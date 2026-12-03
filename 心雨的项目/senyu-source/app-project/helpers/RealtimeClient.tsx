// Reconnecting Floot Realtime client (browser). Connects to the wss endpoint
// returned by the _realtime/token response (cross-origin is fine — the token
// rides the query string), refreshes its token, auto-reconnects with
// exponential backoff + jitter, heartbeats under API Gateway's 10-min idle
// timeout, reconnects a socket that stopped delivering (see "Liveness" below),
// and re-subscribes on reconnect. Messages are at-most-once — use
// onReconnect() to refetch any state that may have changed while disconnected.
//
// Every token fetch and every send is a request to YOUR backend, billed to the
// app, so the client keeps them bounded on its own:
//  - one connection attempt at a time: connect() is a no-op while connecting,
//    connected or waiting to retry, so app code may call it freely;
//  - the backoff only resets after a connection stayed up for a minute, so a
//    socket that opens and drops at once still backs off (up to a minute);
//  - a 401/403 from _realtime/token (signed out) is retried slowly, from 30 s
//    up to every 10 minutes. Call connect() right after sign-in to connect at
//    once (at most one attempt per 10 s);
//  - send() batches: messages sent while a send request is in flight, or within
//    50 ms, go up together in one request.
// The provider connects on mount; app code does not need to call connect().

import { postRealtimeToken } from "../endpoints/_realtime/token_POST.schema";
import { postRealtimeSend } from "../endpoints/_realtime/send_POST.schema";
import { postRealtimeLastseen } from "../endpoints/_realtime/lastseen_POST.schema";

export type RealtimeStatus = "connecting" | "connected" | "disconnected";
type Handler = (data: any) => void;
// The current roster of a presence channel. count is the server's number on a
// batched channel (presenceBatchOf) and members.length everywhere else.
export type PresenceRoster = { members: string[]; count: number };
// The server refused a subscribe: the channel is not in this connection's token
// grant ("not_granted"), it already holds the most channels a connection may
// ("limit_reached", 256), or the name is not allowed ("invalid_channel", e.g. it
// has a "#"). Nothing arrives on a refused channel.
export type SubscriptionRefusal = {
  channel: string;
  reason: "not_granted" | "limit_reached" | "invalid_channel" | (string & {});
};
type QueuedSend = {
  channel: string;
  data: unknown;
  coalesceKey?: string;
  waiters: { resolve: () => void; reject: (e: unknown) => void }[];
};

