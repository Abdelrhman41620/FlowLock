import { motion } from 'framer-motion';
import { Activity, Check, Gamepad2, Gauge, Globe, History, ListFilter, Mic, MonitorPlay, RefreshCw, Server, ShieldCheck, SlidersHorizontal, Stethoscope, Wifi } from 'lucide-react';
import { useApp } from '../lib/app-state';
import { fmtAgo } from '../lib/format';
import { heroGroup, heroItem, rowGroup, rowItem, secondaryGroup } from '../lib/motion';
import { Bars, ClientCard, Hero, Kpi, Panel, Ring, SectionCard } from '../components/ui/Templates';
import AnimatedNumber from '../components/ui/AnimatedNumber';

export function SpeedTestScreen() {
  const { settings, snapshot } = useApp();
  const ar = settings.lang === 'ar';
  const steps = [ar ? 'البينغ' : 'Ping', ar ? 'التنزيل' : 'Download', ar ? 'الرفع' : 'Upload', ar ? 'النتيجة' : 'Results'];

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid grid-cols-12 gap-3">
        <div className="col-span-7">
          <Hero eyebrow={ar ? 'هذا الجهاز' : 'This PC'} title={ar ? 'اختبار السرعة' : 'Speed Test'} buttons={[{ label: ar ? 'ابدأ الاختبار' : 'Start test', primary: true }, { label: ar ? 'الراوتر' : 'Router' }]}>
            <div className="mt-4 flex items-center gap-5">
              <Ring value={100} size={124} tone="light" label={ar ? 'النتيجة' : 'done'} />
              <ol className="space-y-1.5">
                {steps.map((s, i) => (
                  <li key={s} className="flex items-center gap-2 text-[11.5px] text-[var(--accent-ink)]">
                    <span className="grid h-4 w-4 place-items-center rounded-full border border-[color-mix(in_srgb,var(--accent-ink)_40%,transparent)] text-[9px]">
                      {i < 3 ? <Check className="h-2.5 w-2.5" strokeWidth={3} /> : i + 1}
                    </span>
                    {s}
                  </li>
                ))}
              </ol>
            </div>
            <div className="mt-4 grid grid-cols-3 gap-3 border-t border-[color-mix(in_srgb,var(--accent-ink)_20%,transparent)] pt-3">
              {([
                [ar ? 'التنزيل' : 'Download', 486.2, 'Mbps', 1],
                [ar ? 'الرفع' : 'Upload', 42.7, 'Mbps', 1],
                [ar ? 'البينغ' : 'Ping', 12, 'ms', 0],
              ] as [string, number, string, number][]).map(([l, v, u, dp]) => (
                <div key={l}>
                  <p className="num text-[17px] font-semibold text-[var(--accent-ink-strong)]">
                    <AnimatedNumber value={v} fromZero format={(n) => n.toFixed(dp)} />
                  </p>
                  <p className="text-[9.5px] uppercase tracking-wider text-[color-mix(in_srgb,var(--accent-ink)_80%,transparent)]">{u}</p>
                  <p className="mt-0.5 text-[10px] text-[color-mix(in_srgb,var(--accent-ink)_70%,transparent)]">{l}</p>
                </div>
              ))}
            </div>
          </Hero>
        </div>

        <SectionCard className="col-span-5" title={ar ? 'الاختبارات السابقة' : 'Previous runs'} hint={ar ? 'آخر سبعة' : 'The last seven'}>
          <motion.div variants={rowGroup} initial="hidden" animate="show" className="divide-y divide-[#fff4ea]/[0.06]">
            {snapshot.speedTest.history.slice(0, 7).map((run) => (
              <motion.div key={run.id} variants={rowItem} className="flex items-center justify-between gap-2 py-2 text-[11px]">
                <span className="text-[var(--text-dim)]">{fmtAgo(run.at)}</span>
                <span className="flex items-center gap-1 text-[var(--text-dim)]">
                  {run.target === 'pc' ? <Gauge className="h-3 w-3" /> : <Wifi className="h-3 w-3" />}
                  {run.target === 'pc' ? (ar ? 'الجهاز' : 'PC') : ar ? 'الراوتر' : 'Router'}
                </span>
                <span className="num text-[var(--text-2)]">{run.downMbps.toFixed(0)}</span>
                <span className="num text-[var(--text-dim)]">{run.upMbps.toFixed(0)}</span>
                <span className="num text-[var(--text-dim)]">{run.pingMs.toFixed(0)} ms</span>
              </motion.div>
            ))}
          </motion.div>
        </SectionCard>

        <Panel className="col-span-7 p-5">
          <p className="label">{ar ? 'الجهاز مقابل الخط' : 'This PC against the line'}</p>
          {[
            { l: ar ? 'تنزيل' : 'Download', v: 486.2, cap: 500 },
            { l: ar ? 'رفع' : 'Upload', v: 42.7, cap: 50 },
          ].map((r) => (
            <div key={r.l} className="mt-3">
              <div className="flex items-baseline justify-between text-[11px]">
                <span className="text-[var(--text-2)]">{r.l}</span>
                <span className="num text-[var(--text-dim)]">
                  <AnimatedNumber value={r.v} fromZero format={(n) => n.toFixed(1)} /> / {r.cap} Mbps
                </span>
              </div>
              <div className="mt-1.5 h-1.5 overflow-hidden rounded-full bg-[#fff4ea]/[0.08]">
                <div className="h-full rounded-full bg-[color-mix(in_srgb,var(--accent)_75%,transparent)]" style={{ width: `${(r.v / r.cap) * 100}%` }} />
              </div>
            </div>
          ))}
          <p className="mt-3 border-t border-[#fff4ea]/[0.08] pt-2 text-[10.5px] text-[var(--text-dim)]">
            {ar ? 'الخط 500/50، وهذا ما وصل إليه الجهاز منه.' : 'The line is 500/50. This is the part of it this PC reaches.'}
          </p>
        </Panel>
        <Panel className="col-span-5 p-5">
          <p className="label">{ar ? 'آخر اختبار للراوتر' : 'The last router run'}</p>
          <div className="mt-2 flex items-baseline gap-2">
            <span className="num text-[26px] font-semibold leading-none text-[var(--text-strong)]">
              <AnimatedNumber value={921} fromZero />
            </span>
            <span className="text-[10.5px] text-[var(--text-dim)]">Mbps</span>
          </div>
          <p className="mt-1.5 text-[10.5px] text-[var(--text-dim)]">{ar ? '٣ ساعات مضت · ٩١٨ رفع · ١ مللي' : '3 hours ago · 918 up · 1 ms'}</p>
          <p className="mt-2 border-t border-[#fff4ea]/[0.08] pt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
            {ar ? 'الراوتر ليس الحد هنا.' : 'The router is not the limit here.'}
          </p>
        </Panel>
      </motion.div>
    </div>
  );
}

