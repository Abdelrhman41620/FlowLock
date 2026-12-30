import { motion } from 'framer-motion';
import { ArrowDown, ArrowUp, Gamepad2 } from 'lucide-react';
import { useApp } from '../../lib/app-state';
import { press } from '../../lib/motion';
import { screenMeta } from '../../screens/meta';

export default function TopBar() {
  const { screen, t, gameMode, setGameMode, settings, engineState, still, frame, snapshot } = useApp();
  // Bytes to the unit a person reads: KB/s until it is a megabyte, then MB/s.
  const fmtRate = (bps: number) => {
    const kbs = bps / 1000;
    return kbs >= 1000 ? `${(kbs / 1000).toFixed(1)} MB/s` : `${kbs.toFixed(1)} KB/s`;
  };
  // With a frame arriving, the dot reports what the engine says now; without
  // one (the plain browser) it reports the mock. Once a frame has arrived, a
  // dropped feed turns it grey: the numbers on screen stopped arriving and the
  // strip must not keep saying everything is fine.
  // In the host the dot follows the feed, not the mock: grey until the feed is
  // up, then whatever the engine says. In a plain browser it is the mock.
  const connected = engineState === 'connected';
  const stateLabel = engineState === 'connected' ? t('top.connected') : engineState === 'offline' ? t('top.disconnected') : t('top.notReported');
  const stateColor = engineState === 'connected' ? 'var(--good)' : engineState === 'offline' ? 'var(--danger)' : 'var(--dim)';
  // The two rates the header carries, from the frame when there is one and from
  // the snapshot otherwise, formatted as one LTR run each.
  // The header carries the two rates the engine is reporting: the frame's own
  // app rows when a frame is arriving, the snapshot's totals in the browser.
  const downBps = frame ? frame.apps.reduce((n, a) => n + a.downBps, 0) : snapshot.totals.downBps;
  const upBps = frame ? frame.apps.reduce((n, a) => n + a.upBps, 0) : snapshot.totals.upBps;
  const downRate = fmtRate(downBps);
  const upRate = fmtRate(upBps);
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
    <header className="relative z-20 flex h-11 shrink-0 items-center justify-between gap-3 overflow-hidden border-b border-[var(--border)] bg-[var(--bg-chassis)] px-3">
      {/* Reading start: the state tag, then the two rates as flat inline readouts
          with no box around them, exactly as the document lays them out. */}
      <div className="flex min-w-0 items-center gap-2.5">
        <span
          className={`flex h-[22px] items-center gap-2 rounded-[var(--r-control)] border border-[var(--border)] bg-[var(--card)] ps-2.5 pe-2.5 text-[length:var(--fs-caption)] text-[var(--text)]`}
          style={{ borderInlineStartWidth: 2, borderInlineStartColor: stateColor }}
        >
          <span
            className={`h-1.5 w-1.5 rounded-full ${connected ? 'bg-[var(--good)]' : 'bg-[var(--dim)]'} ${
              connected && !still ? 'alive-dot' : ''
            }`}
          />
          {stateLabel}
        </span>
        <span className="hidden h-[18px] w-px bg-[var(--border)] @[560px]:block" />
        <span className="hidden items-center gap-1.5 text-[length:var(--fs-caption)] text-[var(--dim)] @[560px]:flex">
          <ArrowDown className="h-3 w-3 text-[var(--accent2)]" strokeWidth={2} />
          <span dir="ltr" className="font-mono text-[length:var(--fs-mono)] text-[var(--text)]">{downRate}</span>
        </span>
        <span className="hidden items-center gap-1.5 text-[length:var(--fs-caption)] text-[var(--dim)] @[560px]:flex">
          <ArrowUp className="h-3 w-3 text-[var(--accent)]" strokeWidth={2} />
          <span dir="ltr" className="font-mono text-[length:var(--fs-mono)] text-[var(--text)]">{upRate}</span>
        </span>
      </div>

      <div className="flex shrink-0 items-center gap-2">
        <motion.button
          type="button"
          onClick={() => setGameMode(!gameMode)}
          {...press}
          className={`flex h-7 items-center gap-2 rounded-[var(--r-control)] border px-3 text-[length:var(--fs-caption)] font-medium transition-colors ${
            gameMode
              ? 'border-[color-mix(in_srgb,var(--accent)_45%,transparent)] bg-[color-mix(in_srgb,var(--accent)_18%,transparent)] text-[var(--text)]'
              : 'border-[color-mix(in_srgb,var(--accent)_45%,transparent)] bg-[color-mix(in_srgb,var(--accent)_10%,transparent)] text-[color-mix(in_srgb,var(--text)_60%,var(--accent))]'
          }`}
        >
          <Gamepad2 className="h-3.5 w-3.5" strokeWidth={2} />
          {gameMode ? t('top.gameModeOn') : t('top.gameMode')}
        </motion.button>
      </div>
    </header>
  );
}
