// Device-side limits are in UTF-8 bytes (firmware: config/Config.h,
// identity/ClientRegistry.h). Hebrew and Arabic letters take 2 bytes each, so
// names are cut by bytes, never in the middle of a character.
export const DEVICE_NAME_BYTES = 31;
export const SHUTTER_NAME_BYTES = 31;
export const CLIENT_NAME_BYTES = 40;

export function utf8Length(s: string): number {
  let n = 0;
  for (const ch of s) {
    const cp = ch.codePointAt(0)!;
    n += cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
  }
  return n;
}

// Trims, removes control characters (the device refuses them) and cuts to maxBytes.
export function cleanName(s: string, maxBytes: number): string {
  let out = '';
  let n = 0;
  for (const ch of s.trim().replace(/[\u0000-\u001f\u007f]/g, '')) {
    const len = utf8Length(ch);
    if (n + len > maxBytes) break;
    out += ch;
    n += len;
  }
  return out.trim();
}
