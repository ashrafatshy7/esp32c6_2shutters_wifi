import { hostsToProbe, intToIp, ipToInt } from '../lib/discovery/subnet';
import { backoffMs } from '../lib/net/backoff';
import { cleanName, utf8Length } from '../lib/text';

describe('subnet', () => {
  it('converts addresses', () => {
    expect(ipToInt('192.168.1.10')).toBe(0xc0a8010a);
    expect(intToIp(0xc0a8010a)).toBe('192.168.1.10');
    expect(ipToInt('1.2.3')).toBeNull();
    expect(ipToInt('1.2.3.256')).toBeNull();
    expect(ipToInt('a.b.c.d')).toBeNull();
  });
  it('lists the /24 without network, broadcast and the phone', () => {
    const h = hostsToProbe('192.168.1.10', '255.255.255.0');
    expect(h).toHaveLength(253);
    expect(h[0]).toBe('192.168.1.1');
    expect(h).not.toContain('192.168.1.10');
    expect(h).not.toContain('192.168.1.255');
  });
  it('limits big subnets to the /24 and handles small ones', () => {
    expect(hostsToProbe('10.1.2.3', '255.255.0.0')).toHaveLength(253);
    expect(hostsToProbe('10.1.2.3', '255.255.255.248')).toEqual(['10.1.2.1', '10.1.2.2', '10.1.2.4', '10.1.2.5', '10.1.2.6']);
    expect(hostsToProbe('10.1.2.3', null)).toHaveLength(253);
    expect(hostsToProbe('bad', null)).toEqual([]);
  });
});

describe('names (UTF-8 limits of the device)', () => {
  it('counts bytes', () => {
    expect(utf8Length('abc')).toBe(3);
    expect(utf8Length('שלום')).toBe(8);
    expect(utf8Length('مرحبا')).toBe(10);
    expect(utf8Length('😀')).toBe(4);
  });
  it('cuts by bytes without splitting characters and removes control characters', () => {
    const he = 'תריס בסלון הגדול ליד המרפסת';
    const out = cleanName(he, 31);
    expect(utf8Length(out)).toBeLessThanOrEqual(31);
    expect(he.startsWith(out)).toBe(true);
    expect(cleanName('  a\u0007b\n ', 31)).toBe('ab');
    expect(cleanName('😀😀', 5)).toBe('😀');
  });
});

describe('reconnect backoff', () => {
  it('doubles up to 30 s', () => {
    expect([0, 1, 2, 3, 4, 5, 6, 20].map(backoffMs)).toEqual([1000, 2000, 4000, 8000, 16000, 30000, 30000, 30000]);
    expect(backoffMs(-1)).toBe(1000);
  });
});