export function HistoryScreen() {
  const { settings, snapshot } = useApp();
  const ar = settings.lang === 'ar';
  const days = [42, 61, 38, 74, 55, 83, 47, 66, 52, 71, 44, 59];

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid min-h-0 auto-rows-fr grid-cols-12 gap-3">
        <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-12 grid grid-cols-4 gap-3">
          <Kpi label={ar ? 'هذا الشهر' : 'This month'} value="310" unit="GB" footer={ar ? 'مستخدم' : 'used'} tone="burgundy" />
          <Kpi label={ar ? 'اليوم' : 'Today'} value="12.4" unit="GB" footer={ar ? 'حتى الآن' : 'so far'} />
          <Kpi label={ar ? 'اختبارات' : 'Runs'} value="7" footer={ar ? 'آخر ٣ أيام' : 'last 3 days'} />
          <Kpi label={ar ? 'متوسط البينغ' : 'Average ping'} value="27" unit="ms" footer={ar ? 'كل الجلسات' : 'all sessions'} />
        </motion.div>

        <Panel className="col-span-12 p-5">
          <div className="flex items-start justify-between">
            <div>
              <h3 className="text-[12.5px] font-medium text-[var(--text-strong)]">{ar ? 'الاستخدام باليوم' : 'Usage by day'}</h3>
              <p className="mt-0.5 text-[10.5px] text-[var(--text-dim)]">{ar ? 'آخر ١٢ يوماً' : 'Last 12 days'}</p>
            </div>
            <div className="flex gap-1.5">
              {[ar ? 'استخدام' : 'Usage', ar ? 'بينغ' : 'Ping'].map((f, i) => (
                <button key={f} type="button" className={`h-7 rounded-lg border px-2.5 text-[10.5px] ${i === 0 ? 'border-[color-mix(in_srgb,var(--accent-line)_25%,transparent)] bg-[color-mix(in_srgb,var(--accent)_20%,transparent)] text-[var(--accent-ink)]' : 'border-[#fff4ea]/10 bg-[#fff4ea]/[0.04] text-[var(--text-dim)]'}`}>
                  {f}
                </button>
              ))}
            </div>
          </div>
          <div className="mt-4">
            <Bars values={days} labels={days.map((_, i) => `${i + 1}`)} />
          </div>
        </Panel>

        <SectionCard className="col-span-12" title={ar ? 'الاختبارات' : 'Runs'} hint={ar ? 'كل اختبار مسجّل' : 'Every recorded run'}>
          <div className="divide-y divide-[#fff4ea]/[0.06]">
            {snapshot.speedTest.history.slice(0, 5).map((r) => (
              <div key={r.id} className="flex items-center justify-between gap-3 py-2 text-[11.5px]">
                <span className="text-[var(--text-dim)]">{fmtAgo(r.at)}</span>
                <span className="text-[var(--text-dim)]">{r.server}</span>
                <span className="num text-[var(--text-2)]">{r.downMbps.toFixed(1)} Mbps</span>
                <span className="num text-[var(--text-dim)]">{r.upMbps.toFixed(1)} Mbps</span>
                <span className="num text-[var(--text-dim)]">{r.pingMs} ms</span>
              </div>
            ))}
          </div>
        </SectionCard>
      </motion.div>
    </div>
  );
}

