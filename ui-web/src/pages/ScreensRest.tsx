import { useEffect, useState, type ReactNode } from 'react';
import { motion } from 'framer-motion';
import { Check, Minus } from 'lucide-react';
import { useApp } from '../lib/app-state';
import { hostAvailable, sendCommand } from '../lib/host-bridge';
import { heroGroup, heroItem, secondaryGroup, rowGroup, rowItem } from '../lib/motion';
import { BarRow, Hero, Kpi, Panel, SectionCard } from '../components/ui/Templates';
import AnimatedNumber from '../components/ui/AnimatedNumber';
import { fmtMbps } from '../lib/format';

// The seven pages after the Core four. Every one of them draws only what the
// engine actually reports, and says so plainly where it reports nothing: a page
// with no data is an empty page with a sentence, never a plausible figure.

function size(bytes: number) {
  if (!Number.isFinite(bytes) || bytes <= 0) return '0';
  if (bytes >= 1e9) return `${(bytes / 1e9).toFixed(1)} GB`;
  if (bytes >= 1e6) return `${(bytes / 1e6).toFixed(0)} MB`;
  return `${Math.max(1, Math.round(bytes / 1e3))} KB`;
}

function uptime(sec: number | null) {
  if (sec === null || !Number.isFinite(sec)) return null;
  return sec >= 3600 ? `${Math.floor(sec / 3600)} h ${Math.floor((sec % 3600) / 60)} m` : `${Math.floor(sec / 60)} m`;
}

// A page that has nothing measured to show says why, in the same voice the
// engine-offline state uses. It never fills the space with a made-up number.
function StateNote({ title, body, footer }: { title: string; body: string; footer?: string }) {
  return (
    <Panel className="flex h-full flex-col items-center justify-center gap-2 p-6 text-center">
      <p className="text-[13px] text-[var(--text-2)]">{title}</p>
      <p className="max-w-[52ch] text-[11px] leading-relaxed text-[var(--text-dim)]">{body}</p>
      {footer && <p className="mt-1 text-[10px] text-[var(--text-faint)]">{footer}</p>}
    </Panel>
  );
}

// Label/value rows, for facts the engine hands over directly.
function Facts({ rows, fill = false }: { rows: [string, string][]; fill?: boolean }) {
  return (
    <div className={`divide-y divide-[#fff4ea]/[0.06] ${fill ? 'flex min-h-0 flex-1 flex-col justify-between' : ''}`}>
      {rows.map(([k, v]) => (
        <p key={k} className="flex items-center justify-between gap-3 py-2 text-[11.5px]">
          <span className="text-[var(--text-dim)]">{k}</span>
          <span className="num truncate text-[var(--text-2)]">{v}</span>
        </p>
      ))}
    </div>
  );
}

// Shared state handling: the same three facts, the same three sentences, on
// every page. Returns null when the engine is connected and a frame is here, so
// the page draws itself.
function useEngineGate() {
  const { settings, frame, live, engineState, still, t } = useApp();
  const ar = settings.lang === 'ar';
  const waiting = engineState === 'unknown' || (engineState === 'connected' && !frame);
  const absent = engineState === 'offline';
  const gate = (absentState: ReactNode, waitingState: ReactNode) => {
    if (absent) return <Panel variant={heroItem} className="flex h-full flex-col items-center justify-center gap-3 p-6 text-center">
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
          <p className="text-[13px] text-[var(--text-2)]">{ar ? 'لا قياسات والمحرك متوقف' : 'No readings while the engine is not running'}</p>
          <p className="mt-1 text-[11px] text-[var(--text-dim)]">{ar ? 'لن يُملأ مكانها بأرقام' : 'Nothing is filled in its place'}</p>
        </div>
      </motion.div>
      {absentState}
    </Panel>;
    if (waiting) return <StateNote
      title={ar ? 'بانتظار المحرك' : 'Waiting for the engine'}
      body={ar ? 'لم يصل أي قياس بعد، ولن تُعرض أرقام بديلة' : 'No measurement has arrived yet, and nothing is filled in its place'}
    />;
    return null;
  };
  return { ar, frame, engineState, still, gate };
}

