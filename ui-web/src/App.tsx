import { useCallback, useEffect, useState } from 'react';
import { AnimatePresence, MotionConfig, motion } from 'framer-motion';
import { AppStateProvider, useApp } from './lib/app-state';
import { useEngineStream } from './hooks/useEngineStream';
import { MOCK_SNAPSHOT, type EngineSnapshot } from './data/mockSnapshot';
import type { LiveFrame } from './data/liveFrame';
import { screenIn, springBase } from './lib/motion';
import Sidebar from './components/layout/Sidebar';
import TopBar from './components/layout/TopBar';
import CommandPalette from './components/layout/CommandPalette';
import PageAbout from './components/ui/PageAbout';
import { AppsScreen, GameScreen, GuardScreen, LimitsScreen } from './pages/ScreensCore';
import {
  AboutScreen,
  DoctorScreen,
  FeaturesScreen,
  HistoryScreen,
  SpeedTestScreen,
  VoiceScreen,
  VpnScreen,
} from './pages/ScreensRest';
import Settings from './pages/Settings';
import Welcome from './pages/Welcome';

function Backdrop() {
  const { still } = useApp();
  return (
    <div aria-hidden className="pointer-events-none absolute inset-0 overflow-hidden">
      <div className={`absolute -top-40 start-[18%] h-[560px] w-[760px] rounded-full bg-[var(--accent)]/[0.16] blur-[140px] ${still ? '' : 'alive-a'}`} />
      <div className={`absolute -bottom-56 end-[-60px] h-[520px] w-[680px] rounded-full bg-[#d9a98a]/[0.10] blur-[150px] ${still ? '' : 'alive-b'}`} />
      <div className="absolute inset-0 bg-[radial-gradient(ellipse_at_top,rgba(255,244,234,0.05),transparent_60%)]" />
    </div>
  );
}

// The window's browser is torn down whenever the app goes to the background and
// built again when it comes back, so the page starts from nothing. What the
// person was looking at is kept here: the screen they were on and how far down
// each screen's list they had scrolled.
function KeepPlace({ screen }: { screen: string }) {
  useEffect(() => {
    if (typeof window === 'undefined') return;
    const key = `flowlock.scroll.${screen}`;
    // Restore once the screen has painted, so the scroller exists and has its
    // full height.
    const id = window.requestAnimationFrame(() => {
      const el = document.querySelector<HTMLElement>('main .scroll-thin');
      const saved = Number(window.localStorage.getItem(key) ?? '0');
      if (el && saved > 0) el.scrollTop = saved;
    });
    const onScroll = (e: Event) => {
      const el = e.target as HTMLElement | null;
      if (el && el.classList?.contains('scroll-thin') && el.closest('main')) {
        window.localStorage.setItem(key, String(el.scrollTop));
      }
    };
    document.addEventListener('scroll', onScroll, true);
    return () => {
      window.cancelAnimationFrame(id);
      document.removeEventListener('scroll', onScroll, true);
    };
  }, [screen]);
  return null;
}

// The settled screen, spelled out in full. Turning Game Mode on in the middle
// of a page change used to hand the wrapper an animate of {opacity:1} alone,
// which left whatever the entry had reached - a half-drawn blur - frozen on
// screen. A still screen is this, and nothing else, so the blur always lands on
// zero.
const stillScreen = { opacity: 1, scale: 1, filter: 'blur(0px)' };

function ScreenBody() {
  const { screen } = useApp();
  switch (screen) {
    case 'welcome':
      return <Welcome />;
    case 'apps':
      return <AppsScreen />;
    case 'game':
      return <GameScreen />;
    case 'guard':
      return <GuardScreen />;
    case 'limits':
      return <LimitsScreen />;
    case 'speedtest':
      return <SpeedTestScreen />;
    case 'history':
      return <HistoryScreen />;
    case 'doctor':
      return <DoctorScreen />;
    case 'voice':
      return <VoiceScreen />;
    case 'vpn':
      return <VpnScreen />;
    case 'features':
      return <FeaturesScreen />;
    case 'about':
      return <AboutScreen />;
    case 'settings':
    default:
      return <Settings />;
  }
}

