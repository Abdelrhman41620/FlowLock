import { useEffect, useRef, useState } from 'react';
import { motion } from 'framer-motion';
import { ArrowDown, ArrowUp, Gamepad2, MessageCircle, Chrome, Music2, RefreshCw, Download } from 'lucide-react';
import { useApp } from '../lib/app-state';
import { hostAvailable, sendCommand } from '../lib/host-bridge';
import { fmtMbps } from '../lib/format';
import { heroGroup, heroItem, secondaryGroup, rowGroup, rowItem } from '../lib/motion';
import { BarRow, Bars, ClientCard, Donut, Hero, Kpi, Panel, SectionCard } from '../components/ui/Templates';
import AnimatedNumber from '../components/ui/AnimatedNumber';

// The four Core tabs. Every one is one of the reference's three templates.

// The fields the Apps screen actually draws. Both the mock rows and the live
// frame's rows fit it, so the screen never has to know which one it holds.
type ScreenApp = {
  id: string;
  name: string;
  // The program's own icon as an image, when the host could read one from its
  // exe. It is drawn bare on the surface, with no box behind it.
  icon?: string;
  downBps: number;
  upBps: number;
  blocked: boolean;
  throttled: boolean;
  level: number;
  isGame: boolean;
};

// The drawn glyph a row falls back to when the program's own icon is not there.
const icons: Record<string, typeof Gamepad2> = {
  valorant: Gamepad2,
  discord: MessageCircle,
  chrome: Chrome,
  steam: Download,
  spotify: Music2,
  wu: RefreshCw,
};

// A program's icon: its own artwork when the host read one from the exe, and
// the drawn glyph otherwise. Either way it sits straight on the surface - no
// tile, no circle, no backdrop.
function AppIcon({ app, px }: { app: ScreenApp; px: number }) {
  if (app.icon) {
    return (
      <img
        src={app.icon}
        alt=""
        draggable={false}
        className="select-none object-contain"
        style={{ width: px, height: px }}
      />
    );
  }
  const Glyph = icons[app.id] ?? Chrome;
  return <Glyph style={{ width: px * 0.85, height: px * 0.85 }} className="text-[#e9c9b6]" />;
}

