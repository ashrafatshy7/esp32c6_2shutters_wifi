// Remote control through Home Assistant: address checks, finding a controller's
// covers in the entity registry (real unique_id format from the firmware), state
// mapping, and the WebSocket conversation against a scripted Home Assistant.
import { HaClient, HaError } from '../lib/ha/client';
import { applyEntityEvent, channelFromHa, haWebSocketUrl, looksLikeToken, normalizeHaUrl, shutterEntities } from '../lib/ha/mapping';
import { HaRemote } from '../lib/ha/remote';

describe('addresses and tokens', () => {
  it('accepts https only and normalizes', () => {
    expect(normalizeHaUrl('home.duckdns.org/')).toBe('https://home.duckdns.org');
    expect(normalizeHaUrl(' https://Home.DuckDNS.org:8123/ ')).toBe('https://home.duckdns.org:8123');
    expect(normalizeHaUrl('https://x.example/ha/')).toBe('https://x.example/ha');
    expect(normalizeHaUrl('http://home.duckdns.org')).toBeNull();
    expect(normalizeHaUrl('')).toBeNull();
    expect(normalizeHaUrl('https://bad host')).toBeNull();
    expect(normalizeHaUrl('https://a..b')).toBeNull();
    expect(haWebSocketUrl('https://home.duckdns.org')).toBe('wss://home.duckdns.org/api/websocket');
  });
  it('recognizes a JWT-shaped token', () => {
    expect(looksLikeToken('eyJhbGciOi.eyJpc3MiOi.abc_DEF-123')).toBe(true);
    expect(looksLikeToken('password')).toBe(false);
  });
});

const REGISTRY = [
  { entity_id: 'cover.shutters_shutter_1', unique_id: 'f0f5bd0bf8c4_shutter1', platform: 'mqtt', disabled_by: null, name: null, original_name: 'Shutter 1' },
  { entity_id: 'cover.living_room', unique_id: 'f0f5bd0bf8c4_shutter2', platform: 'mqtt', disabled_by: null, name: 'Living room', original_name: 'Shutter 2' },
  { entity_id: 'sensor.shutters_rssi', unique_id: 'f0f5bd0bf8c4_rssi', platform: 'mqtt' },
  { entity_id: 'cover.other', unique_id: 'aabbccddeeff_shutter1', platform: 'mqtt' },
  { entity_id: 'cover.disabled', unique_id: 'f0f5bd0bf8c4_shutter3', platform: 'mqtt', disabled_by: 'user' },
  { entity_id: 'cover.not_mqtt', unique_id: 'f0f5bd0bf8c4_shutter4', platform: 'template' },
];

describe('entity mapping', () => {
  it('finds the controller covers by its device ID, also renamed ones', () => {
    expect(shutterEntities(REGISTRY, 'C6-BD0BF8C4')).toEqual({
      1: { entityId: 'cover.shutters_shutter_1', name: 'Shutter 1' },
      2: { entityId: 'cover.living_room', name: 'Living room' },
    });
    expect(shutterEntities(REGISTRY, 'C6-00000000')).toEqual({});
    expect(shutterEntities(REGISTRY, 'nonsense')).toEqual({});
  });

  it('maps cover states, deriving open/closed/stopped from the position', () => {
    expect(channelFromHa(1, { s: 'open', a: { current_position: 77 } })).toMatchObject({ state: 'stopped', motion: 'idle', position: 77 });
    expect(channelFromHa(1, { s: 'open', a: { current_position: 100 } })).toMatchObject({ state: 'open', position: 100 });
    expect(channelFromHa(1, { s: 'closed', a: {} })).toMatchObject({ state: 'closed', position: 0 });
    expect(channelFromHa(1, { s: 'opening', a: { current_position: 20 } })).toMatchObject({ state: 'opening', motion: 'opening' });
    expect(channelFromHa(1, { s: 'closing', a: { current_position: 150 } })).toMatchObject({ motion: 'closing', position: 100 });
  });

  it('applies subscribe_entities events', () => {
    let st = applyEntityEvent({}, { a: { 'cover.a': { s: 'open', a: { current_position: 50, friendly_name: 'A' } } } });
    st = applyEntityEvent(st, { c: { 'cover.a': { '+': { s: 'closing', a: { current_position: 40 } } } } });
    expect(st['cover.a']).toEqual({ s: 'closing', a: { current_position: 40, friendly_name: 'A' } });
    st = applyEntityEvent(st, { c: { 'cover.a': { '-': { a: ['friendly_name'] } } } });
    expect(st['cover.a']).toEqual({ s: 'closing', a: { current_position: 40 } });
    st = applyEntityEvent(st, { r: ['cover.a'] });
    expect(st).toEqual({});
  });
});

// A scripted Home Assistant WebSocket server.
class FakeHa {
  sockets: FakeSocket[] = [];
  token = 'aaa.bbb.ccc';
  calls: Record<string, unknown>[] = [];
  create = (url: string) => {
    const s = new FakeSocket(url, this);
    this.sockets.push(s);
    setTimeout(() => s.deliver({ type: 'auth_required', ha_version: '2026.12.1' }), 0);
    return s as unknown as WebSocket;
  };
}