function Shell({ onFrame, onLink }: { onFrame: (frame: LiveFrame) => void; onLink: (up: boolean) => void }) {
  const { screen, gameMode, still, snapshot, setSnapshot } = useApp();
  useEngineStream({ seed: snapshot, paused: still, apply: setSnapshot, onFrame, onLink });

  return (
    <MotionConfig reducedMotion={gameMode ? 'always' : 'never'} transition={springBase}>
      <div className="relative flex h-full overflow-hidden bg-[var(--bg)] text-[var(--text)]">
        <Backdrop />
        <Sidebar />
        {/* The page is its own surface, standing off the rail: the window
            behind both shows through the gap, so the two panels read as two
            objects rather than one surface with a line drawn on it. */}
        <div className="relative z-10 m-2.5 ms-3.5 flex min-w-0 flex-1 flex-col rounded-2xl border border-[#fff4ea]/[0.13] bg-[#fff4ea]/[0.045] p-4 backdrop-blur-2xl shadow-glass">
          <div aria-hidden className="pointer-events-none absolute inset-x-0 top-0 h-px bg-gradient-to-r from-transparent via-[#fff4ea]/25 to-transparent" />
          <TopBar />
          <main className="relative min-h-0 flex-1 overflow-hidden">
            {/* The change carries the eye instead of replacing it: the outgoing
                screen is still there, already built, while the incoming one
                resolves over it out of a blur. Both are mounted for the whole
                transition, so there is never a frame with nothing in it and
                never a moment where the new screen is empty and then fills. */}
            <AnimatePresence initial={false} mode="sync">
              <motion.div
                key={screen}
                initial={gameMode || still ? stillScreen : screenIn.initial}
                animate={gameMode || still ? stillScreen : screenIn.animate}
                exit={gameMode || still ? stillScreen : screenIn.exit}
                transition={gameMode || still ? { duration: 0 } : screenIn.transition}
                className="absolute inset-0"
              >
                <div className="flex h-full flex-col">
                  <div className="min-h-0 flex-1">
                    <ScreenBody />
                  </div>
                  {/* Every page carries its own about line at the foot, outside
                      its scroller so it never scrolls away from the page. */}
                  {screen !== 'welcome' && <PageAbout screen={screen} />}
                </div>
                <KeepPlace screen={screen} />
              </motion.div>
            </AnimatePresence>
          </main>
        </div>
        {/* Ctrl+K, on every screen: the tabs, the programs and the settings. */}
        <CommandPalette />
      </div>
    </MotionConfig>
  );
}

export default function App() {
  const [snapshot, setSnapshot] = useState<EngineSnapshot>(MOCK_SNAPSHOT);
  const [frame, setFrame] = useState<LiveFrame | null>(null);
  const [linked, setLinked] = useState(false);
  // A frame is the engine's own answer, so it does not only feed the screens
  // that read `frame` directly: it replaces the design numbers everywhere else
  // too. Doctor, About, History and the header read `snapshot`, and after this
  // they read the engine's version, driver, mode, uptime, ping and apps rather
  // than the ones this file was designed on. What the engine does not send yet
  // (the line test, the update check) is left as it was rather than blanked.
  const onFrame = useCallback((f: LiveFrame) => {
    setFrame(f);
    setSnapshot((prev) => {
      const apps = f.apps.map((a) => ({
        id: a.name.toLowerCase(),
        name: a.name,
        exe: a.path ?? a.name,
        downBps: a.downBps,
        upBps: a.upBps,
        totalDown: a.totalDown ?? 0,
        totalUp: a.totalUp ?? 0,
        blocked: a.blocked,
        throttled: a.throttled,
        level: (a.level === 3 ? 3 : a.level === 2 ? 2 : a.level === 1 ? 1 : 0) as 0 | 1 | 2 | 3,
        isGame: a.isGame,
        allowed: true,
        icon: a.icon,
      }));
      return {
        ...prev,
        ts: f.ts,
        engine: {
          ...prev.engine,
          connected: f.engine.connected,
          version: f.engine.version,
          driver: f.engine.driver,
          mode: f.engine.mode === 'light' ? 'light' : 'full',
          uptimeSec: f.engine.uptimeSec,
        },
        ping: {
          ...prev.ping,
          ms: f.ping.ms,
          jitterMs: f.ping.jitterMs,
          lossPct: f.ping.lossPct,
          baselineMs: f.ping.baselineMs,
          guardActive: f.ping.guardActive,
        },
        apps,
        totals: {
          ...prev.totals,
          downBps: apps.reduce((n, a) => n + a.downBps, 0),
          upBps: apps.reduce((n, a) => n + a.upBps, 0),
        },
        game: {
          active: f.game.active,
          auto: f.game.auto,
          detected: f.game.detected,
          exempt: f.game.exempt,
          cutCount: f.game.cutCount,
        },
      };
    });
  }, []);
  return (
    <AppStateProvider snapshot={snapshot} setSnapshot={setSnapshot} frame={frame} linked={linked}>
      <Shell onFrame={onFrame} onLink={setLinked} />
    </AppStateProvider>
  );
}
