import { derivePairingSecrets } from '../lib/crypto/pairing';
import {
  type FlowDeps,
  FlowError,
  type FlowParams,
  nextStep,
  runAp,
  runClaimOnly,
  runEz,
  type StageEvent,
} from '../lib/provisioning/flow';
import { HttpError } from '../lib/protocol/http';
import type { DeviceInfo } from '../lib/protocol/types';
import { V } from './vectors';

const info: DeviceInfo = {
  protocol: 1, deviceId: V.deviceId, deviceType: 'dual_shutter', name: 'Shutters', model: 'm', firmwareVersion: '2.0.0',
  channels: 2, capabilities: ['open', 'close', 'stop', 'position'], positionEstimated: true, claimed: false, pairing: true,
};

const params: FlowParams = {
  deviceId: V.deviceId,
  secrets: derivePairingSecrets(V.setupCode, V.deviceId),
  apSsid: V.apSsid,
  network: { ssid: 'Home', bssid: 'aa:bb:cc:dd:ee:ff', password: 'secret-pass' },
  clientId: V.protocol.clientId,
  clientName: 'Phone',
  sessionHex: '00112233445566778899aabbccddeeff',
};

function deps(over: Partial<{ [K in keyof FlowDeps]: Partial<FlowDeps[K]> | FlowDeps[K] }> = {}) {
  const calls: string[] = [];
  const d: FlowDeps = {
    esptouch: {
      available: () => true,
      run: async (p) => {
        calls.push(`esptouch:${p.ssid}:${p.aesKey}:${p.reservedHex}`);
        return { address: '10.0.0.7' };
      },
      ...(over.esptouch as object),
    },
    softap: {
      join: async (s, pw) => void calls.push(`join:${s}:${pw}`),
      connect: async (s, pop) => void calls.push(`connect:${s}:${pop}`),
      provision: async (s) => void calls.push(`provision:${s}`),
      leave: async (s) => void calls.push(`leave:${s}`),
      ...(over.softap as object),
    },
    locate: (over.locate as FlowDeps['locate']) ?? (async (id, hints) => {
      calls.push(`locate:${id}:${hints.join(',')}`);
      return { host: hints[0] ?? '10.0.0.9', info };
    }),
    claim: (over.claim as FlowDeps['claim']) ?? (async (host) => {
      calls.push(`claim:${host}`);
      return new Uint8Array(32).fill(7);
    }),
    connect: (over.connect as FlowDeps['connect']) ?? (async (host) => {
      calls.push(`connect-session:${host}`);
      return null;
    }),
  };
  return { d, calls };
}

const collect = () => {
  const events: StageEvent[] = [];
  return { events, emit: (e: StageEvent) => events.push(e) };
};

describe('EZ mode flow', () => {
  it('uses the device key, finds the device at the acknowledged address, pairs and connects', async () => {
    const { d, calls } = deps();
    const { events, emit } = collect();
    const r = await runEz(params, d, emit, new AbortController().signal);
    expect(calls).toEqual([
      `esptouch:Home:${V.secrets.esptouchKey}:${params.sessionHex}`,
      `locate:${V.deviceId}:10.0.0.7`,
      'claim:10.0.0.7',
      'connect-session:10.0.0.7',
    ]);
    expect(r.host).toBe('10.0.0.7');
    expect(events.filter((e) => e.status === 'done').map((e) => e.stage)).toEqual(['sendCredentials', 'deviceJoining', 'locate', 'claim', 'connect']);
  });

  it('reports a timeout and offers AP mode', async () => {
    const { d } = deps({ esptouch: { run: async () => { throw new Error('timeout'); } } });
    const { events, emit } = collect();
    const err = await runEz(params, d, emit, new AbortController().signal).catch((e) => e);
    expect(err).toBeInstanceOf(FlowError);
    expect(err.code).toBe('ez_timeout');
    expect(events[events.length - 1]).toEqual({ stage: 'sendCredentials', status: 'failed', detail: 'ez_timeout' });
    expect(nextStep(err.code, 'ez')).toBe('fallbackToAp');
  });

  it('fails clearly without the native module', async () => {
    const { d } = deps({ esptouch: { available: () => false } });
    await expect(runEz(params, d, () => undefined, new AbortController().signal)).rejects.toMatchObject({ code: 'ez_unavailable' });
  });

  it('stops when cancelled', async () => {
    const ac = new AbortController();
    const { d } = deps({
      esptouch: {
        run: (_p, signal) => new Promise((_, rej) => signal.addEventListener('abort', () => rej(new Error('cancelled')))),
      },
    });
    const pending = runEz(params, d, () => undefined, ac.signal);
    ac.abort();
    await expect(pending).rejects.toMatchObject({ code: 'cancelled' });
    expect(nextStep('cancelled', 'ez')).toBe('none');
  });
});