export class RealtimeClient {
  private ws: WebSocket | null = null;
  private channels = new Map<string, Set<Handler>>();
  // Presence handlers are tracked separately from data handlers but share the
  // same underlying channel subscription. They receive the whole roster, which
  // the client keeps per channel, so a second component watching the same
  // channel gets it at once instead of waiting for (or re-requesting) a snapshot.
  private presenceChannels = new Map<string, Set<Handler>>();
  private rosters = new Map<string, Set<string>>();
  private rosterCounts = new Map<string, number>();
  // Subscribes the server refused on the current socket (its token). Cleared on
  // every new socket, which fetches a new token and re-subscribes.
  private refusals = new Map<string, SubscriptionRefusal>();
  private refusalListeners = new Set<(r: SubscriptionRefusal) => void>();
  private status: RealtimeStatus = "disconnected";
  private statusListeners = new Set<(s: RealtimeStatus) => void>();
  private reconnectListeners = new Set<() => void>();
  private delay = 500;
  private readonly maxDelay = 60 * 1000;
  // The backoff resets only after a connection stayed open this long.
  private readonly stableAfterMs = 60 * 1000;
  private connectedAt = 0;
  // Signed out (401/403 from _realtime/token): retried slowly, never in a loop.
  private authBlocked = false;
  private authDelay = 30 * 1000;
  private readonly maxAuthDelay = 10 * 60 * 1000;
  private readonly authRetryFloorMs = 10 * 1000;
  private lastAttemptAt = 0;
  private reconnectAt = 0;
  // Bumped by every open() and close(): an attempt whose token arrives after a
  // newer attempt (or a close) started is dropped instead of opening a socket.
  private attempt = 0;
  // Outgoing messages waiting for the next send request (see send()).
  private sendQueue: QueuedSend[] = [];
  private sendTimer: ReturnType<typeof setTimeout> | null = null;
  private sendInFlight = false;
  private readonly sendBatchMs = 50;
  private readonly maxSendBatch = 50;
  // Liveness: a half-open socket (a phone app in the background, a network
  // change, a NAT timeout) still says OPEN and delivers nothing until its close
  // arrives minutes later, and what was sent meanwhile is lost. So while the
  // page is visible, a socket that received nothing for livenessIdleMs is
  // pinged; the server answers { pong }, and if nothing at all arrives within
  // pongTimeoutMs the socket is closed and reconnected (onReconnect fires).
  // A busy socket never pings. A socket only gets this check once its server
  // has answered a ping (one is sent on connect): an older server never
  // answers, and its sockets keep the plain keepalive below.
  // Hidden pages, and servers that don't answer, ping only after
  // idlePingAfterMs with nothing sent or received (just under API Gateway's
  // 10-min idle close); a hidden page checks its socket when it is shown again.
  private readonly livenessIdleMs = 45 * 1000;
  private readonly pongTimeoutMs = 10 * 1000;
  private readonly idlePingAfterMs = 8 * 60 * 1000;
  private readonly heartbeatTickMs = 5 * 1000;
  // Subscribe and unsubscribe are separate requests the server may run in
  // either order. A listener that remounts (unsubscribe, then subscribe at
  // once) could leave this socket off the channel while it still listens, and
  // nothing would tell it. So an unsubscribe waits unsubscribeDelayMs and is
  // dropped if a listener comes back, and every resubscribeEveryMs the socket
  // repeats its subscribes, which puts it back on a channel it was dropped
  // from for any reason. Presence channels are not repeated: each subscribe
  // there re-sends the roster, which is billed.
  private readonly unsubscribeDelayMs = 2 * 1000;
  private readonly resubscribeEveryMs = 5 * 60 * 1000;
  private lastResubscribe = 0;
  private pendingUnsubscribes = new Map<string, ReturnType<typeof setTimeout>>();
  private lastActivity = Date.now();
  private lastReceived = 0;
  private pongSeen = false;
  private pingSentAt = 0;
  private pingSeq = 0;
  private lastTick = 0;
  private closedByUser = false;
  private hasConnectedOnce = false;
  private heartbeatTimer: ReturnType<typeof setInterval> | null = null;
  private reconnectTimer: ReturnType<typeof setTimeout> | null = null;
  private async fetchToken(): Promise<{ token: string; wssEndpoint: string }> {
    const res = await postRealtimeToken();
    if ("error" in res) {
      const err = new Error(res.error) as Error & { status?: number };
      err.status = res.status;
      throw err;
    }
    if (typeof res.userId === "string") this.userId = res.userId;
    return { token: res.token, wssEndpoint: res.wssEndpoint };
  }

  // The userId _realtime/token minted this connection for (null before the
  // first token). Shared state messages carry it as "from".
  private userId: string | null = null;
  getUserId(): string | null {
    return this.userId;
  }

  /**
   * Open the connection. Safe to call any time: it does nothing while
   * connecting, connected or waiting to retry. After a sign-in, call it to
   * connect at once instead of waiting out the signed-out retry.
   */
  async connect(): Promise<void> {
    if (!this.closedByUser) {
      if (this.status === "connecting" || this.status === "connected") return;
      if (this.reconnectTimer && !this.authBlocked) return;
    }
    this.closedByUser = false;
    if (typeof document !== "undefined") {
      document.addEventListener("visibilitychange", this.onVisibility);
    }
    if (typeof window !== "undefined") {
      window.addEventListener("online", this.onVisibility);
    }
    if (this.authBlocked) {
      // Signed out last time: connect() may cut the slow retry short (a
      // sign-in just happened), but never to less than authRetryFloorMs after
      // the last attempt, so code calling connect() in a loop stays bounded.
      const at = this.lastAttemptAt + this.authRetryFloorMs;
      if (at > Date.now()) {
        if (!this.reconnectTimer || this.reconnectAt > at) this.armReconnect(at - Date.now());
        return;
      }
    }
    await this.open();
  }