export function AppsScreen() {
  const { snapshot, settings, frame, live, linked, engineState, still, t } = useApp();
  const ar = settings.lang === 'ar';
  // Block and unblock are the one order this screen can give. Nothing flips
  // here: the row's state comes from the engine's own frame, so a rule that did
  // not save keeps reading as the engine reports it.
  const [busy, setBusy] = useState<string | null>(null);
  const [note, setNote] = useState<string | null>(null);
  // Depth on the hero row: two numbers on the page root, read by the layers.
  // Same listener shape as the Welcome page - one passive handler, one frame,
  // no render. Nothing is scheduled while the app is still.
  const rootRef = useRef<HTMLDivElement | null>(null);
  useEffect(() => {
    const el = rootRef.current;
    if (!el) return;
    // The OS switch counts as well as the app's own: a person who asked Windows
    // for less motion did not ask for a parallax because our setting is off.
    const osStill = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    if (still || osStill) {
      el.style.setProperty('--px', '0');
      el.style.setProperty('--py', '0');
      return;
    }
    let raf = 0;
    const onMove = (e: PointerEvent) => {
      if (raf) return;
      raf = requestAnimationFrame(() => {
        raf = 0;
        const r = el.getBoundingClientRect();
        el.style.setProperty('--px', (((e.clientX - r.left) / r.width - 0.5) * 2).toFixed(3));
        el.style.setProperty('--py', (((e.clientY - r.top) / r.height - 0.5) * 2).toFixed(3));
      });
    };
    window.addEventListener('pointermove', onMove, { passive: true });
    return () => {
      window.removeEventListener('pointermove', onMove);
      if (raf) cancelAnimationFrame(raf);
    };
  }, [still]);
  const canCommand = hostAvailable() && linked && engineState === 'connected';
  const setBlocked = async (exe: string, on: boolean) => {
    if (busy || !canCommand) return;
    setBusy(exe);
    setNote(null);
    const ack = await sendCommand('app.rule', 4000, { arg: exe, on });
    setBusy(null);
    if (!ack.ok) {
      setNote(
        ack.error === 'timeout'
          ? ar ? 'لا رد من المحرك' : 'No answer from the engine'
          : ar ? 'المحرك لم يأخذ الأمر' : 'The engine did not take it',
      );
    }
  };
  // The first screen on the live bridge. When the engine is pushing, the rows,
  // the rates and the priorities are its numbers; everything else on this
  // screen is the same layout it was designed on. In a plain browser there is
  // no frame, so the mock drives it exactly as before.
  const liveApps: ScreenApp[] | null = frame
    ? frame.apps.map((a) => ({
        id: a.name.toLowerCase().replace(/\.exe$/, ''),
        name: a.name,
        icon: a.icon,
        downBps: a.downBps,
        upBps: a.upBps,
        blocked: a.blocked,
        throttled: a.throttled,
        level: a.level,
        isGame: a.isGame,
      }))
    : null;
  // Nothing to draw means nothing on the page: no frame yet, or no engine to
  // send one. Mock rows under a header that says offline would be invented
  // numbers read as current, so the screen says which of the two it is.
  const waiting = engineState === 'unknown' || (live && !frame);
  const absent = !waiting && engineState !== 'connected';
  const apps = [...(waiting ? [] : liveApps ?? snapshot.apps)].sort((a, b) => b.downBps - a.downBps);
  const total = Math.max(1, apps.reduce((n, a) => n + a.downBps, 0));
  const heaviest = apps[0];

  if (absent) {
    return (
      <Panel variant={heroItem} className="flex h-full flex-col items-center justify-center gap-3 p-6 text-center">
        <motion.div
          initial={still ? false : { opacity: 0, y: 8 }}
          animate={{ opacity: 1, y: 0 }}
          transition={{ duration: still ? 0 : 0.5, ease: [0.22, 1, 0.36, 1] }}
          className="flex flex-col items-center gap-3"
        >
          <span className="flex h-8 items-center gap-2 rounded-full border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] px-3 text-[11px] text-[var(--text-2)]">
            <span className="h-1.5 w-1.5 rounded-full bg-[var(--text-faint)]" />
            {t('top.disconnected')}
          </span>
          <div>
            <p className="text-[13px] text-[var(--text-2)]">
              {ar ? 'لا قياسات والمحرك متوقف' : 'No readings while the engine is not running'}
            </p>
            <p className="mt-1 text-[11px] text-[var(--text-dim)]">
              {ar ? 'لن يُملأ مكانها بأرقام' : 'Nothing is filled in its place'}
            </p>
          </div>
        </motion.div>
      </Panel>
    );
  }

  if (waiting) {
    return (
      <Panel className="flex h-full flex-col items-center justify-center gap-2 p-6 text-center">
        <p className="text-[13px] text-[var(--text-2)]">{ar ? 'بانتظار المحرك' : 'Waiting for the engine'}</p>
        <p className="text-[11px] text-[var(--text-dim)]">
          {ar ? 'لم يصل أي قياس بعد، ولن تُعرض أرقام بديلة' : 'No measurement has arrived yet, and nothing is filled in its place'}
        </p>
      </Panel>
    );
  }

  // A frame with no apps in it is a real answer: nothing is on the line. The
  // page says that instead of drawing a gauge over an empty list.
  if (apps.length === 0) {
    return (
      <Panel className="flex h-full flex-col items-center justify-center gap-2 p-6 text-center">
        <p className="text-[13px] text-[var(--text-2)]">{ar ? 'لا شيء على الخط الآن' : 'Nothing on the line right now'}</p>
        <p className="text-[11px] text-[var(--text-dim)]">
          {ar ? 'المحرك يعمل ولم يرسل أي تطبيق بعد' : 'The engine is up and has not reported an app yet'}
        </p>
      </Panel>
    );
  }

  return (
    <div ref={rootRef} className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex flex-col gap-3">
        {/* The gauge first, with the four app cards beside it; the heaviest-apps
            list sits under both. Same cards, same type, same spacing - only the
            arrangement changed. */}
        <div className={`grid grid-cols-12 gap-3 ${still ? '' : 'depth depth-near'}`}>
          {/* The heaviest program is the page's headline, not a footnote: its
              name is the largest thing here, its share is the ring, and what it
              is doing sits under both. */}
          <Panel edge={!still} className="col-span-5 flex flex-col p-5">
            <p className="label">{ar ? 'حصته من الخط' : 'Its share of the line'}</p>
            <h3 className="mt-1.5 truncate text-[17px] font-semibold tracking-tight text-[var(--text-strong)]">{heaviest?.name}</h3>
            <div className="mt-2 flex flex-1 items-center justify-center">
              <Donut value={(heaviest.downBps / total) * 100} caption={ar ? 'من الاستخدام' : 'of the line'} size={172} draw={!still} />
            </div>
            <div className="mt-2 flex items-center justify-center gap-2 text-[10.5px]">
              <span className="flex items-center gap-1 rounded-full border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] px-2.5 py-[3px] text-[var(--text-2)]">
                <ArrowDown className="h-3 w-3 text-[var(--accent-soft)]" />{fmtMbps(heaviest.downBps)} Mbps
              </span>
              <span className="flex items-center gap-1 rounded-full border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] px-2.5 py-[3px] text-[var(--text-dim)]">
                <ArrowUp className="h-3 w-3 text-[#d9c7a3]/80" />{fmtMbps(heaviest.upBps)} Mbps
              </span>
            </div>
          </Panel>

          <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-7 grid grid-cols-2 gap-3">
            {apps.slice(0, 4).map((a) => {
              const state = a.blocked ? (ar ? 'محجوب' : 'blocked') : a.throttled ? (ar ? 'مخفَّض' : 'throttled') : ar ? 'يعمل' : 'running';
              const lvl = ['critical', 'high', 'normal', 'low'][a.level] ?? 'normal';
              return (
                <ClientCard
                  key={a.id}
                  iconBare
                  icon={<AppIcon app={a} px={24} />}
                  name={a.name}
                  secondary={a.isGame ? (ar ? 'لعبة' : 'game') : ar ? 'تطبيق' : 'app'}
                  note={`${state} · ${ar ? 'أولوية' : 'priority'} ${lvl}`}
                  primary={<><AnimatedNumber value={a.downBps} format={fmtMbps} fromZero /> Mbps</>}
                  stack
                />
              );
            })}
          </motion.div>
        </div>

        <SectionCard
          edge={!still}
          title={ar ? 'أثقل التطبيقات' : 'Heaviest apps'}
          hint={ar ? 'الاستخدام الآن، مرتّباً' : 'Right now, heaviest first'}
        >
          {/* The card grows with the list up to seven whole rows; past that it
              keeps its height and the rows scroll inside it, so the page and
              the rail stay where they are however many apps are open. Seven is
              the count that still ends above the fold in the window's own size,
              so no row is ever cut and every app is still reachable. */}
          <motion.div
            variants={rowGroup}
            initial="hidden"
            animate="show"
            className="scroll-thin max-h-[329px] overflow-y-auto overscroll-contain pe-1 py-1"
            style={{
              // A row that does not fit fades out at the card's edge instead of
              // being sliced in half, so the list reads as continuing.
              maskImage: 'linear-gradient(to bottom, black calc(100% - 22px), transparent)',
              WebkitMaskImage: 'linear-gradient(to bottom, black calc(100% - 22px), transparent)',
            }}
          >
            {apps.map((a) => (
              <motion.div key={a.id} variants={rowItem}>
                <BarRow
                  icon={<AppIcon app={a} px={20} />}
                  name={a.name}
                  meta={<><AnimatedNumber value={a.downBps} format={fmtMbps} fromZero /> Mbps</>}
                  value={(a.downBps / total) * 100}
                  tone={a.isGame ? 'wine' : 'sand'}
                  action={
                    <button
                      type="button"
                      onClick={() => setBlocked(a.name, !a.blocked)}
                      disabled={!canCommand || busy === (a.name)}
                      className={`h-6 rounded-md border px-2 text-[10px] transition-colors disabled:opacity-40 ${
                        a.blocked
                          ? 'border-[#c4566b]/45 bg-[#c4566b]/[0.16] text-[var(--text-strong)]'
                          : 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] text-[var(--text-dim)] hover:text-[var(--text-2)]'
                      }`}
                    >
                      {busy === (a.name) ? '…' : a.blocked ? (ar ? 'إلغاء الحجب' : 'Unblock') : ar ? 'حجب' : 'Block'}
                    </button>
                  }
                />
              </motion.div>
            ))}
          </motion.div>
        </SectionCard>
      </motion.div>
    </div>
  );
}

