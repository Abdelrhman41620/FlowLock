// What the engine sends while the page is hosted in FlowLock itself.
//
// Step one of the binding: one read-only frame a second, carrying the Apps
// numbers, ping, loss, jitter and whether the engine is there. Field names match
// src/core/snapshotjson.cpp, and the host never reads anything back from here.
export type LiveApp = {
  name: string;
  // The exe's own path, and its icon as a PNG data URL the host read from that
  // file. Both are absent when the engine has not identified the process or the
  // icon could not be read; the page then draws its own glyph.
  path?: string;
  icon?: string;
  downBps: number;
  upBps: number;
  // What this program has moved since the engine started, in bytes. The engine
  // has always sent these; the page uses them for Limits.
  totalDown: number;
  totalUp: number;
  level: number;
  blocked: boolean;
  throttled: boolean;
  isGame: boolean;
};

export type LiveFrame = {
  schema: number;
  ts: number;
  engine: { connected: boolean; version: string; driver: string; mode: string; uptimeSec: number };
  ping: { ms: number; lossPct: number; jitterMs: number; baselineMs: number; guardActive: boolean };
  // The detected game (null when there is none) and what Game Mode is holding
  // back right now. All of it is the engine's own answer.
  game: {
    detected: string | null;
    active: boolean;
    auto: boolean;
    cutCount: number;
    exempt: string[];
  };
  apps: LiveApp[];
};
