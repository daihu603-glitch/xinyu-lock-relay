// Pure helpers for Floot Realtime live queries and shared state. No imports, so
// the backend and the browser both use it.
//
// Message shapes on a live-query channel (published by @floot/realtime's
// publishQuery / invalidateQuery):
//   { __floot: "query", data }   the query's new data: replace the cache with it
//   { __floot: "invalidate" }    the data changed: refetch (throttled)
// and on a shared-state channel (useSharedState / usePeerStates):
//   { __floot: "state", key, from, value }   value null = cleared

/**
 * The realtime channel of a live query, derived from its React Query key:
 * ["team-board", 3] -> "q:team-board:3". Grant it in _realtime/token by its
 * first segment, e.g. "q:team-board:*" (or one id: "q:team-board:3"); only
 * connections granted the channel receive the query's pushed data.
 */
export function queryChannel(queryKey: readonly unknown[]): string {
  const parts = queryKey.map((part) => {
    const text = part !== null && typeof part === "object" ? JSON.stringify(part) : String(part);
    return encodeURIComponent(text).replace(
      /[!'()*~]/g,
      (c) => "%" + c.charCodeAt(0).toString(16).toUpperCase(),
    );
  });
  return "q:" + parts.join(":");
}

/**
 * Run fn at most once per intervalMs: the first trigger runs at once, triggers
 * inside the interval collapse into one run at its end. A burst of 45
 * "invalidate" signals during a quiz question becomes ~1 refetch per second per
 * client instead of 45.
 */
export function createThrottle(
  fn: () => void,
  intervalMs: number,
): { trigger: () => void; cancel: () => void } {
  let lastRunAt = -Infinity;
  let timer: ReturnType<typeof setTimeout> | null = null;
  const run = () => {
    lastRunAt = Date.now();
    fn();
  };
  return {
    trigger: () => {
      if (timer) return; // a trailing run is already scheduled
      const wait = lastRunAt + intervalMs - Date.now();
      if (wait <= 0) {
        run();
        return;
      }
      timer = setTimeout(() => {
        timer = null;
        run();
      }, wait);
    },
    cancel: () => {
      if (timer) clearTimeout(timer);
      timer = null;
    },
  };
}

export type PeerStates<T> = Record<string, { value: T; seenAt: number }>;

/**
 * Fold one message into the peers' states for key. Returns the same object
 * when nothing changed (so React skips a render). Ignores this client's own
 * messages and other keys.
 */
export function applyPeerStateMessage<T>(
  states: PeerStates<T>,
  msg: unknown,
  key: string,
  me: string | null,
  now: number,
): PeerStates<T> {
  if (!msg || typeof msg !== "object") return states;
  const m = msg as { __floot?: unknown; key?: unknown; from?: unknown; value?: unknown };
  if (m.__floot !== "state" || m.key !== key) return states;
  if (typeof m.from !== "string" || !m.from || m.from === me) return states;
  if (m.value === null || m.value === undefined) {
    if (!(m.from in states)) return states;
    const next = { ...states };
    delete next[m.from];
    return next;
  }
  return { ...states, [m.from]: { value: m.value as T, seenAt: now } };
}

/** Drop peers not heard from within ttlMs (a closed tab sends no "cleared"). */
export function prunePeerStates<T>(
  states: PeerStates<T>,
  now: number,
  ttlMs: number,
): PeerStates<T> {
  let changed = false;
  const next: PeerStates<T> = {};
  for (const [from, entry] of Object.entries(states)) {
    if (now - entry.seenAt < ttlMs) next[from] = entry;
    else changed = true;
  }
  return changed ? next : states;
}
