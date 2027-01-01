import { useEffect, useRef, useState } from 'react';
import { motion } from 'framer-motion';
import { ArrowDown, ArrowUp, Gamepad2, MessageCircle, Chrome, Music2, RefreshCw, Download } from 'lucide-react';
import { useApp } from '../lib/app-state';
import { hostAvailable, sendCommand } from '../lib/host-bridge';
import { fmtMbps } from '../lib/format';
import { heroGroup, heroItem, secondaryGroup, rowGroup, rowItem } from '../lib/motion';
import { BarRow, Bars, ClientCard, Donut, Hero, Kpi, Panel, SectionCard } from '../components/ui/Templates';
import AnimatedNumber from '../components/ui/AnimatedNumber';
import LatencyChart, { type PingSample } from '../components/charts/LatencyChart';
import Toggle from '../components/ui/Toggle';
import { bytesText, kbText, PRIORITY_NAMES, QUOTA_ACTIONS, QUOTA_PERIODS, runSetting, settingNote } from '../lib/settings-commands';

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
  // The per-program editor: one row open at a time, its draft values seeded
  // from the engine's own settings when it opens, and its answer read back from
  // the frame rather than assumed.
  const [editing, setEditing] = useState<string | null>(null);
  const [limDown, setLimDown] = useState('0');
  const [limUp, setLimUp] = useState('0');
  const [limNote, setLimNote] = useState<string | null>(null);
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
  const liveSettings = frame?.settings;
  const openEditor = (exe: string) => {
    if (editing === exe) {
      setEditing(null);
      return;
    }
    const rule = liveSettings?.rules?.[exe];
    setLimDown(String(rule?.downKB ?? 0));
    setLimUp(String(rule?.upKB ?? 0));
    setLimNote(null);
    setEditing(exe);
  };
  const applySetting = async (cmd: string, extra?: Record<string, unknown>) => {
    if (!canCommand || busy) return;
    setBusy((extra?.exe as string) ?? null);
    setLimNote(null);
    const r = await runSetting(cmd, extra);
    setBusy(null);
    const why = settingNote(r, ar);
    if (why) setLimNote(why);
  };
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
          <Panel edge={!still} className="col-span-5 flex h-full min-h-0 flex-col p-5">
            <p className="label">{ar ? 'حصته من الخط' : 'Its share of the line'}</p>
            <h3 className="mt-1.5 truncate text-[17px] font-semibold tracking-tight text-[var(--text-strong)]">{heaviest?.name}</h3>
            <div className="mt-2 flex flex-1 items-center justify-center">
              <Donut value={(heaviest.downBps / total) * 100} caption={ar ? 'من الاستخدام' : 'of the line'} size={172} draw={!still} />
            </div>
            <div className="mt-2 flex items-center justify-center gap-2 text-[10.5px]">
              <span className="flex items-center gap-1 rounded-full border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] px-2.5 py-[3px] text-[var(--text-2)]">
                <ArrowDown className="h-3 w-3 text-[var(--accent-soft)]" /><span dir="ltr">{fmtMbps(heaviest.downBps)} Mbps</span>
              </span>
              <span className="flex items-center gap-1 rounded-full border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] px-2.5 py-[3px] text-[var(--text-dim)]">
                <ArrowUp className="h-3 w-3 text-[#d9c7a3]/80" /><span dir="ltr">{fmtMbps(heaviest.upBps)} Mbps</span>
              </span>
            </div>
          </Panel>

          <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-7 grid auto-rows-fr grid-cols-2 gap-3">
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
                  primary={<span dir="ltr"><AnimatedNumber value={a.downBps} format={fmtMbps} fromZero /> Mbps</span>}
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
                  meta={<span dir="ltr"><AnimatedNumber value={a.downBps} format={fmtMbps} fromZero /> Mbps</span>}
                  value={(a.downBps / total) * 100}
                  tone={a.isGame ? 'wine' : 'sand'}
                  action={
                    <span className="flex items-center gap-1">
                      <button
                        type="button"
                        onClick={() => openEditor(a.name)}
                        disabled={!canCommand}
                        className={`h-6 rounded-md border px-2 text-[10px] transition-colors disabled:opacity-40 ${
                          editing === a.name
                            ? 'border-[#d9c7a3]/40 bg-[#d9c7a3]/[0.14] text-[var(--text-strong)]'
                            : 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] text-[var(--text-dim)] hover:text-[var(--text-2)]'
                        }`}
                      >
                        {ar ? 'حدود' : 'Limits'}
                      </button>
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
                    </span>
                  }
                />
                {editing === a.name && (
                  <div className="mb-1 mt-1.5 rounded-lg border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.03] p-2.5">
                    <div className="flex flex-wrap items-center gap-1.5">
                      <span className="me-1 text-[10px] text-[var(--text-dim)]">{ar ? 'الأولوية' : 'Priority'}</span>
                      {PRIORITY_NAMES[ar ? 'ar' : 'en'].map((p, lvl) => {
                        const now = liveSettings?.prio.levels?.[a.name] ?? 2;
                        return (
                          <button
                            key={p}
                            type="button"
                            disabled={!canCommand || busy === a.name}
                            onClick={() => void applySetting('app.priority', { exe: a.name, level: lvl })}
                            className={`h-6 rounded-md border px-2 text-[10px] transition-colors disabled:opacity-40 ${
                              now === lvl
                                ? 'border-[color-mix(in_srgb,var(--accent-line)_45%,transparent)] bg-[color-mix(in_srgb,var(--accent)_18%,transparent)] text-[var(--text-strong)]'
                                : 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.03] text-[var(--text-dim)] hover:text-[var(--text-2)]'
                            }`}
                          >
                            {p}
                          </button>
                        );
                      })}
                    </div>
                    <div className="mt-2 flex flex-wrap items-end gap-2">
                      <label className="text-[10px] text-[var(--text-dim)]">
                        {ar ? 'تحميل' : 'Down'}
                        <input
                          dir="ltr"
                          type="number"
                          min={0}
                          value={limDown}
                          disabled={!canCommand}
                          onChange={(e) => setLimDown(e.target.value)}
                          className="ms-1 h-6 w-16 rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-1.5 text-center text-[10px] text-[var(--text-2)] disabled:opacity-40"
                        />
                        <span className="ms-1">KB/s</span>
                      </label>
                      <label className="text-[10px] text-[var(--text-dim)]">
                        {ar ? 'رفع' : 'Up'}
                        <input
                          dir="ltr"
                          type="number"
                          min={0}
                          value={limUp}
                          disabled={!canCommand}
                          onChange={(e) => setLimUp(e.target.value)}
                          className="ms-1 h-6 w-16 rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-1.5 text-center text-[10px] text-[var(--text-2)] disabled:opacity-40"
                        />
                        <span className="ms-1">KB/s</span>
                      </label>
                      <button
                        type="button"
                        disabled={!canCommand || busy === a.name}
                        onClick={() =>
                          void applySetting('app.limit', {
                            exe: a.name,
                            downKB: Math.max(0, Math.round(Number(limDown) || 0)),
                            upKB: Math.max(0, Math.round(Number(limUp) || 0)),
                          })
                        }
                        className="h-6 rounded-md border border-[color-mix(in_srgb,var(--accent-line)_40%,transparent)] bg-[color-mix(in_srgb,var(--accent)_20%,transparent)] px-2.5 text-[10px] text-[var(--text-strong)] transition-colors disabled:opacity-40"
                      >
                        {ar ? 'تطبيق' : 'Apply'}
                      </button>
                    </div>
                    <p className="mt-1.5 text-[10px] leading-relaxed text-[var(--text-dim)]">
                      {ar ? 'المحرك الآن: ' : 'The engine has: '}
                      <span dir="ltr">{kbText(liveSettings?.rules?.[a.name]?.downKB ?? 0, ar)}</span>
                      {' · '}
                      <span dir="ltr">{kbText(liveSettings?.rules?.[a.name]?.upKB ?? 0, ar)}</span>
                      {liveSettings && !liveSettings.prio.on ? (ar ? ' · تشكيل الأولويات مقفول' : ' · priority shaping is off') : ''}
                    </p>
                    {limNote && <p className="mt-1 text-[10px] text-[var(--accent-soft)]">{limNote}</p>}
                  </div>
                )}
              </motion.div>
            ))}
          </motion.div>
        </SectionCard>
      </motion.div>
    </div>
  );
}

