// Keeps one authenticated session per paired device while the app is in the
// foreground, reconnects with exponential backoff, follows address changes
// (DHCP) through discovery, and feeds live state (including changes made with
// the physical buttons or the RF remote) into the store.
// Away from home (device not on the local network) the shutters are controlled
// through the user's Home Assistant when it is set up in the app (lib/ha); the
// app switches back to the direct local session when the phone is home again.
import NetInfo from '@react-native-community/netinfo';
import { AppState as RNAppState, type AppStateStatus } from 'react-native';

import { locateDevice } from '../discovery/discovery';
import { HaError } from '../ha/client';
import { HaRemote } from '../ha/remote';
import { backoffMs } from './backoff';
import { DeviceConnection, type Reply, RequestError } from '../protocol/connection';
import { getInfo } from '../protocol/http';
import { type ChannelState, type DeviceState, parseState, type ShutterAction } from '../protocol/types';
import { deleteDeviceKey, getClientId, loadDeviceKey, loadHaToken } from '../../state/secure';
import { type Device, useApp } from '../../state/store';

export const haRemote = new HaRemote(async () => {
  const url = useApp.getState().settings.haUrl;
  if (!url) return null;
  const token = await loadHaToken();
  return token ? { url, token } : null;
});

// The device's state while it is reached through Home Assistant: the shutters
// are live, the rest is what the device last reported locally.
function remoteState(id: string, prev: DeviceState | undefined, dev: Device | undefined, channels: ChannelState[]): DeviceState {
  return {
    deviceId: id,
    name: dev?.name ?? prev?.name ?? '',
    type: prev?.type ?? dev?.type ?? '',
    fw: prev?.fw ?? dev?.firmware ?? '',
    uptimeS: prev?.uptimeS ?? 0,
    net: prev?.net ?? { state: '', ssid: '', rssi: 0, ip: '', mqtt: 'connected', pairing: false },
    channels,
  };
}

type Entry = {
  conn: DeviceConnection | null;
  remote: boolean; // controlled through Home Assistant right now
  attempt: number;
  timer: ReturnType<typeof setTimeout> | null;
  connecting: boolean;
};


class DeviceManager {
  private entries = new Map<string, Entry>();
  private active = RNAppState.currentState === 'active';
  private started = false;
  private inflight = new Map<string, Promise<Reply>>();

  start() {
    if (this.started) return;
    this.started = true;
    RNAppState.addEventListener('change', (s: AppStateStatus) => {
      const wasActive = this.active;
      this.active = s === 'active';
      if (this.active && !wasActive) this.connectAll(true);
      if (!this.active && wasActive) this.closeAll();
    });
    NetInfo.addEventListener((n) => {
      if (n.isConnected && this.active) this.connectAll(true);
    });
    useApp.subscribe((s, prev) => {
      if (s.devices !== prev.devices) {
        for (const id of this.entries.keys()) if (!s.devices[id]) this.drop(id);
        this.connectAll(false);
      }
      if (s.settings.haUrl !== prev.settings.haUrl) this.remoteConfigChanged();
    });
    this.connectAll(false);
  }

  private entry(id: string): Entry {
    let e = this.entries.get(id);
    if (!e) {
      e = { conn: null, remote: false, attempt: 0, timer: null, connecting: false };
      this.entries.set(id, e);
    }
    return e;
  }

  connectAll(now: boolean) {
    if (!this.active) return;
    for (const id of Object.keys(useApp.getState().devices)) {
      const e = this.entry(id);
      if (e.conn?.status === 'online' || e.connecting) continue;
      if (e.remote && !now) continue; // remote: looked for locally again on network changes
      if (now) {
        e.attempt = 0;
        if (e.timer) clearTimeout(e.timer);
        e.timer = null;
      }
      if (!e.timer) void this.connect(id);
    }
  }

  private closeAll() {
    for (const [id, e] of this.entries) {
      if (e.timer) clearTimeout(e.timer);
      e.timer = null;
      e.conn?.close();
      e.conn = null;
      e.remote = false;
      useApp.getState().setStatus(id, 'idle');
    }
    haRemote.close();
  }

  private drop(id: string) {
    const e = this.entries.get(id);
    if (!e) return;
    if (e.timer) clearTimeout(e.timer);
    e.conn?.close();
    if (e.remote) haRemote.detach(id);
    this.entries.delete(id);
  }

  // The Home Assistant address or token was changed in the settings.
  remoteConfigChanged() {
    haRemote.close();
    for (const [id, e] of this.entries) {
      if (!e.remote) continue;
      e.remote = false;
      useApp.getState().setStatus(id, 'offline');
    }
    this.connectAll(true);
  }

  // Control through Home Assistant. Returns false when it is not set up or fails.
  private async connectRemote(id: string): Promise<boolean> {
    if (!useApp.getState().settings.haUrl) return false;
    const e = this.entry(id);
    e.conn?.close();
    e.conn = null;
    const names = Object.fromEntries((useApp.getState().live[id]?.channels ?? []).map((c) => [c.ch, c.name]));
    if (!e.remote) useApp.getState().setStatus(id, 'connecting');
    e.remote = true;
    try {
      await haRemote.attach(
        id,
        {
          onChannels: (channels, available) => {
            if (!this.entries.get(id)?.remote) return;
            const s = useApp.getState();
            s.setVia(id, 'remote');
            s.setLive(id, remoteState(id, s.live[id], s.devices[id], channels));
            s.setStatus(id, available ? 'online' : 'offline');
          },
          onClosed: () => {
            const en = this.entries.get(id);
            if (!en?.remote) return;
            en.remote = false;
            useApp.getState().setStatus(id, 'offline');
            this.schedule(id);
          },
        },
        names,
      );
      e.attempt = 0;
      return true;
    } catch {
      e.remote = false;
      return false;
    }
  }