export function GameScreen() {
  const { snapshot, settings, gameMode, setGameMode, frame, linked, live, engineState, t } = useApp();
  const ar = settings.lang === 'ar';
  // The one command that exists: Turn on Game Mode. The button waits for the
  // engine's ACK before it flips; if none comes, it says so and stays off.
  const [pending, setPending] = useState(false);
  const [note, setNote] = useState<string | null>(null);
  // One state decides both the words and whether an order can be sent: the
  // same state the strip at the top is showing.
  const canCommand = hostAvailable() && linked && engineState === 'connected';
  const engineWord =
    engineState === 'connected' ? t('top.connected') : engineState === 'offline' ? t('top.disconnected') : t('top.notReported');
  const turnOn = async () => {
    if (pending || !canCommand) return;
    setPending(true);
    setNote(null);
    const ack = await sendCommand('gameMode.on');
    setPending(false);
    if (ack.ok && ack.state?.gameMode) {
      setGameMode(true);
      return;
    }
    setNote(
      ack.error === 'timeout'
        ? ar ? 'لا رد من المحرك' : 'No answer from the engine'
        : ar ? 'المحرك لم يأخذ الأمر' : 'The engine did not take it',
    );
  };
  // Second screen on the live bridge: ping, loss, jitter, the detected game and
  // what Game Mode is holding back come from the engine's own frame. Without a
  // frame (a plain browser) the mock drives the screen as before.
  const g = frame
    ? {
        detected: frame.game.detected,
        auto: frame.game.auto,
        cutCount: frame.game.cutCount,
        exempt: frame.game.exempt,
      }
    : snapshot.game;
  const ping = frame
    ? { ms: frame.ping.ms, lossPct: frame.ping.lossPct, jitterMs: frame.ping.jitterMs, baselineMs: frame.ping.baselineMs }
    : snapshot.ping;
  // How long the engine has been up, in the engine's own seconds. With no
  // frame there is nothing to report, so the panel says so rather than showing
  // a made-up session length.
  // Hosted with no frame yet: the screen shows dashes. Mock numbers under a
  // header that says the engine is offline would read as live.
  const waiting = live && !frame;
  const dash = '—';
  const noFrame = ar ? 'لا إطار بعد' : 'no frame yet';
  const upSec = frame && Number.isFinite(frame.engine.uptimeSec) ? frame.engine.uptimeSec : null;
  const upFor =
    upSec === null
      ? ar ? 'يعمل' : 'Running'
      : upSec >= 3600
        ? `${Math.floor(upSec / 3600)} h ${Math.floor((upSec % 3600) / 60)} m`
        : `${Math.floor(upSec / 60)} m`;
  // Nothing invented on this screen: the number is what the engine reports, and
  // there is no "ping saved" ring until the engine can report the pre-guard ping
  // (phase 3).

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid min-h-0 auto-rows-fr grid-cols-12 gap-3">
        <div className="col-span-8">
          <Hero
            eyebrow={ar ? 'اللعبة المكتشفة' : 'Detected game'}
            title={waiting ? dash : g.detected ?? (ar ? 'لا توجد لعبة' : 'No game detected')}
            value={waiting ? dash : g.cutCount}
            unit={ar ? 'تطبيقاً موقوفاً' : 'apps held back'}
            buttons={[
              {
                label: gameMode
                  ? ar ? 'وضع اللعب يعمل' : 'Game Mode is on'
                  : pending
                    ? ar ? 'جارٍ التشغيل…' : 'Turning on…'
                    : ar ? 'تشغيل وضع اللعب' : 'Turn on Game Mode',
                primary: true,
                onClick: turnOn,
                disabled: gameMode || pending || !canCommand,
              },
              { label: ar ? 'تعديل قائمة السماح' : 'Edit allowed list' },
            ]}
          >
            {(note || !canCommand) && (
              <p className="mt-2 text-[10.5px] text-[color-mix(in_srgb,var(--accent-ink)_85%,transparent)]">
                {note ??
                  (engineState === 'connected'
                    ? ''
                    : ar
                      ? `${engineWord} — لا يمكن إرسال الأمر`
                      : `${engineWord} — nothing can be sent`)}
              </p>
            )}
          </Hero>
        </div>

        <Panel className="col-span-4 p-5">
          <p className="label">{ar ? 'المحرك' : 'Engine'}</p>
          <p className="num mt-2 text-[22px] font-semibold text-[var(--text-strong)]">
            {engineState !== 'connected' ? engineWord : upSec === null ? (ar ? 'يعمل' : 'Running') : upFor}
          </p>
          <p className="mt-1 text-[10.5px] text-[var(--text-dim)]">
            {engineState !== 'connected'
              ? ar ? 'لا قياسات بعد' : 'No measurement yet'
              : upSec === null
                ? ar ? 'المدة لم تُبلَّغ بعد' : 'uptime not reported yet'
                : ar ? 'اللعبة وديسكورد فقط' : 'The game and Discord only'}
          </p>
          <div className="mt-3 space-y-1.5 border-t border-[#fff4ea]/[0.08] pt-2.5 text-[10.5px] text-[var(--text-dim)]">
            <p className="flex justify-between"><span>{ar ? 'مقطوع' : 'Cut off'}</span><span className="num text-[var(--text-2)]">{waiting ? dash : g.cutCount}</span></p>
            <p className="flex justify-between"><span>{ar ? 'يبقى متصلاً' : 'Kept online'}</span><span className="text-[var(--text-2)]">{waiting ? dash : g.exempt.join(', ')}</span></p>
          </div>
        </Panel>

        <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-12 grid grid-cols-4 gap-3">
          <Kpi label={ar ? 'البينغ' : 'Ping'} value={waiting ? dash : ping.ms.toFixed(0)} unit={waiting ? undefined : 'ms'} footer={waiting ? noFrame : `${ar ? 'الأساس' : 'baseline'} ${ping.baselineMs} ms`} tone="burgundy" />
          <Kpi label={ar ? 'الفقدان' : 'Loss'} value={waiting ? dash : ping.lossPct.toFixed(1)} unit={waiting ? undefined : '%'} footer={waiting ? noFrame : ar ? 'نظيف' : 'clean'} />
          <Kpi label={ar ? 'التذبذب' : 'Jitter'} value={waiting ? dash : ping.jitterMs.toFixed(1)} unit={waiting ? undefined : 'ms'} footer={waiting ? noFrame : ar ? 'مستقر' : 'steady'} />
          <Kpi label={ar ? 'تطبيقات مقطوعة' : 'Apps cut'} value={waiting ? dash : String(g.cutCount)} footer={waiting ? noFrame : ar ? 'أثناء اللعب' : 'while playing'} />
        </motion.div>

        <div className="col-span-12 grid grid-cols-3 gap-3">
          {[
            { t: ar ? 'قائمة السماح' : 'Allowed list', b: waiting ? dash : g.exempt.join(' · '), h: ar ? 'تبقى متصلة في وضع اللعب' : 'stays online in game mode' },
            { t: ar ? 'ما تم قطعه' : 'Held back', b: waiting ? dash : `${g.cutCount} ${ar ? 'تطبيقاً' : 'apps'}`, h: ar ? 'كل شيء آخر' : 'everything else' },
            { t: ar ? 'القاعدة' : 'The rule', b: waiting ? dash : g.auto ? (ar ? 'يبدأ تلقائياً' : 'Starts by itself') : (ar ? 'يدوي' : 'Manual'), h: ar ? 'عند اكتشاف لعبة' : 'when a game is detected' },
          ].map((c) => (
            <Panel key={c.t} className="flex flex-col justify-center p-6">
              <p className="text-[13px] text-[var(--text-dim)]">{c.t}</p>
              <p className="mt-3 truncate text-[19px] font-medium text-[var(--text-strong)]">{c.b}</p>
              <p className="mt-1.5 text-[12px] text-[var(--text-dim)]">{c.h}</p>
            </Panel>
          ))}
        </div>
      </motion.div>
    </div>
  );
}

