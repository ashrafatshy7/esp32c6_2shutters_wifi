// The add-device flow as a sequence of real, verified stages. Nothing here
// reports success on its own: every stage completes only on an answer from the
// device (or the phone's OS), and every failure is reported with a reason.
// Platform services are injected (see adapters.ts), so the logic is unit-tested.
import type { PairingSecrets } from '../crypto/pairing';
import type { DeviceInfo, DeviceState } from '../protocol/types';

export type Method = 'ez' | 'ap';

export type Stage =
  | 'joinAp' // AP: phone joins the device's protected access point
  | 'secureSession' // AP: Security 2 (SRP6a with the device's PoP) session
  | 'sendCredentials' // EZ: ESPTouch V2 broadcast / AP: encrypted network settings
  | 'deviceJoining' // device joins the home Wi-Fi and gets an IP address
  | 'returnHome' // AP: phone leaves the device network
  | 'locate' // find the device on the home network
  | 'claim' // prove the setup code, receive this app's key
  | 'connect'; // authenticated control session works

export const EZ_STAGES: Stage[] = ['sendCredentials', 'deviceJoining', 'locate', 'claim', 'connect'];
export const AP_STAGES: Stage[] = ['joinAp', 'secureSession', 'deviceJoining', 'returnHome', 'locate', 'claim', 'connect'];

export type FailureCode =
  | 'ez_timeout' // the device never confirmed the EZ-mode settings
  | 'ez_unavailable' // ESPTouch cannot run (no native module / multicast not allowed)
  | 'ap_join_failed'
  | 'ap_join_denied'
  | 'ap_join_manual' // iOS could not join by itself: the user joins in Settings, then retries
  | 'secure_session_failed' // wrong setup code (PoP) or not this device
  | 'wrong_password'
  | 'network_not_found'
  | 'provision_failed'
  | 'device_not_found'
  | 'pairing_closed'
  | 'wrong_code'
  | 'claim_failed'
  | 'locked' // too many wrong attempts: the device waits 2 minutes
  | 'connect_failed'
  | 'cancelled';

export class FlowError extends Error {
  constructor(public readonly code: FailureCode, public readonly stage: Stage, detail?: string) {
    super(detail ? `${code}: ${detail}` : code);
  }
}

export type Network = { ssid: string; bssid?: string; password: string };

export type FlowParams = {
  deviceId: string;
  secrets: PairingSecrets;
  apSsid: string;
  network: Network;
  clientId: string;
  clientName: string;
  sessionHex: string; // EZ: 16 random bytes sent as ESPTouch reserved data
};

export type FlowResult = { host: string; info: DeviceInfo; clientKey: Uint8Array; state: DeviceState | null };

export interface FlowDeps {
  esptouch: {
    available(): boolean;
    // Resolves with the device's IP once the device acknowledged (it only does so
    // after it joined the network and got an address). Rejects on error / abort.
    run(p: { ssid: string; bssid?: string; password: string; aesKey: string; reservedHex: string }, signal: AbortSignal, timeoutMs: number): Promise<{ address: string }>;
  };
  softap: {
    join(ssid: string, password: string): Promise<void>;
    connect(apSsid: string, pop: string, apPassword: string): Promise<void>;
    provision(ssid: string, password: string): Promise<void>; // resolves when the device reports success
    leave(apSsid: string): Promise<void>;
  };
  locate(deviceId: string, hints: string[], signal: AbortSignal, timeoutMs: number): Promise<{ host: string; info: DeviceInfo }>;
  claim(host: string, p: FlowParams): Promise<Uint8Array>;
  connect(host: string, deviceId: string, clientId: string, clientKey: Uint8Array): Promise<DeviceState | null>;
}

export type StageEvent = { stage: Stage; status: 'active' | 'done' | 'failed'; detail?: string };

export const EZ_TIMEOUT_MS = 70000; // the device listens 60 s; a little slack for the ack
export const LOCATE_TIMEOUT_MS = 45000;

function classifyProvisionError(e: unknown): FailureCode {
  const m = String((e as Error)?.message ?? e).toLowerCase();
  if (m.includes('auth') || m.includes('password') || m.includes('handshake')) return 'wrong_password';
  if (m.includes('not found') || m.includes('notfound') || m.includes('no_ap') || m.includes('network_not_found')) return 'network_not_found';
  return 'provision_failed';
}

function claimFailure(e: unknown): FailureCode {
  const code = String((e as { code?: unknown })?.code ?? (e as Error)?.message ?? '');
  if (code.includes('pairing_closed')) return 'pairing_closed';
  if (code.includes('too_many_attempts')) return 'locked';
  if (code.includes('bad_proof') || code.includes('device_not_verified') || code.includes('wrong_device')) return 'wrong_code';
  return 'claim_failed';
}

