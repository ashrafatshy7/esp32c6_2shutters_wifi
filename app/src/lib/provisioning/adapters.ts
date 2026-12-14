// Real implementations of FlowDeps on top of the native modules.
import { ESPDevice, ESPSecurity, ESPTransport } from '@orbital-systems/react-native-esp-idf-provisioning';
import { Platform } from 'react-native';

import { SmarthomeNative } from '../../../modules/smarthome-native';
import { apSsidFor, SEC2_USERNAME } from '../crypto/pairing';
import { locateDevice } from '../discovery/discovery';
import { DeviceConnection } from '../protocol/connection';
import { claimDevice, getInfo } from '../protocol/http';
import { type DeviceState, parseState } from '../protocol/types';
import type { FlowDeps } from './flow';

// The device's address on its own access point (ESP-IDF SoftAP default).
const DEVICE_AP_HOST = '192.168.4.1';

function esptouchRun(
  p: { ssid: string; bssid?: string; password: string; aesKey: string; reservedHex: string },
  signal: AbortSignal,
  timeoutMs: number,
): Promise<{ address: string }> {
  const native = SmarthomeNative;
  if (!native) return Promise.reject(new Error('esptouch unavailable'));
  if (signal.aborted) return Promise.reject(new Error('cancelled'));
  return new Promise((resolve, reject) => {
    let settled = false;
    const subs = [
      native.addListener('onEsptouchResult', (r) => done(null, { address: r.address })),
      native.addListener('onEsptouchError', (e) => done(new Error(e.message || 'esptouch error'))),
    ];
    const timer = setTimeout(() => done(new Error('timeout')), timeoutMs);
    const onAbort = () => done(new Error('cancelled'));
    signal.addEventListener('abort', onAbort);
    function done(err: Error | null, v?: { address: string }) {
      if (settled) return;
      settled = true;
      clearTimeout(timer);
      signal.removeEventListener('abort', onAbort);
      subs.forEach((s) => s.remove());
      try {
        native!.esptouchStop(); // stops the broadcast and frees the socket
      } catch {
        // already stopped
      }
      if (err) reject(err);
      else resolve(v!);
    }
    native.esptouchStart(p.ssid, p.bssid ?? '', p.password, p.aesKey, p.reservedHex).catch((e: Error) => done(e));
  });
}

// One provisioning session at a time (the native library holds one device).
let apDevice: ESPDevice | null = null;

// True when the phone is on this device's own AP (its API answers at 192.168.4.1).
async function onDeviceAp(apSsid: string): Promise<boolean> {
  const info = await getInfo(DEVICE_AP_HOST, 3000).catch(() => null);
  return info != null && apSsidFor(info.deviceId) === apSsid;
}

export const realDeps: FlowDeps = {
  esptouch: {
    available: () => SmarthomeNative != null,
    run: esptouchRun,
  },
  softap: {
    async join(ssid, password) {
      // Android: the provisioning library requests the network itself
      // (WifiNetworkSpecifier) inside connect(). iOS: NEHotspotConfiguration.
      if (Platform.OS !== 'ios') return;
      try {
        if (!SmarthomeNative) throw new Error('native module unavailable');
        await SmarthomeNative.joinHotspot(ssid, password);
      } catch (e) {
        if ((e as { code?: string }).code === 'E_USER_DENIED') throw new Error('denied');
        // No Hotspot entitlement (free developer team) or iOS refused: if the user
        // joined the device network in Settings, carry on; otherwise ask them to.
        if (await onDeviceAp(ssid)) return;
        throw new Error('manual join needed');
      }
    },
    async connect(apSsid, pop, apPassword) {
      apDevice?.disconnect();
      apDevice = new ESPDevice({ name: apSsid, transport: ESPTransport.softap, security: ESPSecurity.secure2 });
      // Security 2: SRP6a handshake keyed by the device's PoP; a wrong code fails here.
      await apDevice.connect(pop, apPassword, SEC2_USERNAME);
    },
    async provision(ssid, password) {
      if (!apDevice) throw new Error('not connected');
      // Lets the user see a clear "network not visible" error (e.g. 5 GHz only).
      try {
        const list = await apDevice.scanWifiList();
        if (list.length > 0 && !list.some((n) => n.ssid === ssid)) throw new Error('network_not_found');
      } catch (e) {
        if ((e as Error).message === 'network_not_found') throw e;
        // scanning is optional; provisioning reports its own errors
      }
      const res = await apDevice.provision(ssid, password);
      if (res?.status !== 'success') throw new Error(String(res?.status ?? 'provision_failed'));
    },
    async leave(apSsid) {
      try {
        apDevice?.disconnect();
      } finally {
        apDevice = null;
        if (SmarthomeNative) {
          if (Platform.OS === 'ios') SmarthomeNative.forgetHotspot(apSsid);
          else SmarthomeNative.releaseNetworkBinding();
        }
        // Give the phone a moment to return to the home network.
        await new Promise((r) => setTimeout(r, 3000));
      }
    },
  },
  async locate(deviceId, hints, signal, timeoutMs) {
    return locateDevice(deviceId, { hints, signal, timeoutMs });
  },
  async claim(host, p) {
    return claimDevice({ host, deviceId: p.deviceId, claimKey: p.secrets.claimKey, clientId: p.clientId, clientName: p.clientName });
  },
  async connect(host, deviceId, clientId, clientKey) {
    const conn = new DeviceConnection({ deviceId, clientId, clientKey });
    return verifyConnection(conn, host);
  },
};

// Opens a session, reads the state once and closes it again (the app's
// connection manager takes over afterwards).
async function verifyConnection(conn: DeviceConnection, host: string): Promise<DeviceState | null> {
  try {
    await conn.open(host);
    const reply = await conn.request('state');
    return parseState(reply.state);
  } finally {
    conn.close();
  }
}