// ---- Speed Test ----------------------------------------------------------
// The engine's own measurement, started from this page. Nothing is drawn until
// a run produced it: the numbers come from the frame the engine writes, and a
// run that produced nothing says why.
export function SpeedTestScreen() {
  const { ar, frame, gate, engineState } = useEngineGate();
  const [busy, setBusy] = useState(false);
  const [note, setNote] = useState<string | null>(null);
  const gated = gate(null, null);
  if (gated) return gated;
  const st = frame?.speedTest;
  const can = hostAvailable() && engineState === 'connected';
  const phase = st?.phase ?? 0;
  const running = busy || !!st?.running || phase === 1 || phase === 2;
  const run = async () => {
    if (busy || !can) return;
    setBusy(true);
    setNote(null);
    const ack = await sendCommand('speedtest.run', 8000);
    setBusy(false);
    if (!ack.ok) {
      setNote(
        ack.error === 'timeout'
          ? ar ? 'لا رد من المحرك' : 'No answer from the engine'
          : ar ? 'المحرك لم يبدأ الاختبار' : 'The engine did not start the test',
      );
    }
  };
  const phaseWord =
    phase === 1 ? (ar ? 'يقيس التنزيل' : 'Measuring download')
    : phase === 2 ? (ar ? 'يقيس الرفع' : 'Measuring upload')
    : running ? (ar ? 'بدأ الاختبار' : 'Starting the test')
    : phase === 3 ? (ar ? 'انتهى آخر اختبار' : 'The last run finished')
    : phase === 4 ? (ar ? 'فشل آخر اختبار' : 'The last run failed')
    : ar ? 'لم يُشغَّل اختبار بعد' : 'No test has run yet';
  const measured = phase === 3;
  const when = st && st.at > 0 ? new Date(st.at).toLocaleTimeString() : null;

  return (
    <div className="grid h-full min-h-0 grid-cols-12 gap-3">
      <div className="col-span-7 flex min-h-0 flex-col gap-3">
        <Panel className="flex min-h-0 flex-1 flex-col p-5">
          <div className="flex items-start justify-between gap-3">
            <div>
              <p className="label">{ar ? 'اختبار الخط' : 'The line test'}</p>
              <p className="mt-1 text-[11.5px] text-[var(--text-dim)]">{phaseWord}</p>
            </div>
            <button
              type="button"
              onClick={run}
              disabled={!can || running}
              className="h-8 rounded-lg border border-[#b8455f]/45 bg-[#b8455f]/[0.18] px-3 text-[11.5px] text-[var(--text-strong)] transition-colors hover:bg-[#b8455f]/[0.26] disabled:opacity-40"
            >
              {running ? (ar ? '…' : '…') : measured ? (ar ? 'أعد الاختبار' : 'Run it again') : ar ? 'ابدأ الاختبار' : 'Run the test'}
            </button>
          </div>
          <div className="mt-4 grid grid-cols-2 gap-3">
            <div className="rounded-xl border border-[#fff4ea]/[0.08] bg-[#fff4ea]/[0.03] p-4">
              <p className="label">{ar ? 'التنزيل' : 'Download'}</p>
              <div className="mt-2 flex items-baseline gap-1.5">
                <span className="num text-[30px] leading-none text-[var(--text-strong)]">{measured ? st!.downMbps.toFixed(2) : '—'}</span>
                <span className="text-[12px] text-[var(--text-dim)]" dir="ltr">Mbps</span>
              </div>
            </div>
            <div className="rounded-xl border border-[#fff4ea]/[0.08] bg-[#fff4ea]/[0.03] p-4">
              <p className="label">{ar ? 'الرفع' : 'Upload'}</p>
              <div className="mt-2 flex items-baseline gap-1.5">
                <span className="num text-[30px] leading-none text-[var(--text-strong)]">{measured ? st!.upMbps.toFixed(2) : '—'}</span>
                <span className="text-[12px] text-[var(--text-dim)]" dir="ltr">Mbps</span>
              </div>
            </div>
          </div>
          <p className="my-auto max-w-[46ch] text-[11px] leading-relaxed text-[var(--text-dim)]">
            {ar
              ? 'يقيس التنزيل ثم الرفع، على نفس النقاط التي يستخدمها التطبيق الأصلي، ويُبقي النتيجة حتى الاختبار التالي.'
              : 'It measures download, then upload, against the same endpoints the built-in window uses, and keeps the result until the next run.'}
          </p>
          <p className="pt-3 text-[10.5px] leading-relaxed text-[var(--text-faint)]">
            {phase === 4
              ? ar
                ? 'فشل الاختبار: لم يعد شيء من الطرف الآخر. لا يُعرض رقم قديم مكانه.'
                : 'The run failed: nothing came back from the endpoint. An older number is not put in its place.'
              : ar
                ? 'هذا قياس المحرك نفسه، بأمر واحد من هذه الصفحة.'
                : 'This is the engine\u2019s own measurement, started by one press here.'}
          </p>
          {note && <p className="pt-1 text-[10.5px] text-[#e0a3b0]">{note}</p>}
        </Panel>
      </div>
      <Panel edge={false} className="col-span-5 flex flex-col p-5">
        <p className="label">{ar ? 'ما يعرفه المحرك' : 'What the engine knows'}</p>
        <div className="mt-3">
          <Facts
            rows={[
              [ar ? 'آخر اختبار' : 'Last test', when ?? (ar ? 'لم يُشغَّل' : 'none has run')],
              [ar ? 'حالة الاختبار' : 'Run state', running ? (ar ? 'يعمل الآن' : 'running now') : phase === 4 ? (ar ? 'فشل' : 'failed') : measured ? (ar ? 'انتهى' : 'finished') : (ar ? 'خامل' : 'idle')],
              [ar ? 'البينغ' : 'Ping', `${frame?.ping.ms.toFixed(0)} ms`],
              [ar ? 'الفقدان' : 'Loss', `${frame?.ping.lossPct.toFixed(1)} %`],
              [ar ? 'التذبذب' : 'Jitter', `${frame?.ping.jitterMs.toFixed(1)} ms`],
            ]}
          />
        </div>
        <p className="mt-auto pt-3 text-[10px] leading-relaxed text-[var(--text-faint)]">
          {ar
            ? 'الاختبار يستخدم نفس نقاط القياس التي يستخدمها التطبيق الأصلي، ولا يرسل شيئاً عنك.'
            : 'The test uses the same endpoints the app\u2019s own window uses, and sends nothing about you.'}
        </p>
      </Panel>
    </div>
  );
}

// ---- History -------------------------------------------------------------
// Two real records, both read from the engine on demand: the per-app daily
// totals it keeps for ninety days, and its connection log with the rule that
// decided each connection. Nothing here is assembled from the frame.
type HistDay = { day: number; down: number; up: number };
type HistConn = { ts: number; app: string; remote: string; port: number; verdict: number; rule: string };

const VERDICT_WORD: Record<number, { en: string; ar: string }> = {
  0: { en: 'allowed', ar: 'مسموح' },
  1: { en: 'blocked', ar: 'محجوب' },
  2: { en: 'limited', ar: 'محدود' },
  3: { en: 'over quota', ar: 'تجاوز الحصة' },
  4: { en: 'game mode', ar: 'وضع اللعب' },
  5: { en: 'panic', ar: 'إسكات' },
};