export function DoctorScreen() {
  const { settings } = useApp();
  const ar = settings.lang === 'ar';
  const cards = [
    { t: ar ? 'مشاكل' : 'Issues', n: 0, d: ar ? 'لا شيء يمنع اللعب' : 'Nothing is in the way', tone: 'text-[var(--ok)]', icon: ShieldCheck,
      items: ar ? ['المشغّل محمّل', 'لا تعارض مع Vanguard', 'لا حزم مفقودة في الاختبار'] : ['Driver loaded', 'No Vanguard conflict', 'No loss in the check'] },
    { t: ar ? 'تحذيرات' : 'Warnings', n: 2, d: ar ? 'الراوتر يفقد حزماً' : 'The router drops packets', tone: 'text-[#f0c48a]', icon: Stethoscope,
      items: ar ? ['فقدان 0.4% عند الراوتر', 'تذبذب 3.1 مللي ثانية'] : ['0.4% loss at the router', 'Jitter 3.1 ms'] },
    { t: ar ? 'سليم' : 'Passed', n: 9, d: ar ? 'المشغّل والمسار' : 'Driver and path', tone: 'text-[#a8d8ff]', icon: Check,
      items: ar ? ['البينغ 27 مللي', 'الخط 500/50', 'لا تطبيقات محجوبة'] : ['Ping 27 ms', 'Line 500/50', 'No apps blocked'] },
  ];
  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="flex min-h-full flex-col gap-3">
        <Panel className="p-5">
          <p className="label">{ar ? 'الخلاصة' : 'In short'}</p>
          <p className="mt-2 text-[15px] text-[var(--text-strong)]">
            {ar ? 'الاتصال سليم. الراوتر هو من يفقد الحزم، لا التطبيق.' : 'The connection is healthy. The router is dropping packets, not the app.'}
          </p>
          <p className="mt-1 text-[11px] text-[var(--text-dim)]">
            {ar ? 'الفحص استغرق ٢ ثانية وغطّى المشغّل والمسار والبينغ.' : 'The check took 2 s and covered the driver, the path and ping.'}
          </p>
        </Panel>
        <div className="grid grid-cols-3 gap-3">
          {cards.map((c) => (
            <Panel key={c.t} className="p-5">
              <div className="flex items-center justify-between">
                <p className="text-[12px] text-[var(--text-2)]">{c.t}</p>
                <c.icon className={`h-4 w-4 ${c.tone}`} />
              </div>
              <p className="num mt-3 text-[30px] font-semibold leading-none text-[var(--text-strong)]">{c.n}</p>
              <p className="mt-2 text-[10.5px] text-[var(--text-dim)]">{c.d}</p>
              <ul className="mt-3 space-y-1.5 border-t border-[#fff4ea]/[0.08] pt-2.5">
                {c.items.map((it) => (
                  <li key={it} className="flex items-start gap-1.5 text-[10.5px] text-[var(--text-dim)]">
                    <span className="mt-[5px] h-1 w-1 shrink-0 rounded-full bg-[#fff4ea]/30" />
                    {it}
                  </li>
                ))}
              </ul>
            </Panel>
          ))}
        </div>

        <div className="grid grid-cols-12 gap-3">
          <Panel className="col-span-7 p-5">
            <p className="label">{ar ? 'ما فحصه' : 'What the check covered'}</p>
            <ul className="mt-2 grid grid-cols-2 gap-x-4">
              {(ar
                ? ['المشغّل محمّل', 'المسار إلى الراوتر', 'فقدان الحزم', 'التذبذب', 'أسماء النطاقات', 'منفذ اللعبة']
                : ['Driver loaded', 'Path to the router', 'Packet loss', 'Jitter', 'DNS answers', 'Game port open']
              ).map((it) => (
                <li key={it} className="flex items-center gap-1.5 py-1 text-[10.5px] text-[var(--text-dim)]">
                  <Check className="h-3 w-3 shrink-0 text-[var(--ok)]" strokeWidth={3} />
                  {it}
                </li>
              ))}
            </ul>
            <p className="mt-2 border-t border-[#fff4ea]/[0.08] pt-2 text-[10px] leading-relaxed text-[var(--text-faint)]">
              {ar ? 'ستة فحوص، كلها على هذا الجهاز. لا يُرفع شيء.' : 'Six checks, all on this PC. Nothing is uploaded.'}
            </p>
          </Panel>
          <Panel className="col-span-5 p-5">
            <p className="label">{ar ? 'ما تفعله الآن' : 'What to do next'}</p>
            <ol className="mt-2 space-y-1.5">
              {(ar
                ? ['أعد تشغيل الراوتر حين لا يلعب أحد', 'شغّل الفحص مرة أخرى بعد عشر دقائق', 'التطبيق لا يستطيع إصلاح جهة الراوتر']
                : ['Restart the router when nobody is playing', 'Run the check again in ten minutes', 'The app cannot fix the router side']
              ).map((it, i) => (
                <li key={it} className="flex items-start gap-2 text-[10.5px] text-[var(--text-dim)]">
                  <span className="grid h-4 w-4 shrink-0 place-items-center rounded-full border border-[#fff4ea]/20 text-[9px] text-[var(--text-2)]">{i + 1}</span>
                  {it}
                </li>
              ))}
            </ol>
            <button
              type="button"
              className="mt-3 flex h-8 items-center gap-2 rounded-lg border border-[color-mix(in_srgb,var(--accent-line)_25%,transparent)] bg-[color-mix(in_srgb,var(--accent)_22%,transparent)] px-3 text-[11.5px] font-medium text-[var(--text-strong)]"
            >
              <RefreshCw className="h-3.5 w-3.5" />
              {ar ? 'أعد الفحص' : 'Run check again'}
            </button>
            <p className="mt-1.5 text-[10px] text-[var(--text-faint)]">{ar ? 'يستغرق نحو ثانيتين.' : 'Takes about two seconds.'}</p>
          </Panel>
        </div>
      </motion.div>
    </div>
  );
}

