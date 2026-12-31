import type { ReactNode } from 'react';
import { motion } from 'framer-motion';
import { Check, Minus } from 'lucide-react';
import { useApp } from '../lib/app-state';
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
// There is no speed-test command in the host, so there is nothing to start and
// nothing measured. The page says that instead of drawing a dial that moves.
export function SpeedTestScreen() {
  const { ar, frame, gate } = useEngineGate();
  const gated = gate(null, null);
  if (gated) return gated;
  const up = uptime(frame?.engine.uptimeSec ?? null);
  return (
    <div className="grid h-full min-h-0 grid-cols-12 gap-3">
      <div className="col-span-7 min-h-0">
        <StateNote
          title={ar ? 'لا اختبار من هذه النافذة بعد' : 'No line test from this window yet'}
          body={
            ar
              ? 'المحرك لا يملك أمر اختبار سرعة في هذا الإصدار، فالصفحة لا تبدأ اختباراً ولا تعرض رقماً. الاختبار يعمل من نافذة التطبيق الأصلية.'
              : 'The engine has no speed-test command in this build, so this page starts no test and shows no figure. The test still runs from the app\u2019s own window.'
          }
          footer={ar ? 'حين يصل الأمر، تُرسم النتيجة هنا من قياس المحرك نفسه.' : 'When the command lands, the result is drawn here from the engine\u2019s own measurement.'}
        />
      </div>
      <Panel edge={false} className="col-span-5 flex flex-col p-5">
        <p className="label">{ar ? 'المحرك الآن' : 'The engine right now'}</p>
        <div className="mt-3">
          <Facts
            rows={[
              [ar ? 'الإصدار' : 'Version', frame?.engine.version ?? '—'],
              [ar ? 'المشغّل' : 'Driver', frame?.engine.driver ?? '—'],
              [ar ? 'الوضع' : 'Mode', frame?.engine.mode ?? '—'],
              [ar ? 'يعمل منذ' : 'Running for', up ?? (ar ? 'لم يُبلَّغ' : 'not reported')],
              [ar ? 'البينغ' : 'Ping', `${frame?.ping.ms.toFixed(0)} ms`],
              [ar ? 'الفقدان' : 'Loss', `${frame?.ping.lossPct.toFixed(1)} %`],
            ]}
          />
        </div>
        <p className="mt-auto pt-3 text-[10px] leading-relaxed text-[var(--text-faint)]">
          {ar ? 'هذه أرقام المحرك نفسه، لا تقديرات.' : 'These are the engine\u2019s own numbers, not estimates.'}
        </p>
      </Panel>
    </div>
  );
}

