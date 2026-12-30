import { useState } from 'react';
import { MotionConfig, motion } from 'framer-motion';
import { AppStateProvider, useApp } from './lib/app-state';
import { useEngineStream } from './hooks/useEngineStream';
import { MOCK_SNAPSHOT, type EngineSnapshot } from './data/mockSnapshot';
import type { LiveFrame } from './data/liveFrame';
import { fade, springBase } from './lib/motion';
import Sidebar from './components/layout/Sidebar';
import TopBar from './components/layout/TopBar';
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
  return (
    <div aria-hidden className="pointer-events-none absolute inset-0 overflow-hidden">
      <div className="absolute -top-40 start-[18%] h-[560px] w-[760px] rounded-full bg-[var(--accent)]/[0.16] blur-[140px]" />
      <div className="absolute -bottom-56 end-[-60px] h-[520px] w-[680px] rounded-full bg-[#d9a98a]/[0.10] blur-[150px]" />
      <div className="absolute inset-0 bg-[radial-gradient(ellipse_at_top,rgba(255,244,234,0.05),transparent_60%)]" />
    </div>
  );
}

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
        {/* The main glass window, sitting in front of the rail. */}
        <div className="relative z-10 m-3 ms-0 flex min-w-0 flex-1 flex-col rounded-2xl border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.035] p-4 backdrop-blur-2xl shadow-glass">
          <TopBar />
          <main className="min-h-0 flex-1">
            {/* No exit animation and no wait: the new screen mounts in the same
                frame as the click, so navigation never shows an empty frame. */}
            <motion.div
              key={screen}
              initial={{ opacity: 0 }}
              animate={{ opacity: 1 }}
              transition={{ duration: 0.12, ease: [0.22, 1, 0.36, 1] }}
              className="h-full"
            >
              <ScreenBody />
            </motion.div>
          </main>
        </div>
      </div>
    </MotionConfig>
  );
}

export default function App() {
  const [snapshot, setSnapshot] = useState<EngineSnapshot>(MOCK_SNAPSHOT);
  const [frame, setFrame] = useState<LiveFrame | null>(null);
  const [linked, setLinked] = useState(false);
  return (
    <AppStateProvider snapshot={snapshot} setSnapshot={setSnapshot} frame={frame} linked={linked}>
      <Shell onFrame={setFrame} onLink={setLinked} />
    </AppStateProvider>
  );
}