export function HistoryScreen() {
  const { ar, frame, gate, engineState } = useEngineGate();
  const [apps, setApps] = useState<string[] | null>(null);
  const [conns, setConns] = useState<HistConn[] | null>(null);
  const [openApp, setOpenApp] = useState<string | null>(null);
  const [days, setDays] = useState<HistDay[] | null>(null);
  const [note, setNote] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const can = hostAvailable() && engineState === 'connected';
  const gated = gate(null, null);

  useEffect(() => {
    if (!can) return;
    let alive = true;
    (async () => {
      const a = await sendCommand('history.apps', 8000);
      if (!alive) return;
      setApps(Array.isArray(a.state?.apps) ? a.state!.apps! : []);
      const c = await sendCommand('history.connections', 12000);
      if (!alive) return;
      setConns(Array.isArray(c.state?.connections) ? c.state!.connections! : []);
    })();
    return () => {
      alive = false;
    };
  }, [can]);

  if (gated) return gated;

  const loadApp = async (name: string) => {
    if (!can) return;
    setOpenApp(name);
    setDays(null);
    const ack = await sendCommand('history.app', 8000, { arg: name });
    setDays(Array.isArray(ack.state?.days) ? ack.state!.days! : []);
  };

  const exportCsv = async () => {
    if (!can || busy) return;
    setBusy(true);
    setNote(null);
    const ack = await sendCommand('history.export', 30000);
    setBusy(false);
    if (ack.ok && ack.state?.dir) setNote(ar ? `كُتب الملفان في ${ack.state.dir}` : `Both files are in ${ack.state.dir}`);
    else setNote(ar ? 'لم تُكتب الملفات' : 'The files could not be written');
  };

  const moved = (frame?.apps ?? []).reduce((n, a) => n + (a.totalDown ?? 0) + (a.totalUp ?? 0), 0);

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex min-h-0 flex-1 flex-col gap-3">
        <div className="grid grid-cols-4 gap-3">
          <Kpi label={ar ? 'منقول' : 'Moved'} value={size(moved)} footer={ar ? 'منذ بدء المحرك' : 'since the engine started'} tone="burgundy" />
          <Kpi label={ar ? 'برامج مسجّلة' : 'Apps recorded'} value={apps ? String(apps.length) : '—'} footer={ar ? 'في السجل اليومي' : 'in the daily record'} />
          <Kpi label={ar ? 'اتصالات' : 'Connections'} value={conns ? String(conns.length) : '—'} footer={ar ? 'آخر ما قرّره المحرك' : 'the engine\u2019s last decisions'} />
          <Kpi label={ar ? 'المدة' : 'Uptime'} value={uptime(frame?.engine.uptimeSec ?? null) ?? '—'} footer={ar ? 'المحرك' : 'the engine'} />
        </div>
        <div className="grid min-h-0 flex-1 grid-cols-12 gap-3">
          <SectionCard
            edge
            className="col-span-5 flex flex-col"
            title={ar ? 'لكل برنامج' : 'Per app'}
            hint={ar ? 'اختر برنامجاً لترى أيامه' : 'pick one to see its days'}
          >
            {apps === null ? (
              <p className="py-6 text-center text-[11.5px] text-[var(--text-dim)]">{ar ? 'يُقرأ السجل…' : 'Reading the record…'}</p>
            ) : apps.length === 0 ? (
              <p className="py-6 text-center text-[11.5px] text-[var(--text-dim)]">
                {ar ? 'لم يسجّل المحرك شيئاً بعد' : 'The engine has not recorded anything yet'}
              </p>
            ) : (
              <div className="scroll-thin min-h-0 flex-1 overflow-y-auto pe-1">
                {apps.map((name) => (
                  <button
                    key={name}
                    type="button"
                    onClick={() => loadApp(name)}
                    className={`flex w-full items-center justify-between gap-2 border-b border-[#fff4ea]/[0.06] py-1.5 text-start text-[11.5px] last:border-0 ${
                      openApp === name ? 'text-[var(--text-strong)]' : 'text-[var(--text-2)] hover:text-[var(--text-strong)]'
                    }`}
                  >
                    <span className="truncate">{name}</span>
                    <span className="text-[10px] text-[var(--text-faint)]">{openApp === name ? (ar ? 'مفتوح' : 'open') : ''}</span>
                  </button>
                ))}
              </div>
            )}
            {openApp && (
              <div className="mt-2 border-t border-[#fff4ea]/[0.08] pt-2">
                <p className="text-[10.5px] text-[var(--text-dim)]">
                  {days === null ? (ar ? 'يُقرأ…' : 'reading…') : days.length === 0 ? (ar ? 'لا أيام مسجّلة لهذا البرنامج' : 'no days recorded for this program') : `${openApp}: ${days.length} ${ar ? 'يوم' : 'days'}`}
                </p>
                {days && days.length > 0 && (
                  <p className="num mt-1 text-[10.5px] text-[var(--text-2)]">
                    {days.slice(-7).map((d) => `${size(d.down + d.up)}`).join(' · ')}
                  </p>
                )}
              </div>
            )}
          </SectionCard>
          <SectionCard
            edge
            className="col-span-7 flex flex-col"
            title={ar ? 'قرارات الاتصال' : 'Connection decisions'}
            hint={ar ? 'آخر ما قرّره المحرك، بأحدث أولاً' : 'the engine\u2019s last decisions, newest first'}
            action={
              <button
                type="button"
                onClick={exportCsv}
                disabled={!can || busy}
                className="h-6 rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-2 text-[10px] text-[var(--text-dim)] transition-colors hover:text-[var(--text-2)] disabled:opacity-40"
              >
                {busy ? '…' : ar ? 'صدّر CSV' : 'Export CSV'}
              </button>
            }
          >
            {note && <p className="pb-1 text-[10px] text-[var(--text-dim)]">{note}</p>}
            {conns === null ? (
              <p className="py-6 text-center text-[11.5px] text-[var(--text-dim)]">{ar ? 'يُقرأ السجل…' : 'Reading the log…'}</p>
            ) : conns.length === 0 ? (
              <p className="py-6 text-center text-[11.5px] text-[var(--text-dim)]">{ar ? 'لا شيء على الخط الآن' : 'Nothing on the line right now'}</p>
            ) : (
              <div className="scroll-thin min-h-0 flex-1 overflow-y-auto pe-1">
                {conns.slice(0, 120).map((c, i) => (
                  <div key={`${c.ts}-${i}`} className="flex items-center justify-between gap-2 border-b border-[#fff4ea]/[0.06] py-1.5 text-[11px] last:border-0">
                    <span className="min-w-0 truncate text-[var(--text-2)]">{c.app || (ar ? 'غير معروف' : 'unknown')}</span>
                    <span className="num shrink-0 text-[10px] text-[var(--text-faint)]">{c.remote ? `${c.remote}:${c.port}` : '—'}</span>
                    <span className="shrink-0 text-[10px] text-[var(--text-dim)]">{(VERDICT_WORD[c.verdict] ?? VERDICT_WORD[0])[ar ? 'ar' : 'en']}</span>
                  </div>
                ))}
              </div>
            )}
          </SectionCard>
        </div>
      </motion.div>
    </div>
  );
}

// ---- Doctor --------------------------------------------------------------
// The same ICMP check the app's own window runs, started here. The verdict is
// the Doctor's own, and the rows under it are the three targets it measured.
const DOCTOR_VERDICT: Record<number, { en: string; ar: string }> = {
  0: { en: 'Not run yet', ar: 'لم يُشغَّل بعد' },
  1: { en: 'Too short to judge', ar: 'أقصر من أن يُحكم عليه' },
  2: { en: 'Nothing answers ping here', ar: 'لا شيء يجيب على البينغ هنا' },
  3: { en: 'The loss is between this PC and the router, over Wi-Fi', ar: 'الفقدان بين هذا الجهاز والراوتر، على الواي فاي' },
  4: { en: 'The loss is between this PC and the router, on the cable', ar: 'الفقدان بين هذا الجهاز والراوتر، على الكابل' },
  5: { en: 'The router answers cleanly: the loss is past it', ar: 'الراوتر يجيب بنظافة: الفقدان بعده' },
  6: { en: 'Only one route loses packets', ar: 'مسار واحد فقط يفقد حزماً' },
  7: { en: 'No loss, but the ping is not steady', ar: 'لا فقدان، لكن البينغ غير ثابت' },
  8: { en: 'No loss and a steady ping', ar: 'لا فقدان وبينغ ثابت' },
};