export function VoiceScreen() {
  const { settings } = useApp();
  const ar = settings.lang === 'ar';
  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid grid-cols-12 gap-3">
        <div className="col-span-8">
          <Hero
            eyebrow="Discord"
            title={ar ? 'الصوت متصل ونظيف' : 'Voice connected, clean'}
            value="0.4"
            unit={ar ? '% فقدان' : '% loss'}
            ring={100 - 0.4}
            ringLabel={ar ? 'نظيف' : 'clean'}
            buttons={[{ label: ar ? 'أصلح الآن' : 'Fix now', primary: true }, { label: ar ? 'الحالة' : 'Status' }]}
          />
        </div>
        <Panel className="col-span-4 p-5">
          <p className="label">{ar ? 'القناة' : 'Route'}</p>
          <p className="mt-2 text-[13px] text-[var(--text-2)]">{ar ? 'ديسكورد عبر UDP' : 'Discord over UDP'}</p>
          <p className="mt-1 text-[10.5px] text-[var(--text-dim)]">{ar ? 'أولوية الصوت محفوظة أثناء اللعب' : 'Voice priority held during play'}</p>
          <div className="mt-3 flex items-center gap-2 text-[10.5px] text-[var(--ok)]">
            <Mic className="h-3.5 w-3.5" /> {ar ? 'يعمل' : 'Running'}
          </div>
        </Panel>
        <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-12 grid grid-cols-4 gap-3">
          <Kpi label={ar ? 'التذبذب' : 'Jitter'} value="3.1" unit="ms" tone="burgundy" footer={ar ? 'حد ٣٠' : 'cap 30'} />
          <Kpi label={ar ? 'الفقدان' : 'Loss'} value="0.4" unit="%" footer={ar ? 'نظيف' : 'clean'} />
          <Kpi label={ar ? 'البينغ' : 'Ping'} value="27" unit="ms" />
          <Kpi label={ar ? 'إعادة التوجيه' : 'Reroutes'} value="0" footer={ar ? 'لا حاجة' : 'none needed'} />
        </motion.div>

        <Panel className="col-span-7 p-5">
          <p className="label">{ar ? 'ما يفعله أصلح الآن' : 'What Fix now does'}</p>
          <ol className="mt-2 space-y-1.5">
            {(ar
              ? ['يرفع صوت ديسكورد فوق التنزيلات', 'يقيّد التذبذب عند ٣٠ مللي', 'يعيد التوجيه لو تجاوز الفقدان ١٪']
              : ['Puts Discord voice above downloads', 'Holds jitter under 30 ms', 'Reroutes if loss passes 1%']
            ).map((it, i) => (
              <li key={it} className="flex items-start gap-2 text-[10.5px] text-[var(--text-dim)]">
                <span className="grid h-4 w-4 shrink-0 place-items-center rounded-full border border-[#fff4ea]/20 text-[9px] text-[var(--text-2)]">{i + 1}</span>
                {it}
              </li>
            ))}
          </ol>
        </Panel>
        <Panel className="col-span-5 p-5">
          <p className="label">{ar ? 'هذه الجلسة' : 'This session'}</p>
          <div className="mt-2 space-y-0 text-[11px]">
            {(ar
              ? [['سقف التذبذب', '٣٠ مللي — محفوظ'], ['حد الفقدان', '١٪ — ٠٫٤ نظيف'], ['إعادة التوجيه', '٠ — لا حاجة']]
              : [['Jitter cap', '30 ms — held'], ['Loss limit', '1% — clean at 0.4%'], ['Reroutes', '0 — none needed']]
            ).map(([k, v]) => (
              <div key={k} className="flex justify-between border-t border-[#fff4ea]/[0.06] py-2 first:border-0">
                <span className="text-[var(--text-dim)]">{k}</span>
                <span className="text-[var(--text-2)]">{v}</span>
              </div>
            ))}
          </div>
        </Panel>
      </motion.div>
    </div>
  );
}

