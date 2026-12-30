import { motion } from 'framer-motion';
import { Gamepad2, ShieldCheck } from 'lucide-react';
import { useApp } from '../../lib/app-state';
import { fade, press } from '../../lib/motion';
import { screenMeta } from '../../screens/meta';

export default function TopBar() {
  const { screen, t, gameMode, setGameMode, settings, engineState, still } = useApp();
  // With a frame arriving, the dot reports what the engine says now; without
  // one (the plain browser) it reports the mock. Once a frame has arrived, a
  // dropped feed turns it grey: the numbers on screen stopped arriving and the
  // strip must not keep saying everything is fine.
  // In the host the dot follows the feed, not the mock: grey until the feed is
  // up, then whatever the engine says. In a plain browser it is the mock.
  const connected = engineState === 'connected';
  const stateLabel = engineState === 'connected' ? t('top.connected') : engineState === 'offline' ? t('top.disconnected') : t('top.notReported');
  const meta = screenMeta(screen === 'welcome' ? 'apps' : screen);
  const copy =
    screen === 'welcome'
      ? settings.lang === 'ar'
        ? { label: 'أهلاً بك', title: 'أهلاً بك', subtitle: 'أول تشغيل' }
        : { label: 'Welcome', title: 'Welcome', subtitle: 'First run' }
      : settings.lang === 'ar'
        ? meta.ar
        : meta.en;

  return (
    <motion.header
      variants={{ hidden: { opacity: 0 }, show: { opacity: 1, transition: { ...fade } } }}
      initial="hidden"
      animate="show"
      className="page-head flex shrink-0 items-start justify-between gap-4 px-1 pb-3 pt-1"
    >
      <div className="min-w-0">
        <h1 className="truncate text-[17px] font-semibold tracking-tight text-[var(--text-strong)]">{copy.title}</h1>
        <p className="truncate text-[11.5px] text-[var(--text-dim)]">{copy.subtitle}</p>
      </div>

      <div className="page-head-chips flex shrink-0 items-center gap-2">
        <span className="flex h-8 items-center gap-2 rounded-full border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] px-3 text-[11px] text-[var(--text-2)]">
          {/* A light that is alive, not a lamp that is on: it breathes while the
              engine is connected, and holds still when it is not. */}
          <span
            className={`h-1.5 w-1.5 rounded-full ${connected ? 'bg-[var(--ok)]' : 'bg-[var(--text-faint)]'} ${
              connected && !still ? 'alive-dot' : ''
            }`}
          />
          <ShieldCheck className="h-3.5 w-3.5 text-[var(--text-dim)]" strokeWidth={2} />
          {stateLabel}
        </span>
        <motion.button
          type="button"
          onClick={() => setGameMode(!gameMode)}
          {...press}
          className={`flex h-8 items-center gap-2 rounded-full border px-3 text-[11px] font-medium transition-colors ${
            gameMode
              ? 'border-[color-mix(in_srgb,var(--accent-line)_35%,transparent)] bg-[color-mix(in_srgb,var(--accent)_25%,transparent)] text-[var(--accent-ink)]'
              : 'border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] text-[var(--text-2)] hover:bg-[#fff4ea]/[0.08]'
          }`}
        >
          <Gamepad2 className="h-3.5 w-3.5" strokeWidth={2} />
          {gameMode ? t('top.gameModeOn') : t('top.gameMode')}
        </motion.button>
      </div>
    </motion.header>
  );
}