  private setStatus(s: RealtimeStatus) {
    if (this.status === s) return;
    this.status = s;
    this.statusListeners.forEach((cb) => {
      try { cb(s); } catch {}
    });
  }

  // Detach a socket's handlers and close it, so its late onclose/onerror can
  // never act on the client's current state (kill a new socket's heartbeat or
  // schedule a second reconnect).
  private dropSocket() {
    if (!this.ws) return;
    const old = this.ws;
    this.ws = null;
    try {
      old.onopen = null;
      old.onmessage = null;
      old.onerror = null;
      old.onclose = null;
      old.close();
    } catch {}
  }

  private async open(): Promise<void> {
    if (this.closedByUser) return;
    if (this.reconnectTimer) {
      clearTimeout(this.reconnectTimer);
      this.reconnectTimer = null;
    }
    const attempt = ++this.attempt;
    this.lastAttemptAt = Date.now();
    this.dropSocket();
    this.refusals.clear();
    this.setStatus("connecting");
    let creds: { token: string; wssEndpoint: string };
    try {
      creds = await this.fetchToken();
    } catch (error) {
      if (attempt !== this.attempt || this.closedByUser) return;
      // No live socket and the token fetch failed — reflect "disconnected" (not
      // "connecting") so onVisibility's connecting-guard doesn't mistake this for
      // a connect in flight.
      const status = (error as { status?: number } | null)?.status;
      this.setStatus("disconnected");
      if (status === 401 || status === 403) {
        this.authBlocked = true;
        const wait = this.authDelay;
        this.authDelay = Math.min(this.maxAuthDelay, this.authDelay * 2);
        this.armReconnect(wait + Math.floor(wait * 0.3 * Math.random()));
      } else {
        this.scheduleReconnect();
      }
      return;
    }
    if (attempt !== this.attempt || this.closedByUser) return;
    this.authBlocked = false;
    this.authDelay = 30 * 1000;
    // Connect directly to the realtime API endpoint (the token endpoint returns
    // it). The token rides the query string, so this works cross-origin — no
    // same-origin proxy needed.
    const sep = creds.wssEndpoint.indexOf("?") === -1 ? "?" : "&";
    let ws: WebSocket;
    try {
      ws = new WebSocket(creds.wssEndpoint + sep + "token=" + encodeURIComponent(creds.token));
    } catch {
      this.setStatus("disconnected");
      this.scheduleReconnect();
      return;
    }
    this.ws = ws;
    ws.onopen = () => {
      this.connectedAt = Date.now();
      this.lastActivity = Date.now();
      this.lastReceived = Date.now();
      this.pongSeen = false;
      this.pingSentAt = 0;
      this.setStatus("connected");
      // Re-subscribe every active channel (data + presence) on (re)connect. A
      // presence re-subscribe also makes the server re-send a fresh roster
      // snapshot, so useRealtimePresence resyncs automatically after a drop.
      for (const channel of this.activeChannels()) {
        this.sendRaw({ action: "subscribe", channel });
      }
      this.lastResubscribe = Date.now();
      // Learn whether this server answers pings (see "Liveness").
      this.sendPing();
      this.startHeartbeat();
      // Fire onReconnect only on a RE-connect, not the first connect — so a
      // useRealtimeReconnect(refetch) handler doesn't double-fetch on mount.
      if (this.hasConnectedOnce) {
        this.reconnectListeners.forEach((cb) => {
          try { cb(); } catch {}
        });
      }
      this.hasConnectedOnce = true;
    };
    ws.onmessage = (ev) => {
      this.lastActivity = Date.now();
      this.lastReceived = Date.now();
      this.pingSentAt = 0; // anything arriving shows the socket delivers
      let parsed: any;
      try {
        parsed = JSON.parse(typeof ev.data === "string" ? ev.data : "");
      } catch {
        return;
      }
      if (!parsed || typeof parsed !== "object") return;
      // The answer to a ping has no "channel" either.
      if (parsed.pong !== undefined && parsed.channel === undefined) {
        this.pongSeen = true;
        return;
      }
      // A refused subscribe rides a top-level "subscription" field with no
      // "channel", so it can never reach a channel's handlers.
      if (parsed.subscription && parsed.channel === undefined) {
        this.applySubscription(parsed.subscription);
        return;
      }
      // Presence rides a top-level "presence" field (snapshot/join/leave/digest);
      // app messages ride "data". Route them separately so an app payload can
      // never be mistaken for a presence event (or vice-versa).
      if (parsed.presence) {
        this.applyPresence(parsed.channel, parsed.presence);
        return;
      }
      const handlers = this.channels.get(parsed.channel);
      if (handlers) {
        handlers.forEach((h) => {
          try { h(parsed.data); } catch {}
        });
      }
    };
    ws.onclose = () => {
      if (this.ws !== ws) return;
      this.ws = null;
      this.socketGone();
    };
    ws.onerror = () => {
      try { ws.close(); } catch {}
    };
  }