async function step<T>(stage: Stage, emit: (e: StageEvent) => void, signal: AbortSignal, fn: () => Promise<T>, fail: (e: unknown) => FailureCode): Promise<T> {
  if (signal.aborted) throw new FlowError('cancelled', stage);
  emit({ stage, status: 'active' });
  try {
    const v = await fn();
    if (signal.aborted) throw new FlowError('cancelled', stage);
    emit({ stage, status: 'done' });
    return v;
  } catch (e) {
    const err = e instanceof FlowError ? e : new FlowError(signal.aborted ? 'cancelled' : fail(e), stage, String((e as Error)?.message ?? e));
    emit({ stage, status: 'failed', detail: err.code });
    throw err;
  }
}

async function finish(p: FlowParams, deps: FlowDeps, emit: (e: StageEvent) => void, signal: AbortSignal, hints: string[]): Promise<FlowResult> {
  const found = await step('locate', emit, signal, () => deps.locate(p.deviceId, hints, signal, LOCATE_TIMEOUT_MS), () => 'device_not_found');
  const clientKey = await step('claim', emit, signal, () => deps.claim(found.host, p), claimFailure);
  const state = await step('connect', emit, signal, () => deps.connect(found.host, p.deviceId, p.clientId, clientKey), () => 'connect_failed');
  return { host: found.host, info: found.info, clientKey, state };
}

export async function runEz(p: FlowParams, deps: FlowDeps, emit: (e: StageEvent) => void, signal: AbortSignal): Promise<FlowResult> {
  if (signal.aborted) throw new FlowError('cancelled', 'sendCredentials');
  if (!deps.esptouch.available()) throw new FlowError('ez_unavailable', 'sendCredentials');
  // sendCredentials ends when the device acknowledges; the device sends the ack
  // only after it joined the network with an IP address, so deviceJoining is
  // confirmed by the same answer.
  emit({ stage: 'sendCredentials', status: 'active' });
  let ack: { address: string };
  try {
    ack = await deps.esptouch.run(
      { ssid: p.network.ssid, bssid: p.network.bssid, password: p.network.password, aesKey: p.secrets.esptouchKey, reservedHex: p.sessionHex },
      signal,
      EZ_TIMEOUT_MS,
    );
  } catch (e) {
    const code: FailureCode = signal.aborted ? 'cancelled' : String((e as Error)?.message).includes('unavailable') ? 'ez_unavailable' : 'ez_timeout';
    emit({ stage: 'sendCredentials', status: 'failed', detail: code });
    throw new FlowError(code, 'sendCredentials', String((e as Error)?.message ?? e));
  }
  emit({ stage: 'sendCredentials', status: 'done' });
  emit({ stage: 'deviceJoining', status: 'done', detail: ack.address });
  return finish(p, deps, emit, signal, ack.address ? [ack.address] : []);
}

export async function runAp(p: FlowParams, deps: FlowDeps, emit: (e: StageEvent) => void, signal: AbortSignal): Promise<FlowResult> {
  let joined = false;
  try {
    await step('joinAp', emit, signal, async () => {
      await deps.softap.join(p.apSsid, p.secrets.apPassword);
      joined = true;
    }, joinFailure);
    await step('secureSession', emit, signal, () => deps.softap.connect(p.apSsid, p.secrets.pop, p.secrets.apPassword), () => 'secure_session_failed');
    // One call: the encrypted network settings go to the device, which joins the
    // network and reports the result (success only with an IP address).
    await step('deviceJoining', emit, signal, () => deps.softap.provision(p.network.ssid, p.network.password), classifyProvisionError);
  } catch (e) {
    if (joined) await deps.softap.leave(p.apSsid).catch(() => undefined);
    throw e;
  }
  await step('returnHome', emit, signal, () => deps.softap.leave(p.apSsid), () => 'provision_failed');
  return finish(p, deps, emit, signal, []);
}

// The device is already on the home network (set up earlier, or through its
// web page): only find it, pair and connect.
export const CLAIM_STAGES: Stage[] = ['locate', 'claim', 'connect'];

export async function runClaimOnly(p: FlowParams, deps: FlowDeps, emit: (e: StageEvent) => void, signal: AbortSignal, hints: string[] = []): Promise<FlowResult> {
  return finish(p, deps, emit, signal, hints);
}

function joinFailure(e: unknown): FailureCode {
  const m = String((e as Error)?.message);
  if (m.includes('denied')) return 'ap_join_denied';
  if (m.includes('manual')) return 'ap_join_manual';
  return 'ap_join_failed';
}

// What to offer after a failure.
export function nextStep(code: FailureCode, method: Method): 'fallbackToAp' | 'retryPassword' | 'retry' | 'checkCode' | 'repeatGesture' | 'joinManually' | 'none' {
  if (code === 'cancelled') return 'none';
  if (code === 'ap_join_manual') return 'joinManually';
  if (method === 'ez' && (code === 'ez_timeout' || code === 'ez_unavailable')) return 'fallbackToAp';
  if (code === 'wrong_password' || code === 'network_not_found') return 'retryPassword';
  if (code === 'secure_session_failed' || code === 'wrong_code') return 'checkCode';
  if (code === 'pairing_closed') return 'repeatGesture';
  return 'retry';
}