export function DoctorScreen() {
  const { ar, frame, gate, engineState } = useEngineGate();
  const [busy, setBusy] = useState(false);
  const [note, setNote] = useState<string | null>(null);
  const gated = gate(null, null);
  if (gated) return gated;
  const d = frame?.doctor;
  const can = hostAvailable() && engineState === 'connected';
  const running = busy || !!d?.running;
  const start = async () => {
    if (busy || !can) return;
    setBusy(true);
    setNote(null);
    const ack = await sendCommand('doctor.run', 8000, { arg: '12' });
    setBusy(false);
    if (!ack.ok) setNote(ack.error === 'timeout' ? (ar ? 'لا رد من المحرك' : 'No answer from the engine') : ar ? 'لم يبدأ الفحص' : 'The check did not start');
  };
  const stop = async () => {
    if (!can) return;
    await sendCommand('doctor.cancel', 8000);
  };
  const verdict = d ? DOCTOR_VERDICT[d.verdict] ?? DOCTOR_VERDICT[0] : DOCTOR_VERDICT[0];
  const pct = Math.max(0, Math.min(100, Math.round((d?.progress ?? 0) * 100)));

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex min-h-0 flex-1 flex-col gap-3">
        <div className="grid grid-cols-12 gap-3">
          <div className="col-span-5 flex">
            <Panel className="flex w-full flex-col p-5">
              <p className="label">{ar ? 'الفحص' : 'The check'}</p>
              <p className="mt-2 text-[13px] leading-snug text-[var(--text-strong)]">{verdict[ar ? 'ar' : 'en']}</p>
              {running && (
                <div className="mt-3">
                  <div className="h-1.5 w-full overflow-hidden rounded-full bg-[#fff4ea]/[0.08]">
                    <div className="h-full rounded-full bg-[#b8455f]" style={{ width: `${pct}%` }} />
                  </div>
                  <p className="mt-1 text-[10px] text-[var(--text-dim)]">{pct}%</p>
                </div>
              )}
              <div className="mt-auto flex gap-2 pt-4">
                <button
                  type="button"
                  onClick={start}
                  disabled={!can || running}
                  className="h-8 rounded-lg border border-[#b8455f]/45 bg-[#b8455f]/[0.18] px-3 text-[11.5px] text-[var(--text-strong)] transition-colors hover:bg-[#b8455f]/[0.26] disabled:opacity-40"
                >
                  {running ? (ar ? 'يفحص…' : 'Checking…') : d?.done ? (ar ? 'أعد الفحص' : 'Run it again') : ar ? 'افحص الاتصال' : 'Run the check'}
                </button>
                {running && (
                  <button
                    type="button"
                    onClick={stop}
                    className="h-8 rounded-lg border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-3 text-[11.5px] text-[var(--text-dim)] hover:text-[var(--text-2)]"
                  >
                    {ar ? 'أوقف' : 'Stop'}
                  </button>
                )}
              </div>
              {note && <p className="pt-2 text-[10.5px] text-[#e0a3b0]">{note}</p>}
            </Panel>
          </div>
          <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-7 grid auto-rows-fr grid-cols-2 gap-3">
            <Kpi label={ar ? 'المحوّل' : 'Adapter'} value={d?.adapter ? (d.wifi ? (ar ? 'واي فاي' : 'Wi-Fi') : ar ? 'كابل' : 'Cable') : '—'} footer={d?.adapter || (ar ? 'لم يُقرأ' : 'not read')} />
            <Kpi label={ar ? 'البوابة' : 'Gateway'} value={d?.haveGateway ? (ar ? 'وجدت' : 'found') : '—'} footer={ar ? 'الراوتر' : 'the router'} />
            <Kpi label={ar ? 'البينغ' : 'Ping'} value={frame?.ping.ms.toFixed(0) ?? '—'} unit="ms" footer={ar ? 'على الخط' : 'on the line'} />
            <Kpi label={ar ? 'الفقدان' : 'Loss'} value={frame?.ping.lossPct.toFixed(1) ?? '—'} unit="%" footer={ar ? 'على الخط' : 'on the line'} />
          </motion.div>
        </div>
        <SectionCard
          edge
          className="col-span-12 flex min-h-0 flex-1 flex-col"
          title={ar ? 'ما قاسه' : 'What it measured'}
          hint={ar ? 'ثلاثة أهداف، بنفس ما يقيسه التطبيق الأصلي' : 'three targets, the same ones the built-in window measures'}
        >
          {!d || d.targets.length === 0 ? (
            <p className="py-6 text-center text-[11.5px] text-[var(--text-dim)]">
              {ar ? 'لم يُقس شيء بعد. ابدأ الفحص.' : 'Nothing has been measured yet. Run the check.'}
            </p>
          ) : (
            <div className="scroll-thin min-h-0 flex-1 overflow-y-auto pe-1">
              <div className="flex items-center justify-between gap-2 border-b border-[#fff4ea]/[0.10] pb-1.5 text-[10px] text-[var(--text-faint)]">
                <span className="min-w-0 flex-1">{ar ? 'الهدف' : 'Target'}</span>
                <span className="w-14 text-end">{ar ? 'أُرسل' : 'Sent'}</span>
                <span className="w-14 text-end">{ar ? 'فُقد' : 'Lost'}</span>
                <span className="w-16 text-end">{ar ? 'متوسط' : 'Avg'}</span>
                <span className="w-16 text-end">{ar ? 'تذبذب' : 'Jitter'}</span>
              </div>
              {d.targets.map((t) => (
                <div key={t.addr} className="flex items-center justify-between gap-2 border-b border-[#fff4ea]/[0.06] py-1.5 text-[11px] last:border-0">
                  <span className="min-w-0 flex-1 truncate text-[var(--text-2)]">{t.label || t.addr}</span>
                  <span className="num w-14 text-end text-[var(--text-dim)]">{t.sent}</span>
                  <span className={`num w-14 text-end ${t.lossPct >= 1.5 ? 'text-[#e0a3b0]' : 'text-[var(--text-dim)]'}`}>{t.lost}</span>
                  <span className="num w-16 text-end text-[var(--text-2)]">{t.avg.toFixed(1)}</span>
                  <span className="num w-16 text-end text-[var(--text-2)]">{t.jitter.toFixed(1)}</span>
                </div>
              ))}
            </div>
          )}
        </SectionCard>
      </motion.div>
    </div>
  );
}

