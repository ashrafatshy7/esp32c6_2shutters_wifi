// Plain HTTP calls of the local API: public info and the claim (pairing).
import { randomHex } from '../crypto/random';
import { claimedProof, claimProof, clientKeyFor, macEquals } from './auth';
import { type DeviceInfo, parseInfo } from './types';

export class HttpError extends Error {
  constructor(
    public readonly status: number,
    public readonly code: string,
  ) {
    super(`${status} ${code}`);
  }
}

export async function fetchJson(url: string, init: RequestInit & { timeoutMs?: number } = {}): Promise<unknown> {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), init.timeoutMs ?? 4000);
  try {
    const res = await fetch(url, { ...init, signal: controller.signal, headers: { Accept: 'application/json', ...init.headers } });
    const text = await res.text();
    let body: unknown = null;
    try {
      body = text ? JSON.parse(text) : null;
    } catch {
      throw new HttpError(res.status, 'bad_json');
    }
    if (!res.ok) {
      const code = typeof body === 'object' && body && 'error' in body ? String((body as { error: unknown }).error) : 'http_error';
      throw new HttpError(res.status, code);
    }
    return body;
  } finally {
    clearTimeout(timer);
  }
}

export async function getInfo(host: string, timeoutMs = 3000): Promise<DeviceInfo | null> {
  try {
    return parseInfo(await fetchJson(`http://${host}/api/v1/info`, { timeoutMs }));
  } catch {
    return null;
  }
}

export type ClaimParams = {
  host: string;
  deviceId: string;
  claimKey: Uint8Array;
  clientId: string;
  clientName: string;
};

// Proves knowledge of the setup code and receives this app's own key. The
// device proves in return that it knows the same code (mutual authentication),
// so a look-alike device on the network cannot capture the pairing.
export async function claimDevice(p: ClaimParams): Promise<Uint8Array> {
  const challenge = await fetchJson(`http://${p.host}/api/v1/claim`, { timeoutMs: 5000 });
  const c = challenge as { nonce?: unknown; deviceId?: unknown };
  if (typeof c?.nonce !== 'string' || !/^[0-9a-f]{32}$/.test(c.nonce)) throw new HttpError(0, 'bad_challenge');
  if (c.deviceId !== p.deviceId) throw new HttpError(0, 'wrong_device');
  const cnonce = randomHex(16);
  const proof = claimProof(p.claimKey, p.deviceId, p.clientId, c.nonce, cnonce);
  const reply = (await fetchJson(`http://${p.host}/api/v1/claim`, {
    method: 'POST',
    timeoutMs: 6000,
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ clientId: p.clientId, clientName: p.clientName, nonce: c.nonce, clientNonce: cnonce, proof }),
  })) as { ok?: unknown; proof?: unknown };
  const key = clientKeyFor(p.claimKey, p.deviceId, p.clientId, c.nonce, cnonce);
  if (reply?.ok !== true || !macEquals(claimedProof(key, p.deviceId, cnonce), reply.proof)) {
    throw new HttpError(0, 'device_not_verified');
  }
  return key;
}