describe('AP mode flow', () => {
  it('joins the protected AP with the derived password and PoP, provisions, then leaves', async () => {
    const { d, calls } = deps();
    await runAp(params, d, () => undefined, new AbortController().signal);
    expect(calls).toEqual([
      `join:${V.apSsid}:${V.secrets.apPassword}`,
      `connect:${V.apSsid}:${V.secrets.pop}`,
      'provision:Home',
      `leave:${V.apSsid}`,
      `locate:${V.deviceId}:`,
      'claim:10.0.0.9',
      'connect-session:10.0.0.9',
    ]);
  });

  it('returns the phone to its network when provisioning fails', async () => {
    const { d, calls } = deps({ softap: { provision: async () => { throw new Error('Auth error'); } } });
    const err = await runAp(params, d, () => undefined, new AbortController().signal).catch((e) => e);
    expect(err.code).toBe('wrong_password');
    expect(calls[calls.length - 1]).toBe(`leave:${V.apSsid}`);
    expect(nextStep(err.code, 'ap')).toBe('retryPassword');
  });

  it('a wrong setup code fails the secure session', async () => {
    const { d, calls } = deps({ softap: { connect: async () => { throw new Error('handshake failed'); } } });
    const err = await runAp(params, d, () => undefined, new AbortController().signal).catch((e) => e);
    expect(err.code).toBe('secure_session_failed');
    expect(calls).toContain(`leave:${V.apSsid}`);
    expect(nextStep(err.code, 'ap')).toBe('checkCode');
  });

  it('a declined join is reported as such and nothing is left joined', async () => {
    const { d, calls } = deps({ softap: { join: async () => { throw new Error('denied'); } } });
    const err = await runAp(params, d, () => undefined, new AbortController().signal).catch((e) => e);
    expect(err.code).toBe('ap_join_denied');
    expect(calls.some((c) => c.startsWith('leave'))).toBe(false);
  });

  it('a network the device cannot see is reported', async () => {
    const { d } = deps({ softap: { provision: async () => { throw new Error('network_not_found'); } } });
    await expect(runAp(params, d, () => undefined, new AbortController().signal)).rejects.toMatchObject({ code: 'network_not_found' });
  });
});

describe('claim errors', () => {
  const run = (e: unknown) => {
    const { d } = deps({ claim: async () => { throw e; } });
    return runClaimOnly(params, d, () => undefined, new AbortController().signal, ['10.0.0.3']).catch((x) => x.code);
  };
  it('maps device answers', async () => {
    await expect(run(new HttpError(403, 'pairing_closed'))).resolves.toBe('pairing_closed');
    await expect(run(new HttpError(401, 'bad_proof'))).resolves.toBe('wrong_code');
    await expect(run(new HttpError(0, 'device_not_verified'))).resolves.toBe('wrong_code');
    await expect(run(new HttpError(429, 'too_many_attempts'))).resolves.toBe('locked');
    await expect(run(new Error('network'))).resolves.toBe('claim_failed');
    expect(nextStep('pairing_closed', 'ez')).toBe('repeatGesture');
  });
  it('a device that cannot be found is reported', async () => {
    const { d } = deps({ locate: async () => { throw new Error('device_not_found'); } });
    await expect(runClaimOnly(params, d, () => undefined, new AbortController().signal)).rejects.toMatchObject({ code: 'device_not_found', stage: 'locate' });
  });
});

describe('manual AP join (no Hotspot entitlement)', () => {
  it('asks the user to join in Settings, then retries', async () => {
    const { d, calls } = deps({ softap: { join: async () => { throw new Error('manual join needed'); } } });
    const err = await runAp(params, d, () => undefined, new AbortController().signal).catch((e) => e);
    expect(err.code).toBe('ap_join_manual');
    expect(calls).not.toContain(`leave:${V.apSsid}`);
    expect(nextStep('ap_join_manual', 'ap')).toBe('joinManually');
  });
});