export function GuardScreen() {
  const { snapshot, settings } = useApp();
  const ar = settings.lang === 'ar';
  const series = snapshot.ping.history.filter((_, i) => i % 2 === 0).map((p) => p.ms);

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid grid-cols-12 gap-3">
        <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-12 grid grid-cols-4 gap-3">
          <Kpi label={ar ? 'البينغ الآن' : 'Ping now'} value={snapshot.ping.ms.toFixed(0)} unit="ms" footer={`${ar ? 'الأساس' : 'baseline'} ${snapshot.ping.baselineMs} ms`} tone="burgundy" />
          <Kpi label={ar ? 'الارتفاعات' : 'Spikes'} value="7" footer={ar ? 'آخر ساعة' : 'last hour'} />
          <Kpi label={ar ? 'التدخلات' : 'Interventions'} value="3" footer={ar ? 'تطبيقات أُبطئت' : 'apps slowed'} />
          <Kpi label={ar ? 'الوقت المحمي' : 'Protected'} value="42" unit="min" footer={ar ? 'من اللعب' : 'of play'} />
        </motion.div>

        <Panel className="col-span-12 p-5">
          <div className="flex items-start justify-between">
            <div>
              <h3 className="text-[12.5px] font-medium text-[var(--text-strong)]">{ar ? 'البينغ والتدخلات' : 'Ping and interventions'}</h3>
              <p className="mt-0.5 text-[10.5px] text-[var(--text-dim)]">{ar ? 'آخر ٦٠ ثانية' : 'Last 60 seconds'}</p>
            </div>
            <div className="flex gap-1.5">
              {[ar ? 'اليوم' : 'Today', ar ? '٧ أيام' : '7 days'].map((f, i) => (
                <button
                  key={f}
                  type="button"
                  className={`h-7 rounded-lg border px-2.5 text-[10.5px] ${
                    i === 0 ? 'border-[color-mix(in_srgb,var(--accent-line)_25%,transparent)] bg-[color-mix(in_srgb,var(--accent)_20%,transparent)] text-[var(--accent-ink)]' : 'border-[#fff4ea]/10 bg-[#fff4ea]/[0.04] text-[var(--text-dim)]'
                  }`}
                >
                  {f}
                </button>
              ))}
            </div>
          </div>
          <div className="mt-4">
            <Bars values={series} labels={series.map((_, i) => `${i * 2}s`)} />
          </div>
        </Panel>

        <Panel className="col-span-7 p-5">
          <p className="label">{ar ? 'ما فعله' : 'What it did'}</p>
          <ul className="mt-1 divide-y divide-[#fff4ea]/[0.06]">
            {(ar
              ? [['ديسكورد', 'الصوت محفوظ، التنزيلات أُبطئت'], ['ستيم', 'التنزيل أُوقف مؤقتاً'], ['تحديث ويندوز', 'أُوقف مؤقتاً']]
              : [['Discord', 'voice kept, downloads slowed'], ['Steam', 'download paused'], ['Windows Update', 'paused']]
            ).map(([n, d]) => (
              <li key={n} className="flex items-center justify-between gap-3 py-2 text-[11.5px]">
                <span className="text-[var(--text-2)]">{n}</span>
                <span className="text-[var(--text-dim)]">{d}</span>
              </li>
            ))}
          </ul>
        </Panel>
        <Panel className="col-span-5 p-5">
          <p className="label">{ar ? 'القاعدة' : 'The rule'}</p>
          <p className="mt-2 text-[12px] leading-relaxed text-[var(--text-2)]">
            {ar ? 'ارتفاع فوق الأساس لمدة ثانيتين يبطئ الخلفية. حين يستقر البينغ، يعود كل شيء.' : 'A spike above the baseline for 2 s slows the background. When ping settles, everything comes back.'}
          </p>
          <p className="mt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
            {ar ? 'لا شيء يبقى مبطئاً بعد الجلسة.' : 'Nothing stays slowed after the session.'}
          </p>
        </Panel>
      </motion.div>
    </div>
  );
}

