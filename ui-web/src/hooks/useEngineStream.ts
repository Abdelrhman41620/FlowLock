import { useEffect, useRef } from 'react';
import type { EngineSnapshot } from '../data/mockSnapshot';
import type { LiveFrame } from '../data/liveFrame';

// Where the numbers come from.
//
// In the WebView2 host the engine opens a WebSocket on 127.0.0.1 and injects
// { port, token } before any page script runs. Then this file only listens: no
// polling, no request, no synchronous call into the engine. In a plain browser
// (the dev loop) there is no boot object, so the mock file drives the screen.
//
// The payload type is the same either way, so nothing else in the UI knows
// which one it is talking to.

export type Boot = { port: number; token: string };

declare global {
  interface Window {
    __FLOWLOCK_BOOT__?: Boot;
  }
}

function tick(prev: EngineSnapshot): EngineSnapshot {
  const history = prev.ping.history.slice(1);
  const last = prev.ping.history[prev.ping.history.length - 1];
  const drift = Math.sin(prev.ping.history.length / 9) * 2.4;
  const ms = Math.max(9, Math.round((last.ms * 0.72 + (prev.ping.baselineMs + drift) * 0.28 + 1.1) * 10) / 10);
  history.push({ t: Date.now(), ms, loss: last.loss });

  const apps = prev.apps.map((a) => {
    if (a.blocked) return a;
    const wobble = 0.86 + Math.random() * 0.28;
    return { ...a, downBps: Math.round(a.downBps * wobble), upBps: Math.round(a.upBps * wobble) };
  });
  const downBps = apps.reduce((n, a) => n + a.downBps, 0);
  const upBps = apps.reduce((n, a) => n + a.upBps, 0);

  return {
    ...prev,
    ts: Date.now(),
    apps,
    ping: { ...prev.ping, ms, jitterMs: Math.round((1.6 + Math.random() * 1.8) * 10) / 10, history },
    totals: {
      ...prev.totals,
      downBps,
      upBps,
      sessionDown: prev.totals.sessionDown + downBps,
      sessionUp: prev.totals.sessionUp + upBps,
    },
  };
}

export function useEngineStream({
  seed,
  paused,
  apply,
  onFrame,
  onLink,
}: {
  seed: EngineSnapshot;
  paused: boolean;
  apply: (next: EngineSnapshot) => void;
  onFrame: (frame: LiveFrame) => void;
  // True while the host's feed is up, false the moment it drops. The page says
  // so instead of drawing the last frame as if it were current.
  onLink: (up: boolean) => void;
}) {
  const latest = useRef(seed);
  latest.current = seed;
  const boot = typeof window === 'undefined' ? undefined : window.__FLOWLOCK_BOOT__;

  // Phase 2: the host pushes; the page only reads.
  useEffect(() => {
    if (!boot) return;
    let socket: WebSocket | null = null;
    let retry = 0;
    let closed = false;

    const open = () => {
      if (closed) return;
      socket = new WebSocket(`ws://127.0.0.1:${boot.port}/?token=${boot.token}`);
      socket.onopen = () => onLink(true);
      socket.onmessage = (event) => {
        try {
          onFrame(JSON.parse(event.data) as LiveFrame);
          onLink(true);
        } catch {
          // A frame we cannot read is skipped, never guessed at.
        }
      };
      socket.onclose = () => {
        onLink(false);
        if (closed) return;
        // One second, then try again: the host may be restarting its feed.
        retry = window.setTimeout(open, 1000);
      };
      socket.onerror = () => socket?.close();
    };
    open();

    return () => {
      closed = true;
      window.clearTimeout(retry);
      socket?.close();
    };
  }, [boot?.port, boot?.token, onFrame, onLink]);

  // Phase 1 only: the mock ticker. Cancelled in game mode, and never started
  // when the host is feeding us.
  useEffect(() => {
    if (boot || paused) return;
    let raf = 0;
    let lastAt = performance.now();
    const loop = (now: number) => {
      if (now - lastAt >= 1000) {
        lastAt = now;
        apply(tick(latest.current));
      }
      raf = requestAnimationFrame(loop);
    };
    raf = requestAnimationFrame(loop);
    return () => cancelAnimationFrame(raf);
  }, [boot, paused, apply]);
}