  // After the current socket closed, or was dropped as dead: retry through the
  // normal bounded backoff.
  private socketGone() {
    this.stopHeartbeat();
    // Reset the backoff only for a connection that stayed up: one that opens
    // and drops right away keeps backing off instead of reconnecting every
    // half second.
    if (this.connectedAt && Date.now() - this.connectedAt >= this.stableAfterMs) {
      this.delay = 500;
    }
    this.connectedAt = 0;
    if (!this.closedByUser) {
      this.setStatus("disconnected");
      this.scheduleReconnect();
    }
  }

  private armReconnect(wait: number) {
    if (this.reconnectTimer) clearTimeout(this.reconnectTimer);
    this.reconnectAt = Date.now() + wait;
    this.reconnectTimer = setTimeout(() => {
      this.reconnectTimer = null;
      this.open();
    }, wait);
  }

  // One pending retry at most: a second failure while a retry is already
  // waiting never stacks another timer.
  private scheduleReconnect() {
    if (this.closedByUser || this.reconnectTimer) return;
    const jitter = Math.floor(this.delay * 0.3 * Math.random());
    const wait = Math.min(this.maxDelay, this.delay) + jitter;
    this.delay = Math.min(this.maxDelay, this.delay * 2);
    this.armReconnect(wait);
  }

