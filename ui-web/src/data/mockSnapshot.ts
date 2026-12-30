// The mock engine snapshot. Phase 1 draws only from this file; phase 2 swaps
// the source for the WebSocket feed and nothing else changes. The shape follows
// what the C++ engine already exposes (ProcRow, ping state, line capacity), so
// the binding step is a serialiser, not a redesign.

export type AppRow = {
  id: string;
  name: string;
  exe: string;
  downBps: number;
  upBps: number;
  totalDown: number;
  totalUp: number;
  blocked: boolean;
  throttled: boolean;
  level: 0 | 1 | 2 | 3;
  isGame: boolean;
  allowed: boolean;
  // A program's own icon, when there is one to show. The mock has none: the
  // real icons come from the exes the engine names.
  icon?: string;
};

export type PingSample = { t: number; ms: number; loss: number };

export type SpeedRun = {
  id: string;
  at: number;
  target: 'pc' | 'router';
  pingMs: number;
  downMbps: number;
  upMbps: number;
  server: string;
};

export type EngineSnapshot = {
  schema: 1;
  ts: number;
  engine: {
    connected: boolean;
    version: string;
    driver: string;
    mode: 'full' | 'light';
    admin: boolean;
    uptimeSec: number;
  };
  connection: {
    adapter: string;
    localIp: string;
    gateway: string;
    dns: string;
    lineDownMbps: number;
    lineUpMbps: number;
  };
  ping: {
    ms: number;
    jitterMs: number;
    lossPct: number;
    baselineMs: number;
    guardActive: boolean;
    target: string;
    history: PingSample[];
  };
  totals: { downBps: number; upBps: number; sessionDown: number; sessionUp: number };
  apps: AppRow[];
  game: { active: boolean; auto: boolean; detected: string | null; exempt: string[]; cutCount: number };
  update: { available: boolean; version: string | null };
  speedTest: { history: SpeedRun[] };
};

const MIN = 60_000;
const now = Date.now();

// A 60-second ping trace with the character of a real line: a steady floor, a
// slow drift, and two short spikes. Deterministic, so a screenshot taken today
// matches the one taken tomorrow.
function buildHistory(): PingSample[] {
  const out: PingSample[] = [];
  let v = 26;
  for (let i = 0; i < 60; i++) {
    const drift = Math.sin(i / 7.5) * 3.1 + Math.sin(i / 2.3) * 1.4;
    const spike = i === 21 ? 11 : i === 22 ? 6 : i === 47 ? 8 : 0;
    const wobble = ((i * 37) % 11) / 11 - 0.5;
    v = 26 + drift + spike + wobble * 2.2;
    out.push({
      t: now - (59 - i) * 1000,
      ms: Math.max(9, Math.round(v * 10) / 10),
      loss: i === 21 ? 4 : i === 47 ? 2 : 0,
    });
  }
  return out;
}

export const MOCK_SNAPSHOT: EngineSnapshot = {
  schema: 1,
  ts: now,
  engine: {
    connected: true,
    version: '1.9.4',
    driver: 'WinDivert 2.2.2',
    mode: 'full',
    admin: true,
    uptimeSec: 5_064,
  },
  connection: {
    adapter: 'Ethernet · Intel I225-V',
    localIp: '192.168.1.24',
    gateway: '192.168.1.1',
    dns: '1.1.1.1 · 8.8.8.8',
    lineDownMbps: 500,
    lineUpMbps: 50,
  },
  ping: {
    ms: 27,
    jitterMs: 2.4,
    lossPct: 0.4,
    baselineMs: 24,
    guardActive: true,
    target: '162.249.72.1',
    history: buildHistory(),
  },
  totals: { downBps: 14_860_000, upBps: 2_310_000, sessionDown: 41_900_000_000, sessionUp: 6_200_000_000 },
  apps: [
    {
      id: 'valorant',
      name: 'VALORANT',
      exe: 'VALORANT-Win64-Shipping.exe',
      downBps: 486_000,
      upBps: 214_000,
      totalDown: 1_240_000_000,
      totalUp: 320_000_000,
      blocked: false,
      throttled: false,
      level: 0,
      isGame: true,
      allowed: true,
    },
    {
      id: 'discord',
      name: 'Discord',
      exe: 'Discord.exe',
      downBps: 312_000,
      upBps: 168_000,
      totalDown: 2_900_000_000,
      totalUp: 740_000_000,
      blocked: false,
      throttled: false,
      level: 1,
      isGame: false,
      allowed: true,
    },
    {
      id: 'chrome',
      name: 'Google Chrome',
      exe: 'chrome.exe',
      downBps: 11_400_000,
      upBps: 1_180_000,
      totalDown: 28_400_000_000,
      totalUp: 3_100_000_000,
      blocked: false,
      throttled: false,
      level: 2,
      isGame: false,
      allowed: false,
    },
    {
      id: 'steam',
      name: 'Steam',
      exe: 'steam.exe',
      downBps: 2_140_000,
      upBps: 62_000,
      totalDown: 9_600_000_000,
      totalUp: 180_000_000,
      blocked: false,
      throttled: true,
      level: 3,
      isGame: false,
      allowed: false,
    },
    {
      id: 'spotify',
      name: 'Spotify',
      exe: 'Spotify.exe',
      downBps: 41_000,
      upBps: 6_000,
      totalDown: 640_000_000,
      totalUp: 22_000_000,
      blocked: false,
      throttled: false,
      level: 2,
      isGame: false,
      allowed: false,
    },
    {
      id: 'wu',
      name: 'Windows Update',
      exe: 'TiWorker.exe',
      downBps: 0,
      upBps: 0,
      totalDown: 3_400_000_000,
      totalUp: 41_000_000,
      blocked: true,
      throttled: false,
      level: 3,
      isGame: false,
      allowed: false,
    },
  ],
  game: {
    active: false,
    auto: true,
    detected: 'VALORANT',
    exempt: ['VALORANT', 'Discord'],
    cutCount: 14,
  },
  update: { available: true, version: '2.0.3' },
  speedTest: {
    history: [
      {
        id: 'r1',
        at: now - 42 * MIN,
        target: 'pc',
        pingMs: 12,
        downMbps: 486.2,
        upMbps: 42.7,
        server: 'Frankfurt · DE',
      },
      {
        id: 'r2',
        at: now - 3 * 60 * MIN,
        target: 'router',
        pingMs: 1,
        downMbps: 921.4,
        upMbps: 918.0,
        server: 'Router · 192.168.1.1',
      },
      {
        id: 'r3',
        at: now - 26 * 60 * MIN,
        target: 'pc',
        pingMs: 14,
        downMbps: 471.8,
        upMbps: 41.2,
        server: 'Frankfurt · DE',
      },
      {
        id: 'r4',
        at: now - 27 * 60 * MIN,
        target: 'router',
        pingMs: 1,
        downMbps: 918.6,
        upMbps: 921.2,
        server: 'Router · 192.168.1.1',
      },
      {
        id: 'r5',
        at: now - 50 * 60 * MIN,
        target: 'pc',
        pingMs: 13,
        downMbps: 479.4,
        upMbps: 42.1,
        server: 'Frankfurt · DE',
      },
      {
        id: 'r6',
        at: now - 74 * 60 * MIN,
        target: 'pc',
        pingMs: 15,
        downMbps: 462.0,
        upMbps: 40.8,
        server: 'Frankfurt · DE',
      },
    ],
  },
};
