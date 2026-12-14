// The full session handshake and framing against a scripted device that uses
// the vector nonces, so every byte the app sends is checked against the values
// the firmware computes.
import { fromHex } from '../lib/crypto/hmac';
import { signFrame, verifyFrame } from '../lib/protocol/auth';
import { type ConnStatus, DeviceConnection, PING_INTERVAL_MS } from '../lib/protocol/connection';
import type { DeviceState } from '../lib/protocol/types';
import { V } from './vectors';

jest.mock('../lib/crypto/random', () => ({
  randomHex: () => require('../../../docs/protocol-test-vectors.json').protocol.cnonce,
  randomBytes: (n: number) => new Uint8Array(n),
}));

const P = V.protocol;
const session = fromHex(P.sessionKeyHex);

class FakeSocket {
  onopen: (() => void) | null = null;
  onmessage: ((e: { data: string }) => void) | null = null;
  onerror: (() => void) | null = null;
  onclose: (() => void) | null = null;
  sent: string[] = [];
  closed = false;
  constructor(public url: string) {}
  send(s: string) {
    this.sent.push(s);
  }
  close() {
    this.closed = true;
  }
  deliver(s: string) {
    this.onmessage?.({ data: s });
  }
}

const open: DeviceConnection[] = [];

function setup() {
  let sock!: FakeSocket;
  const statuses: ConnStatus[] = [];
  const states: DeviceState[] = [];
  const conn = new DeviceConnection({
    deviceId: V.deviceId,
    clientId: P.clientId,
    clientKey: fromHex(P.clientKeyHex),
    onStatus: (s) => statuses.push(s),
    onState: (s) => states.push(s),
    createSocket: (url) => {
      sock = new FakeSocket(url);
      return sock as unknown as WebSocket;
    },
  });
  open.push(conn);
  return { conn, sock: () => sock, statuses, states };
}

async function handshake(t: ReturnType<typeof setup>) {
  const opened = t.conn.open('10.0.0.5');
  const s = t.sock();
  expect(s.url).toBe('ws://10.0.0.5/api/v1/ws');
  s.onopen?.();
  expect(JSON.parse(s.sent[0])).toEqual({ t: 'hello', v: 1, clientId: P.clientId, cnonce: P.cnonce });
  s.deliver(JSON.stringify({ t: 'challenge', nonce: P.nonce, deviceId: V.deviceId }));
  expect(JSON.parse(s.sent[1])).toEqual({ t: 'auth', mac: P.authMac });
  s.deliver(JSON.stringify({ t: 'welcome', proof: P.deviceProof }));
  await opened;
  return s;
}

const stateJson = (seq: number, pos: number) =>
  JSON.stringify({
    ev: 'state',
    seq,
    state: { deviceId: V.deviceId, name: 'n', type: 'dual_shutter', fw: '2.0.0', uptimeS: 1, net: { state: 'READY' }, channels: [{ ch: 1, name: 'a', state: 'stopped', motion: 'idle', position: pos }] },
  });