  // Background tabs throttle our keepalive + reconnect timers, so a hidden tab
  // can idle-close and then sit disconnected. When it's foregrounded (or the
  // network comes back), retry NOW instead of waiting for a throttled timer.
  // Signed out is the exception: that waits for its slow retry or a connect().
  // An open socket may have died while hidden or offline: check it now.
  private onVisibility = () => {
    if (this.closedByUser || this.authBlocked) return;
    if (typeof document !== "undefined" && document.visibilityState !== "visible") return;
    if (this.status === "connecting") return; // a connect is already in flight
    if (this.ws && this.ws.readyState === WebSocket.OPEN) {
      const quiet = Date.now() - this.lastReceived >= this.pongTimeoutMs;
      if (this.pongSeen && !this.pingSentAt && quiet) this.sendPing();
      return;
    }
    if (Date.now() - this.lastAttemptAt < 2000) return; // flicking tabs
    this.open();
  };
  private startHeartbeat() {
    this.stopHeartbeat();
    this.lastTick = Date.now();
    this.heartbeatTimer = setInterval(() => this.heartbeat(), this.heartbeatTickMs);
  }
  private heartbeat() {
    const now = Date.now();
    // Timers that stalled (a frozen or throttled page) say nothing about the
    // socket: forget the ping in flight instead of judging it.
    const stalled = now - this.lastTick > 3 * this.heartbeatTickMs;
    this.lastTick = now;
    if (now - this.lastResubscribe >= this.resubscribeEveryMs) this.resubscribe(now);
    if (this.pingSentAt) {
      if (stalled) {
        this.pingSentAt = 0;
      } else if (now - this.pingSentAt < this.pongTimeoutMs) {
        return;
      } else if (this.pongSeen) {
        // Nothing arrived since the ping: the socket stopped delivering.
        console.warn("Floot Realtime: the connection stopped answering; reconnecting.");
        this.dropSocket();
        this.socketGone();
        return;
      } else {
        this.pingSentAt = 0; // an older server: no answer expected
      }
    }
    const visible = typeof document === "undefined" || document.visibilityState !== "hidden";
    if (this.pongSeen && visible && now - this.lastReceived >= this.livenessIdleMs) {
      this.sendPing();
    } else if (now - this.lastActivity >= this.idlePingAfterMs) {
      // Only ping if the connection has been idle long enough to risk API
      // Gateway's 10-min timeout; active traffic keeps it alive for free.
      this.sendPing();
    }
  }
  private sendPing() {
    if (!this.ws || this.ws.readyState !== WebSocket.OPEN) return;
    this.sendRaw({ action: "ping", id: ++this.pingSeq });
    this.pingSentAt = Date.now();
    // A ping sent now (a page shown again after its timers froze) is judged
    // from now: the next tick must not read the frozen stretch as stalled.
    this.lastTick = this.pingSentAt;
  }
  private resubscribe(now: number) {
    this.lastResubscribe = now;
    for (const channel of this.activeChannels()) {
      if (channel.startsWith("__presence") || this.refusals.has(channel)) continue;
      this.sendRaw({ action: "subscribe", channel });
    }
  }
  private unsubscribeLater(channel: string) {
    const prev = this.pendingUnsubscribes.get(channel);
    if (prev) clearTimeout(prev);
    const timer = setTimeout(() => {
      this.pendingUnsubscribes.delete(channel);
      if (!this.isChannelActive(channel)) this.sendRaw({ action: "unsubscribe", channel });
    }, this.unsubscribeDelayMs);
    this.pendingUnsubscribes.set(channel, timer);
  }
  private stopHeartbeat() {
    if (this.heartbeatTimer) {
      clearInterval(this.heartbeatTimer);
      this.heartbeatTimer = null;
    }
  }

  private sendRaw(obj: unknown) {
    if (this.ws && this.ws.readyState === WebSocket.OPEN) {
      try { this.ws.send(JSON.stringify(obj)); this.lastActivity = Date.now(); } catch {}
    }
  }

  // A channel is "active" (subscribed on the socket) if it has EITHER data or
  // presence handlers — so the subscribe/unsubscribe frame is sent once for both.
  private isChannelActive(channel: string): boolean {
    return this.channels.has(channel) || this.presenceChannels.has(channel);
  }
  private activeChannels(): Set<string> {
    const active = new Set<string>();
    for (const c of this.channels.keys()) active.add(c);
    for (const c of this.presenceChannels.keys()) active.add(c);
    return active;
  }

