// The one command path to the engine.
//
// The page never calls the engine. It posts one message to the host, the host
// does the call, and the engine's answer comes back as an ACK carrying the
// state the engine reports. Nothing on screen changes until that ACK lands, so
// a command the engine did not take never shows as done.

export type Ack = {
  id: string;
  ok: boolean;
  error?: string;
  // What the host reports after the command. `started` is set by the one
  // lifecycle action, `gameMode` by the network command, and the rest by the
  // five pages that drive their own module (the line test, the tunnel, the
  // Doctor, Voice Fix and History).
  state?: {
    gameMode?: boolean;
    started?: boolean;
    engine?: boolean;
    exe?: string;
    blocked?: boolean;
    path?: string;
    running?: boolean;
    vpn?: number;
    country?: string;
    mode?: string;
    refreshing?: boolean;
    doctor?: string;
    seconds?: number;
    apps?: string[];
    app?: string;
    days?: { day: number; down: number; up: number }[];
    connections?: { ts: number; app: string; remote: string; port: number; verdict: number; rule: string }[];
    dir?: string;
    voice?: number;
    ran?: string;
  };
};

type Webview = {
  postMessage: (message: unknown) => void;
  addEventListener: (type: 'message', handler: (event: { data: unknown }) => void) => void;
};

declare global {
  interface Window {
    chrome?: { webview?: Webview };
  }
}

const waiting = new Map<string, (ack: Ack) => void>();
let listening = false;

function host(): Webview | undefined {
  return typeof window === 'undefined' ? undefined : window.chrome?.webview;
}

function listen() {
  if (listening) return;
  const w = host();
  if (!w) return;
  listening = true;
  w.addEventListener('message', (event) => {
    const ack = event.data as Ack | undefined;
    if (!ack || typeof ack.id !== 'string') return;
    const resolve = waiting.get(ack.id);
    if (!resolve) return;
    waiting.delete(ack.id);
    resolve(ack);
  });
}

export function hostAvailable(): boolean {
  return !!host();
}

// Resolves with the ACK, or with a timeout ACK if the host never answers. It
// never rejects and it never hangs: the caller always gets an answer it can
// show.
export function sendCommand(cmd: string, timeoutMs = 4000, extra?: Record<string, unknown>): Promise<Ack> {
  const w = host();
  if (!w) return Promise.resolve({ id: '', ok: false, error: 'no-host' });
  listen();
  const id = `c-${Date.now().toString(36)}-${Math.random().toString(36).slice(2, 8)}`;
  return new Promise<Ack>((resolve) => {
    const timer = setTimeout(() => {
      waiting.delete(id);
      resolve({ id, ok: false, error: 'timeout' });
    }, timeoutMs);
    waiting.set(id, (ack) => {
      clearTimeout(timer);
      resolve(ack);
    });
    w.postMessage({ id, cmd, ...(extra ?? {}) });
  });
}