export function VpnScreen() {
  const { settings } = useApp();
  const ar = settings.lang === 'ar';
  const servers = [
    { name: ar ? 'ألمانيا' : 'Germany', ping: '38 ms', load: '31%' },
    { name: ar ? 'هولندا' : 'Netherlands', ping: '44 ms', load: '52%' },
    { name: ar ? 'فرنسا' : 'France', ping: '49 ms', load: '18%' },
    { name: ar ? 'تركيا' : 'Türkiye', ping: '61 ms', load: '64%' },
    { name: ar ? 'إسبانيا' : 'Spain', ping: '66 ms', load: '22%' },
    { name: ar ? 'بولندا' : 'Poland', ping: '71 ms', load: '47%' },
    { name: ar ? 'السويد' : 'Sweden', ping: '78 ms', load: '35%' },
    { name: ar ? 'رومانيا' : 'Romania', ping: '84 ms', load: '29%' },
  ];
  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid grid-cols-12 gap-3">
        <div className="col-span-8">
          <Hero
            eyebrow={ar ? 'الحالة' : 'Status'}
            title={ar ? 'غير متصل — الاتصال العادي يعمل' : 'Not connected — the normal line is in use'}
            buttons={[{ label: ar ? 'اتصل' : 'Connect', primary: true }, { label: ar ? 'اختر دولة' : 'Pick a country' }]}
          >
            <p className="mt-3 text-[10.5px] text-[color-mix(in_srgb,var(--accent-ink)_80%,transparent)]">
              {ar ? 'لا يوجد قاطع: لو فشل النفق تعود الوصلة العادية فوراً.' : 'No kill switch: if the tunnel fails, the normal line comes straight back.'}
            </p>
          </Hero>
        </div>
        <Panel className="col-span-4 p-5">
          <p className="label">{ar ? 'النفق' : 'Tunnel'}</p>
          <p className="mt-2 text-[13px] text-[var(--text-2)]">OpenVPN · TCP 443</p>
          <p className="mt-1 text-[10.5px] text-[var(--text-dim)]">{ar ? 'مصادر VPNGate' : 'VPNGate sources'}</p>
          <div className="mt-3 flex items-center gap-2 text-[10.5px] text-[var(--text-dim)]">
            <Globe className="h-3.5 w-3.5" /> {ar ? '٣١ خادماً' : '31 servers'}
          </div>
        </Panel>
        <motion.div variants={secondaryGroup} initial="hidden" animate="show" className="col-span-12 grid grid-cols-4 gap-3">
          {servers.map((s) => (
            <ClientCard key={s.name} icon={<Globe className="h-4 w-4" />} name={s.name} secondary={`${ar ? 'حمل' : 'load'} ${s.load}`} primary={s.ping} />
          ))}
        </motion.div>

        <Panel className="col-span-7 p-5">
          <p className="label">{ar ? 'لو فشل النفق' : 'If the tunnel fails'}</p>
          <ul className="mt-2 space-y-1.5">
            {(ar
              ? ['لا قاطع، الوصلة العادية تعود فوراً', 'لا تغيير في إعدادات الشبكة', 'ديسكورد والصوت لا ينقطعان']
              : ['No kill switch: the normal line comes straight back', 'No network settings are changed', 'Discord and voice do not drop']
            ).map((it) => (
              <li key={it} className="flex items-start gap-1.5 text-[10.5px] text-[var(--text-dim)]">
                <span className="mt-[5px] h-1 w-1 shrink-0 rounded-full bg-[#fff4ea]/30" />
                {it}
              </li>
            ))}
          </ul>
        </Panel>
        <Panel className="col-span-5 p-5">
          <p className="label">{ar ? 'كيف يُختار' : 'How it picks'}</p>
          <p className="mt-2 text-[11.5px] leading-relaxed text-[var(--text-2)]">
            {ar ? 'أقل بينغ، بشرط أن يكون الحمل تحت ٥٠٪.' : 'Lowest ping, as long as the load is under 50%.'}
          </p>
          <p className="mt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
            {ar ? 'الخوادم من VPNGate، وتُقرأ عند الطلب فقط.' : 'Servers come from VPNGate and are read only when you ask.'}
          </p>
        </Panel>
      </motion.div>
    </div>
  );
}