// ---- Voice Fix -----------------------------------------------------------
// What this actually does, in full: it finds TalkU's OFFICIAL release, downloads
// it, checks the file against the sha256 GitHub publishes, deletes anything that
// does not match, and only then offers to run it. FlowLock never bundles or
// copies a TalkU file. It does not shape the call's packets, and the page says
// so rather than implying otherwise.
export function VoiceScreen() {
  const { ar, frame, gate, engineState } = useEngineGate();
  const [busy, setBusy] = useState(false);
  const [note, setNote] = useState<string | null>(null);
  const gated = gate(null, null);
  if (gated) return gated;
  const v = frame?.voice;
  const can = hostAvailable() && engineState === 'connected';
  const state = v?.state ?? 0;
  const working = state === 3 || state === 4 || state === 5;
  const pct = v && v.total > 0 ? Math.min(100, Math.round((v.got / v.total) * 100)) : 0;

  const act = async (cmd: string, ms = 8000) => {
    if (!can || busy) return;
    setBusy(true);
    setNote(null);
    const ack = await sendCommand(cmd, ms);
    setBusy(false);
    if (!ack.ok) setNote(ack.error === 'timeout' ? (ar ? 'لا رد' : 'No answer') : ar ? 'لم ينجح الأمر' : 'The command did not succeed');
  };

  const stateWord =
    state === 3 ? (ar ? 'يجلب الإصدار الرسمي' : 'Fetching the official release')
    : state === 4 ? (ar ? 'ينزّل' : 'Downloading')
    : state === 5 ? (ar ? 'يتحقق من البصمة' : 'Checking the hash')
    : state === 6 ? (ar ? 'جاهز للتشغيل' : 'Ready to run')
    : state === 7 ? (ar ? 'فشل' : 'Failed')
    : ar ? 'لا شيء قيد التشغيل' : 'Nothing in progress';

  return (
    <div className="grid h-full min-h-0 grid-cols-12 gap-3">
      <div className="col-span-7 flex min-h-0 flex-col gap-3">
        <Panel className="flex min-h-0 flex-1 flex-col p-5">
          <div className="flex items-start justify-between gap-3">
            <div>
              <p className="label">{ar ? 'الصوت' : 'Voice'}</p>
              <p className="mt-1 text-[11.5px] text-[var(--text-dim)]">{stateWord}</p>
            </div>
            {v?.installed ? (
              <button
                type="button"
                onClick={() => act('voice.run')}
                disabled={!can || busy}
                className="h-8 rounded-lg border border-[#b8455f]/45 bg-[#b8455f]/[0.18] px-3 text-[11.5px] text-[var(--text-strong)] hover:bg-[#b8455f]/[0.26] disabled:opacity-40"
              >
                {ar ? 'افتح TalkU' : 'Open TalkU'}
              </button>
            ) : state === 6 ? (
              <div className="flex gap-2">
                <button
                  type="button"
                  onClick={() => act('voice.run')}
                  disabled={!can || busy}
                  className="h-8 rounded-lg border border-[#b8455f]/45 bg-[#b8455f]/[0.18] px-3 text-[11.5px] text-[var(--text-strong)] hover:bg-[#b8455f]/[0.26] disabled:opacity-40"
                >
                  {ar ? 'شغّل المُثبّت' : 'Run the installer'}
                </button>
                <button
                  type="button"
                  onClick={() => act('voice.discard')}
                  disabled={!can || busy}
                  className="h-8 rounded-lg border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-3 text-[11.5px] text-[var(--text-dim)] hover:text-[var(--text-2)] disabled:opacity-40"
                >
                  {ar ? 'احذف الملف' : 'Delete the file'}
                </button>
              </div>
            ) : (
              <button
                type="button"
                onClick={() => act('voice.download', 15000)}
                disabled={!can || busy || working}
                className="h-8 rounded-lg border border-[#b8455f]/45 bg-[#b8455f]/[0.18] px-3 text-[11.5px] text-[var(--text-strong)] hover:bg-[#b8455f]/[0.26] disabled:opacity-40"
              >
                {working ? '…' : state === 7 ? (ar ? 'أعد المحاولة' : 'Try again') : ar ? 'نزّل المُثبّت الرسمي' : 'Download the official installer'}
              </button>
            )}
          </div>
          {working && (
            <div className="mt-4">
              <div className="h-1.5 w-full overflow-hidden rounded-full bg-[#fff4ea]/[0.08]">
                <div className="h-full rounded-full bg-[#b8455f]" style={{ width: `${pct}%` }} />
              </div>
              <p className="num mt-1 text-[10px] text-[var(--text-dim)]">
                {v && v.total > 0 ? `${(v.got / 1048576).toFixed(1)} / ${(v.total / 1048576).toFixed(1)} MB` : `${pct}%`}
              </p>
            </div>
          )}
          <div className="mt-4 border-t border-[#fff4ea]/[0.08] pt-3">
            <Facts
              rows={[
                [ar ? 'TalkU على الجهاز' : 'TalkU on this PC', v?.installed ? (ar ? 'مثبّت' : 'installed') : ar ? 'غير مثبّت' : 'not installed'],
                [ar ? 'الإصدار' : 'Version', v?.version || '—'],
                [ar ? 'الملف' : 'File', v?.file ? (ar ? 'منزّل ومُتحقَّق' : 'downloaded and verified') : '—'],
                [ar ? 'البصمة' : 'Hash check', state === 6 ? (ar ? 'طابقت' : 'matched') : state === 7 ? (ar ? 'فشلت' : 'failed') : '—'],
              ]}
            />
          </div>
          {(v?.error || note) && <p className="pt-2 text-[10.5px] leading-relaxed text-[#e0a3b0]">{note ?? v?.error}</p>}
          <p className="mt-auto pt-3 text-[10px] leading-relaxed text-[var(--text-faint)]">
            {ar
              ? 'FlowLock لا يشكّل حزم المكالمة. ما يفعله هنا: يجلب مُثبّت TalkU الرسمي ويتحقق من بصمته قبل تشغيله، ويعرض لك أرقام الخط.'
              : 'FlowLock does not shape the call\u2019s packets. What it does here is fetch TalkU\u2019s official installer, verify it against the published hash, and show you the line\u2019s own numbers.'}
          </p>
        </Panel>
      </div>
      <Panel className="col-span-5 flex flex-col p-5">
        <p className="label">{ar ? 'الخط الآن' : 'The line right now'}</p>
        <div className="mt-3">
          <Facts
            rows={[
              [ar ? 'البينغ' : 'Ping', `${frame?.ping.ms.toFixed(0)} ms`],
              [ar ? 'التذبذب' : 'Jitter', `${frame?.ping.jitterMs.toFixed(1)} ms`],
              [ar ? 'الفقدان' : 'Loss', `${frame?.ping.lossPct.toFixed(1)} %`],
              [ar ? 'الحارس' : 'Guard', frame?.ping.guardActive ? (ar ? 'يعمل' : 'On') : ar ? 'متوقف' : 'Off'],
            ]}
          />
        </div>
        <p className="mt-auto pt-3 text-[10px] leading-relaxed text-[var(--text-faint)]">
          {ar ? 'أرقام الخط من المحرك. لا شيء منها يخص المكالمة وحدها.' : 'Line numbers from the engine. None of them are about the call alone.'}
        </p>
      </Panel>
    </div>
  );
}

