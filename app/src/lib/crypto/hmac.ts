// HMAC-SHA256 and hex helpers (pure TypeScript, @noble/hashes), bit-identical to
// the firmware's src/core/Sha256.cpp. Verified against docs/protocol-test-vectors.json.
import { hmac } from '@noble/hashes/hmac.js';
import { sha256 } from '@noble/hashes/sha2.js';
import { bytesToHex as nobleToHex, hexToBytes as nobleFromHex, utf8ToBytes } from '@noble/hashes/utils.js';

export function utf8(s: string): Uint8Array {
  return utf8ToBytes(s);
}

export function hmacSha256(key: Uint8Array | string, msg: Uint8Array | string): Uint8Array {
  return hmac(sha256, typeof key === 'string' ? utf8(key) : key, typeof msg === 'string' ? utf8(msg) : msg);
}

export function hmacHex(key: Uint8Array | string, msg: string): string {
  return toHex(hmacSha256(key, msg));
}

export function toHex(b: Uint8Array): string {
  return nobleToHex(b);
}

export function fromHex(hex: string): Uint8Array {
  if (hex.length % 2 !== 0 || !/^[0-9a-fA-F]*$/.test(hex)) throw new Error('invalid hex');
  return nobleFromHex(hex.toLowerCase());
}

export function isHex(s: unknown, minLen: number, maxLen: number): s is string {
  return typeof s === 'string' && s.length >= minLen && s.length <= maxLen && /^[0-9a-fA-F]*$/.test(s);
}

// Comparison in time independent of where the first difference is.
export function constantTimeEqualHex(a: string, b: string): boolean {
  if (a.length !== b.length) return false;
  const x = a.toLowerCase();
  const y = b.toLowerCase();
  let diff = 0;
  for (let i = 0; i < x.length; i++) diff |= x.charCodeAt(i) ^ y.charCodeAt(i);
  return diff === 0;
}