  private schedule(id: string) {
    const e = this.entry(id);
    if (!this.active || e.timer || !useApp.getState().devices[id]) return;
    const delay = backoffMs(e.attempt++);
    e.timer = setTimeout(() => {
      e.timer = null;
      void this.connect(id);
    }, delay);
  }

  private async connect(id: string) {
    const e = this.entry(id);
    const app = useApp.getState();
    const dev = app.devices[id];
    if (!dev || e.connecting || !this.active) return;
    e.connecting = true;
    try {
      const key = await loadDeviceKey(id);
      if (!key) {
        app.setStatus(id, 'unauthorized');
        return;
      }
      // Look for the device on the local network (only when the phone is on Wi-Fi / Ethernet).
      const net = await NetInfo.fetch();
      let host: string | null = null;
      if (net.type === 'wifi' || net.type === 'ethernet') {
        host = dev.host;
        if (!(await getInfo(host, 2500))) {
          // Address changed (DHCP) or device not here: look for it by ID.
          try {
            const found = await locateDevice(id, { hints: [host], timeoutMs: 8000 });
            host = found.host;
            useApp.getState().updateDevice(id, { host });
          } catch {
            host = null;
          }
        }
      }
      if (!host) {
        // Not reachable locally (away from home): try Home Assistant.
        if (await this.connectRemote(id)) return;
        app.setStatus(id, 'offline');
        this.schedule(id);
        return;
      }
      if (e.remote) {
        e.remote = false;
        haRemote.detach(id);
      }
      const clientId = await getClientId();
      e.conn?.close();
      const conn = new DeviceConnection({
        deviceId: id,
        clientId,
        clientKey: key,
        onStatus: (s) => {
          if (this.entries.get(id)?.conn !== conn) return;
          useApp.getState().setStatus(id, s);
          if (s === 'offline') this.schedule(id);
        },
        onState: (st) => {
          useApp.getState().setLive(id, st);
          if (st.name && st.name !== useApp.getState().devices[id]?.name) {
            // renamed elsewhere (another phone, Home Assistant, web page)
            useApp.getState().updateDevice(id, { name: st.name });
          }
        },
      });
      e.conn = conn;
      await conn.open(host);
      e.attempt = 0;
      useApp.getState().setVia(id, 'local');
      const reply = await conn.request('state');
      const st = parseState(reply.state);
      if (st) useApp.getState().setLive(id, st);
    } catch (err) {
      if (err instanceof RequestError && err.code === 'unauthorized') {
        useApp.getState().setStatus(id, 'unauthorized');
      } else {
        this.schedule(id);
      }
    } finally {
      e.connecting = false;
    }
  }

  // Sends one command. The same command to the same device while an identical
  // one is still waiting for its answer is not sent twice (double taps).
  request(id: string, op: string, params: Record<string, unknown> = {}): Promise<Reply> {
    const e = this.entries.get(id);
    const key = `${id}|${op}|${JSON.stringify(params)}`;
    const existing = this.inflight.get(key);
    if (existing) return existing;
    let p: Promise<Reply>;
    if (e?.remote) {
      // Through Home Assistant only the shutters can be controlled.
      if (op !== 'shutter') return Promise.reject(new RequestError('remote_unsupported'));
      const position = typeof params.position === 'number' ? params.position : undefined;
      p = haRemote.shutter(id, params.ch as number | 'all', params.action as ShutterAction, position).then(
        (): Reply => ({ re: 0, ok: true }),
        (err: unknown) => {
          throw new RequestError(err instanceof HaError ? err.code : 'failed');
        },
      );
    } else {
      const conn = e?.conn;
      if (!conn || conn.status !== 'online') {
        this.connectAll(true);
        return Promise.reject(new RequestError('offline'));
      }
      p = conn.request(op, params);
    }
    p = p.finally(() => this.inflight.delete(key));
    this.inflight.set(key, p);
    return p;
  }

  shutter(id: string, ch: number | 'all', action: ShutterAction, position?: number) {
    return this.request(id, 'shutter', position === undefined ? { ch, action } : { ch, action, position });
  }

  // Group control: every channel of every given device, in parallel.
  async group(ids: string[], action: Exclude<ShutterAction, 'position'>) {
    return Promise.allSettled(ids.map((id) => this.shutter(id, 'all', action)));
  }

  // Removes the device from this app. The device is asked to forget this app's
  // key as well (so the key is useless even if it were ever recovered); when the
  // device is offline the local key is still deleted.
  async forget(id: string) {
    try {
      const clientId = await getClientId();
      await this.request(id, 'client_remove', { clientId });
    } catch {
      // offline: the device keeps the entry until removed from another app or reset
    }
    this.drop(id);
    await deleteDeviceKey(id);
    useApp.getState().removeDevice(id);
  }

  // Resolves true once the device's session is up (or false after timeoutMs).
  async waitOnline(id: string, timeoutMs = 10000): Promise<boolean> {
    const deadline = Date.now() + timeoutMs;
    this.connectAll(true);
    while (Date.now() < deadline) {
      if (this.entries.get(id)?.conn?.status === 'online') return true;
      await new Promise((r) => setTimeout(r, 250));
    }
    return false;
  }

  reconnect(id: string) {
    const e = this.entry(id);
    e.attempt = 0;
    if (e.timer) clearTimeout(e.timer);
    e.timer = null;
    void this.connect(id);
  }
}

export const deviceManager = new DeviceManager();
