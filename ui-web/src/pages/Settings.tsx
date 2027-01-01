import { useState, type ReactNode } from 'react';
import { motion } from 'framer-motion';
import { Check, ExternalLink } from 'lucide-react';
import Toggle from '../components/ui/Toggle';
import { Panel, SectionCard } from '../components/ui/Templates';
import { useApp } from '../lib/app-state';
import { heroGroup } from '../lib/motion';
import { hostAvailable, sendCommand } from '../lib/host-bridge';
import { kbText, runSetting, settingNote, OSD_CORNERS, OSD_READINGS } from '../lib/settings-commands';

// Settings, told honestly: the three things that belong to this window, and the
// engine's own switches, which are the engine's switches because this window now
// writes the same config the app's own window writes. Every switch here shows
// the value that came back from the engine, never the one that was asked for.

// The four colourways this build ships, matching the tokens in index.css. The
// eight redesign palettes are not in this build.
const PALETTES = [
  { id: 'burgundy', name: 'Burgundy', nameAr: 'عنابي', dots: ['#b8455f', '#e8a3b1', '#16110f'] },
  { id: 'teal', name: 'Teal', nameAr: 'أزرق مخضر', dots: ['#2f8f7f', '#8fd6c8', '#0d1917'] },
  { id: 'indigo', name: 'Indigo', nameAr: 'نيلي', dots: ['#5b6ee1', '#a9b3f7', '#0e1120'] },
  { id: 'cream', name: 'Cream', nameAr: 'كريمي', dots: ['#8e2b40', '#d8a3ae', '#efe7db'] },
];

// One engine switch: its name, one line of what it does, and the control.
function SwitchRow({ title, hint, control, last = false }: { title: string; hint: string; control: ReactNode; last?: boolean }) {
  return (
    <div className={`flex items-center justify-between gap-4 ${last ? 'pt-3' : 'py-3'}`}>
      <div className="min-w-0">
        <p className="text-[12.5px] text-[var(--text-2)]">{title}</p>
        <p className="mt-0.5 text-[11px] text-[var(--text-dim)]">{hint}</p>
      </div>
      <div className="flex shrink-0 items-center gap-2">{control}</div>
    </div>
  );
}

