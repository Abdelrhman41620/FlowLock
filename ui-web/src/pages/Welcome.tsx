import { useEffect, useRef, useState } from 'react';
import { motion } from 'framer-motion';
import { hostAvailable, sendCommand } from '../lib/host-bridge';
import { useApp } from '../lib/app-state';

// The screen a new install opens on: design two, the split, with the status card
// built as three layers of glass.
//
// The card is three layers, relative on top of each other:
//   1  a halo, 40px larger on every side, radial gradient in the theme colour,
//      blur(56px), opacity 0.45. It comes up once with the card and settles;
//      it never breathes in a loop.
//   2  the glass body: linear-gradient(135deg, var(--surface-tint), transparent
//      85%) over backdrop-filter: blur(18px), with a mask that fades the bottom
//      only (black 55%, transparent 100%) so the card melts into the page
//      instead of stopping at an edge. No fade from the right: the values on
//      the right stay legible.
//   3  the edges: no full border - a transparent border with only the top and
//      left edges coloured, and one inset highlight instead of a black shadow.
// The text sits in its own layer above all three with z-index 2, so the mask
// never touches it.
//
// The arrival, one curve (cubic-bezier(0.22, 1, 0.36, 1)), no bounce:
//   0.00-0.45s  the words on the left
//   0.18-0.65s  the card: opacity 0, translateX 20px, scale 0.98, blur 8px
//   0.35-0.80s  the three rows, 80ms apart, rising 10px; the dividers draw
//               left to right over 400ms from transform-origin left
//
// The card carries real engine values, so the state machine below is untouched:
// the Engine row is the engine's own state, and it only ever says Ready when a
// real frame says the engine is connected. While it is starting the dot pulses;
// the moment it is connected the pulse stops and the dot holds.

const EASE = [0.22, 1, 0.36, 1] as const;

const DARK = {
  '--surface-tint': 'rgba(142,45,69,0.22)',
  '--glow-color': 'rgba(155,45,72,0.42)',
  '--glass-edge-strong': 'rgba(255,255,255,0.12)',
  '--glass-edge-soft': 'rgba(255,255,255,0.05)',
  '--text-label': 'rgba(244,239,239,0.58)',
  '--text-value': '#F4EFEF',
  '--page-title': '#F4EFEF',
  '--page-body': '#A69A9D',
} as const;

const LIGHT = {
  '--surface-tint': 'rgba(142,45,69,0.08)',
  '--glow-color': 'rgba(142,45,69,0.14)',
  '--glass-edge-strong': 'rgba(42,26,29,0.14)',
  '--glass-edge-soft': 'rgba(42,26,29,0.06)',
  '--text-label': 'rgba(42,26,29,0.60)',
  '--text-value': '#2A1A1D',
  '--page-title': '#2A1A1D',
  '--page-body': 'rgba(42,26,29,0.62)',
} as const;

const copy = {
  en: {
    welcome: 'Welcome.',
    sub: 'Your line, under control.',
    body: 'FlowLock shapes background traffic locally on your PC — no accounts, no cloud, no guesswork.',
    start: 'Start the engine →',
    starting: 'Starting…',
    retry: 'Retry',
    openApps: 'Open apps',
    explore: 'Explore tabs',
    labels: { engine: 'Engine', mode: 'Mode', priority: 'Priority' },
    values: { mode: 'Local WinDivert', priority: 'Game + Voice protected' },
    engine: { offline: 'Offline', starting: 'Starting', ready: 'Ready', notReported: 'Not reported' },
  },
  ar: {
    welcome: 'أهلاً بك.',
    sub: 'خطك تحت السيطرة.',
    body: 'FlowLock ينظّم حركة الشبكة محلياً على جهازك — بدون حسابات، بدون سحابة، وبدون تخمين.',
    start: '← تشغيل المحرك',
    starting: 'جارٍ التشغيل…',
    retry: 'إعادة المحاولة',
    openApps: 'فتح التطبيقات',
    explore: 'استكشف التبويبات',
    labels: { engine: 'المحرك', mode: 'الوضع', priority: 'الأولوية' },
    values: { mode: 'WinDivert محلي', priority: 'اللعبة والصوت محميان' },
    engine: { offline: 'غير متصل', starting: 'يبدأ', ready: 'جاهز', notReported: 'لم يُبلَّغ عنه' },
  },
};

