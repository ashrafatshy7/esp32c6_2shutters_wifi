// One authenticated WebSocket session with a device (docs/PROTOCOL.md):
//   app -> {"t":"hello","v":1,"clientId","cnonce"}
//   dev -> {"t":"challenge","nonce","deviceId"}
//   app -> {"t":"auth","mac"}          proves the app's key
//   dev -> {"t":"welcome","proof"}     proves the device's key (mutual)
// then signed frames "<mac>.<json>" with a "seq" counter both ways. The device
// checks the app's seq strictly; the app accepts each device seq once within a
// 32-frame window, because a reply (sent at once) can overtake a queued event.
// Commands are answered by {"re":<seq>,"ok":...}; the device pushes
// {"ev":"state","state":{...}} on every change, including physical button presses.
// While online the app pings every 15 s: the device closes a session it hears
// nothing from for 45 s, and a ping without an answer tells the app the link is gone.
import { randomHex } from '../crypto/random';
import { authMac, deviceProof, macEquals, PROTOCOL_VERSION, sessionKey, signFrame, verifyFrame } from './auth';
import { type DeviceState, parseState } from './types';

export type ConnStatus = 'idle' | 'connecting' | 'online' | 'offline' | 'unauthorized';

export type Reply = { re: number; ok: boolean; error?: string; detail?: string; [k: string]: unknown };

export class RequestError extends Error {
  constructor(public readonly code: string, public readonly detail?: string) {
    super(detail ? `${code}: ${detail}` : code);
  }
}

type Pending = { resolve: (r: Reply) => void; reject: (e: Error) => void; timer: ReturnType<typeof setTimeout> };

export type ConnectionOptions = {
  deviceId: string;
  clientId: string;
  clientKey: Uint8Array;
  onStatus?: (s: ConnStatus, detail?: string) => void;
  onState?: (s: DeviceState) => void;
  // Injected for tests; the global WebSocket otherwise.
  createSocket?: (url: string) => WebSocket;
};

const HANDSHAKE_TIMEOUT_MS = 6000;
export const PING_INTERVAL_MS = 15000;
const PING_TIMEOUT_MS = 5000;

export class DeviceConnection {
  private ws: WebSocket | null = null;
  private session: Uint8Array | null = null;
  private txSeq = 0;
  private rxHigh = 0;
  private rxWindow = 0; // bit i = rxHigh - i was seen
  private pending = new Map<number, Pending>();
  private nonce = '';
  private cnonce = '';
  private handshakeTimer: ReturnType<typeof setTimeout> | null = null;
  private pingTimer: ReturnType<typeof setInterval> | null = null;
  private pinging = false;
  private _status: ConnStatus = 'idle';
  private openPromise: { resolve: () => void; reject: (e: Error) => void } | null = null;

  constructor(private readonly o: ConnectionOptions) {}

  get status(): ConnStatus {
    return this._status;
  }

  private setStatus(s: ConnStatus, detail?: string) {
    this._status = s;
    this.o.onStatus?.(s, detail);
  }

  // Resolves once authenticated. Rejects on timeout, wrong device or refused key.
  open(host: string): Promise<void> {
    this.close();
    this.setStatus('connecting');
    return new Promise((resolve, reject) => {
      this.openPromise = { resolve, reject };
      const url = `ws://${host}/api/v1/ws`;
      const ws = this.o.createSocket ? this.o.createSocket(url) : new WebSocket(url);
      this.ws = ws;
      this.handshakeTimer = setTimeout(() => this.fail('offline', 'handshake_timeout'), HANDSHAKE_TIMEOUT_MS);
      ws.onopen = () => {
        this.cnonce = randomHex(16);
        ws.send(JSON.stringify({ t: 'hello', v: PROTOCOL_VERSION, clientId: this.o.clientId, cnonce: this.cnonce }));
      };
      ws.onmessage = (ev: MessageEvent) => this.onMessage(typeof ev.data === 'string' ? ev.data : '');
      ws.onerror = () => this.fail('offline', 'socket_error');
      ws.onclose = () => this.fail(this._status === 'unauthorized' ? 'unauthorized' : 'offline', 'closed');
    });
  }

  close() {
    if (this.handshakeTimer) clearTimeout(this.handshakeTimer);
    this.handshakeTimer = null;
    if (this.pingTimer) clearInterval(this.pingTimer);
    this.pingTimer = null;
    this.pinging = false;
    const ws = this.ws;
    this.ws = null;
    this.session = null;
    if (ws) {
      ws.onopen = ws.onmessage = ws.onerror = ws.onclose = null;
      try {
        ws.close();
      } catch {
        // already closed
      }
    }
    for (const p of this.pending.values()) {
      clearTimeout(p.timer);
      p.reject(new RequestError('disconnected'));
    }
    this.pending.clear();
    if (this.openPromise) {
      this.openPromise.reject(new RequestError('closed'));
      this.openPromise = null;
    }
    if (this._status === 'online' || this._status === 'connecting') this.setStatus('idle');
  }

