import { useState } from 'react';
import { motion } from 'framer-motion';
import { ArrowDown, ArrowUp, Gamepad2, MessageCircle, Chrome, Music2, RefreshCw, Download } from 'lucide-react';
import { useApp } from '../lib/app-state';
import { hostAvailable, sendCommand } from '../lib/host-bridge';
import { fmtMbps } from '../lib/format';
import { heroGroup, secondaryGroup, rowGroup, rowItem } from '../lib/motion';
import { BarRow, Bars, ClientCard, Donut, Hero, Kpi, Panel, SectionCard } from '../components/ui/Templates';
import AnimatedNumber from '../components/ui/AnimatedNumber';
import { Keycap, Meter, PrimaryButton, DangerButton, RailSlider, SecondaryButton, Segmented, Tag } from '../components/ui/controls';
import Toggle from '../components/ui/Toggle';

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
  return <Glyph style={{ width: px * 0.85, height: px * 0.85, color: 'var(--dim)' }} />;
}

export function AppsScreen() {
  const { snapshot, settings, frame, live } = useApp();
  const ar = settings.lang === 'ar';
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
  // Hosted but no frame yet: there is nothing to draw. Mock rows here would be
  // mock numbers under a live-looking header, so the screen says it is waiting.
  const waiting = live && !frame;
  const apps = [...(waiting ? [] : liveApps ?? snapshot.apps)].sort((a, b) => b.downBps - a.downBps);
  const total = Math.max(1, apps.reduce((n, a) => n + a.downBps, 0));
  const heaviest = apps[0];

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
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex flex-col gap-3">
        {/* The gauge first, with the four app cards beside it; the heaviest-apps
            list sits under both. Same cards, same type, same spacing - only the
            arrangement changed. */}
        <div className="apps-band">
          <Panel className="apps-band-main flex flex-col p-5">
            <h3 className="text-[12.5px] font-medium text-[var(--text-strong)]">{ar ? 'حصته من الخط' : 'Its share of the line'}</h3>
            <p className="mt-0.5 text-[10.5px] text-[var(--text-dim)]">{heaviest?.name}</p>
            <div className="donut-wrap mt-4 flex flex-1 items-center justify-center">
              <Donut value={(heaviest.downBps / total) * 100} caption={ar ? 'من الاستخدام' : 'of the line'} size={196} />
            </div>
            <div className="apps-band-foot mt-3 flex items-center justify-center gap-3 text-[10.5px] text-[var(--text-dim)]">
              <span className="flex items-center gap-1"><ArrowDown className="h-3 w-3 text-[var(--accent-soft)]" /><span dir="ltr">{fmtMbps(heaviest.downBps)} Mbps</span></span>
              <span className="flex items-center gap-1"><ArrowUp className="h-3 w-3 text-[#d9c7a3]/80" /><span dir="ltr">{fmtMbps(heaviest.upBps)} Mbps</span></span>
            </div>
          </Panel>

          <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="apps-band-side grid grid-cols-2 gap-3">
            {apps.slice(0, 4).map((a) => {
              const state = a.blocked ? (ar ? 'محجوب' : 'blocked') : a.throttled ? (ar ? 'مخفَّض' : 'throttled') : ar ? 'يعمل' : 'running';
              // Arabic says the priority in Arabic: a half-translated row is
              // worse than an untranslated one.
              const lvl = ar
                ? ['حرجة', 'عالية', 'عادية', 'منخفضة'][a.level] ?? 'عادية'
                : ['critical', 'high', 'normal', 'low'][a.level] ?? 'normal';
              return (
                <ClientCard
                  key={a.id}
                  iconBare
                  icon={<AppIcon app={a} px={24} />}
                  name={a.name}
                  secondary={a.isGame ? (ar ? 'لعبة' : 'game') : ar ? 'تطبيق' : 'app'}
                  note={
                    <span className="flex items-center gap-1.5">
                      <Tag tone={a.blocked ? 'danger' : a.throttled ? 'accent' : 'good'}>{state}</Tag>
                      <Tag tone="dim">{`${ar ? 'أولوية' : 'priority'} ${lvl}`}</Tag>
                    </span>
                  }
                  primary={<span dir="ltr"><AnimatedNumber value={a.downBps} format={fmtMbps} fromZero /> Mbps</span>}
                  stack
                />
              );
            })}
          </motion.div>
        </div>

        <SectionCard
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
          >
            {apps.map((a) => (
              <motion.div key={a.id} variants={rowItem}>
                <BarRow
                  icon={<AppIcon app={a} px={20} />}
                  name={a.name}
                  meta={<span dir="ltr"><AnimatedNumber value={a.downBps} format={fmtMbps} fromZero /> Mbps</span>}
                  value={(a.downBps / total) * 100}
                  tone={a.isGame ? 'wine' : 'sand'}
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
  const [pending, setPending] = useState(false);
  const [note, setNote] = useState<string | null>(null);
  // The one thing the page can order: the engine's Game Mode. The button waits
  // for the engine's ACK before it flips; if none comes, it says so and the
  // control stays where it was.
  const canCommand = hostAvailable() && linked && engineState === 'connected';
  const engineWord =
    engineState === 'connected' ? t('top.connected') : engineState === 'offline' ? t('top.disconnected') : t('top.notReported');
  const run = async (cmd: 'gameMode.on' | 'gameMode.off', want: boolean) => {
    if (pending || !canCommand) return;
    setPending(true);
    setNote(null);
    const ack = await sendCommand(cmd);
    setPending(false);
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
  const g = frame
    ? { detected: frame.game.detected, auto: frame.game.auto, cutCount: frame.game.cutCount, exempt: frame.game.exempt }
    : snapshot.game;
  const ping = frame
    ? { ms: frame.ping.ms, lossPct: frame.ping.lossPct, jitterMs: frame.ping.jitterMs, baselineMs: frame.ping.baselineMs }
    : snapshot.ping;
  const waiting = live && !frame;
  const dash = '—';
  // What Game Mode is allowed to hold back, and what it watches for. Both are
  // the engine's lists; until it can hand them over, the page edits its own copy
  // and the report says so.
  const [allowed, setAllowed] = useState<string[]>(() => (g.exempt.length ? g.exempt : ['Discord']));
  const watched = (frame ? frame.apps : snapshot.apps).filter((a) => a.isGame).map((a) => a.name);
  const [watch, setWatch] = useState<string[]>(() => (watched.length ? watched : ['VALORANT']));
  const running = (frame ? frame.apps : snapshot.apps).map((a) => a.name);
  const [pick, setPick] = useState(running[0] ?? '');
  const [byExe, setByExe] = useState('');
  // The OSD block. Nothing here is measured: these are the choices, and the
  // overlay draws them.
  const [mode, setMode] = useState<'cut' | 'slow'>(settings.behaviour);
  const [bgLimit, setBgLimit] = useState(128);
  const [autoStart, setAutoStart] = useState(g.auto);
  const [closeWithGame, setCloseWithGame] = useState(true);
  const [hotkey, setHotkey] = useState(settings.hotkey !== 'none');
  const [layout, setLayout] = useState<'row' | 'stack' | 'grid'>('row');
  const [corner, setCorner] = useState<'tl' | 'tr' | 'bl' | 'br'>('tr');
  const [colours, setColours] = useState<'soft' | 'mono' | 'neon' | 'warm'>('soft');
  const [metrics, setMetrics] = useState<string[]>(['FPS', 'PING', 'NET']);

  const toggleMetric = (m: string) =>
    setMetrics((cur) => (cur.includes(m) ? cur.filter((x) => x !== m) : [...cur, m]));

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex flex-col gap-3">
        {/* The command row: what the engine is doing on the reading-start, the
            one order it can be given on the reading-end. */}
        <Panel className="p-5">
          <div className="gm-cmd">
            <div className="min-w-0">
              <div className="flex items-center gap-2.5">
                <h3 className="text-[15px] font-medium text-[var(--text-strong)]">{ar ? 'وضع اللعب' : 'Game Mode'}</h3>
                <Toggle
                  checked={gameMode}
                  onChange={(next) => run(next ? 'gameMode.on' : 'gameMode.off', next)}
                  disabled={pending || !canCommand}
                  label="Game Mode"
                />
                <Tag tone={gameMode ? 'good' : 'dim'}>
                  {gameMode ? (ar ? 'يعمل' : 'On') : pending ? (ar ? 'جارٍ…' : 'Working') : ar ? 'متوقف' : 'Off'}
                </Tag>
              </div>
              <p className="mt-2 text-[12px] text-[var(--text-2)]">
                {ar ? 'اللعبة المكتشفة' : 'Detected game'}{' '}
                <span className="font-mono text-[var(--accent)]">{waiting ? dash : g.detected ?? (ar ? 'لا شيء' : 'none')}</span>
              </p>
              <p className="mt-1 truncate text-[11px] text-[var(--text-dim)]">
                {ar ? 'قائمة السماح' : 'Allowed now'}: {waiting ? dash : g.exempt.join(' · ')}
              </p>
              {(note || !canCommand) && (
                <p className="mt-1.5 text-[10.5px] text-[color-mix(in_srgb,var(--accent-ink)_85%,transparent)]">
                  {note ?? (engineState === 'connected' ? '' : ar ? `${engineWord} — لا يمكن إرسال الأمر` : `${engineWord} — nothing can be sent`)}
                </p>
              )}
            </div>
            <div className="gm-cmd-cta shrink-0">
              {gameMode ? (
                <div className="w-[130px] [&>button]:w-full">
                  <DangerButton onClick={() => run('gameMode.off', false)} disabled={pending || !canCommand}>
                    {ar ? 'إنهاء وضع اللعب' : 'Exit game mode'}
                  </DangerButton>
                </div>
              ) : (
                <div className="w-[190px] [&>button]:w-full">
                  <PrimaryButton onClick={() => run('gameMode.on', true)} disabled={pending || !canCommand}>
                    {pending ? (ar ? 'جارٍ التشغيل…' : 'Turning on…') : ar ? 'دخول وضع اللعب' : 'Enter game mode'}
                  </PrimaryButton>
                </div>
              )}
            </div>
          </div>
        </Panel>

        {/* How it behaves, and what the overlay shows. */}
        <Panel className="p-5">
          <div className="gm-form">
            <p className="gm-label">{ar ? 'الطريقة' : 'Mode'}</p>
            <div>
              <Segmented
                ariaLabel={ar ? 'الطريقة' : 'Mode'}
                value={mode}
                onChange={setMode}
                options={[
                  { value: 'cut', label: ar ? 'قطع الخلفية' : 'Cut background' },
                  { value: 'slow', label: ar ? 'إبطاء الخلفية' : 'Slow background' },
                ]}
              />
              <p className="mt-1.5 max-w-[72ch] text-[10.5px] text-[var(--text-dim)]">
                {mode === 'cut'
                  ? ar ? 'كل شيء عدا اللعبة وديسكورد يُقطع.' : 'Everything but the game and Discord is cut.'
                  : ar ? 'كل شيء عدا اللعبة وديسكورد يُبطأ إلى السقف أدناه.' : 'Everything but the game and Discord is slowed to the ceiling below.'}
              </p>
            </div>

            <p className="gm-label">{ar ? 'السقف' : 'Slow to'}</p>
            <div>
              <RailSlider value={bgLimit} min={16} max={1024} step={16} onChange={setBgLimit} suffix=" KB/s" />
            </div>

            <p className="gm-label">{ar ? 'تلقائياً' : 'Automatic'}</p>
            <div className="flex flex-col gap-2">
              <div className="flex items-center gap-2.5">
                <Toggle checked={autoStart} onChange={setAutoStart} label="auto" />
                <span className="text-[11.5px] text-[var(--text-2)]">{ar ? 'يبدأ عند اكتشاف لعبة' : 'Starts when a game is detected'}</span>
              </div>
              <div className="flex items-center gap-2.5">
                <Toggle checked={closeWithGame} onChange={setCloseWithGame} label="close" />
                <span className="text-[11.5px] text-[var(--text-2)]">{ar ? 'ينتهي عند إغلاق اللعبة' : 'Ends when the game closes'}</span>
              </div>
              <div className="flex items-center gap-2.5">
                <Toggle checked={hotkey} onChange={setHotkey} label="hotkey" />
                <span className="text-[11.5px] text-[var(--text-2)]">{ar ? 'مفتاح التشغيل' : 'Toggle with'}</span>
                <Keycap keys={['Ctrl', 'Alt', 'G']} />
              </div>
            </div>

            <p className="gm-label">{ar ? 'شكل الشريط' : 'OSD layout'}</p>
            <div>
              <Segmented
                ariaLabel={ar ? 'شكل الشريط' : 'OSD layout'}
                value={layout}
                onChange={setLayout}
                options={[
                  { value: 'row', label: ar ? 'صف' : 'Row' },
                  { value: 'stack', label: ar ? 'عمود' : 'Stack' },
                  { value: 'grid', label: ar ? 'شبكة' : 'Grid' },
                ]}
              />
            </div>

            <p className="gm-label">{ar ? 'الزاوية' : 'Corner'}</p>
            <div>
              <Segmented
                ariaLabel={ar ? 'الزاوية' : 'Corner'}
                value={corner}
                onChange={setCorner}
                options={[
                  { value: 'tl', label: ar ? 'أعلى يسار' : 'Top left' },
                  { value: 'tr', label: ar ? 'أعلى يمين' : 'Top right' },
                  { value: 'bl', label: ar ? 'أسفل يسار' : 'Bottom left' },
                  { value: 'br', label: ar ? 'أسفل يمين' : 'Bottom right' },
                ]}
              />
            </div>

            <p className="gm-label">{ar ? 'الألوان' : 'Colours'}</p>
            <div>
              <Segmented
                ariaLabel={ar ? 'الألوان' : 'Colours'}
                value={colours}
                onChange={setColours}
                options={[
                  { value: 'soft', label: ar ? 'هادئ' : 'Soft' },
                  { value: 'mono', label: ar ? 'أحادي' : 'Mono' },
                  { value: 'neon', label: ar ? 'نيون' : 'Neon' },
                  { value: 'warm', label: ar ? 'دافئ' : 'Warm' },
                ]}
              />
            </div>

            <p className="gm-label">{ar ? 'القياسات' : 'Metrics'}</p>
            <div className="grid max-w-[420px] grid-cols-3 gap-x-4 gap-y-1.5">
              {['FPS', 'TEMP', 'RAM', 'PING', 'NET', 'GPU'].map((m) => (
                <label key={m} className="flex items-center gap-1.5 font-mono text-[11px] text-[var(--text-2)]">
                  <input
                    type="checkbox"
                    checked={metrics.includes(m)}
                    onChange={() => toggleMetric(m)}
                    className="h-3 w-3 accent-[var(--accent)]"
                  />
                  {m}
                </label>
              ))}
            </div>
          </div>
        </Panel>

        {/* The two lists the mode works from. */}
        <Panel className="p-5">
          <div className="gm-lists">
            <div>
              <p className="label">{ar ? 'مسموح في وضع اللعب' : 'Allowed in game mode'}</p>
              <div className="scroll-thin mt-1.5 h-[110px] overflow-y-auto rounded-[var(--r-control)] border border-[var(--border)] p-1">
                {allowed.length === 0 && (
                  <p className="px-1.5 py-1 text-[11px] text-[var(--text-dim)]">{ar ? 'لا شيء' : 'Nothing yet'}</p>
                )}
                {allowed.map((n) => (
                  <div key={n} className="flex items-center justify-between gap-2 px-1.5 py-[3px]">
                    <span className="truncate text-[11.5px] text-[var(--text-2)]">{n}</span>
                    <button
                      type="button"
                      onClick={() => setAllowed((cur) => cur.filter((x) => x !== n))}
                      className="h-6 shrink-0 rounded-[3px] border border-[color-mix(in_srgb,var(--border)_75%,var(--dim))] bg-[var(--card-hi)] px-2 text-[10.5px] text-[var(--text)] hover:bg-[color-mix(in_srgb,var(--card-hi)_80%,var(--accent))]"
                    >
                      {ar ? 'إزالة' : 'Remove'}
                    </button>
                  </div>
                ))}
              </div>
            </div>
            <div>
              <p className="label">{ar ? 'ألعاب تُراقَب' : 'Games to watch for'}</p>
              <div className="scroll-thin mt-1.5 h-[150px] overflow-y-auto rounded-[var(--r-control)] border border-[var(--border)] p-1">
                {watch.map((n) => (
                  <div key={n} className="flex items-center justify-between gap-2 px-1.5 py-[3px]">
                    <span className="truncate font-mono text-[11px] text-[var(--text-2)]">{n}</span>
                    <button
                      type="button"
                      onClick={() => setWatch((cur) => cur.filter((x) => x !== n))}
                      className="h-6 shrink-0 rounded-[3px] border border-[color-mix(in_srgb,var(--border)_75%,var(--dim))] bg-[var(--card-hi)] px-2 text-[10.5px] text-[var(--text)] hover:bg-[color-mix(in_srgb,var(--card-hi)_80%,var(--accent))]"
                    >
                      {ar ? 'إزالة' : 'Remove'}
                    </button>
                  </div>
                ))}
              </div>
            </div>
          </div>
          <div className="gm-addrow mt-3">
            <select
              value={pick}
              onChange={(e) => setPick(e.target.value)}
              aria-label={ar ? 'تطبيق يعمل الآن' : 'A running app'}
              className="h-8 max-w-[240px] flex-1 rounded-[var(--r-control)] border border-[var(--border)] bg-[var(--card-hi)] px-2 text-[11.5px] text-[var(--text)]"
            >
              {running.map((n) => (
                <option key={n} value={n}>{n}</option>
              ))}
            </select>
            <input
              value={byExe}
              onChange={(e) => setByExe(e.target.value)}
              placeholder={ar ? 'أو باسم الملف' : 'or by exe name'}
              aria-label={ar ? 'باسم الملف' : 'By exe name'}
              className="h-8 max-w-[200px] flex-1 rounded-[var(--r-control)] border border-[var(--border)] bg-[var(--card-hi)] px-2 font-mono text-[11px] text-[var(--text)] placeholder:text-[var(--text-dim)]"
            />
            <SecondaryButton
              onClick={() => {
                const add = byExe.trim() || pick;
                if (!add) return;
                setAllowed((cur) => (cur.includes(add) ? cur : [...cur, add]));
                setByExe('');
              }}
            >
              {ar ? 'إضافة' : 'Add'}
            </SecondaryButton>
          </div>
        </Panel>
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
  const { snapshot, settings } = useApp();
  const ar = settings.lang === 'ar';
  const usedGb = 310;
  const capGb = 500;
  const used = Math.round((usedGb / capGb) * 100);
  const leftGb = capGb - usedGb;

  const quotas = [
    { name: 'VALORANT', used: 28, cap: 40, at: ar ? 'تنبيه فقط' : 'notify only' },
    { name: 'Discord', used: 24, cap: 30, at: ar ? 'تخفيض إلى ١٢٨ ك.ب/ث' : 'throttle 128 KB/s' },
    { name: 'Google Chrome', used: 20, cap: 25, at: ar ? 'تخفيض إلى ٢٥٦ ك.ب/ث' : 'throttle 256 KB/s' },
    { name: 'Steam', used: 16, cap: 100, at: ar ? 'حجب' : 'block' },
    { name: ar ? 'هذا الجهاز' : 'This PC', used: usedGb, cap: capGb, at: ar ? 'تنبيه فقط' : 'notify only' },
  ];

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="lim-band">
        <Panel className="lim-4 flex flex-col p-5">
          <h3 className="text-[12.5px] font-medium text-[var(--text-strong)]">{ar ? 'الميزانية الشهرية' : 'Monthly budget'}</h3>
          <p className="mt-0.5 text-[10.5px] text-[var(--text-dim)]">
            {usedGb} GB {ar ? 'من' : 'of'} {capGb} GB
          </p>
          <div className="donut-wrap mt-3 flex justify-center">
            <Donut value={used} caption={ar ? 'مستخدم' : 'used'} />
          </div>
          <div className="mt-3 space-y-0 text-[11px]">
            {[
              [ar ? 'مستخدم' : 'Used', `${usedGb} GB`],
              [ar ? 'باقٍ' : 'Left', `${leftGb} GB`],
              [ar ? 'يتجدد' : 'Resets', ar ? '١ من الشهر، ٤ ص' : '1st of the month, 4 am'],
            ].map(([k, v]) => (
              <div key={k} className="flex justify-between border-t border-[#fff4ea]/[0.06] py-2 first:border-0">
                <span className="text-[var(--text-dim)]">{k}</span>
                <span className="text-[var(--text-2)]">{v}</span>
              </div>
            ))}
          </div>
        </Panel>

        <SectionCard className="lim-8" title={ar ? 'توزيع الاستخدام' : 'Where it goes'} hint={ar ? 'أعلى التطبيقات هذا الشهر' : 'Top apps this month'}>
          <motion.div variants={rowGroup} initial="hidden" animate="show" className="space-y-3">
            {snapshot.apps.slice(0, 5).map((a, i) => (
              <motion.div key={a.id} variants={rowItem}>
                <BarRow name={a.name} meta={`${(28 - i * 4).toFixed(0)} GB`} value={38 - i * 6} tone={i === 0 ? 'wine' : 'sand'} />
              </motion.div>
            ))}
          </motion.div>
        </SectionCard>

        <SectionCard className="lim-8" title={ar ? 'الحصص' : 'Quotas'} hint={ar ? 'صف لكل تطبيق، وللجهاز' : 'One row per app, and the machine'}>
          <motion.div variants={rowGroup} initial="hidden" animate="show" className="divide-y divide-[#fff4ea]/[0.06]">
            {quotas.map((q) => {
              const pct = Math.round((q.used / q.cap) * 100);
              return (
                <motion.div key={q.name} variants={rowItem} className="py-2.5">
                  <div className="flex items-baseline justify-between gap-3 text-[11.5px]">
                    <span className="truncate text-[var(--text-2)]">{q.name}</span>
                    <span className="num shrink-0 text-[var(--text-dim)]">
                      {q.used} / {q.cap} GB
                    </span>
                  </div>
                  {/* Threshold colours from the document: good below 75, amber at
                      75, signal amber at 90, danger at 98. */}
                  <div className="mt-1.5">
                    <Meter value={pct} tone={pct >= 98 ? 'danger' : pct >= 90 ? 'accent' : pct >= 75 ? 'accent' : 'good'} />
                  </div>
                  <div className="mt-1 flex items-center justify-between text-[10px] text-[var(--text-dim)]">
                    <span>
                      {ar ? 'شهرياً' : 'monthly'} · {pct}%
                    </span>
                    <span className="flex items-center gap-1.5">
                      <Tag tone={pct >= 90 ? 'danger' : pct >= 75 ? 'accent' : 'dim'}>{q.at}</Tag>
                    </span>
                  </div>
                </motion.div>
              );
            })}
          </motion.div>
        </SectionCard>

        <Panel className="lim-4 p-5">
          <p className="label">{ar ? 'عند الوصول إلى الحد' : 'When a cap is hit'}</p>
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

        <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-12 grid grid-cols-4 gap-3">
          <ClientCard icon={<ArrowDown className="h-4 w-4" />} name={ar ? 'حد يومي' : 'Daily limit'} secondary={ar ? 'يتجدد ٤ ص' : 'resets 4 am'} primary="40 GB" />
          <ClientCard icon={<ArrowUp className="h-4 w-4" />} name={ar ? 'حد شهري' : 'Monthly limit'} secondary={ar ? 'يتجدد ١' : 'resets on the 1st'} primary="500 GB" />
          <ClientCard icon={<Download className="h-4 w-4" />} name={ar ? 'حد الخلفية' : 'Background cap'} secondary={ar ? 'عند اللعب' : 'during games'} primary="64 KB/s" />
          <ClientCard icon={<Gamepad2 className="h-4 w-4" />} name={ar ? 'أولوية اللعبة' : 'Game priority'} secondary={ar ? 'دائماً' : 'always'} primary={ar ? 'حرجة' : 'Critical'} />
        </motion.div>
      </motion.div>
    </div>
  );
}
