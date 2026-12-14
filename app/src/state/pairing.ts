// The add-device session, in memory only. Holds the setup code (typed by the user)
// and the Wi-Fi password until the device is added or the user cancels; both
// are wiped by reset(). EZ -> AP fallback reuses the network kept here, so the
// user does not type the password again.
import { create } from 'zustand';

import type { PairingInfo } from '../lib/crypto/pairing';
import type { FlowResult, Method, Network } from '../lib/provisioning/flow';

type PairingState = {
  info: PairingInfo | null;
  network: Network | null;
  method: Method | 'claim' | null;
  host: string | null; // claim-only: address the device was found at
  result: FlowResult | null;
  setInfo: (i: PairingInfo) => void;
  setNetwork: (n: Network) => void;
  setMethod: (m: Method | 'claim', host?: string | null) => void;
  setResult: (r: FlowResult) => void;
  // Success: keep only the result; the setup code and Wi-Fi password are dropped.
  finish: (r: FlowResult) => void;
  reset: () => void;
};

export const usePairing = create<PairingState>()((set) => ({
  info: null,
  network: null,
  method: null,
  host: null,
  result: null,
  setInfo: (info) => set({ info }),
  setNetwork: (network) => set({ network }),
  setMethod: (method, host = null) => set({ method, host }),
  setResult: (result) => set({ result }),
  finish: (result) => set({ result, info: null, network: null, host: null }),
  reset: () => set({ info: null, network: null, method: null, host: null, result: null }),
}));