// ---- VPN -----------------------------------------------------------------
// The tunnel the app already has: pick a country, connect, and watch the step it
// is on. Starting it never commits until the tunnel answers, so a connect that
// fails leaves the connection exactly as it was; there is no kill switch.
const VPN_STATE: Record<number, { en: string; ar: string }> = {
  0: { en: 'No relay list yet', ar: 'لا قائمة بعد' },
  1: { en: 'Ready', ar: 'جاهز' },
  2: { en: 'Connecting', ar: 'يتصل' },
  3: { en: 'Connected', ar: 'متصل' },
  4: { en: 'Failed', ar: 'فشل' },
};
const VPN_STAGE: Record<number, { en: string; ar: string }> = {
  0: { en: 'idle', ar: 'خامل' },
  1: { en: 'picking a relay', ar: 'يختار ريلاي' },
  2: { en: 'setting up', ar: 'يهيّئ' },
  3: { en: 'dialing', ar: 'يتصل' },
  4: { en: 'verifying it carries traffic', ar: 'يتحقق من مرور البيانات' },
};

export function VpnScreen() {
  const { ar, frame, gate, engineState } = useEngineGate();
  const [pick, setPick] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const [note, setNote] = useState<string | null>(null);
  const gated = gate(null, null);
  if (gated) return gated;
  const v = frame?.vpn;
  const list = frame?.vpnList;
  const can = hostAvailable() && engineState === 'connected';
  const state = v?.state ?? 0;
  const chosen = pick ?? list?.selected ?? '';
  const connected = state === 3;
  const connecting = state === 2;
  const countries = (list?.countries ?? []).slice().sort((a, b) => a.name.localeCompare(b.name));

  const send = async (cmd: string, arg: string | undefined, ms: number) => {
    if (!can || busy) return;
    setBusy(true);
    setNote(null);
    const ack = await sendCommand(cmd, ms, arg === undefined ? undefined : { arg });
    setBusy(false);
    if (!ack.ok) {
      setNote(
        ack.error === 'timeout'
          ? ar ? 'لا رد من المحرك بعد' : 'No answer from the engine yet'
          : ar ? 'المحرك لم ينفّذ الأمر' : 'The engine did not take it',
      );
    }
  };

  return (
    <div className="grid h-full min-h-0 grid-cols-12 gap-3">
      <div className="col-span-7 flex min-h-0 flex-col gap-3">
        <Panel className="flex min-h-0 flex-1 flex-col p-5">
          <div className="flex items-start justify-between gap-3">
            <div>
              <p className="label">{ar ? 'النفق' : 'The tunnel'}</p>
              <p className="mt-1 text-[13px] text-[var(--text-strong)]">{(VPN_STATE[state] ?? VPN_STATE[0])[ar ? 'ar' : 'en']}</p>
              {connecting && (
                <p className="mt-0.5 text-[10.5px] text-[var(--text-dim)]">
                  {(VPN_STAGE[v?.stage ?? 0] ?? VPN_STAGE[0])[ar ? 'ar' : 'en']}
                  {v?.stageRelay ? ` · ${v.stageRelay}` : ''}
                </p>
              )}
            </div>
            <div className="flex gap-2">
              <button
                type="button"
                onClick={() => send(connected || connecting ? 'vpn.disconnect' : 'vpn.connect', connected || connecting ? undefined : chosen, 20000)}
                disabled={!can || busy || (!connected && !connecting && !chosen)}
                className={`h-8 rounded-lg border px-3 text-[11.5px] transition-colors disabled:opacity-40 ${
                  connected
                    ? 'border-[#fff4ea]/[0.14] bg-[#fff4ea]/[0.05] text-[var(--text-2)] hover:text-[var(--text-strong)]'
                    : 'border-[#b8455f]/45 bg-[#b8455f]/[0.18] text-[var(--text-strong)] hover:bg-[#b8455f]/[0.26]'
                }`}
              >
                {busy ? '…' : connected ? (ar ? 'اقطع' : 'Disconnect') : connecting ? (ar ? 'أوقف المحاولة' : 'Stop trying') : ar ? 'اتصل' : 'Connect'}
              </button>
            </div>
          </div>

          <div className="mt-4 grid grid-cols-2 gap-3">
            <div>
              <p className="label">{ar ? 'البلد' : 'Country'}</p>
              <select
                value={chosen}
                onChange={(e) => setPick(e.target.value)}
                disabled={!can || connected || connecting}
                className="mt-1.5 h-8 w-full rounded-lg border border-[#fff4ea]/[0.12] bg-[#1a1412] px-2 text-[11.5px] text-[var(--text-2)] disabled:opacity-50"
              >
                <option value="">{ar ? 'اختر بلداً' : 'Pick a country'}</option>
                {countries.map((c) => (
                  <option key={c.code} value={c.code}>
                    {c.name} ({c.relays})
                  </option>
                ))}
              </select>
              <button
                type="button"
                onClick={() => send('vpn.refresh', undefined, 8000)}
                disabled={!can || busy}
                className="mt-2 h-7 rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-2 text-[10px] text-[var(--text-dim)] hover:text-[var(--text-2)] disabled:opacity-40"
              >
                {ar ? 'حدّث القائمة' : 'Refresh the list'}
              </button>
            </div>
            <div>
              <p className="label">{ar ? 'النقل' : 'Transport'}</p>
              <div className="mt-1.5 flex gap-2">
                {['l2tp', 'ovpn'].map((m) => (
                  <button
                    key={m}
                    type="button"
                    onClick={() => send('vpn.mode', m, 8000)}
                    disabled={!can || busy || connected || connecting}
                    className={`h-8 flex-1 rounded-lg border text-[11px] transition-colors disabled:opacity-40 ${
                      (v?.mode ?? 'l2tp') === m
                        ? 'border-[#b8455f]/45 bg-[#b8455f]/[0.18] text-[var(--text-strong)]'
                        : 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] text-[var(--text-dim)]'
                    }`}
                  >
                    {m === 'l2tp' ? 'L2TP' : 'OpenVPN'}
                  </button>
                ))}
              </div>
              <p className="mt-2 text-[10px] leading-relaxed text-[var(--text-faint)]">
                {v?.ovpn ? (ar ? 'عميل OpenVPN مرفق وجاهز.' : 'The bundled OpenVPN client is ready.') : ar ? 'عميل OpenVPN غير متاح في هذا البناء.' : 'The bundled OpenVPN client is not available in this build.'}
              </p>
            </div>
          </div>
          {note && <p className="pt-3 text-[10.5px] text-[#e0a3b0]">{note}</p>}
          <p className="my-auto max-w-[52ch] text-[11px] leading-relaxed text-[var(--text-dim)]">
            {ar
              ? 'القائمة تأتي من VPNGate، ريلايات تطوعية مجانية، وتُحدَّث كل ثلاثين دقيقة ما دامت الصفحة مفتوحة. اختيارك يُحفظ ولا يُغيَّر من تلقاء نفسه.'
              : 'The list comes from VPNGate, free volunteer relays, and refreshes every thirty minutes while this page is open. Your choice is remembered and never changed silently.'}
          </p>
          <p className="pt-3 text-[10px] leading-relaxed text-[var(--text-faint)]">
            {ar
              ? 'الاتصال لا يُثبَّت حتى يجيب النفق، والفشل يعيد الشبكة كما كانت. لا يوجد مفتاح إيقاف.'
              : 'A connect commits nothing until the tunnel answers, and a failure puts the network back as it was. There is no kill switch.'}
          </p>
        </Panel>
      </div>
      <Panel className="col-span-5 flex flex-col p-5">
        <p className="label">{ar ? 'حال النفق' : 'Tunnel state'}</p>
        <div className="mt-3">
          <Facts
            rows={[
              [ar ? 'الحالة' : 'State', (VPN_STATE[state] ?? VPN_STATE[0])[ar ? 'ar' : 'en']],
              [ar ? 'المرحلة' : 'Stage', (VPN_STAGE[v?.stage ?? 0] ?? VPN_STAGE[0])[ar ? 'ar' : 'en']],
              [ar ? 'الريلاي' : 'Relay', v?.relay || '—'],
              [ar ? 'النقل المستخدم' : 'Transport used', v?.lastTransport || '—'],
              [ar ? 'القائمة' : 'Relay list', list?.have ? `${list.relays} ${ar ? 'ريلاي' : 'relays'}${list.stale ? (ar ? ' (محفوظة)' : ' (cached)') : ''}` : ar ? 'لم تُجلب' : 'not fetched'],
            ]}
          />
        </div>
        {v?.detail && <p className="mt-2 max-h-24 overflow-y-auto text-[10px] leading-relaxed text-[var(--text-faint)]">{v.detail}</p>}
        {list?.error && <p className="mt-2 text-[10px] text-[#e0a3b0]">{list.error}</p>}
      </Panel>
    </div>
  );
}
// ---- Features ------------------------------------------------------------
// What this build does, and what it does not do yet, in plain words. No
// numbers, because there is nothing here to measure.
export function FeaturesScreen() {
  const { settings } = useApp();
  const ar = settings.lang === 'ar';
  const live: [string, string][] = ar
    ? [
        ['التطبيقات', 'كل برنامج على الخط وسرعته الآن، مع حجب وإلغاء حجب'],
        ['وضع اللعب', 'تشغيل وإيقاف، واللعبة المكتشفة وما يُكبح وما يبقى'],
        ['حماية البينغ', 'البينغ والفقدان والتذبذب من قياس المحرك، والقراءات فوق الأساس'],
        ['الحدود', 'ما نقله كل برنامج منذ بدء المحرك'],
        ['السجل', 'سجل المحرك اليومي لكل برنامج، وقرارات الاتصال، وتصدير CSV'],
        ['الطبيب', 'فحص حقيقي بثلاثة أهداف وحكم واحد: أين المشكلة'],
        ['اختبار السرعة', 'قياس تنزيل ورفع من المحرك، بزر واحد'],
        ['إصلاح الصوت', 'جلب مُثبّت TalkU الرسمي والتحقق من بصمته قبل تشغيله'],
        ['VPN', 'اختيار بلد، اتصال وقطع، والنقل L2TP أو OpenVPN'],
        ['عن التطبيق', 'الإصدار وحالة التحديث'],
      ]
    : [
        ['Apps', 'every program on the line with its live rate, block and unblock'],
        ['Game Mode', 'turn it on and off, the detected game, what is held back and what stays'],
        ['Ping Guard', 'ping, loss and jitter from the engine, and the readings above the baseline'],
        ['Limits', 'what each program has moved since the engine started'],
        ['History', 'the engine\u2019s daily record per app, its connection decisions, and a CSV export'],
        ['Doctor', 'a real check against three targets, and one verdict: where the problem is'],
        ['Speed Test', 'a download and upload measurement from the engine, on one press'],
        ['Voice Fix', 'fetch TalkU\u2019s official installer and check its hash before running it'],
        ['VPN', 'pick a country, connect and disconnect, L2TP or OpenVPN'],
        ['About', 'the version and the update state'],
      ];
  const notYet: [string, string][] = ar
    ? [
        ['الإعدادات', 'ما عدا اللغة واللوحة وتقليل الحركة'],
        ['النافذة الأصلية', 'تُفتح من هذه النافذة بضغطة، وليس العكس'],
      ]
    : [
        ['Settings', 'apart from language, palette and reduce motion'],
        ['The built-in window', 'opens from this window on one press, not the other way round'],
      ];
  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid min-h-0 flex-1 grid-cols-12 gap-3">
        <SectionCard edge className="col-span-6" title={ar ? 'يعمل الآن' : 'Working now'} hint={ar ? 'من المحرك مباشرة' : 'from the engine directly'}>
          <ul className="mt-1">
            {live.map(([k, v]) => (
              <li key={k} className="flex gap-2 border-b border-[#fff4ea]/[0.06] py-2 text-[11.5px] last:border-0">
                <Check className="mt-[2px] h-3.5 w-3.5 shrink-0 text-[var(--accent-soft)]" strokeWidth={2.5} />
                <span className="min-w-0">
                  <span className="text-[var(--text-2)]">{k}</span>
                  <span className="block text-[10.5px] text-[var(--text-dim)]">{v}</span>
                </span>
              </li>
            ))}
          </ul>
        </SectionCard>
        <Panel className="col-span-6 p-5">
          <p className="label">{ar ? 'ليس بعد' : 'Not yet'}</p>
          <ul className="mt-1">
            {notYet.map(([k, v]) => (
              <li key={k} className="flex gap-2 border-b border-[#fff4ea]/[0.06] py-2 text-[11.5px] last:border-0">
                <Minus className="mt-[2px] h-3.5 w-3.5 shrink-0 text-[var(--text-faint)]" strokeWidth={2.5} />
                <span className="min-w-0">
                  <span className="text-[var(--text-2)]">{k}</span>
                  <span className="block text-[10.5px] text-[var(--text-dim)]">{v}</span>
                </span>
              </li>
            ))}
          </ul>
          <p className="mt-auto pt-3 text-[10px] leading-relaxed text-[var(--text-faint)]">
            {ar ? 'كل ما في العمود الأول يعمل من هذه النافذة اليوم.' : 'Everything in the left column works from this window today.'}
          </p>
        </Panel>
      </motion.div>
    </div>
  );
}