class FakeSocket {
  onmessage: ((e: { data: string }) => void) | null = null;
  onerror: (() => void) | null = null;
  onclose: (() => void) | null = null;
  closed = false;
  constructor(public url: string, private ha: FakeHa) {}
  deliver(m: unknown) {
    this.onmessage?.({ data: JSON.stringify(m) });
  }
  send(raw: string) {
    const m = JSON.parse(raw);
    setTimeout(() => this.answer(m), 0);
  }
  private answer(m: Record<string, unknown>) {
    const id = m.id;
    switch (m.type) {
      case 'auth':
        this.deliver(m.access_token === this.ha.token ? { type: 'auth_ok', ha_version: '2026.12.1' } : { type: 'auth_invalid', message: 'Invalid access token' });
        break;
      case 'config/entity_registry/list':
        this.deliver({ id, type: 'result', success: true, result: REGISTRY });
        break;
      case 'subscribe_entities':
        this.deliver({ id, type: 'result', success: true, result: null });
        this.deliver({
          id,
          type: 'event',
          event: { a: { 'cover.shutters_shutter_1': { s: 'open', a: { current_position: 77 } }, 'cover.living_room': { s: 'closed', a: { current_position: 0 } } } },
        });
        break;
      case 'call_service':
        this.ha.calls.push(m);
        this.deliver({ id, type: 'result', success: true, result: { context: {} } });
        break;
      case 'ping':
        this.deliver({ id, type: 'pong' });
        break;
      default:
        this.deliver({ id, type: 'result', success: false, error: { code: 'unknown_command', message: 'Unknown command.' } });
    }
  }
  close() {
    this.closed = true;
  }
}

const flush = () => new Promise((r) => setTimeout(r, 5));

describe('Home Assistant connection', () => {
  it('authenticates, and reports a refused token', async () => {
    const ha = new FakeHa();
    const ok = new HaClient({ url: 'wss://h/api/websocket', token: ha.token, createSocket: ha.create });
    await ok.open();
    expect(ok.haVersion).toBe('2026.12.1');
    await expect(ok.send('nope')).rejects.toMatchObject({ code: 'unknown_command' });
    ok.close();

    const bad = new HaClient({ url: 'wss://h/api/websocket', token: 'x.y.z', createSocket: ha.create });
    await expect(bad.open()).rejects.toMatchObject({ code: 'auth_invalid' });
  });

  it('test() finds which paired devices Home Assistant knows', async () => {
    const ha = new FakeHa();
    const r = await HaRemote.test({ url: 'https://h', token: ha.token }, ['C6-BD0BF8C4', 'C6-11111111'], { createSocket: ha.create });
    expect(r).toEqual({ haVersion: '2026.12.1', found: ['C6-BD0BF8C4'] });
    expect(ha.sockets[0].url).toBe('wss://h/api/websocket');
    expect(ha.sockets[0].closed).toBe(true);
  });

  it('streams shutter state and sends cover services', async () => {
    const ha = new FakeHa();
    const remote = new HaRemote(async () => ({ url: 'https://h', token: ha.token }), { createSocket: ha.create });
    const seen: { channels: unknown; available: boolean }[] = [];
    await remote.attach('C6-BD0BF8C4', { onChannels: (channels, available) => seen.push({ channels, available }), onClosed: () => undefined }, { 1: 'Kitchen' });
    await flush();
    expect(seen.at(-1)).toEqual({
      available: true,
      channels: [
        { ch: 1, name: 'Kitchen', state: 'stopped', motion: 'idle', position: 77, estimated: true },
        { ch: 2, name: 'Living room', state: 'closed', motion: 'idle', position: 0, estimated: true },
      ],
    });

    await remote.shutter('C6-BD0BF8C4', 1, 'open');
    await remote.shutter('C6-BD0BF8C4', 'all', 'stop');
    await remote.shutter('C6-BD0BF8C4', 2, 'position', 42.4);
    expect(ha.calls.map(({ service, target, service_data }) => ({ service, target, service_data }))).toEqual([
      { service: 'open_cover', target: { entity_id: ['cover.shutters_shutter_1'] }, service_data: {} },
      { service: 'stop_cover', target: { entity_id: ['cover.shutters_shutter_1', 'cover.living_room'] }, service_data: {} },
      { service: 'set_cover_position', target: { entity_id: ['cover.living_room'] }, service_data: { position: 42 } },
    ]);
    await expect(remote.shutter('C6-BD0BF8C4', 3, 'open')).rejects.toMatchObject({ code: 'bad_channel' });
    remote.close();
  });

  it('rejects a device Home Assistant does not know, and works without setup', async () => {
    const ha = new FakeHa();
    const remote = new HaRemote(async () => ({ url: 'https://h', token: ha.token }), { createSocket: ha.create });
    const l = { onChannels: () => undefined, onClosed: () => undefined };
    await expect(remote.attach('C6-11111111', l)).rejects.toMatchObject({ code: 'not_in_ha' });
    remote.close();
    const off = new HaRemote(async () => null);
    await expect(off.attach('C6-BD0BF8C4', l)).rejects.toBeInstanceOf(HaError);
  });

  it('tells listeners when the link drops', async () => {
    const ha = new FakeHa();
    const remote = new HaRemote(async () => ({ url: 'https://h', token: ha.token }), { createSocket: ha.create });
    const closed: string[] = [];
    await remote.attach('C6-BD0BF8C4', { onChannels: () => undefined, onClosed: (e) => closed.push(e.code) });
    ha.sockets[0].onclose?.();
    expect(closed).toEqual(['closed']);
  });
});
