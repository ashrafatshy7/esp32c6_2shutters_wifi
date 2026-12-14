import { toHex } from '../lib/crypto/hmac';
import { fromHex } from '../lib/crypto/hmac';
import { claimDevice, HttpError } from '../lib/protocol/http';
import { V } from './vectors';

jest.mock('../lib/crypto/random', () => ({
  randomHex: () => require('../../../docs/protocol-test-vectors.json').protocol.cnonce,
  randomBytes: (n: number) => new Uint8Array(n),
}));

const P = V.protocol;

function mockDevice(postReply: (body: Record<string, string>) => { status: number; body: unknown }, deviceId = V.deviceId) {
  const posted: Record<string, string>[] = [];
  globalThis.fetch = jest.fn(async (_url: string, init?: RequestInit) => {
    if (!init?.method || init.method === 'GET') {
      return new Response(JSON.stringify({ nonce: P.nonce, deviceId, ttlS: 60 }), { status: 200 });
    }
    const body = JSON.parse(String(init.body));
    posted.push(body);
    const r = postReply(body);
    return new Response(JSON.stringify(r.body), { status: r.status });
  }) as unknown as typeof fetch;
  return posted;
}

const params = { host: '10.0.0.5', deviceId: V.deviceId, claimKey: fromHex(V.secrets.claimKeyHex), clientId: P.clientId, clientName: 'Test phone' };

describe('claim (pairing)', () => {
  it('sends the firmware proof and returns the per-app key', async () => {
    const posted = mockDevice(() => ({ status: 200, body: { ok: true, deviceId: V.deviceId, name: 'x', proof: P.claimedProof } }));
    const key = await claimDevice(params);
    expect(posted[0]).toEqual({ clientId: P.clientId, clientName: 'Test phone', nonce: P.nonce, clientNonce: P.cnonce, proof: P.claimProof });
    expect(toHex(key)).toBe(P.clientKeyHex);
  });

  it('refuses a device that cannot prove the same setup code', async () => {
    mockDevice(() => ({ status: 200, body: { ok: true, proof: '1'.repeat(64) } }));
    await expect(claimDevice(params)).rejects.toMatchObject({ code: 'device_not_verified' });
  });

  it('refuses a challenge from a different device', async () => {
    mockDevice(() => ({ status: 200, body: {} }), 'C6-00000000');
    await expect(claimDevice(params)).rejects.toMatchObject({ code: 'wrong_device' });
  });

  it('passes on the device error codes', async () => {
    mockDevice(() => ({ status: 403, body: { error: 'pairing_closed' } }));
    await expect(claimDevice(params)).rejects.toEqual(new HttpError(403, 'pairing_closed'));
    mockDevice(() => ({ status: 401, body: { error: 'bad_proof' } }));
    await expect(claimDevice(params)).rejects.toMatchObject({ code: 'bad_proof' });
  });
});
