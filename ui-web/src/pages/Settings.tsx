import { motion } from 'framer-motion';
import { Check } from 'lucide-react';
import Toggle from '../components/ui/Toggle';
import { Panel, SectionCard } from '../components/ui/Templates';
import { useApp } from '../lib/app-state';
import { heroGroup } from '../lib/motion';

// Settings, told honestly: three things this window really changes, and the
// engine's own settings listed with the plain truth that it does not take them
// from here yet. A switch that flips nothing is worse than a sentence.

// The four colourways this build ships, matching the tokens in index.css. The
// eight redesign palettes are not in this build.
const PALETTES = [
  { id: 'burgundy', name: 'Burgundy', nameAr: 'عنابي', dots: ['#b8455f', '#e8a3b1', '#16110f'] },
  { id: 'teal', name: 'Teal', nameAr: 'أزرق مخضر', dots: ['#2f8f7f', '#8fd6c8', '#0d1917'] },
  { id: 'indigo', name: 'Indigo', nameAr: 'نيلي', dots: ['#5b6ee1', '#a9b3f7', '#0e1120'] },
  { id: 'cream', name: 'Cream', nameAr: 'كريمي', dots: ['#8e2b40', '#d8a3ae', '#efe7db'] },
];

const ENGINE_SETTINGS: { en: [string, string]; ar: [string, string] }[] = [
  { en: ['Start with Windows', 'sign-in and the tray'], ar: ['يبدأ مع ويندوز', 'عند تسجيل الدخول وفي علبة النظام'] },
  { en: ['Detect games automatically', 'and show the Game Mode button'], ar: ['اكتشاف الألعاب تلقائياً', 'وإظهار زر وضع اللعب'] },
  { en: ['Notifications', 'quota warnings and updates'], ar: ['الإشعارات', 'تحذيرات الحصص والتحديثات'] },
  { en: ['In-game overlay', 'FPS, ping and speed over the game'], ar: ['الطبقة داخل اللعبة', 'الإطارات والبينغ والسرعة فوق اللعبة'] },
  { en: ['When a game starts', 'cut other apps, or slow them'], ar: ['عند بدء لعبة', 'قطع البرامج الأخرى أو إبطاؤها'] },
  { en: ['Keep it in the tray', 'closing the window keeps shaping'], ar: ['يبقى في علبة النظام', 'إغلاق النافذة يبقي التشكيل'] },
  { en: ['Hotkey', 'to open the window'], ar: ['اختصار', 'لفتح النافذة'] },
  { en: ['Start delay', 'before the mode engages'], ar: ['تأخير البدء', 'قبل تفعيل الوضع'] },
];

export default function Settings() {
  const { settings, set } = useApp();
  const ar = settings.lang === 'ar';

  return (
    <div className="scroll-thin flex h-full flex-col gap-3 overflow-y-auto pe-1 pb-2 pt-1 ps-0.5">
      <motion.div variants={heroGroup} initial="hidden" animate="show" className="grid min-h-0 flex-1 grid-cols-12 gap-3">
        <SectionCard
          edge
          className="col-span-7 flex min-h-0 flex-col"
          bodyClassName="flex min-h-0 flex-1 flex-col"
          title={ar ? 'هذه النافذة' : 'This window'}
          hint={ar ? 'ما يتغيّر فعلاً من هنا' : 'what actually changes from here'}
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
                  ? 'هذه الصفحة لا تغيّر شيئاً في الشبكة: لا تقطع برنامجاً ولا تفتح منفذاً ولا توقف الحارس.'
                  : 'Nothing on this page changes the network: it cuts no program, opens no port and does not stop the guard.'}
              </p>
            </div>
          </div>
        </SectionCard>

        <Panel edge className="col-span-5 flex min-h-0 flex-col p-5">
          <p className="label">{ar ? 'إعدادات المحرك' : 'The engine settings'}</p>
          <p className="mt-1 text-[9.5px] uppercase tracking-[0.14em] text-[var(--text-faint)]">
            {ar ? 'يُدار بواسطة المحرك · للقراءة فقط' : 'Managed by the engine · read-only here'}
          </p>
          <p className="mt-2 text-[11px] leading-relaxed text-[var(--text-dim)]">
            {ar
              ? 'هذه إعدادات التطبيق نفسه، ولا يأخذها من هذه النافذة بعد. لذلك لا مفاتيح هنا: مفتاح لا يغيّر شيئاً أسوأ من سطر يقول الحقيقة.'
              : 'These belong to the app itself, and it does not take them from this window yet. So there are no switches here: a switch that changes nothing is worse than a line that tells the truth.'}
          </p>
          <div className="mt-3 min-h-0 flex-1 overflow-y-auto scroll-thin pe-1">
            <ul className="divide-y divide-[#fff4ea]/[0.06]">
              {ENGINE_SETTINGS.map((row) => {
                const [k, v] = ar ? row.ar : row.en;
                return (
                  <li key={k} className="py-2">
                    <p className="text-[11.5px] text-[var(--text-2)]">{k}</p>
                    <p className="text-[10.5px] text-[var(--text-dim)]">{v}</p>
                  </li>
                );
              })}
            </ul>
          </div>
          <p className="pt-3 text-[10px] text-[var(--text-faint)]">
            {ar ? 'تُضبط من نافذة التطبيق الأصلية.' : 'Set them in the app\u2019s own window.'}
          </p>
        </Panel>
      </motion.div>
    </div>
  );
}
