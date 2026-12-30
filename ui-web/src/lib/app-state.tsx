import { createContext, useCallback, useContext, useEffect, useMemo, useState, type ReactNode } from 'react';
import { translator, type Lang, type StringKey } from './i18n';
import type { EngineSnapshot } from '../data/mockSnapshot';
import type { LiveFrame } from '../data/liveFrame';

import type { ScreenId } from '../screens/meta';

// The twelve tabs, plus the welcome screen a new install opens on. The welcome
// is not a tab: it has no place in the rail and nothing in SCREEN_META.
export type Screen = ScreenId | 'welcome';

export type Settings = {
  lang: Lang;
  startup: boolean;
  detect: boolean;
  notify: boolean;
  overlay: boolean;
  behaviour: 'cut' | 'slow';
  tray: boolean;
  hotkey: 'f' | 'g' | 'none';
  delay: 'none' | '10' | '30';
  theme: string;
  accent: string;
  palette: string;
  reduceMotion: boolean;
};

type AppState = {
  screen: Screen;
  setScreen: (s: Screen) => void;
  settings: Settings;
  set: <K extends keyof Settings>(key: K, value: Settings[K]) => void;
  gameMode: boolean;
  setGameMode: (on: boolean) => void;
  // True when movement should be suppressed: game mode, or the user's own
  // "reduce motion" switch.
  still: boolean;
  // True when the engine is feeding the page: numbers land as they arrive, and
  // no animation runs on a frame we did not choose.
  live: boolean;
  t: (key: StringKey, vars?: Record<string, string | number>) => string;
  snapshot: EngineSnapshot;
  setSnapshot: (s: EngineSnapshot) => void;
  // The last frame the engine pushed, or null in a plain browser. Step one of
  // the binding: only the Apps screen reads it, and every other screen keeps
  // the mock it was designed on.
  frame: LiveFrame | null;
  // Whether the host's feed is up right now. False while it is down, so no
  // screen keeps a green light over numbers that stopped arriving.
  linked: boolean;
};

const DEFAULTS: Settings = {
  lang: 'en',
  startup: true,
  detect: true,
  notify: true,
  overlay: false,
  behaviour: 'cut',
  tray: true,
  hotkey: 'f',
  delay: 'none',
  theme: 'calm-glass',
  accent: 'emerald',
  palette: 'burgundy',
  reduceMotion: false,
};

const Ctx = createContext<AppState | null>(null);

export const PALETTES = [
  { id: 'burgundy', name: 'Warm burgundy', dots: ['#b8455f', '#7d2438', '#16110f'] },
  { id: 'teal', name: 'Deep teal', dots: ['#2f8f7f', '#175f52', '#0d1917'] },
  { id: 'indigo', name: 'Midnight indigo', dots: ['#5b6ee1', '#33409c', '#0e1120'] },
  { id: 'cream', name: 'Warm cream', dots: ['#8e2b40', '#d8a3ae', '#efe7db'] },
] as const;

function readPalette(): string {
  if (typeof window === 'undefined') return 'burgundy';
  const saved = window.localStorage.getItem('flowlock.palette') ?? 'burgundy';
  return PALETTES.some((p) => p.id === saved) ? saved : 'burgundy';
}

function readLang(): Lang {
  if (typeof window === 'undefined') return 'en';
  return window.localStorage.getItem('flowlock.lang') === 'ar' ? 'ar' : 'en';
}

// First run: the welcome screen is where the app opens until the person picks a
// tab. After that it is remembered and the app opens on Apps like it always has.
function readWelcomeSeen(): boolean {
  if (typeof window === 'undefined') return true;
  return window.localStorage.getItem('flowlock.welcome.seen') === '1';
}

export function AppStateProvider({
  children,
  snapshot,
  setSnapshot,
  frame,
  linked,
}: {
  children: ReactNode;
  snapshot: EngineSnapshot;
  setSnapshot: (s: EngineSnapshot) => void;
  frame: LiveFrame | null;
  linked: boolean;
}) {
  const [screen, setScreenState] = useState<Screen>(() => (readWelcomeSeen() ? 'apps' : 'welcome'));
  const setScreen = useCallback((s: Screen) => {
    // Leaving the welcome is what makes it a first-run screen rather than the
    // home screen: the next launch goes straight to the work.
    if (s !== 'welcome' && typeof window !== 'undefined') window.localStorage.setItem('flowlock.welcome.seen', '1');
    setScreenState(s);
  }, []);
  const [gameMode, setGameMode] = useState(false);
  const [settings, setSettings] = useState<Settings>({ ...DEFAULTS, lang: readLang(), palette: readPalette() });

  // The whole document flips for Arabic, so every logical utility mirrors with it.
  useEffect(() => {
    const root = document.documentElement;
    root.lang = settings.lang;
    root.dir = settings.lang === 'ar' ? 'rtl' : 'ltr';
    window.localStorage.setItem('flowlock.lang', settings.lang);
  }, [settings.lang]);

  // One attribute on the root element swaps every colour token in the interface.
  useEffect(() => {
    document.documentElement.dataset.palette = settings.palette;
    window.localStorage.setItem('flowlock.palette', settings.palette);
  }, [settings.palette]);

  const set = useCallback(<K extends keyof Settings>(key: K, value: Settings[K]) => {
    setSettings((s) => ({ ...s, [key]: value }));
  }, []);

  const t = useMemo(() => translator(settings.lang), [settings.lang]);
  const still = gameMode || settings.reduceMotion;
  const live = typeof window !== 'undefined' && !!window.__FLOWLOCK_BOOT__;

  const value = useMemo<AppState>(
    () => ({ screen, setScreen, settings, set, gameMode, setGameMode, still, live, t, snapshot, setSnapshot, frame, linked }),
    [screen, settings, set, gameMode, still, live, t, snapshot, setSnapshot, frame, linked],
  );

  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}

export function useApp(): AppState {
  const ctx = useContext(Ctx);
  if (!ctx) throw new Error('useApp outside AppStateProvider');
  return ctx;
}