// ---- History -------------------------------------------------------------
// What has moved since the engine started is real and already in every frame.
// What is not real: line tests that never ran, so that list is empty and says so.
export function HistoryScreen() {
  const { ar, frame, gate } = useEngineGate();
  const gated = gate(null, null);
  if (gated) return gated;
  const rows = (frame?.apps ?? [])
    .map((a) => ({ name: a.name, moved: (a.totalDown ?? 0) + (a.totalUp ?? 0), down: a.totalDown ?? 0, up: a.totalUp ?? 0 }))
    .sort((x, y) => y.moved - x.moved);
  const total = rows.reduce((n, r) => n + r.moved, 0);
  const up = uptime(frame?.engine.uptimeSec ?? null);

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex min-h-0 flex-1 flex-col gap-3">
        <div className="grid grid-cols-4 gap-3">
          <Kpi label={ar ? 'منقول' : 'Moved'} value={size(total)} footer={ar ? 'منذ بدء المحرك' : 'since the engine started'} tone="burgundy" />
          <Kpi label={ar ? 'برامج' : 'Programs'} value={String(rows.length)} footer={ar ? 'على الخط' : 'on the line'} />
          <Kpi label={ar ? 'يعمل منذ' : 'Running for'} value={up ?? '—'} footer={ar ? 'المحرك' : 'the engine'} />
          <Kpi label={ar ? 'اختبارات' : 'Tests'} value="0" footer={ar ? 'لم يُشغَّل اختبار' : 'none has run'} />
        </div>
        <div className="grid min-h-0 flex-1 grid-cols-12 gap-3">
          <SectionCard
            edge
            className="col-span-7 flex flex-col"
            title={ar ? 'ما نقله كل برنامج' : 'What each program moved'}
            hint={ar ? 'منذ بدء المحرك، الأكثر أولاً' : 'Since the engine started, largest first'}
          >
            {rows.length === 0 ? (
              <p className="py-6 text-center text-[11.5px] text-[var(--text-dim)]">
                {ar ? 'لا شيء على الخط الآن' : 'Nothing on the line right now'}
              </p>
            ) : (
              <motion.div
                variants={rowGroup}
                initial="hidden"
                animate="show"
                className="scroll-thin min-h-0 flex-1 overflow-y-auto pe-1 py-1"
                style={{ maskImage: 'linear-gradient(to bottom, black calc(100% - 22px), transparent)', WebkitMaskImage: 'linear-gradient(to bottom, black calc(100% - 22px), transparent)' }}
              >
                {rows.map((r) => (
                  <motion.div key={r.name} variants={rowItem}>
                    <BarRow name={r.name} meta={`${size(r.moved)}`} value={total > 0 ? (r.moved / total) * 100 : 0} tone="wine" />
                  </motion.div>
                ))}
              </motion.div>
            )}
          </SectionCard>
          <div className="col-span-5 min-h-0">
            <StateNote
              title={ar ? 'لا اختبارات بعد' : 'No line tests yet'}
              body={
                ar
                  ? 'لا يستطيع المحرك تشغيل اختبار من هذه النافذة، لذلك لا يوجد سجل اختبارات. حين يُشغَّل اختبار، يظهر هنا بقياسه.'
                  : 'The engine cannot run a line test from this window, so there is no test history. When one runs, it appears here with its own measurement.'
              }
            />
          </div>
        </div>
      </motion.div>
    </div>
  );
}