type Status = 'idle' | 'starting' | 'connected' | 'failed';

export default function Welcome() {
  const { settings, setScreen, snapshot, frame, linked, live, still, engineState, t: tr } = useApp();
  const ar = settings.lang === 'ar';
  const t = copy[ar ? 'ar' : 'en'];
  const light = settings.palette === 'cream';
  const vars = light ? LIGHT : DARK;
  const engineUp = engineState === 'connected';
  const [status, setStatus] = useState<Status>(engineUp ? 'connected' : 'idle');
  const [ack, setAck] = useState<'none' | 'pending' | 'ok'>('none');
  const pressedAt = useRef(0);

  useEffect(() => {
    if (pressedAt.current) return;
    setStatus(engineUp ? 'connected' : 'idle');
  }, [engineUp]);

  useEffect(() => {
    if (status !== 'starting' || !engineUp) return;
    const hold = Math.max(0, 350 - (Date.now() - pressedAt.current));
    const id = window.setTimeout(() => setStatus('connected'), hold);
    return () => window.clearTimeout(id);
  }, [status, engineUp]);

  useEffect(() => {
    if (status !== 'starting') return;
    const id = window.setTimeout(() => setStatus((s) => (s === 'starting' ? 'failed' : s)), 4000);
    return () => window.clearTimeout(id);
  }, [status]);

  // Connected after a press: the card stays readable for a beat, then the app
  // opens on the work. Nothing here decides state - the frame already did.
  useEffect(() => {
    if (status !== 'connected' || !pressedAt.current) return;
    const id = window.setTimeout(() => setScreen('apps'), 300);
    return () => window.clearTimeout(id);
  }, [status, setScreen]);

  const onPrimary = async () => {
    if (status === 'connected') {
      setScreen('apps');
      return;
    }
    if (status === 'starting') return;
    if (!hostAvailable()) return;
    pressedAt.current = Date.now();
    setStatus('starting');
    setAck('pending');
    const answer = await sendCommand('engine.start', 6000);
    if (answer.ok && answer.state?.started) {
      setAck('ok');
      return;
    }
    setAck('none');
    setStatus('failed');
  };

  const primary = status === 'connected' ? t.openApps : status === 'failed' ? t.retry : status === 'starting' ? t.starting : t.start;
  const engineValue =
    status === 'connected'
      ? t.engine.ready
      : status === 'starting' && ack === 'ok'
        ? t.engine.starting
        : engineState === 'unknown'
          ? t.engine.notReported
          : t.engine.offline;
  const dot = status === 'connected' ? 'var(--ok)' : status === 'starting' ? 'var(--warn,#c9a227)' : 'var(--text-faint)';
  const rows: [string, string][] = [
    [t.labels.engine, engineValue],
    [t.labels.mode, t.values.mode],
    [t.labels.priority, t.values.priority],
  ];

  return (
    <div className="grid h-full grid-cols-[60%_40%]" style={vars as React.CSSProperties}>
      {/* The screen opens from black, then the words, then the card comes up
          out of a heavy blur into focus. Nothing moves in a loop after that. */}
      {!still && (
        <motion.div
          aria-hidden
          className="pointer-events-none fixed inset-0 z-50 bg-black"
          initial={{ opacity: 1 }}
          animate={{ opacity: 0 }}
          transition={{ duration: 0.55, ease: EASE }}
        />
      )}
      <style>{`
        @keyframes wl-pulse { 0%, 100% { opacity: .35; transform: scale(.8); } 50% { opacity: 1; transform: scale(1.25); } }
        /* The page's own light: three soft fields drifting on long, unrelated
           loops so the movement never repeats visibly. Transform and opacity
           only, so the compositor does the work and the CPU stays quiet. */
        @keyframes wl-drift-a {
          0%   { transform: translate3d(-4%, -3%, 0) scale(1); }
          50%  { transform: translate3d(7%, 6%, 0) scale(1.14); }
          100% { transform: translate3d(-4%, -3%, 0) scale(1); }
        }
        @keyframes wl-drift-b {
          0%   { transform: translate3d(5%, 4%, 0) scale(1.06); }
          50%  { transform: translate3d(-6%, -5%, 0) scale(0.94); }
          100% { transform: translate3d(5%, 4%, 0) scale(1.06); }
        }
        @keyframes wl-drift-c {
          0%   { transform: translate3d(0%, 6%, 0) scale(1.02); opacity: .30; }
          50%  { transform: translate3d(-5%, -4%, 0) scale(1.16); opacity: .55; }
          100% { transform: translate3d(0%, 6%, 0) scale(1.02); opacity: .30; }
        }
        .wl-blob { will-change: transform; }
        .wl-a { animation: wl-drift-a 34s ease-in-out infinite; }
        .wl-b { animation: wl-drift-b 46s ease-in-out infinite; }
        .wl-c { animation: wl-drift-c 58s ease-in-out infinite; }
        @media (prefers-reduced-motion: reduce) {
          .wl-a, .wl-b, .wl-c { animation: none !important; }
        }
      `}</style>

      {/* The living background: three blurred fields in the palette's own
          accent, drifting under everything. Nothing above them moves. */}
      <div aria-hidden className="pointer-events-none absolute inset-0 overflow-hidden" style={{ zIndex: 0 }}>
        <span
          className={still ? 'wl-blob' : 'wl-blob wl-a'}
          style={{
            position: 'absolute',
            top: '-18%',
            left: '-10%',
            width: 720,
            height: 720,
            borderRadius: '50%',
            background: 'radial-gradient(circle at 50% 50%, var(--glow-color), transparent 68%)',
            filter: 'blur(70px)',
            opacity: 0.55,
          }}
        />
        <span
          className={still ? 'wl-blob' : 'wl-blob wl-b'}
          style={{
            position: 'absolute',
            bottom: '-28%',
            right: '-6%',
            width: 820,
            height: 820,
            borderRadius: '50%',
            background: 'radial-gradient(circle at 50% 50%, var(--surface-tint), transparent 70%)',
            filter: 'blur(80px)',
            opacity: 0.7,
          }}
        />
        <span
          className={still ? 'wl-blob' : 'wl-blob wl-c'}
          style={{
            position: 'absolute',
            top: '22%',
            left: '38%',
            width: 560,
            height: 560,
            borderRadius: '50%',
            background: 'radial-gradient(circle at 50% 50%, var(--accent), transparent 72%)',
            filter: 'blur(90px)',
            opacity: 0.3,
          }}
        />
      </div>

      {/* 60%: the words, on the page itself, no card */}
      <div className="relative flex flex-col justify-center ps-12 pe-10" style={{ zIndex: 1 }}>
        <motion.h1
          initial={still ? false : { opacity: 0, y: 26, filter: 'blur(10px)' }}
          animate={{ opacity: 1, y: 0, filter: 'blur(0px)' }}
          transition={{ duration: still ? 0 : 0.62, ease: EASE }}
          style={{ fontSize: 56, fontWeight: 750, letterSpacing: '-0.04em', lineHeight: 1.0, color: 'var(--page-title)' }}
        >
          {t.welcome}
        </motion.h1>
        <motion.p
          initial={still ? false : { opacity: 0, y: 20 }}
          animate={{ opacity: 1, y: 0 }}
          transition={{ delay: still ? 0 : 0.18, duration: still ? 0 : 0.5, ease: EASE }}
          className="mt-5"
          style={{ fontSize: 22, fontWeight: 500, color: 'var(--accent)' }}
        >
          {t.sub}
        </motion.p>
        <motion.p
          initial={still ? false : { opacity: 0, y: 12 }}
          animate={{ opacity: 1, y: 0 }}
          transition={{ delay: still ? 0 : 0.34, duration: still ? 0 : 0.45, ease: EASE }}
          className="mt-4"
          style={{ fontSize: 15, lineHeight: 1.65, maxWidth: '44ch', color: 'var(--page-body)' }}
        >
          {t.body}
        </motion.p>
        <motion.div
          initial={still ? false : { opacity: 0, y: 12 }}
          animate={{ opacity: 1, y: 0 }}
          transition={{ delay: still ? 0 : 0.5, duration: still ? 0 : 0.42, ease: EASE }}
          className="mt-8 flex flex-wrap items-center gap-3"
        >
          <button
            type="button"
            onClick={onPrimary}
            className="h-10 rounded-xl px-4 text-[13px] font-medium"
            style={{ background: '#F5F2F2', color: '#1A1013' }}
          >
            {primary}
          </button>
          <button
            type="button"
            onClick={() => setScreen('apps')}
            className="h-10 rounded-xl px-4 text-[13px] font-medium"
            style={{ border: '1px solid var(--glass-edge-strong)', color: 'var(--text-value)' }}
          >
            {t.explore}
          </button>
        </motion.div>
      </div>

      {/* 40%: the status card, three layers of glass */}
      <div className="relative flex items-center pe-12" style={{ zIndex: 1 }}>
        <motion.div
          initial={still ? false : { opacity: 0, x: ar ? -14 : 14, scale: 0.96, filter: 'blur(18px)' }}
          animate={{ opacity: 1, x: 0, scale: 1, filter: 'blur(0px)' }}
          transition={{ delay: still ? 0 : 0.3, duration: still ? 0 : 0.75, ease: EASE }}
          className="relative w-full"
        >
          {/* 1. the halo: once, with the card, and then it stays still */}
          <div
            aria-hidden
            className="pointer-events-none absolute -inset-10 rounded-[28px]"
            style={{
              background: 'radial-gradient(circle at 70% 20%, var(--glow-color), transparent 70%)',
              filter: 'blur(56px)',
              opacity: 0.45,
            }}
          />
          {/* 2. the glass body: tint over blur, fading out at the bottom only */}
          <div
            aria-hidden
            className="pointer-events-none absolute inset-0 rounded-[24px]"
            style={{
              background: 'linear-gradient(135deg, var(--surface-tint) 0%, transparent 85%)',
              backdropFilter: 'blur(18px)',
              WebkitBackdropFilter: 'blur(18px)',
              maskImage: 'linear-gradient(to bottom, black 55%, transparent 100%)',
              WebkitMaskImage: 'linear-gradient(to bottom, black 55%, transparent 100%)',
              border: '1px solid transparent',
              borderTopColor: 'var(--glass-edge-strong)',
              borderLeftColor: 'var(--glass-edge-soft)',
              boxShadow: 'inset 0 1px 0 rgba(255,255,255,0.06)',
            }}
          />
          {/* 3. the values, above all of it, so the mask never reaches them */}
          <div className="relative z-[2] flex min-h-[360px] flex-col justify-center p-8">
            {rows.map(([label, value], i) => (
              <div key={label}>
                {i > 0 && (
                  <motion.div
                    initial={still ? false : { scaleX: 0 }}
                    animate={{ scaleX: 1 }}
                    transition={{ delay: still ? 0 : 0.35 + i * 0.08, duration: still ? 0 : 0.4, ease: EASE }}
                    style={{ height: 1, background: 'var(--glass-edge-soft)', transformOrigin: ar ? 'right' : 'left' }}
                  />
                )}
                <motion.div
                  initial={still ? false : { opacity: 0, y: 10 }}
                  animate={{ opacity: 1, y: 0 }}
                  transition={{ delay: still ? 0 : 0.35 + i * 0.08, duration: still ? 0 : 0.32, ease: EASE }}
                  className="flex items-baseline justify-between"
                  style={{ padding: '16px 0' }}
                >
                  <span
                    className="uppercase"
                    style={{ fontSize: 12, fontWeight: 500, letterSpacing: '0.04em', opacity: 0.58, color: 'var(--text-label)' }}
                  >
                    {label}
                  </span>
                  <span
                    className="flex max-w-[62%] items-center gap-2 text-end"
                    style={{ fontSize: 14, fontWeight: 600, opacity: 0.96, color: 'var(--text-value)', fontVariantNumeric: 'tabular-nums', lineHeight: 1.35 }}
                  >
                    {i === 0 && (
                      <span className="relative flex h-1.5 w-1.5 items-center justify-center">
                        <span className="absolute inset-0 rounded-full" style={{ background: dot }} />
                        {!still && status === 'starting' && (
                          <span
                            className="absolute h-2.5 w-2.5 rounded-full"
                            style={{ background: dot, animation: 'wl-pulse 1.4s ease-in-out infinite' }}
                          />
                        )}
                      </span>
                    )}
                    {value}
                  </span>
                </motion.div>
              </div>
            ))}
          </div>
        </motion.div>
      </div>
    </div>
  );
}
