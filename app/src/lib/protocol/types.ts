// Messages of the local protocol v1 (docs/PROTOCOL.md). Everything received is
// validated by the parse* functions before use.

export type DeviceInfo = {
  protocol: number;
  deviceId: string;
  deviceType: string;
  name: string;
  model: string;
  firmwareVersion: string;
  channels: number;
  capabilities: string[];
  positionEstimated: boolean;
  claimed: boolean;
  pairing: boolean;
  provSession?: string;
};

export type Motion = 'opening' | 'closing' | 'idle';

export type ChannelState = {
  ch: number;
  name: string;
  state: string; // opening | closing | open | closed | stopped
  motion: Motion;
  position: number; // 0 closed .. 100 open (estimated from travel times)
  estimated: boolean;
  target?: number;
};

export type NetState = {
  state: string; // ProvisioningFsm state, e.g. READY
  ssid: string;
  rssi: number;
  ip: string;
  mqtt: 'off' | 'connected' | 'disconnected';
  pairing: boolean;
};

export type DeviceState = {
  deviceId: string;
  name: string;
  type: string;
  fw: string;
  uptimeS: number;
  net: NetState;
  channels: ChannelState[];
};

export type ShutterAction = 'open' | 'close' | 'stop' | 'position';

const isObj = (v: unknown): v is Record<string, unknown> => typeof v === 'object' && v !== null && !Array.isArray(v);
const str = (v: unknown, max = 128): string => (typeof v === 'string' ? v.slice(0, max) : '');
const num = (v: unknown, lo: number, hi: number, dflt = 0): number =>
  typeof v === 'number' && Number.isFinite(v) ? Math.min(hi, Math.max(lo, v)) : dflt;

export function parseInfo(v: unknown): DeviceInfo | null {
  if (!isObj(v) || typeof v.deviceId !== 'string' || !/^C6-[0-9A-F]{8}$/.test(v.deviceId)) return null;
  if (v.protocol !== 1) return null;
  return {
    protocol: 1,
    deviceId: v.deviceId,
    deviceType: str(v.deviceType, 32),
    name: str(v.name, 64),
    model: str(v.model, 64),
    firmwareVersion: str(v.firmwareVersion, 32),
    channels: num(v.channels, 0, 16),
    capabilities: Array.isArray(v.capabilities) ? v.capabilities.filter((c): c is string => typeof c === 'string') : [],
    positionEstimated: v.positionEstimated === true,
    claimed: v.claimed === true,
    pairing: v.pairing === true,
    provSession: typeof v.provSession === 'string' && /^[0-9a-f]{32}$/.test(v.provSession) ? v.provSession : undefined,
  };
}

function parseChannel(v: unknown): ChannelState | null {
  if (!isObj(v) || typeof v.ch !== 'number') return null;
  const motion = v.motion === 'opening' || v.motion === 'closing' ? v.motion : 'idle';
  return {
    ch: num(v.ch, 1, 16, 1),
    name: str(v.name, 64),
    state: str(v.state, 16),
    motion,
    position: num(v.position, 0, 100),
    estimated: v.estimated !== false,
    target: typeof v.target === 'number' ? num(v.target, 0, 100) : undefined,
  };
}

export function parseState(v: unknown): DeviceState | null {
  if (!isObj(v) || typeof v.deviceId !== 'string' || !Array.isArray(v.channels)) return null;
  const net = isObj(v.net) ? v.net : {};
  const mqtt = net.mqtt === 'connected' || net.mqtt === 'disconnected' ? net.mqtt : 'off';
  return {
    deviceId: v.deviceId,
    name: str(v.name, 64),
    type: str(v.type, 32),
    fw: str(v.fw, 32),
    uptimeS: num(v.uptimeS, 0, 2 ** 32),
    net: {
      state: str(net.state, 32),
      ssid: str(net.ssid, 33),
      rssi: num(net.rssi, -127, 0),
      ip: str(net.ip, 46),
      mqtt,
      pairing: net.pairing === true,
    },
    channels: v.channels.map(parseChannel).filter((c): c is ChannelState => c !== null),
  };
}
