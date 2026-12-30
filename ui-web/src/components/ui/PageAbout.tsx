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
    en: 'Line tests run through the engine against a target you pick, and each result is kept in History.',
    ar: 'اختبارات الخط تعمل عبر المحرك على هدف تختاره، وكل نتيجة تُحفظ في السجل.',
  },
  history: {
    en: 'Past line tests, newest first, with the ping and the rates each one measured.',
    ar: 'اختبارات الخط السابقة، الأحدث أولاً، مع البينغ والسرعات التي قاسها كل منها.',
  },
  doctor: {
    en: 'The engine checking itself: the driver, the capture path, the shaping queue and what it can and cannot see.',
    ar: 'المحرك يفحص نفسه: المشغّل، ومسار الالتقاط، وطابور التشكيل، وما يستطيع رؤيته وما لا يستطيع.',
  },
  voice: {
    en: 'Voice Fix keeps a call steady while the rest of the machine is busy on the line.',
    ar: 'إصلاح الصوت يُبقي المكالمة ثابتة بينما بقية الجهاز مشغول على الخط.',
  },
  vpn: {
    en: 'FlowLock does not run a tunnel of its own; this page is where a VPN would be started and watched.',
    ar: 'FlowLock لا يشغّل نفقاً خاصاً به، وهذه الصفحة مكان تشغيل الـVPN ومراقبته.',
  },
  settings: {
    en: 'How FlowLock behaves on this PC: language, tray, hotkeys, theme and what it does on first run.',
    ar: 'كيف يتصرف FlowLock على هذا الجهاز: اللغة، وعلبة النظام، والاختصارات، والسمة، وما يفعله عند أول تشغيل.',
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