export function FeaturesScreen() {
  const { settings } = useApp();
  const ar = settings.lang === 'ar';
  const items = [
    { icon: SlidersHorizontal, t: ar ? 'حدود لكل تطبيق' : 'Per-app limits', d: ar ? 'تنزيل ورفع وحجب بضغطة' : 'down, up and block in one click', w: ar ? 'التطبيقات' : 'Apps' },
    { icon: Gamepad2, t: ar ? 'وضع اللعب' : 'Game Mode', d: ar ? 'اللعبة وديسكورد فقط' : 'the game and Discord only', w: ar ? 'وضع اللعب' : 'Game mode' },
    { icon: ShieldCheck, t: ar ? 'حماية البينغ' : 'Ping Guard', d: ar ? 'يبطئ الخلفية عند الارتفاع' : 'slows the background on a spike', w: ar ? 'حماية البينغ' : 'Ping Guard' },
    { icon: Gauge, t: ar ? 'الحصص' : 'Quotas', d: ar ? 'ميزانية لكل تطبيق وللجهاز' : 'a budget per app, and one for the machine', w: ar ? 'الحدود' : 'Limits' },
    { icon: ListFilter, t: ar ? 'المرشّحات' : 'Filters', d: ar ? 'قواعد بالترتيب، الأولى تفوز' : 'rules in priority order, first match wins', w: ar ? 'الحدود' : 'Limits' },
    { icon: Activity, t: ar ? 'اختبار السرعة' : 'Speed Test', d: ar ? 'الجهاز والراوتر، مقيساً هنا' : 'this PC and the router, measured here', w: ar ? 'اختبار السرعة' : 'Speed Test' },
    { icon: History, t: ar ? 'السجل' : 'History', d: ar ? '٩٠ يوماً من الاستخدام' : '90 days of usage and every run', w: ar ? 'السجل' : 'History' },
    { icon: Stethoscope, t: ar ? 'الطبيب' : 'Doctor', d: ar ? 'يشرح المشكلة ببساطة' : 'explains the problem plainly', w: ar ? 'الطبيب' : 'Doctor' },
    { icon: Mic, t: ar ? 'إصلاح الصوت' : 'Voice Fix', d: ar ? 'صوت نظيف في فالورانت' : 'clean voice in VALORANT', w: ar ? 'إصلاح الصوت' : 'Voice Fix' },
    { icon: Globe, t: ar ? 'VPN' : 'VPN', d: ar ? 'دولة بضغطة، بلا قاطع' : 'a country in one click, no kill switch', w: ar ? 'VPN' : 'VPN' },
    { icon: MonitorPlay, t: ar ? 'الطبقة العلوية' : 'Overlay', d: ar ? 'إطارات وبينغ فوق اللعبة' : 'FPS and ping over the game', w: ar ? 'الإعدادات' : 'Settings' },
    { icon: Server, t: ar ? 'وضع الخدمة' : 'Service mode', d: ar ? 'التشكيل يعمل والواجهة مغلقة' : 'shaping keeps running with the window closed', w: ar ? 'الإعدادات' : 'Settings' },
  ];
  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div
        variants={heroGroup}
        initial="hidden"
        animate="show"
        className="grid grid-cols-3 auto-rows-[150px] gap-4"
      >
        {items.map((f) => (
          <motion.div key={f.t} variants={heroItem} className="glass flex flex-col p-4">
            <div className="flex items-center gap-2">
              <span className="grid h-7 w-7 shrink-0 place-items-center rounded-lg border border-[#fff4ea]/[0.10] bg-[color-mix(in_srgb,var(--sunken)_60%,transparent)] text-[var(--accent-soft)]">
                <f.icon className="h-3.5 w-3.5" />
              </span>
              <p className="min-w-0 truncate text-[12.5px] text-[var(--text-2)]">{f.t}</p>
            </div>
            <p className="mt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">{f.d}</p>
            <p className="mt-auto text-[10px] text-[var(--text-faint)]">{f.w}</p>
          </motion.div>
        ))}
      </motion.div>
    </div>
  );
}

