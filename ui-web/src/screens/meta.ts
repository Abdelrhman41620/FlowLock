// The twelve tabs FlowLock actually has, in the order the rail shows them.
// Three groups, exactly as the app's own sidebar has always grouped them.
export type ScreenId =
  | 'apps'
  | 'game'
  | 'guard'
  | 'limits'
  | 'speedtest'
  | 'history'
  | 'doctor'
  | 'voice'
  | 'vpn'
  | 'settings'
  | 'features'
  | 'about';

export type Template = 'clients' | 'overview' | 'analytics' | 'special';

export type Meta = {
  id: ScreenId;
  group: 'core' | 'measure' | 'system';
  icon: string;
  en: { label: string; title: string; subtitle: string };
  ar: { label: string; title: string; subtitle: string };
  template: Template;
};

export const SCREEN_META: Meta[] = [
  {
    id: 'apps',
    group: 'core',
    icon: 'apps',
    en: { label: 'Apps', title: 'Apps', subtitle: 'Every program on the line, and what it is using' },
    ar: { label: 'التطبيقات', title: 'التطبيقات', subtitle: 'كل برنامج على الخط وما يستخدمه' },
    template: 'clients',
  },
  {
    id: 'game',
    group: 'core',
    icon: 'game',
    en: { label: 'Game Mode', title: 'Game Mode', subtitle: 'One game, one voice call, everything else held back' },
    ar: { label: 'وضع اللعب', title: 'وضع اللعب', subtitle: 'لعبة واحدة ومكالمة صوتية، والباقي متوقف' },
    template: 'overview',
  },
  {
    id: 'guard',
    group: 'core',
    icon: 'guard',
    en: { label: 'Ping Guard', title: 'Ping Guard', subtitle: 'What it saw, and what it did about it' },
    ar: { label: 'حماية البينغ', title: 'حماية البينغ', subtitle: 'ما رصده وما فعله' },
    template: 'analytics',
  },
  {
    id: 'limits',
    group: 'core',
    icon: 'limits',
    en: { label: 'Limits', title: 'Limits', subtitle: 'What each app has moved' },
    ar: { label: 'الحدود', title: 'الحدود', subtitle: 'ما نقله كل برنامج' },
    template: 'clients',
  },
  {
    id: 'speedtest',
    group: 'measure',
    icon: 'gauge',
    en: { label: 'Speed Test', title: 'Speed Test', subtitle: 'Measure the line from this window' },
    ar: { label: 'اختبار السرعة', title: 'اختبار السرعة', subtitle: 'قياس الخط من هذه النافذة' },
    template: 'special',
  },
  {
    id: 'history',
    group: 'measure',
    icon: 'clock',
    en: { label: 'History', title: 'History', subtitle: 'What has moved since the engine started' },
    ar: { label: 'السجل', title: 'السجل', subtitle: 'ما نُقل منذ بدء المحرك' },
    template: 'analytics',
  },
  {
    id: 'doctor',
    group: 'measure',
    icon: 'doctor',
    en: { label: 'Doctor', title: 'Connection Doctor', subtitle: 'What is wrong, and what to do next' },
    ar: { label: 'الطبيب', title: 'طبيب الاتصال', subtitle: 'ما المشكلة وما الخطوة التالية' },
    template: 'special',
  },
  {
    id: 'voice',
    group: 'measure',
    icon: 'mic',
    en: { label: 'Voice Fix', title: 'Voice Fix', subtitle: 'TalkU\u2019s official installer, checked before it runs' },
    ar: { label: 'إصلاح الصوت', title: 'إصلاح الصوت', subtitle: 'مُثبّت TalkU الرسمي، يُتحقق منه قبل تشغيله' },
    template: 'overview',
  },
  {
    id: 'vpn',
    group: 'measure',
    icon: 'vpn',
    en: { label: 'VPN', title: 'VPN', subtitle: 'Pick a country, connect, and watch the step it is on' },
    ar: { label: 'VPN', title: 'VPN', subtitle: 'اختر بلداً واتصل، وشاهد المرحلة' },
    template: 'special',
  },
  {
    id: 'settings',
    group: 'system',
    icon: 'settings',
    en: { label: 'Settings', title: 'Settings', subtitle: 'What this window really changes' },
    ar: { label: 'الإعدادات', title: 'الإعدادات', subtitle: 'ما تغيّره هذه النافذة فعلاً' },
    template: 'special',
  },
  {
    id: 'features',
    group: 'system',
    icon: 'features',
    en: { label: 'Features', title: 'Features', subtitle: 'Everything the app does, in one place' },
    ar: { label: 'الميزات', title: 'الميزات', subtitle: 'كل ما يفعله التطبيق في مكان واحد' },
    template: 'special',
  },
  {
    id: 'about',
    group: 'system',
    icon: 'about',
    en: { label: 'About', title: 'About', subtitle: 'Engine, version and updates' },
    ar: { label: 'عن التطبيق', title: 'عن التطبيق', subtitle: 'المحرّك والإصدار والتحديثات' },
    template: 'special',
  },
];

export const screenMeta = (id: ScreenId): Meta => SCREEN_META.find((m) => m.id === id) ?? SCREEN_META[0];
