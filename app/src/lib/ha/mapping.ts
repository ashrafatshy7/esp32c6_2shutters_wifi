// Pure helpers for the Home Assistant remote path: address checks, finding a
// controller's shutters among Home Assistant's entities, and turning Home
// Assistant cover states into the app's channel state.
//
// The firmware announces each shutter with the MQTT discovery unique_id
// "<12 hex digits of the Wi-Fi MAC>_shutter<N>", and the app's device ID is
// "C6-" + the last 8 of those digits (both from the same MAC), so a controller's
// covers are found without any setup, even after they were renamed in Home Assistant.
import type { ChannelState } from '../protocol/types';

export type HaEntityState = { s: string; a: Record<string, unknown> };
export type HaStates = Record<string, HaEntityState>;
export type RegistryEntry = { entity_id?: unknown; unique_id?: unknown; platform?: unknown; disabled_by?: unknown; name?: unknown; original_name?: unknown };
export type HaShutter = { entityId: string; name: string };

// "https://example.duckdns.org/" -> "https://example.duckdns.org". Only https is
// accepted: the token must never travel unencrypted over the internet.
export function normalizeHaUrl(input: string): string | null {
  let s = input.trim();
  if (!s) return null;
  if (!/^[a-z][a-z0-9+.-]*:\/\//i.test(s)) s = `https://${s}`;
  const m = /^https:\/\/([^/?#\s]+)(\/[^?#\s]*)?$/i.exec(s);
  if (!m) return null;
  const host = m[1].toLowerCase();
  if (!/^[a-z0-9.-]+(:\d{1,5})?$/.test(host) || host.startsWith('.') || host.includes('..')) return null;
  const path = (m[2] ?? '').replace(/\/+$/, '');
  return `https://${host}${path}`;
}

export const haWebSocketUrl = (base: string) => `${base.replace(/^https:/, 'wss:')}/api/websocket`;

// Long-lived access tokens are JWTs (three base64url parts).
export const looksLikeToken = (t: string) => /^[A-Za-z0-9_-]+\.[A-Za-z0-9_-]+\.[A-Za-z0-9_-]+$/.test(t.trim());

// channel number -> this controller's cover entity (and its name in Home Assistant).
export function shutterEntities(registry: RegistryEntry[], deviceId: string): Record<number, HaShutter> {
  const m = /^C6-([0-9A-F]{8})$/.exec(deviceId);
  if (!m) return {};
  const re = new RegExp(`^[0-9a-f]{4}${m[1].toLowerCase()}_shutter(\\d{1,2})$`);
  const out: Record<number, HaShutter> = {};
  for (const e of registry) {
    if (e.platform !== 'mqtt' || e.disabled_by || typeof e.entity_id !== 'string' || typeof e.unique_id !== 'string') continue;
    if (!e.entity_id.startsWith('cover.')) continue;
    const u = re.exec(e.unique_id);
    if (!u) continue;
    const name = typeof e.name === 'string' && e.name ? e.name : typeof e.original_name === 'string' ? e.original_name : '';
    out[Number(u[1])] = { entityId: e.entity_id, name: name.slice(0, 64) };
  }
  return out;
}

export const isAvailable = (st: HaEntityState | undefined) => !!st && st.s !== 'unavailable' && st.s !== 'unknown';

// A Home Assistant cover state as the app's channel state. Home Assistant shows
// a shutter stopped half way as "open", so the state is derived from the position.
export function channelFromHa(ch: number, st: HaEntityState, prev?: ChannelState): ChannelState {
  const raw = st.a.current_position;
  const position = typeof raw === 'number' && Number.isFinite(raw) ? Math.min(100, Math.max(0, Math.round(raw))) : st.s === 'closed' ? 0 : st.s === 'open' ? 100 : (prev?.position ?? 0);
  const motion = st.s === 'opening' || st.s === 'closing' ? st.s : 'idle';
  const state = motion !== 'idle' ? motion : position >= 100 ? 'open' : position <= 0 ? 'closed' : 'stopped';
  return { ch, name: prev?.name || `${ch}`, state, motion, position, estimated: true };
}

// Applies one `subscribe_entities` event (full states "a", changes "c", removals "r").
export function applyEntityEvent(states: HaStates, ev: unknown): HaStates {
  if (typeof ev !== 'object' || ev === null) return states;
  const e = ev as { a?: Record<string, { s?: unknown; a?: unknown }>; c?: Record<string, { '+'?: { s?: unknown; a?: unknown }; '-'?: { a?: unknown } }>; r?: unknown };
  const next: HaStates = { ...states };
  for (const [id, v] of Object.entries(e.a ?? {})) {
    next[id] = { s: typeof v?.s === 'string' ? v.s : 'unknown', a: isRecord(v?.a) ? { ...v.a } : {} };
  }
  for (const [id, d] of Object.entries(e.c ?? {})) {
    const cur = next[id] ?? { s: 'unknown', a: {} };
    const a = { ...cur.a };
    const plus = d?.['+'];
    if (plus && isRecord(plus.a)) Object.assign(a, plus.a);
    const minus = d?.['-'];
    if (minus && Array.isArray(minus.a)) for (const k of minus.a) if (typeof k === 'string') delete a[k];
    next[id] = { s: plus && typeof plus.s === 'string' ? plus.s : cur.s, a };
  }
  if (Array.isArray(e.r)) for (const id of e.r) if (typeof id === 'string') delete next[id];
  return next;
}

const isRecord = (v: unknown): v is Record<string, unknown> => typeof v === 'object' && v !== null && !Array.isArray(v);