export function AboutScreen() {
  const { settings, snapshot } = useApp();
  const ar = settings.lang === 'ar';
  const mins = Math.round(snapshot.engine.uptimeSec / 60);
  const uptime = `${Math.floor(mins / 60)} h ${mins % 60} m`;

  const build = [
    [ar ? 'الإصدار' : 'Version', snapshot.engine.version],
    [ar ? 'مخطط المحرّك' : 'Engine schema', String(snapshot.schema)],
    [ar ? 'المشغّل' : 'Driver', snapshot.engine.driver],
    [ar ? 'الوضع' : 'Mode', snapshot.engine.mode === 'full' ? (ar ? 'كامل' : 'Full') : ar ? 'خفيف' : 'Light'],
    [ar ? 'مضى على التشغيل' : 'Running for', uptime],
    [ar ? 'الواجهة' : 'UI host', 'WebView2'],
    [ar ? 'الترخيص' : 'Licence', 'MIT'],
  ];

  const notes = ar
    ? [
        'اختبار السرعة يفتح على القرص الآن. كان يفتح على المسار الرسمي، وهو بلا قرص خاص به.',
        'المؤشر يتابع القياس أثناء تشغيله. كان يبقى على الصفر حتى تصل النتيجة.',
      ]
    : [
        'The Speed Test page opens on the dial now. It used to open on the official route, which has no dial of its own.',
        'The needle follows the measurement while it runs. It used to sit at zero for the whole run and jump when the result landed.',
      ];

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <div className="grid grid-cols-12 gap-3">
        <SectionCard className="col-span-5" title={ar ? 'البناء' : 'Build'} hint={ar ? 'هذا الجهاز' : 'This PC'}>
          <div className="space-y-0 text-[11.5px]">
            {build.map(([k, v]) => (
              <div key={k} className="flex justify-between border-t border-[#fff4ea]/[0.06] py-2 first:border-0">
                <span className="text-[var(--text-dim)]">{k}</span>
                <span className="text-[var(--text-2)]">{v}</span>
              </div>
            ))}
          </div>
        </SectionCard>

        <SectionCard className="col-span-7" title={ar ? 'ما تغيّر في 2.0.3' : 'What changed in 2.0.3'} hint={ar ? 'من ملاحظات الإصدار' : 'From the release notes'}>
          <ul className="space-y-2">
            {notes.map((n) => (
              <li key={n} className="flex items-start gap-2 text-[11px] leading-relaxed text-[var(--text-dim)]">
                <span className="mt-[6px] h-1 w-1 shrink-0 rounded-full bg-[color-mix(in_srgb,var(--accent)_75%,transparent)]" />
                {n}
              </li>
            ))}
          </ul>
        </SectionCard>

        <Panel className="col-span-5 p-5">
          <p className="text-[12.5px] text-[var(--text-2)]">{ar ? 'التحديث' : 'Update'}</p>
          <p className="mt-1 text-[11px] text-[var(--text-2)]">
            {snapshot.update.available
              ? `${ar ? 'جاهز' : 'Ready'}: v${snapshot.update.version}`
              : ar
                ? 'أنت على الأحدث'
                : 'You are up to date'}
          </p>
          <p className="mt-1 text-[10.5px] text-[var(--text-dim)]">
            {ar
              ? `على هذا الجهاز ${snapshot.engine.version}. تُعرض الملاحظات هنا قبل تنزيل أي شيء.`
              : `${snapshot.engine.version} is on this PC. Notes appear here before anything is downloaded.`}
          </p>
          <button
            type="button"
            className="mt-3 flex h-8 items-center rounded-lg border border-[color-mix(in_srgb,var(--accent-line)_25%,transparent)] bg-[color-mix(in_srgb,var(--accent)_20%,transparent)] px-3 text-[11.5px] text-[var(--accent-ink)]"
          >
            {ar ? 'تحقق من التحديثات' : 'Check for updates'}
          </button>
        </Panel>

        <Panel className="col-span-7 p-5">
          <p className="label">{ar ? 'محلي فقط' : 'Local only'}</p>
          <ul className="mt-2 space-y-1.5">
            {(ar
              ? ['الواجهة لا تتصل بالشبكة إطلاقاً', 'لا قياس عن بعد ولا حساب', 'المصدر مفتوح، رخصة MIT']
              : ['The interface never calls the network', 'No telemetry and no account', 'Source is open, MIT licence']
            ).map((it) => (
              <li key={it} className="flex items-start gap-1.5 text-[10.5px] text-[var(--text-dim)]">
                <span className="mt-[5px] h-1 w-1 shrink-0 rounded-full bg-[#fff4ea]/30" />
                {it}
              </li>
            ))}
          </ul>
        </Panel>

        <SectionCard className="col-span-7" title={ar ? 'مكوّنات خارجية' : 'Third-party'} hint={ar ? 'كل منها برخصته' : 'Each keeps its own licence'}>
          <div className="space-y-0 text-[11.5px]">
            {[
              ['WinDivert 2.2.2', 'LGPLv3'],
              ['Dear ImGui 1.91.9', 'MIT'],
              ['nlohmann/json', 'MIT'],
              ['WebView2', 'Microsoft'],
            ].map(([k, v]) => (
              <div key={k} className="flex justify-between border-t border-[#fff4ea]/[0.06] py-2 first:border-0">
                <span className="text-[var(--text-dim)]">{k}</span>
                <span className="text-[var(--text-2)]">{v}</span>
              </div>
            ))}
          </div>
        </SectionCard>

        <Panel className="col-span-5 p-5">
          <p className="label">{ar ? 'أين يعيش' : 'Where it lives'}</p>
          <div className="mt-2 space-y-1.5 text-[11px]">
            <p className="num text-[var(--text-2)]">%APPDATA%\FlowLock\config.json</p>
            <p className="num text-[10.5px] text-[var(--text-dim)]">C:\ProgramData\FlowLock\config.json</p>
          </div>
          <p className="mt-2 border-t border-[#fff4ea]/[0.08] pt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
            {ar ? 'الثاني هو ما يستخدمه المحرّك حين يعمل كخدمة، لأن LocalSystem له APPDATA مختلف.' : 'The second is what the engine uses when it runs as a service, because LocalSystem has a different APPDATA.'}
          </p>
        </Panel>
      </div>
    </div>
  );
}