export default function Settings() {
  const { settings, set, frame, linked, engineState, t } = useApp();
  const ar = settings.lang === 'ar';
  const s = frame?.settings;
  // The engine's switches are only real when the engine is there to take them.
  const canCommand = hostAvailable() && linked && engineState === 'connected' && !!s;
  const [note, setNote] = useState<string | null>(null);
  const [slowDraft, setSlowDraft] = useState<string | null>(null);

  const send = async (cmd: string, extra?: Record<string, unknown>) => {
    if (!canCommand) return;
    setNote(null);
    const r = await runSetting(cmd, extra);
    const why = settingNote(r, ar);
    if (why) setNote(why);
  };

  const openBuiltin = async () => {
    const ack = await sendCommand('app.builtin', 4000);
    if (!ack.ok) setNote(ar ? 'لم تُفتح نافذة التطبيق' : 'The app window did not open');
  };

  const saverOn = s?.saver.on ?? false;
  const saverMode = s?.saver.mode ?? 0;
  const slowKB = s?.saver.slowKB ?? 64;
  const prioOn = s?.prio.on ?? false;
  const osdOn = s?.osd.on ?? false;
  const osdMask = s?.osd.mask ?? 0;
  const osdCorner = s?.osd.corner ?? 0;
  const panic = s?.panic ?? false;

  // The mask is the engine's bits, in the order the app's own window lists them.
  const toggleBit = (bit: number) => {
    const next = osdMask ^ (1 << bit);
    void send(osdOn ? 'osd.on' : 'osd.off', { mask: next });
  };

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid min-h-0 flex-1 grid-cols-12 gap-3">
        <SectionCard
          edge
          className="col-span-5 flex min-h-0 flex-col"
          bodyClassName="flex min-h-0 flex-1 flex-col"
          title={ar ? 'هذه النافذة' : 'This window'}
          hint={ar ? 'ما يتغيّر هنا وحده' : 'what only this window owns'}
        >
          <div className="divide-y divide-[#fff4ea]/[0.06]">
            <div className="flex items-center justify-between gap-4 pb-3">
              <div className="min-w-0">
                <p className="text-[12.5px] text-[var(--text-2)]">{ar ? 'اللغة' : 'Language'}</p>
                <p className="mt-0.5 text-[11px] text-[var(--text-dim)]">{ar ? 'العربية تقلب التخطيط كاملاً' : 'Arabic mirrors the whole layout'}</p>
              </div>
              <div className="flex shrink-0 gap-1 rounded-lg border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.04] p-1">
                {(['en', 'ar'] as const).map((l) => (
                  <button
                    key={l}
                    type="button"
                    onClick={() => set('lang', l)}
                    className={`h-7 rounded-md px-3 text-[11px] transition-colors ${
                      settings.lang === l ? 'bg-[var(--accent)] text-[var(--accent-ink-strong)]' : 'text-[var(--text-dim)] hover:text-[var(--text-2)]'
                    }`}
                  >
                    {l === 'en' ? 'English' : 'العربية'}
                  </button>
                ))}
              </div>
            </div>

            <div className="py-3">
              <p className="text-[12.5px] text-[var(--text-2)]">{ar ? 'اللوحة' : 'Palette'}</p>
              <p className="mt-0.5 text-[11px] text-[var(--text-dim)]">{ar ? 'أربع لوحات، نفس التخطيط' : 'Four colourways, same layout'}</p>
              <div className="mt-2.5 grid grid-cols-2 gap-2">
                {PALETTES.map((p) => {
                  const active = settings.palette === p.id;
                  return (
                    <button
                      key={p.id}
                      type="button"
                      onClick={() => set('palette', p.id)}
                      className={`flex items-center gap-2 rounded-xl border px-2.5 py-2 text-start transition-colors ${
                        active
                          ? 'border-[color-mix(in_srgb,var(--accent-line)_40%,transparent)] bg-[color-mix(in_srgb,var(--accent)_18%,transparent)]'
                          : 'border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.04] hover:bg-[#fff4ea]/[0.07]'
                      }`}
                    >
                      <span className="flex shrink-0 gap-1">
                        {p.dots.map((d) => (
                          <span key={d} className="h-2.5 w-2.5 rounded-full" style={{ background: d }} />
                        ))}
                      </span>
                      <span className="truncate text-[11px] text-[var(--text-2)]">{ar ? p.nameAr : p.name}</span>
                      {active && <Check className="ms-auto h-3 w-3 shrink-0 text-[var(--accent-soft)]" strokeWidth={3} />}
                    </button>
                  );
                })}
              </div>
            </div>

            <div className="flex items-center justify-between gap-4 py-3">
              <div className="min-w-0">
                <p className="text-[12.5px] text-[var(--text-2)]">{ar ? 'تقليل الحركة' : 'Reduce motion'}</p>
                <p className="mt-0.5 text-[11px] text-[var(--text-dim)]">
                  {ar ? 'يوقف الحركة هنا، وويندوز يوقفه أيضاً إن طلبته' : 'Stops movement here, and Windows stops it too if asked'}
                </p>
              </div>
              <Toggle checked={settings.reduceMotion} onChange={(v) => set('reduceMotion', v)} label={ar ? 'تقليل الحركة' : 'Reduce motion'} />
            </div>

            <div className="pt-3">
              <p className="label">{ar ? 'أين تُحفظ' : 'Where these live'}</p>
              <p className="mt-2 text-[11px] leading-relaxed text-[var(--text-dim)]">
                {ar
                  ? 'اللغة واللوحة وتقليل الحركة تُحفظ لهذه النافذة على هذا الجهاز. لا يقرأها المحرك ولا يغيّر سلوكه بها.'
                  : 'Language, palette and reduce motion are kept for this window on this PC. The engine does not read them and does not change its behaviour by them.'}
              </p>
              <p className="mt-2 text-[11px] leading-relaxed text-[var(--text-dim)]">
                {ar
                  ? 'ومفاتيح المحرك على اليمين تكتب نفس الإعداد الذي تكتبه نافذة التطبيق، فيقرأها المحرك من نفس الملف.'
                  : 'The engine switches beside this write the same settings the app\u2019s own window writes, so the engine reads them from the same file.'}
              </p>
            </div>
          </div>
        </SectionCard>

        <Panel edge className="col-span-7 flex min-h-0 flex-col p-5">
          <div className="flex items-baseline justify-between gap-3">
            <p className="label">{ar ? 'مفاتيح المحرك' : 'The engine switches'}</p>
            <p className="text-[9.5px] uppercase tracking-[0.14em] text-[var(--text-faint)]">
              {s ? (ar ? 'كما يقرأها المحرك الآن' : 'as the engine has them now') : ar ? 'المحرك غير متصل' : 'the engine is not connected'}
            </p>
          </div>

          {!s ? (
            <p className="mt-3 text-[11px] leading-relaxed text-[var(--text-dim)]">
              {engineState === 'connected'
                ? ar
                  ? 'المحرك يعمل ولم يصل إعداد بعد. لا مفاتيح هنا حتى تصل قيمه، فلا يظهر مفتاح على حالة ليست حالته.'
                  : 'The engine is up and no settings have arrived yet. There are no switches until its values arrive, so no switch shows a state that is not its own.'
                : ar
                  ? 'لا مفاتيح والمحرك متوقف: المفتاح الذي لا يصل إلى المحرك أسوأ من سطر يقول الحقيقة.'
                  : 'No switches while the engine is not running: a switch that cannot reach the engine is worse than a line that tells the truth.'}
            </p>
          ) : (
            <div className="mt-1 min-h-0 flex-1 divide-y divide-[#fff4ea]/[0.06] overflow-y-auto scroll-thin pe-1">
              {/* Save Mode */}
              <div className="py-3">
                <SwitchRow
                  title={ar ? 'وضع التوفير' : 'Save Mode'}
                  hint={
                    saverOn
                      ? saverMode === 1
                        ? ar ? 'مشتغل: لا شيء غير المستثنى يخرج' : 'On: nothing but the exempt list gets out'
                        : ar ? `مشتغل: الباقي عند ${kbText(slowKB, ar)}` : `On: everything else held to ${kbText(slowKB, ar)}`
                      : ar ? 'مقفول، ويبدأ مقفولاً كل مرة' : 'Off, and it starts off every launch'
                  }
                  control={<Toggle checked={saverOn} disabled={!canCommand} onChange={(v) => void send(v ? 'saver.on' : 'saver.off', { mode: saverMode, slowKB })} label={ar ? 'وضع التوفير' : 'Save Mode'} />}
                />
                <div className="flex flex-wrap items-center gap-2">
                  {[
                    { m: 0, en: 'Soft', arLabel: 'هادئ' },
                    { m: 1, en: 'Choke', arLabel: 'خانق' },
                  ].map((opt) => (
                    <button
                      key={opt.m}
                      type="button"
                      disabled={!canCommand}
                      onClick={() => void send(saverOn ? 'saver.on' : 'saver.off', { mode: opt.m, slowKB })}
                      className={`h-6 rounded-md border px-2 text-[10px] transition-colors disabled:opacity-40 ${
                        saverMode === opt.m
                          ? 'border-[color-mix(in_srgb,var(--accent-line)_45%,transparent)] bg-[color-mix(in_srgb,var(--accent)_18%,transparent)] text-[var(--text-strong)]'
                          : 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] text-[var(--text-dim)] hover:text-[var(--text-2)]'
                      }`}
                    >
                      {ar ? opt.arLabel : opt.en}
                    </button>
                  ))}
                  {saverMode === 0 && (
                    <label className="flex items-center gap-1.5 text-[10px] text-[var(--text-dim)]">
                      <span>{ar ? 'السرعة' : 'Rate'}</span>
                      <input
                        type="number"
                        min={8}
                        max={1024}
                        step={8}
                        dir="ltr"
                        disabled={!canCommand}
                        value={slowDraft ?? String(slowKB)}
                        onChange={(e) => setSlowDraft(e.target.value)}
                        onBlur={() => {
                          const v = Number(slowDraft);
                          setSlowDraft(null);
                          if (Number.isFinite(v) && v > 0) void send(saverOn ? 'saver.on' : 'saver.off', { mode: 0, slowKB: v });
                        }}
                        className="h-6 w-16 rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-1.5 text-center text-[10px] text-[var(--text-2)] disabled:opacity-40"
                      />
                      <span>KB/s</span>
                    </label>
                  )}
                </div>
                <p className="mt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
                  {ar
                    ? 'مستوى البرنامج المثبّت وقائمة الاستثناء تُضبطان من نافذة التطبيق، وفيها معاينة الوضع.'
                    : 'The pinned program and the exempt list are set in the app\u2019s own window, which is also where the mode is previewed.'}
                </p>
              </div>

              {/* Priorities */}
              <SwitchRow
                title={ar ? 'تشكيل الأولويات' : 'Priority shaping'}
                hint={prioOn ? (ar ? 'مشتغل: المستويات تحدّ من كل برنامج' : 'On: the levels shape each program') : ar ? 'مقفول: المستويات محفوظة ولا تفعل شيئاً' : 'Off: levels are stored and do nothing'}
                control={<Toggle checked={prioOn} disabled={!canCommand} onChange={(v) => void send(v ? 'prio.on' : 'prio.off')} label={ar ? 'تشكيل الأولويات' : 'Priority shaping'} />}
              />

              {/* OSD */}
              <div className="py-3">
                <SwitchRow
                  title={ar ? 'الطبقة داخل اللعبة' : 'In-game overlay'}
                  hint={osdOn ? (ar ? 'مشتغلة فوق اللعبة' : 'On, drawn over the game') : ar ? 'مقفولة' : 'Off'}
                  control={<Toggle checked={osdOn} disabled={!canCommand} onChange={(v) => void send(v ? 'osd.on' : 'osd.off', { mask: osdMask, corner: osdCorner })} label={ar ? 'الطبقة داخل اللعبة' : 'In-game overlay'} />}
                />
                <div className="flex flex-wrap gap-1.5">
                  {OSD_READINGS[ar ? 'ar' : 'en'].map((label, bit) => {
                    const on = (osdMask & (1 << bit)) !== 0;
                    return (
                      <button
                        key={label}
                        type="button"
                        disabled={!canCommand}
                        onClick={() => toggleBit(bit)}
                        className={`h-6 rounded-md border px-2 text-[10px] transition-colors disabled:opacity-40 ${
                          on
                            ? 'border-[#d9c7a3]/40 bg-[#d9c7a3]/[0.14] text-[var(--text-strong)]'
                            : 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.03] text-[var(--text-dim)] hover:text-[var(--text-2)]'
                        }`}
                      >
                        {label}
                      </button>
                    );
                  })}
                </div>
                <div className="mt-2 flex flex-wrap items-center gap-2">
                  <span className="text-[10px] text-[var(--text-dim)]">{ar ? 'الزاوية' : 'Corner'}</span>
                  {OSD_CORNERS[ar ? 'ar' : 'en'].map((label, c) => (
                    <button
                      key={label}
                      type="button"
                      disabled={!canCommand}
                      onClick={() => void send(osdOn ? 'osd.on' : 'osd.off', { mask: osdMask, corner: c })}
                      className={`h-6 rounded-md border px-2 text-[10px] transition-colors disabled:opacity-40 ${
                        osdCorner === c
                          ? 'border-[color-mix(in_srgb,var(--accent-line)_45%,transparent)] bg-[color-mix(in_srgb,var(--accent)_18%,transparent)] text-[var(--text-strong)]'
                          : 'border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.03] text-[var(--text-dim)] hover:text-[var(--text-2)]'
                      }`}
                    >
                      {label}
                    </button>
                  ))}
                  <button
                    type="button"
                    onClick={() => void openBuiltin()}
                    className="ms-auto flex h-6 items-center gap-1 rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] px-2 text-[10px] text-[var(--text-dim)] transition-colors hover:text-[var(--text-2)]"
                  >
                    <ExternalLink className="h-3 w-3" />
                    {ar ? 'المعاينة في نافذة التطبيق' : 'Preview in the app window'}
                  </button>
                </div>
                <p className="mt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
                  {ar
                    ? 'المعاينة الحيّة ومعالج الإعداد يبقيان في نافذة التطبيق: الصفحة لا ترسم شريطاً فوق شاشتك.'
                    : 'The live preview and the setup wizard stay in the app\u2019s own window: a page cannot draw a strip over your screen.'}
                </p>
              </div>

              {/* Panic */}
              <SwitchRow
                last
                title={ar ? 'كتم الذعر' : 'Panic Mute'}
                hint={panic ? (ar ? 'مشتغل: البرامج خارج وضع اللعب مقطوعة' : 'On: everything outside Game Mode is cut') : ar ? 'مقفول، ولا يُحفظ بعد إعادة التشغيل' : 'Off, and it is not kept after a restart'}
                control={<Toggle checked={panic} disabled={!canCommand} onChange={(v) => void send(v ? 'panic.on' : 'panic.off')} label={ar ? 'كتم الذعر' : 'Panic Mute'} />}
              />

              {note && <p className="py-2 text-[10.5px] text-[var(--accent-soft)]">{note}</p>}
              <p className="py-3 text-[10px] text-[var(--text-faint)]">
                {ar ? 'كل مفتاح هنا يقرأ حالته من المحرك، لا من آخر طلب.' : 'Every switch here reads its state from the engine, not from the last request.'}
              </p>
            </div>
          )}

          <button
            type="button"
            onClick={() => void openBuiltin()}
            className="mt-2 flex h-7 shrink-0 items-center justify-center gap-1.5 rounded-md border border-[#fff4ea]/[0.12] bg-[#fff4ea]/[0.04] text-[10.5px] text-[var(--text-dim)] transition-colors hover:text-[var(--text-2)]"
          >
            <ExternalLink className="h-3 w-3" />
            {ar ? 'افتح نافذة التطبيق' : 'Open the app\u2019s own window'}
          </button>
        </Panel>
      </motion.div>
    </div>
  );
}
