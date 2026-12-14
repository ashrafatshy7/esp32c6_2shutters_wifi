const MAX_BACKOFF_MS = 30000;

// 1 s, 2 s, 4 s ... capped at 30 s.
export function backoffMs(attempt: number): number {
  return Math.min(MAX_BACKOFF_MS, 1000 * 2 ** Math.min(Math.max(attempt, 0), 5));
}
