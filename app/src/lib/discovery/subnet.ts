// IPv4 helpers for the discovery fallback (pure, tested).

export function ipToInt(ip: string): number | null {
  const parts = ip.split('.');
  if (parts.length !== 4) return null;
  let n = 0;
  for (const p of parts) {
    if (!/^\d{1,3}$/.test(p)) return null;
    const v = Number(p);
    if (v > 255) return null;
    n = n * 256 + v;
  }
  return n;
}

export function intToIp(n: number): string {
  return [24, 16, 8, 0].map((s) => (n >>> s) & 255).join('.');
}

// Hosts to probe around the phone's address: the whole subnet when it is /24 or
// smaller, otherwise the /24 the phone is in (home networks are almost always /24).
export function hostsToProbe(ip: string, mask: string | null | undefined): string[] {
  const addr = ipToInt(ip);
  if (addr === null) return [];
  let m = mask ? ipToInt(mask) : null;
  if (m === null || m === 0) m = 0xffffff00;
  if ((m >>> 0) < 0xffffff00) m = 0xffffff00;
  const net = (addr & m) >>> 0;
  const bcast = (net | (~m >>> 0)) >>> 0;
  const out: string[] = [];
  for (let h = net + 1; h < bcast; h++) if (h !== addr) out.push(intToIp(h));
  return out;
}