  // Shared subscribe/unsubscribe-frame refcounting for the data and presence
  // handler maps. A channel stays subscribed on the socket while EITHER map has a
  // handler for it (isChannelActive), so the subscribe/unsubscribe frame is sent
  // exactly once across both — and the logic lives in ONE place.
  private subscribeOn(
    map: Map<string, Set<Handler>>,
    channel: string,
    handler: Handler,
  ): () => void {
    const wasActive = this.isChannelActive(channel);
    let set = map.get(channel);
    if (!set) {
      set = new Set();
      map.set(channel, set);
    }
    set.add(handler);
    // A channel refused as not granted (or invalid) stays refused for this
    // token: asking again only gets the same answer. The next socket fetches a
    // new token and asks again.
    const refusal = this.refusals.get(channel);
    const refusedForToken = !!refusal && refusal.reason !== "limit_reached";
    // A listener back within unsubscribeDelayMs: the unsubscribe is never sent.
    // The subscribe still is (no unsubscribe can overtake it now), so a
    // presence channel gets its roster again.
    const pendingUnsubscribe = this.pendingUnsubscribes.get(channel);
    if (pendingUnsubscribe) {
      clearTimeout(pendingUnsubscribe);
      this.pendingUnsubscribes.delete(channel);
    }
    if (!wasActive && !refusedForToken) this.sendRaw({ action: "subscribe", channel });
    return () => {
      const s = map.get(channel);
      if (s) {
        s.delete(handler);
        if (s.size === 0) map.delete(channel);
      }
      if (!this.isChannelActive(channel)) {
        // Over the limit is about the other channels: unsubscribing frees room.
        if (this.refusals.get(channel)?.reason === "limit_reached") this.refusals.delete(channel);
        if (!this.refusals.has(channel)) this.unsubscribeLater(channel);
      }
    };
  }

  private applySubscription(s: any) {
    if (!s || typeof s !== "object" || s.status !== "refused") return;
    if (typeof s.channel !== "string") return;
    const refusal: SubscriptionRefusal = {
      channel: s.channel,
      reason: typeof s.reason === "string" ? s.reason : "unknown",
    };
    this.refusals.set(refusal.channel, refusal);
    const hint =
      refusal.reason === "not_granted"
        ? " The _realtime/token endpoint does not grant this channel to this user."
        : refusal.reason === "limit_reached"
          ? " This connection already holds the most channels it may (256)."
          : "";
    console.warn(
      'Floot Realtime: subscribe to "' + refusal.channel + '" was refused (' + refusal.reason + "). No messages will arrive on it." + hint,
    );
    this.refusalListeners.forEach((cb) => {
      try { cb(refusal); } catch {}
    });
  }

  /**
   * Why the server refused this channel's subscribe on the current connection,
   * or null if it did not (or has not answered). The server only answers
   * refusals; an accepted subscribe gets no reply.
   */
  getSubscriptionRefusal(channel: string): SubscriptionRefusal | null {
    return this.refusals.get(channel) ?? null;
  }
  /** Fires when the server refuses a subscribe, with the channel and reason. */
  onSubscriptionRefused(cb: (r: SubscriptionRefusal) => void): () => void {
    this.refusalListeners.add(cb);
    return () => this.refusalListeners.delete(cb);
  }

  /** Subscribe to a channel's data messages. Returns an unsubscribe function. */
  subscribe(channel: string, handler: Handler): () => void {
    return this.subscribeOn(this.channels, channel, handler);
  }

  /**
   * Watch a presence channel's roster. The handler gets the whole roster each
   * time it changes, and right away if it is already known. Returns an
   * unsubscribe function. Used by useRealtimePresence; shares the underlying
   * channel subscription with any data subscribers on the same channel.
   */
  subscribePresence(
    channel: string,
    handler: (roster: PresenceRoster) => void,
  ): () => void {
    const unsub = this.subscribeOn(this.presenceChannels, channel, handler);
    const current = this.getPresence(channel);
    if (current) {
      try { handler(current); } catch {}
    }
    return () => {
      unsub();
      if (!this.presenceChannels.has(channel)) {
        this.rosters.delete(channel);
        this.rosterCounts.delete(channel);
      }
    };
  }

  /** The last known roster of a presence channel, or null before its snapshot. */
  getPresence(channel: string): PresenceRoster | null {
    const members = this.rosters.get(channel);
    if (!members) return null;
    return {
      members: Array.from(members),
      count: this.rosterCounts.get(channel) ?? members.size,
    };
  }

