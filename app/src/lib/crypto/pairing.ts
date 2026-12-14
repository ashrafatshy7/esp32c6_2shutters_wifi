// Device identity and pairing secrets, derived from the setup code printed on the
// device (serial console `pairing` / label). Same derivation as the firmware (src/identity/SetupCode.cpp),
// specified in docs/PROTOCOL.md:
//   AP password  = B32(HMAC(code, "softap-psk|"   + deviceId))[0..16]
//   PoP          = B32(HMAC(code, "softap-pop|"   + deviceId))[0..16]
//   ESPTouch key = B32(HMAC(code, "esptouch-key|" + deviceId))[0..16]
//   claim key    =      HMAC(code, "claim-key|"    + deviceId)
// The setup code is only kept in memory during pairing; afterwards the app keeps
// the per-app key the device gave it (secure storage), never the code.
import { hmacSha256 } from './hmac';

export const CROCKFORD = '0123456789ABCDEFGHJKMNPQRSTVWXYZ';
export const SETUP_CODE_LEN = 12;
export const AP_SSID_PREFIX = 'SmartHome-C6-';
export const SEC2_USERNAME = 'wifiprov';
export const DEVICE_ID_RE = /^C6-[0-9A-F]{8}$/;

export type PairingSecrets = {
  apPassword: string;
  pop: string;
  esptouchKey: string;
  claimKey: Uint8Array;
};

export type PairingInfo = {
  deviceId: string;
  setupCode: string; // normalized, 12 characters
  type: string;
};

export function base32(data: Uint8Array, chars: number): string {
  let out = '';
  let acc = 0;
  let bits = 0;
  let pos = 0;
  while (out.length < chars) {
    if (bits < 5) {
      acc = ((acc << 8) | (pos < data.length ? data[pos] : 0)) & 0xffff;
      pos++;
      bits += 8;
    }
    out += CROCKFORD[(acc >> (bits - 5)) & 0x1f];
    bits -= 5;
  }
  return out;
}

// Upper-cases, drops dashes and spaces, maps look-alikes (O->0, I/L->1).
export function normalizeSetupCode(input: string): string | null {
  let out = '';
  for (const raw of input.toUpperCase()) {
    if (raw === '-' || raw === ' ') continue;
    const c = raw === 'O' ? '0' : raw === 'I' || raw === 'L' ? '1' : raw;
    if (!CROCKFORD.includes(c)) return null;
    out += c;
    if (out.length > SETUP_CODE_LEN) return null;
  }
  return out.length === SETUP_CODE_LEN ? out : null;
}

export function formatSetupCode(code: string): string {
  return `${code.slice(0, 4)}-${code.slice(4, 8)}-${code.slice(8, 12)}`;
}

export function apSsidFor(deviceId: string): string {
  return AP_SSID_PREFIX + deviceId.slice(-4);
}

export function derive(code: string, deviceId: string, label: string): Uint8Array {
  return hmacSha256(code, `${label}|${deviceId}`);
}

export function derivePairingSecrets(code: string, deviceId: string): PairingSecrets {
  return {
    apPassword: base32(derive(code, deviceId, 'softap-psk'), 16),
    pop: base32(derive(code, deviceId, 'softap-pop'), 16),
    esptouchKey: base32(derive(code, deviceId, 'esptouch-key'), 16),
    claimKey: derive(code, deviceId, 'claim-key'),
  };
}