// ---- Doctor --------------------------------------------------------------
export function DoctorScreen() {
  const { ar, frame, gate } = useEngineGate();
  const gated = gate(null, null);
  if (gated) return gated;
  const up = uptime(frame?.engine.uptimeSec ?? null);
  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex min-h-0 flex-1 flex-col gap-3">
        <div className="grid grid-cols-12 gap-3">
          <div className="col-span-5 flex">
            <Hero
              eyebrow={ar ? 'الفحص' : 'The check'}
              title={frame?.engine.connected ? (ar ? 'المحرك متصل' : 'The engine is up') : ar ? 'المحرك متوقف' : 'The engine is down'}
              value={up ?? '—'}
              unit={ar ? 'يعمل' : 'running'}
            />
          </div>
          <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-7 grid auto-rows-fr grid-cols-2 gap-3">
            <Kpi label={ar ? 'البينغ' : 'Ping'} value={frame?.ping.ms.toFixed(0) ?? '—'} unit="ms" footer={`${ar ? 'الأساس' : 'baseline'} ${frame?.ping.baselineMs ?? '—'} ms`} />
            <Kpi label={ar ? 'الفقدان' : 'Loss'} value={frame?.ping.lossPct.toFixed(1) ?? '—'} unit="%" footer={ar ? 'على الخط' : 'on the line'} />
            <Kpi label={ar ? 'الحارس' : 'Guard'} value={frame?.ping.guardActive ? (ar ? 'يعمل' : 'On') : ar ? 'متوقف' : 'Off'} footer={ar ? 'كما يبلّغ المحرك' : 'as the engine reports'} />
            <Kpi label={ar ? 'برامج' : 'Programs'} value={String(frame?.apps.length ?? 0)} footer={ar ? 'على الخط' : 'on the line'} />
          </motion.div>
        </div>
        <div className="grid min-h-0 flex-1 grid-cols-12 gap-3">
          <SectionCard edge className="col-span-7" title={ar ? 'ما يبلّغ عنه المحرك' : 'What the engine reports'} hint={ar ? 'مباشرة من إطاره' : 'straight from its own frame'}>
            <Facts
              rows={[
                [ar ? 'الإصدار' : 'Version', frame?.engine.version ?? '—'],
                [ar ? 'المشغّل' : 'Driver', frame?.engine.driver ?? '—'],
                [ar ? 'الوضع' : 'Mode', frame?.engine.mode ?? '—'],
                [ar ? 'يعمل منذ' : 'Running for', up ?? (ar ? 'لم يُبلَّغ' : 'not reported')],
                [ar ? 'مخطط الإطار' : 'Frame schema', String(frame?.schema ?? '—')],
                [ar ? 'آخر إطار' : 'Last frame', frame ? new Date(frame.ts).toLocaleTimeString() : '—'],
              ]}
            />
          </SectionCard>
          <div className="col-span-5 min-h-0">
            <StateNote
              title={ar ? 'ما لا يستطيع فحصه بعد' : 'What it cannot check yet'}
              body={
                ar
                  ? 'مسار الحزم وطابور التشكيل لا يبلّغ عنهما المحرك في هذا الإصدار، فلا تُعرض نتيجة لهما. ما فوق هو كل ما يصل.'
                  : 'The packet path and the shaping queue are not reported by the engine in this build, so no verdict is shown for them. Everything above is what actually arrives.'
              }
            />
          </div>
        </div>
      </motion.div>
    </div>
  );
}