  // Server presence events: "snapshot" (the full roster, on every (re)subscribe),
  // "join" / "leave" (live channels, one per change) and "digest" (batched
  // channels: net joined/left + a fresh count, about every 30s when something
  // changed; resync means "too many changes, fetch a snapshot").
  private applyPresence(channel: string, p: any) {
    if (!p || typeof p !== "object") return;
    const isId = (x: unknown): x is string => typeof x === "string";
    let roster = this.rosters.get(channel);
    if (p.type === "snapshot" && Array.isArray(p.members)) {
      roster = new Set(p.members.filter(isId));
    } else if (!roster) {
      return; // a change before the snapshot — the snapshot already includes it
    } else if (p.type === "join" && isId(p.userId)) {
      roster.add(p.userId);
    } else if (p.type === "leave" && isId(p.userId)) {
      roster.delete(p.userId);
    } else if (p.type === "digest") {
      if (p.resync) {
        this.sendRaw({ action: "subscribe", channel }); // server re-sends a snapshot
      } else {
        for (const id of Array.isArray(p.joined) ? p.joined.filter(isId) : []) roster.add(id);
        for (const id of Array.isArray(p.left) ? p.left.filter(isId) : []) roster.delete(id);
      }
    } else {
      return;
    }
    this.rosters.set(channel, roster);
    if (typeof p.count === "number") this.rosterCounts.set(channel, p.count);
    else this.rosterCounts.delete(channel);
    const current = this.getPresence(channel);
    const handlers = this.presenceChannels.get(channel);
    if (current && handlers) {
      handlers.forEach((h) => {
        try { h(current); } catch {}
      });
    }
  }

  /**
   * Send a message up to the backend. In v1 this rides plain HTTP (your
   * `_realtime/send` endpoint authorizes the end-user and publishes
   * server-side); the WebSocket itself is receive-only from the browser.
   *
   * Messages are batched: everything sent within 50 ms, or while the previous
   * send request is still in flight, goes up in ONE request (in order). The
   * promise resolves when the request carrying this message has returned.
   *
   * coalesceKey makes a message "latest wins": a queued, not yet sent message
   * with the same channel and key is replaced by this one (both promises
   * resolve together). Use it for state that only matters in its newest form —
   * a draft's text, a cursor, a slider — so fast typing costs a request per
   * round trip, not per keystroke. For a typing indicator, use
   * throttledSender() (useRealtimeThrottledSend) instead.
   */
  send(
    channel: string,
    data: unknown,
    opts?: { coalesceKey?: string },
  ): Promise<void> {
    return new Promise<void>((resolve, reject) => {
      const coalesceKey = opts?.coalesceKey;
      if (coalesceKey !== undefined) {
        const queued = this.sendQueue.find(
          (m) => m.channel === channel && m.coalesceKey === coalesceKey,
        );
        if (queued) {
          queued.data = data;
          queued.waiters.push({ resolve, reject });
          return;
        }
      }
      this.sendQueue.push({ channel, data, coalesceKey, waiters: [{ resolve, reject }] });
      this.scheduleSendFlush();
    });
  }

  private scheduleSendFlush() {
    if (this.sendInFlight) return; // the in-flight request flushes the queue when it returns
    if (this.sendQueue.length >= this.maxSendBatch) {
      if (this.sendTimer) clearTimeout(this.sendTimer);
      this.sendTimer = null;
      void this.flushSends();
      return;
    }
    if (this.sendTimer) return;
    this.sendTimer = setTimeout(() => {
      this.sendTimer = null;
      void this.flushSends();
    }, this.sendBatchMs);
  }

