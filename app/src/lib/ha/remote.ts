// Remote control through the user's own Home Assistant, used when a device is
// not reachable on the local network (away from home). The device already
// reports to Home Assistant over MQTT, so nothing changes on the device:
//   app --HTTPS/WSS--> Home Assistant --MQTT--> device
// One WebSocket serves every device. Only shutter control and live shutter
// state go this way; device settings, pairing etc. stay local-only.
import { channelFromHa, haWebSocketUrl, applyEntityEvent, type HaShutter, type HaStates, isAvailable, shutterEntities, type RegistryEntry } from './mapping';
import { HaClient, HaError } from './client';
import type { ChannelState, ShutterAction } from '../protocol/types';

export type RemoteListener = {
  onChannels: (channels: ChannelState[], available: boolean) => void;
  onClosed: (reason: HaError) => void;
};

export type HaCredentials = { url: string; token: string };

type Opts = { createSocket?: (url: string) => WebSocket };

export class HaRemote {
  private client: HaClient | null = null;
  private opening: Promise<HaClient> | null = null;
  private registry: RegistryEntry[] | null = null;
  private states: HaStates = {};
  private subscribed = new Set<string>();
  private map = new Map<string, Record<number, HaShutter>>();
  private listeners = new Map<string, RemoteListener>();
  private names = new Map<string, Record<number, string>>(); // channel names from the device's last local state

  constructor(
    private readonly credentials: () => Promise<HaCredentials | null>,
    private readonly o: Opts = {},
  ) {}

  private async ensure(): Promise<HaClient> {
    if (this.client?.isOpen) return this.client;
    if (this.opening) return this.opening;
    this.opening = (async () => {
      const cred = await this.credentials();
      if (!cred) throw new HaError('not_configured');
      const client = new HaClient({
        url: haWebSocketUrl(cred.url),
        token: cred.token,
        createSocket: this.o.createSocket,
        onClose: (reason) => this.onClientClosed(client, reason),
      });
      await client.open();
      this.client = client;
      this.registry = null;
      this.states = {};
      this.subscribed.clear();
      this.map.clear();
      return client;
    })().finally(() => {
      this.opening = null;
    });
    return this.opening;
  }

  private onClientClosed(client: HaClient, reason: HaError) {
    if (this.client !== client) return;
    this.client = null;
    const ls = [...this.listeners.values()];
    this.listeners.clear();
    for (const l of ls) l.onClosed(reason);
  }

  private async shuttersOf(client: HaClient, deviceId: string): Promise<Record<number, HaShutter>> {
    const known = this.map.get(deviceId);
    if (known && Object.keys(known).length) return known;
    // The registry is read once per connection, and again for a device not found in it (just added to HA).
    if (!this.registry || known) {
      const r = await client.send('config/entity_registry/list');
      this.registry = Array.isArray(r) ? (r as RegistryEntry[]) : [];
    }
    const found = shutterEntities(this.registry, deviceId);
    this.map.set(deviceId, found);
    return found;
  }

  // Starts remote control of a device. Rejects with HaError('not_configured' |
  // 'auth_invalid' | 'unreachable' | 'timeout' | 'not_in_ha' | ...).
  async attach(deviceId: string, listener: RemoteListener, channelNames: Record<number, string> = {}): Promise<void> {
    const client = await this.ensure();
    const shutters = await this.shuttersOf(client, deviceId);
    const ids = Object.values(shutters).map((s) => s.entityId);
    if (!ids.length) throw new HaError('not_in_ha');
    this.names.set(deviceId, channelNames);
    this.listeners.set(deviceId, listener);
    const fresh = ids.filter((e) => !this.subscribed.has(e));
    if (fresh.length) {
      fresh.forEach((e) => this.subscribed.add(e));
      try {
        await client.subscribeEntities(fresh, (ev) => {
          this.states = applyEntityEvent(this.states, ev);
          this.emitAll();
        });
      } catch (e) {
        fresh.forEach((x) => this.subscribed.delete(x));
        this.listeners.delete(deviceId);
        throw e;
      }
    } else {
      this.emit(deviceId);
    }
  }

  detach(deviceId: string) {
    this.listeners.delete(deviceId);
    if (!this.listeners.size) this.close();
  }

  private emitAll() {
    for (const id of this.listeners.keys()) this.emit(id);
  }

  private emit(deviceId: string) {
    const l = this.listeners.get(deviceId);
    const shutters = this.map.get(deviceId);
    if (!l || !shutters) return;
    const names = this.names.get(deviceId) ?? {};
    const channels: ChannelState[] = [];
    let available = false;
    for (const [chStr, s] of Object.entries(shutters)) {
      const ch = Number(chStr);
      const st = this.states[s.entityId];
      if (!st) continue; // not received yet
      if (isAvailable(st)) available = true;
      channels.push({ ...channelFromHa(ch, st), name: names[ch] || s.name || `${ch}` });
    }
    if (!channels.length) return;
    channels.sort((a, b) => a.ch - b.ch);
    l.onChannels(channels, available);
  }

  async shutter(deviceId: string, ch: number | 'all', action: ShutterAction, position?: number): Promise<void> {
    const client = this.client;
    const shutters = this.map.get(deviceId);
    if (!client?.isOpen || !shutters) throw new HaError('closed');
    const ids = ch === 'all' ? Object.values(shutters).map((s) => s.entityId) : shutters[ch] ? [shutters[ch].entityId] : [];
    if (!ids.length) throw new HaError('bad_channel');
    const service = { open: 'open_cover', close: 'close_cover', stop: 'stop_cover', position: 'set_cover_position' }[action];
    const data: Record<string, unknown> = {};
    if (action === 'position') {
      if (typeof position !== 'number' || !(position >= 0 && position <= 100)) throw new HaError('bad_position');
      data.position = Math.round(position);
    }
    await client.send('call_service', { domain: 'cover', service, target: { entity_id: ids }, service_data: data });
  }

  // Checks the address and token, and which of the given devices Home Assistant knows.
  static async test(cred: HaCredentials, deviceIds: string[], o: Opts = {}): Promise<{ haVersion: string; found: string[] }> {
    const client = new HaClient({ url: haWebSocketUrl(cred.url), token: cred.token, createSocket: o.createSocket });
    try {
      await client.open();
      const r = await client.send('config/entity_registry/list');
      const reg = Array.isArray(r) ? (r as RegistryEntry[]) : [];
      return { haVersion: client.haVersion, found: deviceIds.filter((id) => Object.keys(shutterEntities(reg, id)).length > 0) };
    } finally {
      client.close();
    }
  }

  close() {
    const c = this.client;
    this.client = null;
    this.listeners.clear();
    c?.close();
  }
}
