// What the UI needs from "a way to talk to a device": the local WebSocket
// session (DeviceConnection). Away from home the connection manager uses the
// user's Home Assistant instead (lib/ha/remote.ts, shutter control only);
// a vendor cloud relay could be added the same way.
import type { ConnStatus, Reply } from '../protocol/connection';

export interface DeviceTransport {
  readonly status: ConnStatus;
  open(host: string): Promise<void>;
  request(op: string, params?: Record<string, unknown>, timeoutMs?: number): Promise<Reply>;
  close(): void;
}