  private async flushSends(): Promise<void> {
    if (this.sendInFlight) return;
    const batch = this.sendQueue.splice(0, this.maxSendBatch);
    if (batch.length === 0) return;
    this.sendInFlight = true;
    try {
      // A single message keeps the original { channel, data } body.
      await postRealtimeSend(
        batch.length === 1
          ? { channel: batch[0].channel, data: batch[0].data }
          : { messages: batch.map((m) => ({ channel: m.channel, data: m.data })) },
      );
      batch.forEach((m) => m.waiters.forEach((w) => w.resolve()));
    } catch (e) {
      batch.forEach((m) => m.waiters.forEach((w) => w.reject(e)));
    } finally {
      this.sendInFlight = false;
      // What queued up during the request has already waited: send it now.
      if (this.sendQueue.length > 0) void this.flushSends();
    }
  }

  /**
   * A send function for one channel that sends at most once per intervalMs:
   * the first call goes out at once, later calls within the interval keep only
   * the newest data, which goes out when the interval ends. Made for typing
   * indicators and live previews, which fire on every input event:
   *
   *   const typing = client.throttledSender(channels.room(id), 2000);
   *   <input onChange={() => typing.send({ type: "typing" })} />
   *
   * Receivers show "typing…" until ~3 s after the last message. cancel() drops
   * a pending trailing send (e.g. on unmount, or when the message is sent).
   */
  throttledSender(
    channel: string,
    intervalMs: number = 1000,
  ): { send: (data: unknown) => void; cancel: () => void } {
    let lastSentAt = -Infinity;
    let timer: ReturnType<typeof setTimeout> | null = null;
    let pending: { data: unknown } | null = null;
    const fire = (data: unknown) => {
      lastSentAt = Date.now();
      this.send(channel, data).catch(() => {});
    };
    return {
      send: (data: unknown) => {
        const wait = lastSentAt + intervalMs - Date.now();
        if (wait <= 0 && !timer) {
          fire(data);
          return;
        }
        pending = { data };
        if (!timer) {
          timer = setTimeout(() => {
            timer = null;
            if (pending) {
              const p = pending;
              pending = null;
              fire(p.data);
            }
          }, Math.max(0, wait));
        }
      },
      cancel: () => {
        pending = null;
        if (timer) {
          clearTimeout(timer);
          timer = null;
        }
      },
    };
  }

  /**
   * Look up last-seen timestamps (unix seconds) for a BOUNDED set of userIds on a
   * presence channel — the offline people you're rendering. Returns
   * { userId: ts }; an absent userId means online now, or last seen a long time
   * ago. Cache the result (e.g. a React Query with a long staleTime) — last-seen
   * changes slowly, so don't refetch it on every render.
   */
  async lastSeen(channel: string, userIds: string[]): Promise<Record<string, number>> {
    const res = await postRealtimeLastseen({ channel, userIds });
    return "lastSeen" in res ? res.lastSeen : {};
  }

  onStatus(cb: (s: RealtimeStatus) => void): () => void {
    this.statusListeners.add(cb);
    return () => this.statusListeners.delete(cb);
  }
  /** Fires after every (re)connect — refetch state that may have changed. */
  onReconnect(cb: () => void): () => void {
    this.reconnectListeners.add(cb);
    return () => this.reconnectListeners.delete(cb);
  }
  getStatus(): RealtimeStatus {
    return this.status;
  }
  close() {
    this.closedByUser = true;
    this.attempt++; // a token fetch still in flight must not open a socket
    if (this.reconnectTimer) {
      clearTimeout(this.reconnectTimer);
      this.reconnectTimer = null;
    }
    if (typeof document !== "undefined") {
      document.removeEventListener("visibilitychange", this.onVisibility);
    }
    if (typeof window !== "undefined") {
      window.removeEventListener("online", this.onVisibility);
    }
    this.stopHeartbeat();
    this.pendingUnsubscribes.forEach((timer) => clearTimeout(timer));
    this.pendingUnsubscribes.clear();
    this.dropSocket();
    this.connectedAt = 0;
    this.setStatus("disconnected");
  }
}
