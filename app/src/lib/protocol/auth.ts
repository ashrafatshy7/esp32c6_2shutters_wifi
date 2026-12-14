// MACs of the local protocol (docs/PROTOCOL.md), identical to the firmware's
// src/net/LocalProtocol.cpp. All MACs are lower-case hex HMAC-SHA256.
import { constantTimeEqualHex, hmacHex, hmacSha256 } from '../crypto/hmac';

export const PROTOCOL_VERSION = 1;
export const MAX_FRAME = 1024;

const join = (...parts: string[]) => parts.join('|');

export function claimProof(claimKey: Uint8Array, deviceId: string, clientId: string, nonce: string, cnonce: string) {
  return hmacHex(claimKey, join('claim', 'v1', deviceId, clientId, nonce, cnonce));
}

export function clientKeyFor(claimKey: Uint8Array, deviceId: string, clientId: string, nonce: string, cnonce: string) {
  return hmacSha256(claimKey, join('client-key', 'v1', deviceId, clientId, nonce, cnonce));
}

export function claimedProof(clientKey: Uint8Array, deviceId: string, cnonce: string) {
  return hmacHex(clientKey, join('claimed', 'v1', deviceId, cnonce));
}

export function authMac(clientKey: Uint8Array, deviceId: string, clientId: string, nonce: string, cnonce: string) {
  return hmacHex(clientKey, join('auth', 'v1', deviceId, clientId, nonce, cnonce));
}

export function deviceProof(clientKey: Uint8Array, deviceId: string, clientId: string, cnonce: string, nonce: string) {
  return hmacHex(clientKey, join('device', 'v1', deviceId, clientId, cnonce, nonce));
}

export function sessionKey(clientKey: Uint8Array, nonce: string, cnonce: string) {
  return hmacSha256(clientKey, join('session', 'v1', nonce, cnonce));
}

export function macEquals(expected: string, received: unknown): boolean {
  return typeof received === 'string' && /^[0-9a-fA-F]{64}$/.test(received) && constantTimeEqualHex(expected, received);
}

// "<mac>.<json>", mac = HMAC(session, "<dir>.<json>"); dir 'c' = app -> device, 's' = device -> app.
export function signFrame(session: Uint8Array, dir: 'c' | 's', json: string): string {
  return `${hmacHex(session, `${dir}.${json}`)}.${json}`;
}

// Returns the JSON text when the signature is valid, otherwise null.
export function verifyFrame(session: Uint8Array, dir: 'c' | 's', frame: string): string | null {
  if (typeof frame !== 'string' || frame.length < 67 || frame.length > 64 * 1024 || frame[64] !== '.') return null;
  const json = frame.slice(65);
  return macEquals(hmacHex(session, `${dir}.${json}`), frame.slice(0, 64)) ? json : null;
}