export function GameScreen() {
  const { snapshot, settings, gameMode, setGameMode, frame, linked, live, engineState, still, t } = useApp();
  const ar = settings.lang === 'ar';
  // The one control this page owns: the engine's own Game Mode switch, in both
  // directions. The button waits for the engine's ACK before anything on the
  // page says the mode changed; if none comes, it says so and stays as it was.
  const [pending, setPending] = useState<'on' | 'off' | null>(null);
  const [note, setNote] = useState<string | null>(null);
  // One state decides both the words and whether an order can be sent: the
  // same state the strip at the top is showing.
  const canCommand = hostAvailable() && linked && engineState === 'connected';
  const engineWord =
    engineState === 'connected' ? t('top.connected') : engineState === 'offline' ? t('top.disconnected') : t('top.notReported');

  // Depth on the hero row: two numbers on the page root, read by the layers.
  // Same listener shape as the Apps page - one passive handler, one frame, no
  // render. Nothing is scheduled while the app is still.
  const rootRef = useRef<HTMLDivElement | null>(null);
  useEffect(() => {
    const el = rootRef.current;
    if (!el) return;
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

  // Three different facts, three different words. No engine: the page says so
  // and fills nothing in. Host linked with no frame yet: that is not an answer,
  // so it waits rather than guessing. Only a connected engine with a frame puts
  // numbers on this screen.
  const waiting = engineState === 'unknown' || (live && !frame);
  const absent = !waiting && engineState !== 'connected';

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

  const apps: ScreenApp[] = (frame?.apps ?? []).map((a) => ({
    id: a.name.toLowerCase().replace(/\.exe$/, ''),
    name: a.name,
    icon: a.icon,
    downBps: a.downBps,
    upBps: a.upBps,
    blocked: a.blocked,
    throttled: a.throttled,
    level: a.level,
    isGame: a.isGame,
  }));
  const g = frame ? frame.game : snapshot.game;
  const ping = frame ? frame.ping : snapshot.ping;
  // Whether the mode is on is the engine's answer, not this page's.
  const active = g.active;
  // What the engine itself says is exempt, by name. Everything else is what the
  // mode is holding back; the page never decides that for itself.
  const exempt = new Set(g.exempt.map((n) => n.toLowerCase()));
  const game = apps.find((a) => a.isGame) ?? null;
  const kept = apps.filter((a) => a.isGame || exempt.has(a.name.toLowerCase()));
  // Only what the engine is holding back right now: with the mode off, nothing
  // is being cut, so the list is empty rather than listing every program as if
  // it were under a rule it is not under.
  const held = active ? apps.filter((a) => !a.isGame && !exempt.has(a.name.toLowerCase())) : [];
  const total = Math.max(1, apps.reduce((n, a) => n + a.downBps, 0));
  // The game's own share of the line: while Game Mode holds the rest back, this
  // is the number that shows it working, and it is measured, not asserted.
  const share = game ? (game.downBps / total) * 100 : 0;
  const upSec = frame && Number.isFinite(frame.engine.uptimeSec) ? frame.engine.uptimeSec : null;
  const upFor =
    upSec === null
      ? null
      : upSec >= 3600
        ? `${Math.floor(upSec / 3600)} h ${Math.floor((upSec % 3600) / 60)} m`
        : `${Math.floor(upSec / 60)} m`;
  const rule = g.auto ? (ar ? 'يبدأ تلقائياً عند اكتشاف لعبة' : 'starts by itself when a game is detected') : ar ? 'يبدأ يدوياً' : 'starts when you turn it on';

  const toggle = async () => {
    if (pending || !canCommand) return;
    const want = !active;
    setPending(want ? 'on' : 'off');
    setNote(null);
    const ack = await sendCommand(want ? 'gameMode.on' : 'gameMode.off');
    setPending(null);
    if (ack.ok && ack.state?.gameMode === want) {
      setGameMode(want);
      return;
    }
    setNote(
      ack.error === 'timeout'
        ? ar ? 'لا رد من المحرك' : 'No answer from the engine'
        : ar ? 'المحرك لم يأخذ الأمر' : 'The engine did not take it',
    );
  };

  const stateChip = (label: string, online: boolean) => (
    <span
      className={`h-6 rounded-md border px-2 text-[10px] leading-[22px] ${
        online ? 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] text-[var(--text-dim)]' : 'border-[#c4566b]/45 bg-[#c4566b]/[0.16] text-[var(--text-strong)]'
      }`}
    >
      {label}
    </span>
  );

  return (
    <div ref={rootRef} className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex min-h-0 flex-1 flex-col gap-3">
        <div className={`grid grid-cols-12 gap-3 ${still ? '' : 'depth depth-near'}`}>
          {/* The game is the headline: its name, its share of the line, and the
              one switch that changes the mode. Everything under it is what the
              mode is doing right now, in the engine's own numbers. */}
          <div className="col-span-5 flex">
            <Hero
              eyebrow={ar ? 'اللعبة المكتشفة' : 'Detected game'}
              title={g.detected ?? (ar ? 'لا توجد لعبة' : 'No game detected')}
              value={g.cutCount}
              unit={ar ? 'تطبيقاً موقوفاً' : 'apps held back'}
              ring={share}
              ringLabel={ar ? 'من الخط' : 'of the line'}
              buttons={[
                {
                  label: active
                    ? ar ? 'إيقاف وضع اللعب' : 'Turn off Game Mode'
                    : pending === 'on'
                      ? ar ? 'جارٍ التشغيل…' : 'Turning on…'
                      : ar ? 'تشغيل وضع اللعب' : 'Turn on Game Mode',
                  primary: true,
                  onClick: toggle,
                  disabled: pending !== null || !canCommand,
                },
              ]}
            >
              {(note || !canCommand) && (
                <p className="mt-2 text-[10.5px] text-[color-mix(in_srgb,var(--accent-ink)_85%,transparent)]">
                  {note ?? (engineState === 'connected' ? '' : ar ? `${engineWord} — لا يمكن إرسال الأمر` : `${engineWord} — nothing can be sent`)}
                </p>
              )}
            </Hero>
          </div>

          <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-7 grid grid-cols-2 gap-3">
            <Kpi label={ar ? 'البينغ' : 'Ping'} value={ping.ms.toFixed(0)} unit="ms" footer={`${ar ? 'الأساس' : 'baseline'} ${ping.baselineMs} ms`} />
            <Kpi label={ar ? 'الفقدان' : 'Loss'} value={ping.lossPct.toFixed(1)} unit="%" footer={ar ? 'على الخط' : 'on the line'} />
            <Kpi label={ar ? 'التذبذب' : 'Jitter'} value={ping.jitterMs.toFixed(1)} unit="ms" footer={ar ? 'آخر قياس' : 'last reading'} />
            <Kpi label={ar ? 'يبقى متصلاً' : 'Kept online'} value={String(kept.length)} footer={ar ? 'في قائمة السماح' : 'on the allowed list'} />
          </motion.div>
        </div>

        <div className="grid min-h-0 flex-1 grid-cols-12 gap-3">
          <SectionCard
            edge={!still}
            className="col-span-7 flex flex-col"
            title={ar ? 'المكبوح أثناء اللعب' : 'Held back while the game runs'}
            hint={ar ? 'كل ما ليس في قائمة السماح' : 'Everything not on the allowed list'}
          >
            {held.length === 0 ? (
              <p className="py-3 text-[11.5px] text-[var(--text-dim)]">
                {!active
                  ? ar ? 'وضع اللعب متوقف، فلا شيء مكبوح' : 'Game Mode is off, so nothing is held back'
                  : ar ? 'لا شيء مكبوح الآن' : 'Nothing is being held back right now'}
              </p>
            ) : (
              <motion.div
                variants={rowGroup}
                initial="hidden"
                animate="show"
                className="scroll-thin min-h-0 flex-1 overflow-y-auto overscroll-contain pe-1 py-1"
                style={{
                  maskImage: 'linear-gradient(to bottom, black calc(100% - 22px), transparent)',
                  WebkitMaskImage: 'linear-gradient(to bottom, black calc(100% - 22px), transparent)',
                }}
              >
                {held.map((a) => (
                  <motion.div key={a.id} variants={rowItem}>
                    <BarRow
                      icon={<AppIcon app={a} px={20} />}
                      name={a.name}
                      meta={a.blocked ? (ar ? 'محجوب' : 'blocked') : a.throttled ? (ar ? 'مخفَّض' : 'throttled') : ar ? 'يعمل' : 'running'}
                      value={(a.downBps / total) * 100}
                      tone="sand"
                    />
                  </motion.div>
                ))}
              </motion.div>
            )}
          </SectionCard>

          <Panel edge={!still} className="col-span-5 flex flex-col p-5">
            <div className="flex items-start justify-between gap-3">
              <div className="min-w-0">
                <h3 className="text-[12.5px] font-medium text-[var(--text-strong)]">{ar ? 'يبقى متصلاً' : 'Kept online'}</h3>
                <p className="mt-0.5 text-[10.5px] text-[var(--text-dim)]">{rule}</p>
              </div>
              <span className="flex h-6 shrink-0 items-center rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-2 text-[10px] text-[var(--text-dim)]">
                {active ? (ar ? 'وضع اللعب يعمل' : 'Game Mode on') : ar ? 'متوقف' : 'off'}
              </span>
            </div>
            <motion.div variants={rowGroup} initial="hidden" animate="show" className="mt-3 flex flex-1 flex-col justify-center">
              {kept.length === 0 ? (
                <p className="py-2 text-[11.5px] text-[var(--text-dim)]">{ar ? 'لا شيء على الخط الآن' : 'Nothing on the line right now'}</p>
              ) : (
                kept.map((a) => (
                  <motion.div key={a.id} variants={rowItem}>
                    <BarRow
                      icon={<AppIcon app={a} px={20} />}
                      name={a.name}
                      meta={<span dir="ltr">{`${fmtMbps(a.downBps)} Mbps`}</span>}
                      value={(a.downBps / total) * 100}
                      tone={a.isGame ? 'wine' : 'sand'}
                      action={stateChip(a.isGame ? (ar ? 'اللعبة' : 'game') : ar ? 'مُبقى' : 'kept', true)}
                    />
                  </motion.div>
                ))
              )}
            </motion.div>
            <p className="mt-auto pt-3 text-[10.5px] text-[var(--text-dim)]">
              {upFor
                ? ar ? `المحرك يعمل منذ ${upFor}` : `engine up ${upFor}`
                : ar ? 'المدة لم تُبلَّغ بعد' : 'uptime not reported yet'}
            </p>
          </Panel>
        </div>
      </motion.div>
    </div>
  );
}

export function GuardScreen() {
  const { settings, frame, live, engineState, still, t, linked } = useApp();
  const ar = settings.lang === 'ar';
  // The switch itself is the engine's own setting, written where the app's own
  // window writes it and read back from the frame. The Guard KPI stays the
  // engine's live answer, which is not the same thing as the switch.
  const canCommand = hostAvailable() && linked && engineState === 'connected' && !!frame?.settings;
  const [guardNote, setGuardNote] = useState<string | null>(null);
  const guardToggle = async (on: boolean) => {
    if (!canCommand) return;
    setGuardNote(null);
    const r = await runSetting(on ? 'guard.on' : 'guard.off');
    const why = settingNote(r, ar);
    if (why) setGuardNote(why);
  };
  // Readings the engine actually sent while this page was open. Nothing is
  // seeded, so an empty buffer is an empty chart rather than a drawn one.
  const [samples, setSamples] = useState<PingSample[]>([]);
  const lastTs = useRef<number | null>(null);
  useEffect(() => {
    if (!frame) return;
    if (lastTs.current === frame.ts) return;
    lastTs.current = frame.ts;
    const one = { t: frame.ts, ms: frame.ping.ms };
    setSamples((prev) => [...prev, one].slice(-60));
  }, [frame]);

  const waiting = engineState === 'unknown' || (engineState === 'connected' && !frame);
  const absent = engineState === 'offline';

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

  const ping = frame ? frame.ping : null;
  if (!ping) return null;

  const above = samples.filter((s) => s.ms > ping.baselineMs);
  const worst = samples.length ? Math.max(...samples.map((s) => s.ms)) : null;
  const average = samples.length ? samples.reduce((n, s) => n + s.ms, 0) / samples.length : null;

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex min-h-0 flex-1 flex-col gap-3">
        {frame?.settings && (
          <div className="flex items-center justify-between gap-3 rounded-xl border border-[#fff4ea]/[0.08] bg-[#fff4ea]/[0.03] px-3 py-2">
            <div className="min-w-0">
              <p className="text-[11.5px] text-[var(--text-2)]">{ar ? 'حماية البينغ' : 'Ping Guard'}</p>
              <p className="mt-0.5 text-[10px] text-[var(--text-dim)]">
                {frame.settings.guard.on
                  ? ar
                    ? 'مشتغلة: المحرك يبطّئ ما يرفع البينغ'
                    : 'On: the engine slows what pushes the ping up'
                  : ar
                    ? 'مقفولة: لا شيء يُبطّأ'
                    : 'Off: nothing is slowed'}
              </p>
              {guardNote && <p className="mt-0.5 text-[10px] text-[var(--accent-soft)]">{guardNote}</p>}
            </div>
            <Toggle
              checked={frame.settings.guard.on}
              disabled={!canCommand}
              onChange={(v) => void guardToggle(v)}
              label={ar ? 'حماية البينغ' : 'Ping Guard'}
            />
          </div>
        )}
        <div className={`grid grid-cols-4 gap-3 ${still ? '' : 'depth depth-near'}`}>
          <Kpi label={ar ? 'البينغ الآن' : 'Ping now'} value={ping.ms.toFixed(0)} unit="ms" footer={`${ar ? 'الأساس' : 'baseline'} ${ping.baselineMs} ms`} tone="burgundy" />
          <Kpi label={ar ? 'الفقدان' : 'Loss'} value={ping.lossPct.toFixed(1)} unit="%" footer={ar ? 'على الخط' : 'on the line'} />
          <Kpi label={ar ? 'التذبذب' : 'Jitter'} value={ping.jitterMs.toFixed(1)} unit="ms" footer={ar ? 'آخر قياس' : 'last reading'} />
          <Kpi
            label={ar ? 'الحارس' : 'Guard'}
            value={ping.guardActive ? (ar ? 'يعمل' : 'On') : ar ? 'متوقف' : 'Off'}
            footer={ar ? 'كما يبلّغ المحرك' : 'as the engine reports'}
          />
        </div>

        <div className="grid min-h-0 flex-1 grid-cols-12 gap-3">
          <SectionCard
            edge={!still}
            className="col-span-9 flex flex-col"
            bodyClassName="flex min-h-0 flex-1 flex-col"
            title={ar ? 'البينغ، ثانية بثانية' : 'Ping, second by second'}
            hint={
              samples.length
                ? ar
                  ? `${samples.length} قراءة منذ فتح هذه الصفحة`
                  : `${samples.length} readings since this page opened`
                : ar
                  ? 'لا قراءة بعد'
                  : 'no reading yet'
            }
          >
            {samples.length < 2 ? (
              <p className="py-8 text-center text-[11.5px] text-[var(--text-dim)]">
                {ar ? 'سيُرسم الخط من أول قراءتين يرسلهما المحرك' : 'The line starts at the second reading the engine sends'}
              </p>
            ) : (
              <>
              <div className="relative mt-2 min-h-[240px] flex-1">
                <div className="absolute inset-0">
                  <LatencyChart data={samples} baseline={ping.baselineMs} height="100%" />
                </div>
              </div>
              <p className="pt-2 text-[10px] leading-relaxed text-[var(--text-faint)]">
                {ar
                  ? 'قراءات فقط: الصفحة تعرض ما فعله الخط. أما هل تدخّل الحارس عند ارتفاع، فالمحرك لا يبلّغ عنه بعد.'
                  : 'Readings only: this page shows what the line did. Whether the guard acted on a rise is not reported by the engine yet.'}
              </p>
              </>
            )}
          </SectionCard>

          <Panel edge={!still} className="col-span-3 flex flex-col p-5">
            <p className="label">{ar ? 'فوق الأساس' : 'Above the baseline'}</p>
            <p className="num mt-2 text-[30px] font-semibold leading-none text-[var(--text-strong)]">
              {samples.length ? above.length : '—'}
            </p>
            <p className="mt-1 text-[10.5px] text-[var(--text-dim)]">
              {samples.length
                ? ar
                  ? `من ${samples.length} قراءة فوق ${ping.baselineMs} ms`
                  : `of ${samples.length} readings above ${ping.baselineMs} ms`
                : ar
                  ? 'لا قراءات بعد'
                  : 'no readings yet'}
            </p>
            <div className="mt-3 space-y-1.5 border-t border-[#fff4ea]/[0.08] pt-2.5 text-[10.5px] text-[var(--text-dim)]">
              <p className="flex justify-between">
                <span>{ar ? 'أعلى قراءة' : 'Highest'}</span>
                <span className="num text-[var(--text-2)]">{worst === null ? '—' : `${worst.toFixed(0)} ms`}</span>
              </p>
              <p className="flex justify-between">
                <span>{ar ? 'المتوسط' : 'Average'}</span>
                <span className="num text-[var(--text-2)]">{average === null ? '—' : `${average.toFixed(1)} ms`}</span>
              </p>
              <p className="flex justify-between">
                <span>{ar ? 'الأساس' : 'Baseline'}</span>
                <span className="num text-[var(--text-2)]">{ping.baselineMs} ms</span>
              </p>
            </div>
            <p className="mt-auto pt-3 text-[10px] leading-relaxed text-[var(--text-faint)]">
              {ar
                ? 'ما يفعله الحارس بالبرامج لا يبلّغ عنه المحرك بعد، فلا يُعرض هنا.'
                : 'What the guard slows down is not reported by the engine yet, so it is not shown here.'}
            </p>
          </Panel>
        </div>
      </motion.div>
    </div>
  );
}

export function LimitsScreen() {
  const { snapshot, settings, frame, live, linked, engineState } = useApp();
  const ar = settings.lang === 'ar';
  // The quota editor. Every number it shows is the engine's: the definition from
  // the config the engine enforces and the usage its tracker has counted.
  const s = frame?.settings;
  const canCommand = hostAvailable() && linked && engineState === 'connected' && !!s;
  const [qApp, setQApp] = useState('*');
  const [qMb, setQMb] = useState('5120');
  const [qAction, setQAction] = useState(2);
  const [qPeriod, setQPeriod] = useState(2);
  const [qNote, setQNote] = useState<string | null>(null);
  const [qBusy, setQBusy] = useState(false);
  const runQuota = async (cmd: string, extra?: Record<string, unknown>) => {
    if (!canCommand || qBusy) return;
    setQBusy(true);
    setQNote(null);
    const r = await runSetting(cmd, extra);
    setQBusy(false);
    const why = settingNote(r, ar);
    if (why) setQNote(why);
  };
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
  // No frame, no rows: a waiting page must not borrow the sample set to look busy.
  const rows: { name: string; moved: number }[] = (frame ? frame.apps : [])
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

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="lim-band">
        <Panel className="lim-4 flex flex-col p-5">
          <h3 className="text-[12.5px] font-medium text-[var(--text-strong)]">{ar ? 'الاستخدام' : 'Usage'}</h3>
          <p className="mt-0.5 text-[10.5px] text-[var(--text-dim)]">
            {waiting ? (ar ? 'لا إطار بعد' : 'no frame yet') : `${size(totalMoved)} moved ${since}`}
          </p>
          <div className="mt-3 flex justify-center">
            {waiting || !frame ? (
              <p className="py-10 text-center text-[11px] text-[var(--text-dim)]">
                {ar ? 'بانتظار المحرك' : 'Waiting for the engine'}
              </p>
            ) : (
              <Donut value={topShare} caption={ar ? 'من حركة الخط' : 'of the line'} />
            )}
          </div>
          <div className="mt-3 space-y-0 text-[11px]">
            {[
              [ar ? 'المنقول' : 'Moved', waiting ? dash : `${size(totalMoved)} in ${since}`],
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

        <SectionCard
          className="lim-8"
          title={ar ? 'الحصص' : 'Quotas'}
          hint={s ? (ar ? 'ما يحصيه المحرك' : 'what the engine counts') : ar ? 'المحرك غير متصل' : 'the engine is not connected'}
        >
          {(s?.quotas ?? []).length === 0 ? (
            <p className="py-3 text-[11px] leading-relaxed text-[var(--text-dim)]">
              {s
                ? ar
                  ? 'لا حصة واحدة. أضف واحدة من الجانب، وستقرأها من المحرك هنا.'
                  : 'No quota yet. Add one beside this and it reads back from the engine here.'
                : ar
                  ? 'لا حصص حتى يصل إعداد المحرك'
                  : 'No quotas until the engine\u2019s settings arrive'}
            </p>
          ) : (
            <motion.div variants={rowGroup} initial="hidden" animate="show" className="divide-y divide-[#fff4ea]/[0.06]">
              {(s?.quotas ?? []).map((q) => {
                const limit = q.limitBytes + q.extraBytes;
                const pct = limit > 0 ? Math.min(100, Math.round((q.used / limit) * 100)) : 0;
                return (
                  <motion.div key={q.id} variants={rowItem} className="py-2.5" data-testid="quota-row" data-quota-id={q.id} data-quota-app={q.app} data-quota-limit={limit} data-quota-used={q.used}>
                    <div className="flex items-baseline justify-between gap-3 text-[11.5px]">
                      <span className="truncate text-[var(--text-2)]">
                        {q.app === '*' ? (ar ? 'الجهاز كله' : 'The whole machine') : q.app}
                      </span>
                      <span className="num shrink-0 text-[var(--text-dim)]" dir="ltr">
                        {bytesText(q.used)} / {bytesText(limit)}
                      </span>
                    </div>
                    <div className="mt-1.5 h-[5px] w-full overflow-hidden rounded-full bg-[#fff4ea]/[0.07]">
                      <motion.div
                        initial={{ width: 0 }}
                        animate={{ width: `${pct}%` }}
                        transition={{ type: 'spring', stiffness: 260, damping: 24, mass: 0.9 }}
                        className={`h-full rounded-full ${q.reached ? 'bg-gradient-to-r from-[#c4566b] to-[var(--accent-soft)]' : pct >= 75 ? 'bg-gradient-to-r from-[var(--accent-mid)] to-[var(--accent-soft)]' : 'bg-[#d9c7a3]/70'}`}
                      />
                    </div>
                    <div className="mt-1 flex flex-wrap items-center justify-between gap-2 text-[10px] text-[var(--text-dim)]">
                      <span>
                        {QUOTA_ACTIONS[ar ? 'ar' : 'en'][q.action]} · {QUOTA_PERIODS[ar ? 'ar' : 'en'][q.period]}
                        {q.reached ? (ar ? ' · وصلت' : ' · reached') : ''}
                        {q.extraBytes > 0 ? (ar ? ` · +${bytesText(q.extraBytes)}` : ` · +${bytesText(q.extraBytes)}`) : ''}
                      </span>
                      <span className="flex items-center gap-1">
                        <button
                          type="button"
                          disabled={!canCommand || qBusy}
                          onClick={() => void runQuota('quota.topup', { id: q.id, mb: 1024 })}
                          className="h-6 rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-2 text-[10px] text-[var(--text-dim)] transition-colors hover:text-[var(--text-2)] disabled:opacity-40"
                        >
                          {ar ? '+١ جيجا' : '+1 GB'}
                        </button>
                        <button
                          type="button"
                          disabled={!canCommand || qBusy}
                          onClick={() => void runQuota('quota.reset', { id: q.id })}
                          className="h-6 rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-2 text-[10px] text-[var(--text-dim)] transition-colors hover:text-[var(--text-2)] disabled:opacity-40"
                        >
                          {ar ? 'تصفير' : 'Reset'}
                        </button>
                        <button
                          type="button"
                          data-testid="quota-remove"
                          disabled={!canCommand || qBusy}
                          onClick={() => void runQuota('quota.remove', { id: q.id })}
                          className="h-6 rounded-md border border-[#c4566b]/35 bg-[#c4566b]/[0.12] px-2 text-[10px] text-[var(--text-2)] transition-colors disabled:opacity-40"
                        >
                          {ar ? 'حذف' : 'Remove'}
                        </button>
                      </span>
                    </div>
                  </motion.div>
                );
              })}
            </motion.div>
          )}
        </SectionCard>

        <Panel className="lim-4 p-5">
          <p className="label">{ar ? 'أضف حصة' : 'Add a quota'}</p>
          <div className="mt-2 space-y-2">
            <label className="block text-[10px] text-[var(--text-dim)]">
              {ar ? 'البرنامج' : 'Program'}
              <input
                data-testid="quota-app"
                dir="ltr"
                value={qApp}
                disabled={!canCommand}
                onChange={(e) => setQApp(e.target.value)}
                placeholder="*"
                className="mt-1 h-7 w-full rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-2 text-[11px] text-[var(--text-2)] disabled:opacity-40"
              />
            </label>
            <label className="block text-[10px] text-[var(--text-dim)]">
              {ar ? 'الحد (ميجابايت)' : 'Limit (MB)'}
              <input
                data-testid="quota-mb"
                dir="ltr"
                type="number"
                min={1}
                value={qMb}
                disabled={!canCommand}
                onChange={(e) => setQMb(e.target.value)}
                className="mt-1 h-7 w-full rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-2 text-[11px] text-[var(--text-2)] disabled:opacity-40"
              />
            </label>
            <div className="flex flex-wrap gap-1.5">
              {QUOTA_ACTIONS[ar ? 'ar' : 'en'].map((label, a) => (
                <button
                  key={label}
                  type="button"
                  disabled={!canCommand}
                  onClick={() => setQAction(a)}
                  className={`h-6 rounded-md border px-2 text-[10px] transition-colors disabled:opacity-40 ${
                    qAction === a
                      ? 'border-[color-mix(in_srgb,var(--accent-line)_45%,transparent)] bg-[color-mix(in_srgb,var(--accent)_18%,transparent)] text-[var(--text-strong)]'
                      : 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.03] text-[var(--text-dim)] hover:text-[var(--text-2)]'
                  }`}
                >
                  {label}
                </button>
              ))}
            </div>
            <div className="flex flex-wrap gap-1.5">
              {QUOTA_PERIODS[ar ? 'ar' : 'en'].map((label, p) => (
                <button
                  key={label}
                  type="button"
                  disabled={!canCommand}
                  onClick={() => setQPeriod(p)}
                  className={`h-6 rounded-md border px-2 text-[10px] transition-colors disabled:opacity-40 ${
                    qPeriod === p
                      ? 'border-[color-mix(in_srgb,var(--accent-line)_45%,transparent)] bg-[color-mix(in_srgb,var(--accent)_18%,transparent)] text-[var(--text-strong)]'
                      : 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.03] text-[var(--text-dim)] hover:text-[var(--text-2)]'
                  }`}
                >
                  {label}
                </button>
              ))}
            </div>
            <button
              type="button"
              data-testid="quota-add"
              disabled={!canCommand || qBusy}
              onClick={() => {
                const mb = Number(qMb);
                if (!Number.isFinite(mb) || mb <= 0) {
                  setQNote(ar ? 'اكتب حداً بالميجابايت' : 'Give a limit in MB');
                  return;
                }
                void runQuota('quota.add', { app: qApp.trim() || '*', limitMB: Math.round(mb), action: qAction, period: qPeriod });
              }}
              className="h-7 w-full rounded-md border border-[color-mix(in_srgb,var(--accent-line)_40%,transparent)] bg-[color-mix(in_srgb,var(--accent)_20%,transparent)] text-[10.5px] text-[var(--text-strong)] transition-colors disabled:opacity-40"
            >
              {ar ? 'أضف' : 'Add'}
            </button>
            {qNote && <p className="text-[10px] text-[var(--accent-soft)]">{qNote}</p>}
          </div>
          <p className="mt-3 border-t border-[#fff4ea]/[0.08] pt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
            {canCommand
              ? ar
                ? 'الحصة تُكتب في نفس الإعداد الذي تكتبه نافذة التطبيق، وما تراه هنا هو ما يحصيه المحرك. والحدود دقيقة إلى ±١٠٪ تقريباً، لأن التشكيل يعمل بالإسقاط.'
                : 'A quota is written into the same settings the app\u2019s own window writes, and what you see here is what the engine counts. Limits are accurate to about 10%, because shaping works by dropping packets.'
              : ar
                ? 'لا مفاتيح والمحرك متوقف: الحصة لا تصل إلى شيء وهي متوقفة.'
                : 'No controls while the engine is not running: a quota set now would reach nothing.'}
          </p>
        </Panel>

      </motion.div>
    </div>
  );
}
