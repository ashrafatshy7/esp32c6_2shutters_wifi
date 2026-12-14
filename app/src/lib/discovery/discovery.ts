// Finding devices on the local network:
//  1. mDNS / Bonjour: service _smarthome._tcp, TXT id=<deviceId> (fast, preferred)
//  2. fallback: GET /api/v1/info on every address of the phone's /24 subnet
//     (networks that block multicast, or iOS without the local-network grant)
// Every candidate is confirmed with /api/v1/info before it is used.
import NetInfo from '@react-native-community/netinfo';

import { SmarthomeNative } from '../../../modules/smarthome-native';
import { getInfo } from '../protocol/http';
import type { DeviceInfo } from '../protocol/types';
import { hostsToProbe } from './subnet';

export const SERVICE_TYPE = '_smarthome._tcp.';

export type Found = { host: string; info: DeviceInfo; via: 'mdns' | 'scan' | 'known' };

type Options = { signal?: AbortSignal; timeoutMs?: number };

const sleep = (ms: number, signal?: AbortSignal) =>
  new Promise<void>((resolve) => {
    const t = setTimeout(resolve, ms);
    signal?.addEventListener('abort', () => {
      clearTimeout(t);
      resolve();
    });
  });

export async function browseMdns(onFound: (f: Found) => void, { signal, timeoutMs = 6000 }: Options = {}) {
  const native = SmarthomeNative;
  if (!native) return;
  const seen = new Set<string>();
  const sub = native.addListener('onServiceFound', async (s) => {
    const id = s.txt?.id;
    const host = s.addresses?.[0];
    if (!host || seen.has(host)) return;
    seen.add(host);
    const info = await getInfo(host);
    if (info && (!id || info.deviceId === id)) onFound({ host, info, via: 'mdns' });
  });
  try {
    native.mdnsStart(SERVICE_TYPE);
    await sleep(timeoutMs, signal);
  } finally {
    native.mdnsStop();
    sub.remove();
  }
}

export async function scanSubnet(onFound: (f: Found) => void, { signal }: Options = {}) {
  const net = await NetInfo.fetch('wifi');
  if (net.type !== 'wifi' || !net.details) return;
  const details = net.details as { ipAddress?: string | null; subnet?: string | null };
  if (!details.ipAddress) return;
  const hosts = hostsToProbe(details.ipAddress, details.subnet);
  let next = 0;
  const worker = async () => {
    while (next < hosts.length && !signal?.aborted) {
      const host = hosts[next++];
      const info = await getInfo(host, 1500);
      if (info) onFound({ host, info, via: 'scan' });
    }
  };
  await Promise.all(Array.from({ length: 24 }, worker));
}

// Every device on the network (Discovery screen). Results arrive through onFound.
export async function discoverAll(onFound: (f: Found) => void, { signal, timeoutMs = 8000 }: Options = {}) {
  const byId = new Map<string, Found>();
  const report = (f: Found) => {
    if (signal?.aborted || byId.has(f.info.deviceId)) return;
    byId.set(f.info.deviceId, f);
    onFound(f);
  };
  await Promise.all([browseMdns(report, { signal, timeoutMs }), scanSubnet(report, { signal })]);
  return [...byId.values()];
}

export class NotFoundError extends Error {
  constructor() {
    super('device_not_found');
  }
}

// One device by its ID: known addresses first, then mDNS, then the subnet scan;
// repeated until timeoutMs (a freshly provisioned device needs a few seconds).
export async function locateDevice(
  deviceId: string,
  { signal, timeoutMs = 45000, hints = [] }: Options & { hints?: string[] },
): Promise<Found> {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline && !signal?.aborted) {
    for (const host of hints) {
      const info = await getInfo(host, 2000);
      if (info?.deviceId === deviceId) return { host, info, via: 'known' };
    }
    const inner = new AbortController();
    const abort = () => inner.abort();
    signal?.addEventListener('abort', abort);
    let hit: Found | null = null;
    const take = (f: Found) => {
      if (f.info.deviceId === deviceId && !hit) {
        hit = f;
        inner.abort();
      }
    };
    await browseMdns(take, { signal: inner.signal, timeoutMs: 5000 });
    if (!hit) await scanSubnet(take, { signal: inner.signal });
    signal?.removeEventListener('abort', abort);
    if (hit) return hit;
    await sleep(2000, signal);
  }
  throw new NotFoundError();
}
