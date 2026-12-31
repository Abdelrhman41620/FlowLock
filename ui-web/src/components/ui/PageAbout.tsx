import { useApp } from '../../lib/app-state';
import type { ScreenId } from '../../screens/meta';

// One line at the foot of every page saying what the page is for and where its
// numbers come from. It is the page's own about, so a person reading a screen
// does not have to go to the About tab to learn what he is looking at.
const ABOUT: Record<ScreenId, { en: string; ar: string }> = {
  apps: {
    en: 'What each program on this PC is sending and receiving right now, measured by the engine as the packets cross.',
    ar: 'ما يرسله ويستقبل كل برنامج على هذا الجهاز الآن، كما يقيسه المحرك عند عبور الحزم.',
  },
  game: {
    en: 'Game Mode keeps the game and voice online and holds the rest back while a game is running.',
    ar: 'وضع اللعب يُبقي اللعبة والصوت متصلين ويكبح الباقي أثناء اللعب.',
  },
  guard: {
    en: 'Ping Guard watches the line and slows the background when the ping rises above its baseline.',
    ar: 'حارس البينغ يراقب الخط ويُبطئ الخلفية حين يرتفع البينغ فوق أساسه.',
  },
  limits: {
    en: 'What each program has moved since the engine started. A quota is yours to set; nothing here is assumed.',
    ar: 'ما نقله كل برنامج منذ بدء المحرك. الحصة تضبطها أنت، ولا شيء هنا مفترض.',
  },
  speedtest: {
    en: 'The engine has no line-test command in this window yet. When it lands, the test and its result appear here.',
    ar: 'لا يملك المحرك أمر اختبار خط في هذه النافذة بعد. حين يصل، يظهر الاختبار ونتيجته هنا.',
  },
  history: {
    en: 'What each program has moved since the engine started. Line tests appear here once the engine can run one from this window.',
    ar: 'ما نقله كل برنامج منذ بدء المحرك. تظهر اختبارات الخط هنا حين يستطيع المحرك تشغيل واحد من هذه النافذة.',
  },
  doctor: {
    en: 'What the engine reports about itself - version, driver, mode and uptime - and, in the same place, what it cannot check yet.',
    ar: 'ما يبلّغ عنه المحرك نفسه: الإصدار والمشغّل والوضع والمدة، وفي المكان نفسه ما لا يستطيع فحصه بعد.',
  },
  voice: {
    en: 'Voice Fix is not driven from this window yet. The line numbers here are the engine’s own, and none of them are about the call alone.',
    ar: 'إصلاح الصوت لا يُدار من هذه النافذة بعد. أرقام الخط هنا من المحرك نفسه، ولا شيء منها يخص المكالمة وحدها.',
  },
  vpn: {
    en: 'No tunnel is opened from this window yet, and this page says so instead of offering a button that does nothing.',
    ar: 'لا يُفتح نفق من هذه النافذة بعد، والصفحة تقول ذلك بدل زر لا يفعل شيئاً.',
  },
  settings: {
    en: 'What this window really changes - language, palette, motion - and which settings belong to the app itself.',
    ar: 'ما تغيّره هذه النافذة فعلاً: اللغة واللوحة والحركة، وأي الإعدادات تخص التطبيق نفسه.',
  },
  features: {
    en: 'What this build includes, and what is still being built, stated plainly rather than implied.',
    ar: 'ما يشمله هذا الإصدار، وما لا يزال قيد البناء، بصراحة دون تلميح.',
  },
  about: {
    en: 'Version, engine and licence for this install of FlowLock.',
    ar: 'الإصدار والمحرك والترخيص لهذه النسخة من FlowLock.',
  },
};

export default function PageAbout({ screen }: { screen: ScreenId }) {
  const { settings } = useApp();
  const line = ABOUT[screen];
  if (!line) return null;
  return (
    <p className="shrink-0 border-t border-[#fff4ea]/[0.07] px-1 pb-0.5 pt-2 text-[10.5px] leading-relaxed text-[var(--text-dim)]">
      {settings.lang === 'ar' ? line.ar : line.en}
    </p>
  );
}
