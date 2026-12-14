// App state. Persisted (AsyncStorage): devices (no secrets), rooms and settings.
// In memory only: live connection status and device state.
import AsyncStorage from '@react-native-async-storage/async-storage';
import { create } from 'zustand';
import { createJSONStorage, persist } from 'zustand/middleware';

import type { ConnStatus } from '../lib/protocol/connection';
import type { DeviceState } from '../lib/protocol/types';

export type DeviceIcon = 'blinds' | 'window' | 'door' | 'sun' | 'home' | 'bed' | 'sofa' | 'kitchen';

export type Device = {
  deviceId: string;
  name: string;
  type: string;
  model: string;
  firmware: string;
  capabilities: string[];
  channels: number;
  positionEstimated: boolean;
  host: string; // last known address
  roomId: string | null;
  icon: DeviceIcon;
  favorite: boolean;
  addedAt: number;
};

export type Room = { id: string; name: string; icon: DeviceIcon };

export type ThemePref = 'system' | 'light' | 'dark';
export type LanguagePref = 'system' | 'en' | 'he' | 'ar';

export type Settings = {
  theme: ThemePref;
  language: LanguagePref;
  haptics: boolean;
  clientName: string; // shown in the device's list of paired apps
  ezFallbackToAp: boolean; // offer AP mode automatically when EZ mode fails
  haUrl: string; // Home Assistant address for remote control ('' = not used); the token is in secure storage
};

// How a device is reached right now: directly on the local network, or through Home Assistant.
export type Via = 'local' | 'remote';

type Persisted = {
  devices: Record<string, Device>;
  rooms: Room[];
  settings: Settings;
};

type Live = {
  status: Record<string, ConnStatus>;
  live: Record<string, DeviceState>;
  via: Record<string, Via>;
};

type Actions = {
  upsertDevice: (d: Device) => void;
  updateDevice: (id: string, patch: Partial<Device>) => void;
  removeDevice: (id: string) => void;
  addRoom: (r: Room) => void;
  updateRoom: (id: string, patch: Partial<Room>) => void;
  removeRoom: (id: string) => void;
  setSettings: (patch: Partial<Settings>) => void;
  setStatus: (id: string, s: ConnStatus) => void;
  setLive: (id: string, s: DeviceState) => void;
  setVia: (id: string, v: Via) => void;
};

export type AppState = Persisted & Live & Actions;

export const DEFAULT_SETTINGS: Settings = {
  theme: 'system',
  language: 'system',
  haptics: true,
  clientName: '',
  ezFallbackToAp: true,
  haUrl: '',
};

export const useApp = create<AppState>()(
  persist(
    (set) => ({
      devices: {},
      rooms: [],
      settings: DEFAULT_SETTINGS,
      status: {},
      live: {},
      via: {},
      upsertDevice: (d) => set((s) => ({ devices: { ...s.devices, [d.deviceId]: d } })),
      updateDevice: (id, patch) =>
        set((s) => (s.devices[id] ? { devices: { ...s.devices, [id]: { ...s.devices[id], ...patch } } } : s)),
      removeDevice: (id) =>
        set((s) => {
          const devices = { ...s.devices };
          const status = { ...s.status };
          const live = { ...s.live };
          const via = { ...s.via };
          delete devices[id];
          delete status[id];
          delete live[id];
          delete via[id];
          return { devices, status, live, via };
        }),
      addRoom: (r) => set((s) => ({ rooms: [...s.rooms, r] })),
      updateRoom: (id, patch) => set((s) => ({ rooms: s.rooms.map((r) => (r.id === id ? { ...r, ...patch } : r)) })),
      removeRoom: (id) =>
        set((s) => ({
          rooms: s.rooms.filter((r) => r.id !== id),
          devices: Object.fromEntries(
            Object.entries(s.devices).map(([k, d]) => [k, d.roomId === id ? { ...d, roomId: null } : d]),
          ),
        })),
      setSettings: (patch) => set((s) => ({ settings: { ...s.settings, ...patch } })),
      setStatus: (id, st) => set((s) => (s.status[id] === st ? s : { status: { ...s.status, [id]: st } })),
      setLive: (id, st) => set((s) => ({ live: { ...s.live, [id]: st } })),
      setVia: (id, v) => set((s) => (s.via[id] === v ? s : { via: { ...s.via, [id]: v } })),
    }),
    {
      name: 'smarthome-app',
      version: 1,
      storage: createJSONStorage(() => AsyncStorage),
      partialize: (s): Persisted => ({ devices: s.devices, rooms: s.rooms, settings: s.settings }),
      merge: (persisted, current) => {
        const p = (persisted ?? {}) as Partial<Persisted>;
        return { ...current, ...p, settings: { ...DEFAULT_SETTINGS, ...(p.settings ?? {}) } };
      },
    },
  ),
);

export const deviceList = (s: AppState) => Object.values(s.devices).sort((a, b) => a.addedAt - b.addedAt);