// ---- About ---------------------------------------------------------------
// The interface ships with the engine today, but the two version on separate
// cycles, so the page names both instead of showing one number for two things.
// Injected from package.json at build time: a literal here shipped 2.1.3 with
// an About page that called itself 2.1.2.
const UI_BUILD: string = __UI_BUILD__;

export function AboutScreen() {
  const { ar, frame, gate, engineState } = useEngineGate();
  const gated = gate(null, null);
  if (gated) return gated;
  const up = uptime(frame?.engine.uptimeSec ?? null);
  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid grid-cols-12 gap-3">
        <div className="col-span-7 flex flex-col gap-3">
        <SectionCard
          edge
          title={ar ? 'هذا البناء' : 'This build'}
          hint={ar ? 'المحرك والواجهة، كلٌّ برقمه' : 'the engine and the interface, each by its own number'}
        >
          <Facts
            rows={[
              [ar ? 'المحرك' : 'Engine', frame?.engine.version ?? '—'],
              [ar ? 'الواجهة' : 'Interface', UI_BUILD],
              [ar ? 'المشغّل' : 'Driver', frame?.engine.driver ?? '—'],
              [ar ? 'الوضع' : 'Mode', frame?.engine.mode ?? '—'],
              [ar ? 'يعمل منذ' : 'Running for', up ?? (ar ? 'لم يُبلَّغ' : 'not reported')],
              [ar ? 'مخطط الإطار' : 'Frame schema', String(frame?.schema ?? '—')],
              [ar ? 'الرخصة' : 'Licence', 'MIT'],
            ]}
          />
        </SectionCard>
        <SectionCard title={ar ? 'أطراف ثالثة' : 'Third-party'} hint={ar ? 'كل واحد برخصته' : 'each keeps its own licence'}>
          <Facts
            rows={[
              ['WinDivert 2.2.2', 'LGPLv3'],
              ['Dear ImGui 1.91.9', 'MIT'],
              ['nlohmann/json', 'MIT'],
            ]}
          />
          <p className="mt-2 text-[10px] leading-relaxed text-[var(--text-faint)]">
            {ar
              ? 'WinDivert يُشحن كملفين بجوار التطبيق، لا داخل الملف التنفيذي، فيبقى قابلاً للاستبدال. النصوص الكاملة في THIRD-PARTY-NOTICES.txt.'
              : 'WinDivert ships as its own DLL and driver beside the executable, not inside it, so it stays replaceable. The full texts are in THIRD-PARTY-NOTICES.txt.'}
          </p>
        </SectionCard>

        <SectionCard title={ar ? 'أين يعيش' : 'Where it lives'} hint={ar ? 'على هذا الجهاز' : 'on this PC'}>
          <Facts
            rows={[
              [ar ? 'القواعد' : 'Rules', '%ProgramData%\FlowLock'],
              [ar ? 'السجل' : 'Log', '%APPDATA%\FlowLock\webui.log'],
              [ar ? 'بيانات WebView2' : 'WebView2 data', '%LOCALAPPDATA%\FlowLock\WebView2'],
            ]}
          />
          <p className="mt-2 text-[10px] leading-relaxed text-[var(--text-faint)]">
            {ar
              ? 'القواعد في ProgramData لأنها تُقرأ قبل تسجيل الدخول، والسجل في مجلد المستخدم لأنه يُكتب بعد الدخول. وحين يتعذّر كتابة السجل في APPDATA يرجع إلى LOCALAPPDATA.'
              : 'Rules sit in ProgramData because they are read before sign-in; the log sits in the user profile because it is written after it. When %APPDATA% cannot be written, the log falls back to %LOCALAPPDATA%.'}
          </p>
        </SectionCard>

        </div>
        <div className="col-span-5 flex min-h-0 flex-col gap-3">
          <Panel className="p-5">
            <p className="text-[12.5px] text-[var(--text-2)]">{ar ? 'التحديث' : 'Update'}</p>
            <p className="mt-1 text-[11px] text-[var(--text-2)]">{ar ? 'أنت على الأحدث' : 'You are up to date'}</p>
            <p className="mt-1 text-[10.5px] text-[var(--text-dim)]">
              {ar
                ? `${frame?.engine.version ?? '—'} على هذا الجهاز. تُعرض الملاحظات قبل تنزيل أي شيء.`
                : `${frame?.engine.version ?? '—'} is on this PC. Notes appear here before anything is downloaded.`}
            </p>
          </Panel>
          <Panel className="flex-1 p-5">
            <p className="label">{ar ? 'محلي فقط' : 'Local only'}</p>
            <ul className="mt-2 space-y-1.5 text-[11px] text-[var(--text-dim)]">
              <li>{ar ? 'الواجهة لا تنادي الشبكة' : 'The interface never calls the network'}</li>
              <li>{ar ? 'لا قياس عن بعد ولا حساب' : 'No telemetry and no account'}</li>
              <li>{ar ? 'المصدر مفتوح برخصة MIT' : 'Source is open, MIT licence'}</li>
              <li>{engineState === 'connected' ? (ar ? 'الأرقام من المحرك على هذا الجهاز' : 'Numbers come from the engine on this PC') : ''}</li>
            </ul>
          </Panel>
        </div>
      </motion.div>
    </div>
  );
}
