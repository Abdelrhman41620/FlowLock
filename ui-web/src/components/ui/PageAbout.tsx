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
    en: 'One press starts the engine\u2019s own download and upload measurement. Nothing is drawn until a run produced it.',
    ar: 'ضغطة واحدة تبدأ قياس التنزيل والرفع من المحرك نفسه. لا يُرسم شيء قبل أن ينتجه اختبار حقيقي.',
  },
  history: {
    en: 'The engine\u2019s own daily record per app, its connection decisions with the rule that decided each one, and the CSV export.',
    ar: 'سجل المحرك اليومي لكل برنامج، وقرارات الاتصال مع القاعدة التي قرّرتها، وتصدير CSV.',
  },
  doctor: {
    en: 'A real check: plain ICMP to the router and two internet targets, and one verdict that says where the problem most likely is.',
    ar: 'فحص حقيقي: بينغ عادي إلى الراوتر وهدفين على الإنترنت، وحكم واحد يقول أين المشكلة على الأرجح.',
  },
  voice: {
    en: 'TalkU\u2019s official installer, fetched only when you press, checked against the hash GitHub publishes, and deleted if it does not match. FlowLock never bundles it and does not shape the call\u2019s packets.',
    ar: 'مُثبّت TalkU الرسمي، يُجلب فقط عند الضغط، ويُتحقق من بصمته المنشورة على GitHub، ويُحذف إن لم تطابق. FlowLock لا يضمّنه ولا يشكّل حزم المكالمة.',
  },
  vpn: {
    en: 'The app\u2019s own tunnel: pick a country, connect, and watch the step it is on. A connect commits nothing until the tunnel answers, so a failure leaves the connection as it was.',
    ar: 'نفق التطبيق نفسه: اختر بلداً واتصل وشاهد المرحلة. الاتصال لا يُثبَّت حتى يجيب النفق، فالفشل يترك الشبكة كما كانت.',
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
