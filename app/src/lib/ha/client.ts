// One authenticated connection to Home Assistant's WebSocket API
// (wss://<host>/api/websocket):
//   ha  -> {"type":"auth_required"}
//   app -> {"type":"auth","access_token":"..."}
//   ha  -> {"type":"auth_ok"} | {"type":"auth_invalid"}
// then commands {"id":n,"type":...} answered by {"id":n,"type":"result",...},
// and {"id":n,"type":"event"} messages for subscriptions. A ping every 20 s
// notices a dead link (mobile networks drop idle connections silently).
export class HaError extends Error {
  constructor(public readonly code: string, message?: string) {
    super(message ? `${code}: ${message}` : code);
  }
}

const reasonOf = (ev: unknown): string | undefined => {
  const m = (ev as { message?: unknown } | undefined)?.message;
  return typeof m === 'string' && m ? m.slice(0, 200) : undefined;
};

type Pending = { resolve: (v: unknown) => void; reject: (e: Error) => void; timer: ReturnType<typeof setTimeout> };

export type HaClientOptions = {
  url: string; // wss://.../api/websocket
  token: string;
  onClose?: (reason: HaError) => void;
  createSocket?: (url: string) => WebSocket; // injected in tests
};

const AUTH_TIMEOUT_MS = 10000;
const COMMAND_TIMEOUT_MS = 10000;
export const HA_PING_INTERVAL_MS = 20000;

export class HaClient {
  private ws: WebSocket | null = null;
  private nextId = 1;
  private pending = new Map<number, Pending>();
  private subs = new Map<number, (ev: unknown) => void>();
  private pingTimer: ReturnType<typeof setInterval> | null = null;
  private closed = false;
  haVersion = '';

  constructor(private readonly o: HaClientOptions) {}

  // Resolves once authenticated; rejects with HaError('auth_invalid' | 'unreachable' | 'timeout').
  open(): Promise<void> {
    return new Promise((resolve, reject) => {
      let authed = false;
      const ws = this.o.createSocket ? this.o.createSocket(this.o.url) : new WebSocket(this.o.url);
      this.ws = ws;
      const timer = setTimeout(() => fail(new HaError('timeout')), AUTH_TIMEOUT_MS);
      const fail = (e: HaError) => {
        clearTimeout(timer);
        if (!authed) reject(e);
        this.shutdown(e);
      };
      ws.onmessage = (m: { data: unknown }) => {
        let msg: Record<string, unknown>;
        try {
          msg = JSON.parse(String(m.data));
        } catch {
          return;
        }
        if (!authed) {
          if (msg.type === 'auth_required') {
            ws.send(JSON.stringify({ type: 'auth', access_token: this.o.token }));
          } else if (msg.type === 'auth_ok') {
            authed = true;
            clearTimeout(timer);
            this.haVersion = typeof msg.ha_version === 'string' ? msg.ha_version : '';
            this.pingTimer = setInterval(() => void this.ping(), HA_PING_INTERVAL_MS);
            resolve();
          } else if (msg.type === 'auth_invalid') {
            fail(new HaError('auth_invalid', typeof msg.message === 'string' ? msg.message : undefined));
          }
          return;
        }
        this.handle(msg);
      };
      // React Native passes the platform's reason (e.g. a TLS or DNS error) in `message`.
      ws.onerror = (ev: unknown) => fail(new HaError('unreachable', reasonOf(ev)));
      ws.onclose = (ev: unknown) => {
        const c = ev as { code?: unknown; reason?: unknown } | undefined;
        fail(new HaError('closed', [c?.code, c?.reason].filter((x) => x !== undefined && x !== '').join(' ') || undefined));
      };
    });
  }

  private handle(msg: Record<string, unknown>) {
    const id = typeof msg.id === 'number' ? msg.id : -1;
    if (msg.type === 'event') {
      this.subs.get(id)?.(msg.event);
      return;
    }
    const p = this.pending.get(id);
    if (!p) return;
    this.pending.delete(id);
    clearTimeout(p.timer);
    if (msg.type === 'pong') p.resolve(null);
    else if (msg.type === 'result' && msg.success === true) p.resolve(msg.result);
    else {
      const err = (msg.error ?? {}) as { code?: unknown; message?: unknown };
      p.reject(new HaError(typeof err.code === 'string' ? err.code : 'failed', typeof err.message === 'string' ? err.message : undefined));
    }
  }

  send(type: string, payload: Record<string, unknown> = {}, timeoutMs = COMMAND_TIMEOUT_MS): Promise<unknown> {
    const ws = this.ws;
    if (!ws || this.closed) return Promise.reject(new HaError('closed'));
    const id = this.nextId++;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id);
        reject(new HaError('timeout'));
      }, timeoutMs);
      this.pending.set(id, { resolve, reject, timer });
      ws.send(JSON.stringify({ ...payload, id, type }));
    });
  }

  // Live states of the given entities: the callback gets every event (the full
  // states first, then changes). Resolves once Home Assistant accepted it.
  async subscribeEntities(entityIds: string[], onEvent: (ev: unknown) => void): Promise<void> {
    const id = this.nextId; // send() takes this id
    this.subs.set(id, onEvent);
    try {
      await this.send('subscribe_entities', { entity_ids: entityIds });
    } catch (e) {
      this.subs.delete(id);
      throw e;
    }
  }

  private async ping() {
    try {
      await this.send('ping', {}, 8000);
    } catch {
      this.shutdown(new HaError('timeout'));
    }
  }

  private shutdown(reason: HaError) {
    if (this.closed) return;
    this.closed = true;
    if (this.pingTimer) clearInterval(this.pingTimer);
    this.pingTimer = null;
    for (const p of this.pending.values()) {
      clearTimeout(p.timer);
      p.reject(reason);
    }
    this.pending.clear();
    this.subs.clear();
    const ws = this.ws;
    this.ws = null;
    if (ws) {
      ws.onmessage = null;
      ws.onerror = null;
      ws.onclose = null;
      try {
        ws.close();
      } catch {
        // already closed
      }
    }
    this.o.onClose?.(reason);
  }

  get isOpen() {
    return !!this.ws && !this.closed;
  }

  close() {
    this.shutdown(new HaError('closed'));
  }
}
