// What the engine sends while the page is hosted in FlowLock itself.
//
// One frame a second, carrying the Apps numbers, ping, loss, jitter, whether the
// engine is there, and the state of the five pages that drive their own module:
// the line test, the tunnel and its country list, the Doctor and Voice Fix.
// Field names match src/webui/host.cpp and src/core/snapshotjson.cpp, and the
// host never reads anything back from here.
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

// The line test as the engine reports it. `phase`: 0 never run, 1 downloading,
// 2 uploading, 3 finished, 4 failed. The two numbers stay 0 until the run that
// produced them finished, and `fail` says why a run produced nothing.
export type LiveSpeedTest = {
  phase: number;
  running: boolean;
  downMbps: number;
  upMbps: number;
  at: number;
  fail: number;
};

// The tunnel. `state`: 0 no provider, 1 ready, 2 connecting, 3 connected,
// 4 error. `stage` names the step of a connect: 0 idle, 1 picking, 2 setting up,
// 3 dialing, 4 verifying.
export type LiveVpn = {
  state: number;
  stage: number;
  stageRelay: string;
  transport: string;
  lastTransport: string;
  mode: string;
  configured: boolean;
  relay: string;
  detail: string;
  error: string;
  problem: string;
  ovpn: boolean;
};

export type LiveVpnCountry = { code: string; name: string; relays: number };

export type LiveVpnList = {
  have: boolean;
  stale: boolean;
  relays: number;
  selected: string;
  fetchedAt: number;
  error: string;
  host: string;
  countries: LiveVpnCountry[];
};

export type LiveDoctorTarget = {
  label: string;
  addr: string;
  sent: number;
  lost: number;
  avg: number;
  jitter: number;
  max: number;
  lossPct: number;
};

// `verdict` is the Doctor's own judgement: 0 none, 1 too short, 2 no replies,
// 3 local Wi-Fi, 4 local wired, 5 router or provider, 6 one route, 7 spikes,
// 8 healthy.
export type LiveDoctor = {
  running: boolean;
  done: boolean;
  progress: number;
  verdict: number;
  verdictKey: string;
  adapter: string;
  wifi: boolean;
  haveGateway: boolean;
  targets: LiveDoctorTarget[];
};

// Voice Fix. `state`: 0 idle, 3 fetching the release, 4 downloading,
// 5 verifying the hash, 6 ready to run, 7 failed.
export type LiveVoice = {
  installed: boolean;
  version: string;
  path: string;
  state: number;
  got: number;
  total: number;
  tag: string;
  error: string;
  file: string;
};

// One data quota as the engine has it: the definition from the config, and the
// usage the tracker has counted against it. The page shows the engine's number,
// never one it worked out for itself.
export type LiveQuota = {
  id: string;
  app: string;
  limitBytes: number;
  used: number;
  reached: boolean;
  // 0 notify, 1 throttle, 2 block
  action: number;
  // 0 day, 1 week, 2 month
  period: number;
  // 0 both directions, 1 down only, 2 up only
  dir: number;
  resetDay: number;
  resetHour: number;
  enabled: boolean;
  extraBytes: number;
  throttleBps: number;
};

// The switches this page drives, read from the config the engine enforces. Every
// control below is the value the engine has now, not the value last asked for.
export type LiveSettings = {
  saver: {
    on: boolean;
    // 0 Soft (a slow rate), 1 Choke (nothing but the exempt list)
    mode: number;
    slowKB: number;
    level: number;
    app: string;
    keep: string[];
    chokeKeep: string[];
  };
  guard: { on: boolean };
  osd: { on: boolean; mask: number; corner: number; theme: number; layout: number; inGame: boolean };
  prio: { on: boolean; levels: Record<string, number> };
  // Per-program ceilings, in KB/s. 0 means unlimited, as it does in the config.
  rules: Record<string, { downKB: number; upKB: number }>;
  quotas: LiveQuota[];
  // Panic Mute is the engine's live flag, not a saved setting: it is off again
  // after a restart, and the page says so where it shows it.
  panic: boolean;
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
  // The switches the page drives and the values behind them. Absent from a
  // frame the host built before this existed, which is why it is optional.
  settings?: LiveSettings;
  speedTest?: LiveSpeedTest;
  vpn?: LiveVpn;
  vpnList?: LiveVpnList;
  doctor?: LiveDoctor;
  voice?: LiveVoice;
};
