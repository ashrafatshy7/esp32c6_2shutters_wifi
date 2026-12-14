import { requireOptionalNativeModule } from 'expo';
import type { EventSubscription } from 'expo-modules-core';

export type EsptouchResult = { address: string; bssid: string };
export type MdnsService = {
  name: string;
  host: string;
  port: number;
  addresses: string[];
  txt: Record<string, string>;
};

type Events = {
  onEsptouchResult: (e: EsptouchResult) => void;
  onEsptouchStopped: () => void;
  onEsptouchError: (e: { message: string }) => void;
  onServiceFound: (e: MdnsService) => void;
  onServiceLost: (e: { name: string }) => void;
};

interface SmarthomeNativeModule {
  esptouchStart(ssid: string, bssid: string, password: string, aesKey: string, reservedDataHex: string): Promise<void>;
  esptouchStop(): void;
  mdnsStart(type: string): void;
  mdnsStop(): void;
  joinHotspot(ssid: string, password: string): Promise<'joined' | 'already' | 'unsupported'>;
  forgetHotspot(ssid: string): void;
  releaseNetworkBinding(): void;
  addListener<K extends keyof Events>(event: K, listener: Events[K]): EventSubscription;
}

// null when running without the development build (e.g. Expo Go or the tests):
// callers show a clear message instead of failing later.
export const SmarthomeNative = requireOptionalNativeModule<SmarthomeNativeModule>('SmarthomeNative');

export function nativeAvailable(): boolean {
  return SmarthomeNative != null;
}