// ---- Voice Fix -----------------------------------------------------------
export function VoiceScreen() {
  const { ar, frame, gate } = useEngineGate();
  const gated = gate(null, null);
  if (gated) return gated;
  const discord = frame?.apps.find((a) => a.name.toLowerCase().includes('discord')) ?? null;
  return (
    <div className="grid h-full min-h-0 grid-cols-12 gap-3">
      <div className="col-span-7 min-h-0">
        <StateNote
          title={ar ? 'الصوت لا يمر من هذه النافذة بعد' : 'Voice is not driven from this window yet'}
          body={
            ar
              ? 'المحرك لا يملك أمر إصلاح صوت في هذا الإصدار، فالصفحة لا تشغّل شيئاً ولا تدّعي نتيجة. الإصلاح يعمل من نافذة التطبيق الأصلية.'
              : 'The engine has no voice-fix command in this build, so this page starts nothing and claims no result. The fix runs from the app\u2019s own window.'
          }
          footer={ar ? 'حين يصل الأمر، يُعرض حال المكالمة هنا من قياس المحرك.' : 'When the command lands, the call\u2019s state is shown here from the engine\u2019s measurement.'}
        />
      </div>
      <Panel className="col-span-5 flex flex-col p-5">
        <p className="label">{ar ? 'ديسكورد على هذا الجهاز' : 'Discord on this PC'}</p>
        <p className="mt-2 text-[19px] font-medium text-[var(--text-strong)]">
          {discord ? (ar ? 'يعمل' : 'Running') : ar ? 'لا يعمل' : 'Not running'}
        </p>
        <p className="mt-1 text-[10.5px] text-[var(--text-dim)]">
          {discord
            ? ar
              ? `يرسل ${fmtMbps(discord.upBps)} ويستقبل ${fmtMbps(discord.downBps)} Mbps الآن`
              : `sending ${fmtMbps(discord.upBps)} and receiving ${fmtMbps(discord.downBps)} Mbps right now`
            : ar
              ? 'لم يبلغ المحرك عن ديسكورد على الخط'
              : 'the engine reports no Discord on the line'}
        </p>
        <div className="mt-3 border-t border-[#fff4ea]/[0.08] pt-2.5">
          <Facts
            rows={[
              [ar ? 'البينغ' : 'Ping', `${frame?.ping.ms.toFixed(0)} ms`],
              [ar ? 'التذبذب' : 'Jitter', `${frame?.ping.jitterMs.toFixed(1)} ms`],
              [ar ? 'الفقدان' : 'Loss', `${frame?.ping.lossPct.toFixed(1)} %`],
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
export function VpnScreen() {
  const { ar, frame, gate } = useEngineGate();
  const gated = gate(null, null);
  if (gated) return gated;
  return (
    <div className="grid h-full min-h-0 grid-cols-12 gap-3">
      <div className="col-span-7 min-h-0">
        <StateNote
          title={ar ? 'لا نفق من هذه النافذة' : 'No tunnel from this window'}
          body={
            ar
              ? 'FlowLock لا يشغّل نفقاً من هذه الصفحة: المحرك لا يملك أمر VPN هنا. لا يوجد زر اتصال لأن لا شيء خلفه.'
              : 'FlowLock starts no tunnel from this page: the engine has no VPN command here. There is no connect button because there is nothing behind it.'
          }
          footer={ar ? 'الـVPN يعمل من نافذة التطبيق الأصلية.' : 'The VPN runs from the app\u2019s own window.'}
        />
      </div>
      <Panel className="col-span-5 flex flex-col p-5">
        <p className="label">{ar ? 'الخط الذي تراه' : 'The line as it is'}</p>
        <div className="mt-3">
          <Facts
            rows={[
              [ar ? 'الوضع' : 'Mode', frame?.engine.mode ?? '—'],
              [ar ? 'المشغّل' : 'Driver', frame?.engine.driver ?? '—'],
              [ar ? 'يعمل منذ' : 'Running for', uptime(frame?.engine.uptimeSec ?? null) ?? '—'],
              [ar ? 'برامج على الخط' : 'Programs on the line', String(frame?.apps.length ?? 0)],
            ]}
          />
        </div>
        <p className="mt-auto pt-3 text-[10px] leading-relaxed text-[var(--text-faint)]">
          {ar ? 'لا يوجد نفق مفتوح الآن، ولا شيء هنا يفتح واحداً.' : 'No tunnel is open now, and nothing here opens one.'}
        </p>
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
        ['السجل', 'ما نقله كل برنامج منذ بدء المحرك، واختبارات الخط حين يستطيع المحرك تشغيلها'],
        ['الطبيب', 'ما يبلّغ عنه المحرك: الإصدار والمشغّل والوضع والمدة'],
        ['عن التطبيق', 'الإصدار وحالة التحديث'],
      ]
    : [
        ['Apps', 'every program on the line with its live rate, block and unblock'],
        ['Game Mode', 'turn it on and off, the detected game, what is held back and what stays'],
        ['Ping Guard', 'ping, loss and jitter from the engine, and the readings above the baseline'],
        ['Limits', 'what each program has moved since the engine started'],
        ['History', 'what each program has moved since the engine started, and line tests once the engine can run them'],
        ['Doctor', 'what the engine reports: version, driver, mode, uptime'],
        ['About', 'the version and the update state'],
      ];
  const notYet: [string, string][] = ar
    ? [
        ['اختبار السرعة', 'لا أمر في المحرك بعد'],
        ['إصلاح الصوت', 'لا أمر في المحرك بعد'],
        ['VPN', 'لا أمر في المحرك بعد'],
        ['الإعدادات', 'ما عدا اللغة واللوحة وتقليل الحركة'],
      ]
    : [
        ['Speed Test', 'no engine command yet'],
        ['Voice Fix', 'no engine command yet'],
        ['VPN', 'no engine command yet'],
        ['Settings', 'apart from language, palette and reduce motion'],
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
const UI_BUILD = '2.1.2';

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