describe('DeviceConnection', () => {
  afterEach(() => {
    for (const c of open.splice(0)) c.close();
    jest.useRealTimers();
  });

  it('authenticates both ways and signs requests like the firmware', async () => {
    const t = setup();
    const s = await handshake(t);
    expect(t.conn.status).toBe('online');
    const reply = t.conn.request('ping');
    expect(s.sent[2]).toBe(P.clientFrame); // {"op":"ping","seq":1}
    s.deliver(signFrame(session, 's', JSON.stringify({ re: 1, ok: true, seq: 1 })));
    await expect(reply).resolves.toMatchObject({ ok: true, re: 1 });
  });

  it('refuses a device that cannot prove the key', async () => {
    const t = setup();
    const opened = t.conn.open('10.0.0.5');
    const s = t.sock();
    s.onopen?.();
    s.deliver(JSON.stringify({ t: 'challenge', nonce: P.nonce, deviceId: V.deviceId }));
    s.deliver(JSON.stringify({ t: 'welcome', proof: '0'.repeat(64) }));
    await expect(opened).rejects.toMatchObject({ code: 'offline', detail: 'device_not_verified' });
    expect(s.closed).toBe(true);
  });

  it('refuses a different device answering at the address', async () => {
    const t = setup();
    const opened = t.conn.open('10.0.0.5');
    t.sock().onopen?.();
    t.sock().deliver(JSON.stringify({ t: 'challenge', nonce: P.nonce, deviceId: 'C6-00000000' }));
    await expect(opened).rejects.toMatchObject({ detail: 'wrong_device' });
  });

  it('reports unauthorized when the device no longer knows this app', async () => {
    const t = setup();
    const opened = t.conn.open('10.0.0.5');
    t.sock().onopen?.();
    t.sock().deliver(JSON.stringify({ t: 'error', error: 'unknown_client' }));
    await expect(opened).rejects.toMatchObject({ code: 'unauthorized' });
    expect(t.statuses).toContain('unauthorized');
  });

  it('times out a handshake that never finishes', async () => {
    jest.useFakeTimers();
    const t = setup();
    const opened = t.conn.open('10.0.0.5');
    jest.advanceTimersByTime(6001);
    await expect(opened).rejects.toMatchObject({ detail: 'handshake_timeout' });
  });

  it('delivers live state events and ignores replayed ones', async () => {
    const t = setup();
    const s = await handshake(t);
    s.deliver(signFrame(session, 's', stateJson(1, 40)));
    s.deliver(signFrame(session, 's', stateJson(1, 99))); // replay of seq 1
    s.deliver(signFrame(session, 's', stateJson(3, 60)));
    s.deliver(signFrame(session, 's', stateJson(2, 50))); // late but unseen: accepted once
    s.deliver(signFrame(session, 's', stateJson(2, 51))); // seen: dropped
    expect(t.states.map((x) => x.channels[0].position)).toEqual([40, 60, 50]);
  });

  it('drops frames far outside the replay window', async () => {
    const t = setup();
    const s = await handshake(t);
    s.deliver(signFrame(session, 's', stateJson(100, 10)));
    s.deliver(signFrame(session, 's', stateJson(60, 20)));
    expect(t.states).toHaveLength(1);
  });

  it('closes the session on a forged frame', async () => {
    const t = setup();
    const s = await handshake(t);
    const pending = t.conn.request('state');
    s.deliver(`${'a'.repeat(64)}.${stateJson(1, 1)}`);
    await expect(pending).rejects.toMatchObject({ code: 'disconnected' });
    expect(t.statuses[t.statuses.length - 1]).toBe('offline');
  });

  it('maps device errors and timeouts on requests', async () => {
    jest.useFakeTimers();
    const t = setup();
    const opened = t.conn.open('10.0.0.5');
    const s = t.sock();
    s.onopen?.();
    s.deliver(JSON.stringify({ t: 'challenge', nonce: P.nonce, deviceId: V.deviceId }));
    s.deliver(JSON.stringify({ t: 'welcome', proof: P.deviceProof }));
    await opened;
    const bad = t.conn.request('shutter', { ch: 9, action: 'open' });
    const seq = JSON.parse(verifyFrame(session, 'c', s.sent[2])!).seq;
    s.deliver(signFrame(session, 's', JSON.stringify({ re: seq, ok: false, error: 'bad_channel', seq: 1 })));
    await expect(bad).rejects.toMatchObject({ code: 'bad_channel' });
    const slow = t.conn.request('state', {}, 1000);
    jest.advanceTimersByTime(1001);
    await expect(slow).rejects.toMatchObject({ code: 'timeout' });
  });

  it('pings while online and goes offline when a ping is not answered', async () => {
    jest.useFakeTimers();
    const t = setup();
    const s = await handshake(t);
    expect(s.sent).toHaveLength(2);
    jest.advanceTimersByTime(PING_INTERVAL_MS);
    const ping = JSON.parse(verifyFrame(session, 'c', s.sent[2])!);
    expect(ping).toMatchObject({ op: 'ping', seq: 1 });
    s.deliver(signFrame(session, 's', JSON.stringify({ re: ping.seq, ok: true, seq: 1 })));
    await Promise.resolve();
    await Promise.resolve();
    expect(t.conn.status).toBe('online');
    jest.advanceTimersByTime(PING_INTERVAL_MS);
    expect(JSON.parse(verifyFrame(session, 'c', s.sent[3])!)).toMatchObject({ op: 'ping', seq: 2 });
    jest.advanceTimersByTime(5001); // no answer
    await Promise.resolve();
    await Promise.resolve();
    expect(t.conn.status).toBe('offline');
    expect(s.closed).toBe(true);
    jest.advanceTimersByTime(PING_INTERVAL_MS * 3);
    expect(s.sent).toHaveLength(4); // no pings after the session closed
  });

  it('stops pinging when closed', async () => {
    jest.useFakeTimers();
    const t = setup();
    const s = await handshake(t);
    t.conn.close();
    jest.advanceTimersByTime(PING_INTERVAL_MS * 3);
    expect(s.sent).toHaveLength(2);
  });

  it('refuses to send while offline', async () => {
    const t = setup();
    await expect(t.conn.request('ping')).rejects.toMatchObject({ code: 'offline' });
  });
});
