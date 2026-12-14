import { fromHex, toHex } from '../lib/crypto/hmac';
import { authMac, claimedProof, claimProof, clientKeyFor, deviceProof, macEquals, sessionKey, signFrame, verifyFrame } from '../lib/protocol/auth';
import { parseInfo, parseState } from '../lib/protocol/types';
import { V } from './vectors';

const P = V.protocol;
const claimKey = fromHex(V.secrets.claimKeyHex);
const clientKey = fromHex(P.clientKeyHex);
const session = fromHex(P.sessionKeyHex);

describe('protocol MACs (same values as the firmware)', () => {
  it('claim', () => {
    expect(claimProof(claimKey, V.deviceId, P.clientId, P.nonce, P.cnonce)).toBe(P.claimProof);
    expect(toHex(clientKeyFor(claimKey, V.deviceId, P.clientId, P.nonce, P.cnonce))).toBe(P.clientKeyHex);
    expect(claimedProof(clientKey, V.deviceId, P.cnonce)).toBe(P.claimedProof);
  });
  it('session handshake', () => {
    expect(authMac(clientKey, V.deviceId, P.clientId, P.nonce, P.cnonce)).toBe(P.authMac);
    expect(deviceProof(clientKey, V.deviceId, P.clientId, P.cnonce, P.nonce)).toBe(P.deviceProof);
    expect(toHex(sessionKey(clientKey, P.nonce, P.cnonce))).toBe(P.sessionKeyHex);
  });
  it('frames', () => {
    expect(signFrame(session, 'c', P.clientFrameJson)).toBe(P.clientFrame);
    expect(signFrame(session, 's', P.deviceFrameJson)).toBe(P.deviceFrame);
    expect(verifyFrame(session, 's', P.deviceFrame)).toBe(P.deviceFrameJson);
  });
  it('rejects tampered, reflected or malformed frames', () => {
    expect(verifyFrame(session, 's', P.deviceFrame.replace('"seq":1', '"seq":2'))).toBeNull();
    expect(verifyFrame(session, 's', P.clientFrame)).toBeNull(); // app's own frame reflected back
    expect(verifyFrame(session, 's', 'x')).toBeNull();
    expect(verifyFrame(session, 's', `${'0'.repeat(64)}.{}`)).toBeNull();
    expect(verifyFrame(fromHex('00'.repeat(32)), 's', P.deviceFrame)).toBeNull();
  });
  it('macEquals only accepts 64 hex characters', () => {
    expect(macEquals(P.authMac, P.authMac.toUpperCase())).toBe(true);
    expect(macEquals(P.authMac, P.authMac.slice(0, 63))).toBe(false);
    expect(macEquals(P.authMac, 42)).toBe(false);
    expect(macEquals(P.authMac, null)).toBe(false);
  });
});

describe('message validation', () => {
  const info = {
    protocol: 1, deviceId: V.deviceId, deviceType: 'dual_shutter', name: 'Living room', model: 'm', firmwareVersion: '2.0.0',
    channels: 2, capabilities: ['open', 'close', 'stop', 'position', 7], positionEstimated: true, claimed: false, pairing: true,
    provSession: '00112233445566778899aabbccddeeff',
  };
  it('accepts a valid info answer', () => {
    const p = parseInfo(info)!;
    expect(p.deviceId).toBe(V.deviceId);
    expect(p.capabilities).toEqual(['open', 'close', 'stop', 'position']);
    expect(p.provSession).toBe(info.provSession);
  });
  it('rejects wrong protocol or ID', () => {
    expect(parseInfo({ ...info, protocol: 2 })).toBeNull();
    expect(parseInfo({ ...info, deviceId: 'C6-cafe' })).toBeNull();
    expect(parseInfo(null)).toBeNull();
    expect(parseInfo([])).toBeNull();
    expect(parseInfo({ ...info, provSession: 'nothex' })?.provSession).toBeUndefined();
  });
  it('clamps state values', () => {
    const s = parseState({
      deviceId: V.deviceId, name: 'n', type: 't', fw: '2', uptimeS: 5,
      net: { state: 'READY', ssid: 'home', rssi: 50, ip: '10.0.0.2', mqtt: 'weird', pairing: true },
      channels: [{ ch: 1, name: 'a', state: 'open', motion: 'spinning', position: 140 }, { nope: true }],
    })!;
    expect(s.net.rssi).toBe(0);
    expect(s.net.mqtt).toBe('off');
    expect(s.channels).toHaveLength(1);
    expect(s.channels[0].position).toBe(100);
    expect(s.channels[0].motion).toBe('idle');
    expect(parseState({ deviceId: 1 })).toBeNull();
  });
});