export function LimitsScreen() {
  const { snapshot, settings, frame, live } = useApp();
  const ar = settings.lang === 'ar';
  // The numbers on this screen are the engine's own: how much each program has
  // moved since the engine started. Nothing is estimated and nothing is capped
  // by a figure the page made up - a program with no cap says so.
  const dash = '—';
  const waiting = live && !frame;
  const size = (bytes: number) => {
    if (!Number.isFinite(bytes) || bytes <= 0) return '0';
    if (bytes >= 1e9) return `${(bytes / 1e9).toFixed(1)} GB`;
    if (bytes >= 1e6) return `${(bytes / 1e6).toFixed(0)} MB`;
    return `${Math.max(1, Math.round(bytes / 1e3))} KB`;
  };
  const rows = (frame ? frame.apps : snapshot.apps)
    .map((a) => ({ name: a.name, moved: (a.totalDown ?? 0) + (a.totalUp ?? 0) }))
    .sort((x, y) => y.moved - x.moved);
  const totalMoved = rows.reduce((n, r) => n + r.moved, 0);
  const top = rows[0];
  const topShare = totalMoved > 0 && top ? Math.round((top.moved / totalMoved) * 100) : 0;
  const upSec = frame ? frame.engine.uptimeSec : null;
  const since = upSec === null
    ? (ar ? 'منذ بدء المحرك' : 'since the engine started')
    : upSec >= 3600
      ? `${Math.floor(upSec / 3600)} h ${Math.floor((upSec % 3600) / 60)} m`
      : `${Math.floor(upSec / 60)} m`;
  const quotas = rows.slice(0, 5).map((r) => ({ name: r.name, moved: r.moved, share: totalMoved > 0 ? Math.round((r.moved / totalMoved) * 100) : 0 }));

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="lim-band">
        <Panel className="lim-4 flex flex-col p-5">
          <h3 className="text-[12.5px] font-medium text-[var(--text-strong)]">{ar ? 'الاستخدام' : 'Usage'}</h3>
          <p className="mt-0.5 text-[10.5px] text-[var(--text-dim)]">
            {waiting ? (ar ? 'لا إطار بعد' : 'no frame yet') : `${size(totalMoved)} ${since}`}
          </p>
          <div className="mt-3 flex justify-center">
            <Donut value={topShare} caption={ar ? 'من الجلسة' : 'of the session'} />
          </div>
          <div className="mt-3 space-y-0 text-[11px]">
            {[
              [ar ? 'المنقول' : 'Moved', waiting ? dash : size(totalMoved)],
              [ar ? 'الأعلى' : 'Top app', waiting || !top ? dash : `${top.name} · ${size(top.moved)}`],
              [ar ? 'منذ' : 'Since', waiting ? dash : since],
            ].map(([k, v]) => (
              <div key={k} className="flex justify-between border-t border-[#fff4ea]/[0.06] py-2 first:border-0">
                <span className="text-[var(--text-dim)]">{k}</span>
                <span className="text-[var(--text-2)]">{v}</span>
              </div>
            ))}
          </div>
        </Panel>

        <SectionCard className="lim-8" title={ar ? 'توزيع الاستخدام' : 'Where it goes'} hint={ar ? 'منذ بدء المحرك' : 'Since the engine started'}>
          <motion.div variants={rowGroup} initial="hidden" animate="show" className="space-y-3">
            {rows.slice(0, 5).map((r, i) => (
              <motion.div key={r.name} variants={rowItem}>
                <BarRow
                  name={r.name}
                  meta={waiting ? dash : size(r.moved)}
                  value={rows[0] && rows[0].moved > 0 ? Math.max(2, Math.round((r.moved / rows[0].moved) * 100)) : 0}
                  tone={i === 0 ? 'wine' : 'sand'}
                />
              </motion.div>
            ))}
          </motion.div>
        </SectionCard>

        <SectionCard className="lim-8" title={ar ? 'الحصص' : 'Quotas'} hint={ar ? 'استخدام كل تطبيق، بلا حدود مفترضة' : 'What each app moved, no assumed caps'}>
          <motion.div variants={rowGroup} initial="hidden" animate="show" className="divide-y divide-[#fff4ea]/[0.06]">
            {quotas.map((q) => {
              const pct = q.share;
              return (
                <motion.div key={q.name} variants={rowItem} className="py-2.5">
                  <div className="flex items-baseline justify-between gap-3 text-[11.5px]">
                    <span className="truncate text-[var(--text-2)]">{q.name}</span>
                    <span className="num shrink-0 text-[var(--text-dim)]">
                      {waiting ? dash : size(q.moved)}
                    </span>
                  </div>
                  <div className="mt-1.5 h-[5px] w-full overflow-hidden rounded-full bg-[#fff4ea]/[0.07]">
                    <motion.div
                      initial={{ width: 0 }}
                      animate={{ width: `${Math.min(100, pct)}%` }}
                      transition={{ type: 'spring', stiffness: 260, damping: 24, mass: 0.9 }}
                      className={`h-full rounded-full ${pct >= 75 ? 'bg-gradient-to-r from-[var(--accent-mid)] to-[var(--accent-soft)]' : 'bg-[#d9c7a3]/70'}`}
                    />
                  </div>
                  <div className="mt-1 flex items-center justify-between text-[10px] text-[var(--text-dim)]">
                    <span>
                      {ar ? 'من الجلسة' : 'of the session'} · {pct}%
                    </span>
                    <span>
                      {ar ? 'لا حصة' : 'no cap'}
                    </span>
                  </div>
                </motion.div>
              );
            })}
          </motion.div>
        </SectionCard>

        <Panel className="lim-4 p-5">
          <p className="label">{ar ? 'لو ضبطت حصة' : 'Once you set a cap'}</p>
          <ul className="mt-2 space-y-1.5">
            {(ar
              ? ['التطبيق يُخفَّض إلى السرعة في صفه، أو يُحجب إن كان الصف حجباً', 'اللعبة والصوت لا يُقطعان بحصة', '٧٥ و٩٠ و٩٨٪ درجات لون على الشريط، لا نوافذ منبثقة']
              : [
                  'The app drops to the speed on its row, or is blocked if the row says block',
                  'The game and voice are never cut by a quota',
                  '75, 90 and 98% are colour steps on the bar, never popups',
                ]
            ).map((it) => (
              <li key={it} className="flex items-start gap-1.5 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
                <span className="mt-[5px] h-1 w-1 shrink-0 rounded-full bg-[#fff4ea]/30" />
                {it}
              </li>
            ))}
          </ul>
          <p className="mt-3 border-t border-[#fff4ea]/[0.08] pt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
            {ar ? 'الحدود دقيقة إلى ±١٠٪ تقريباً، لأن التشكيل يعمل بالإسقاط.' : 'Limits are accurate to about 10%, because shaping works by dropping packets.'}
          </p>
        </Panel>

      </motion.div>
    </div>
  );
}