  private fail(status: ConnStatus, detail: string) {
    const open = this.openPromise;
    this.openPromise = null;
    this.close();
    this.setStatus(status, detail);
    open?.reject(new RequestError(status === 'unauthorized' ? 'unauthorized' : 'offline', detail));
  }

  private onMessage(text: string) {
    if (!this.session) return this.onHandshake(text);
    const json = verifyFrame(this.session, 's', text);
    if (json === null) return this.fail('offline', 'bad_signature');
    let msg: Record<string, unknown>;
    try {
      msg = JSON.parse(json);
    } catch {
      return this.fail('offline', 'bad_json');
    }
    const seq = msg.seq;
    if (typeof seq !== 'number' || !this.acceptSeq(seq)) return; // replayed / duplicated / too old: ignored
    if (typeof msg.re === 'number') {
      const p = this.pending.get(msg.re);
      if (!p) return;
      this.pending.delete(msg.re);
      clearTimeout(p.timer);
      p.resolve(msg as Reply);
    } else if (msg.ev === 'state') {
      const s = parseState(msg.state);
      if (s && s.deviceId === this.o.deviceId) this.o.onState?.(s);
    }
  }

  private onHandshake(text: string) {
    let msg: Record<string, unknown>;
    try {
      msg = JSON.parse(text);
    } catch {
      return this.fail('offline', 'bad_json');
    }
    if (msg.t === 'error') {
      const code = String(msg.error ?? 'error');
      const unauthorized = code === 'unknown_client' || code === 'bad_auth';
      return this.fail(unauthorized ? 'unauthorized' : 'offline', code);
    }
    if (msg.t === 'challenge') {
      if (msg.deviceId !== this.o.deviceId) return this.fail('offline', 'wrong_device');
      if (typeof msg.nonce !== 'string' || !/^[0-9a-f]{32}$/.test(msg.nonce)) return this.fail('offline', 'bad_challenge');
      this.nonce = msg.nonce;
      const mac = authMac(this.o.clientKey, this.o.deviceId, this.o.clientId, this.nonce, this.cnonce);
      this.ws?.send(JSON.stringify({ t: 'auth', mac }));
      return;
    }
    if (msg.t === 'welcome' && this.nonce) {
      const expected = deviceProof(this.o.clientKey, this.o.deviceId, this.o.clientId, this.cnonce, this.nonce);
      if (!macEquals(expected, msg.proof)) return this.fail('offline', 'device_not_verified');
      this.session = sessionKey(this.o.clientKey, this.nonce, this.cnonce);
      this.txSeq = 0;
      this.rxHigh = 0;
      this.rxWindow = 0;
      if (this.handshakeTimer) clearTimeout(this.handshakeTimer);
      this.handshakeTimer = null;
      this.pingTimer = setInterval(() => this.ping(), PING_INTERVAL_MS);
      this.setStatus('online');
      this.openPromise?.resolve();
      this.openPromise = null;
      return;
    }
    this.fail('offline', 'unexpected');
  }

  private ping() {
    if (this.pinging) return;
    this.pinging = true;
    const ws = this.ws;
    this.request('ping', {}, PING_TIMEOUT_MS)
      .catch((e: unknown) => {
        // 'disconnected' / 'offline': already closed, nothing to do.
        if (e instanceof RequestError && e.code === 'timeout' && this.ws === ws) this.fail('offline', 'ping_timeout');
      })
      .finally(() => {
        if (this.ws === ws) this.pinging = false;
      });
  }

  // Anti-replay window (as in IPsec): each seq once, at most 31 behind the highest.
  private acceptSeq(seq: number): boolean {
    if (!Number.isInteger(seq) || seq <= 0) return false;
    if (seq > this.rxHigh) {
      const shift = seq - this.rxHigh;
      this.rxWindow = shift >= 32 ? 1 : ((this.rxWindow << shift) | 1) >>> 0;
      this.rxHigh = seq;
      return true;
    }
    const back = this.rxHigh - seq;
    if (back >= 32 || (this.rxWindow >>> back) & 1) return false;
    this.rxWindow = (this.rxWindow | (1 << back)) >>> 0;
    return true;
  }

  request(op: string, params: Record<string, unknown> = {}, timeoutMs = 5000): Promise<Reply> {
    if (!this.ws || !this.session || this._status !== 'online') return Promise.reject(new RequestError('offline'));
    const seq = ++this.txSeq;
    const json = JSON.stringify({ ...params, op, seq });
    const frame = signFrame(this.session, 'c', json);
    return new Promise<Reply>((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(seq);
        reject(new RequestError('timeout'));
      }, timeoutMs);
      this.pending.set(seq, {
        resolve: (r) => (r.ok ? resolve(r) : reject(new RequestError(String(r.error ?? 'failed'), r.detail))),
        reject,
        timer,
      });
      this.ws!.send(frame);
    });
  }
}
