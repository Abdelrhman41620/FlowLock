import { motion } from 'framer-motion';
import {
  Clock,
  Gamepad2,
  Gauge,
  Globe,
  Info,
  LayoutGrid,
  Mic,
  Plus,
  Search,
  Shield,
  SlidersHorizontal,
  Sparkles,
  Stethoscope,
} from 'lucide-react';
import appIcon from '../../assets/flowlock-icon.png';
import { useApp } from '../../lib/app-state';
import { springBase, springButton } from '../../lib/motion';
import { SCREEN_META, type ScreenId } from '../../screens/meta';

const GROUP_ORDER = ['core', 'measure', 'system'] as const;
const GROUP_LABEL: Record<string, { en: string; ar: string }> = {
  core: { en: 'Core', ar: 'الأساس' },
  measure: { en: 'Measurement', ar: 'القياس' },
  system: { en: 'System', ar: 'النظام' },
};

const ICONS: Record<string, typeof Gauge> = {
  apps: LayoutGrid,
  game: Gamepad2,
  guard: Shield,
  limits: SlidersHorizontal,
  speedtest: Gauge,
  history: Clock,
  doctor: Stethoscope,
  voice: Mic,
  vpn: Globe,
  settings: SlidersHorizontal,
  features: Sparkles,
  about: Info,
};

// The rail floats: its own margin off the window edge, its own rounded glass,
// a search field on top and the add action pinned to the bottom.
export default function Sidebar() {
  const { screen, setScreen, t, gameMode, snapshot, settings, frame, live } = useApp();

  return (
    <motion.aside
      initial={{ opacity: 0 }}
      animate={{ opacity: 1 }}
      transition={{ duration: 0.18, ease: [0.22, 1, 0.36, 1] }}
      className="relative z-20 m-3 flex w-[248px] shrink-0 flex-col rounded-2xl border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.055] px-3 pb-3 pt-4 backdrop-blur-2xl shadow-glass"
    >
      <div className="flex items-center gap-2.5 px-1.5">
        <img src={appIcon} alt="" className="h-8 w-8 shrink-0 object-contain" />
        <span className="min-w-0">
          <span className="block truncate text-[14px] font-semibold tracking-tight text-[var(--text)]">{t('app.name')}</span>
          <span className="block truncate text-[10.5px] text-[var(--text-dim)]">{t('app.tagline')}</span>
        </span>
      </div>

      <button
        type="button"
        className="mt-4 flex h-9 items-center gap-2 rounded-xl border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] px-2.5 text-[11.5px] text-[var(--text-dim)] hover:bg-[#fff4ea]/[0.08]"
      >
        <Search className="h-3.5 w-3.5" strokeWidth={2} />
        <span className="flex-1 text-start">{t('nav.search')}</span>
        <span className="rounded-md border border-[#fff4ea]/10 px-1 py-[1px] text-[9px] text-[var(--text-dim)]">Ctrl K</span>
      </button>

      <nav className="scroll-thin mt-4 min-h-0 flex-1 overflow-y-auto">
        {GROUP_ORDER.map((group) => (
          <div key={group} className="mb-3">
            <p className="px-2 pb-1.5 text-[9.5px] uppercase tracking-[0.16em] text-[var(--text-dim)]">
              {settings.lang === 'ar' ? GROUP_LABEL[group].ar : GROUP_LABEL[group].en}
            </p>
            <div className="flex flex-col gap-0.5">
              {SCREEN_META.filter((m) => m.group === group).map((m) => {
                const Icon = ICONS[m.icon] ?? Gauge;
                const active = screen === m.id;
                return (
                  <motion.button
                    key={m.id}
                    type="button"
                    onClick={() => setScreen(m.id)}
                    whileHover={{ x: 2 }}
                    whileTap={{ scale: 0.985 }}
                    transition={springButton}
                    className={`relative flex h-9 items-center gap-2.5 rounded-xl px-2.5 text-[12px] transition-colors duration-200 ${
                      active ? 'text-[var(--text-strong)]' : 'text-[var(--text-dim)] hover:text-[var(--text-2)]'
                    }`}
                  >
                    {active && (
                      <motion.span
                        layoutId="nav-pill"
                        transition={springBase}
                        className="absolute inset-0 rounded-xl border border-[color-mix(in_srgb,var(--accent-line)_20%,transparent)] bg-gradient-to-r from-[color-mix(in_srgb,var(--accent)_25%,transparent)] to-[color-mix(in_srgb,var(--accent)_10%,transparent)]"
                      />
                    )}
                    <Icon className={`relative h-[15px] w-[15px] ${active ? 'text-[#f0b7c4]' : 'text-[var(--text-dim)]'}`} strokeWidth={2} />
                    <span className="relative font-medium">{settings.lang === 'ar' ? m.ar.label : m.en.label}</span>
                    {m.id === 'game' && snapshot.game.detected && (
                      <span className="relative ms-auto h-1.5 w-1.5 rounded-full bg-[var(--ok)]" />
                    )}
                  </motion.button>
                );
              })}
            </div>
          </div>
        ))}
      </nav>

      <motion.button
        type="button"
        whileHover={{ y: -1 }}
        whileTap={{ scale: 0.985 }}
        transition={springButton}
        className="mt-1 flex h-9 shrink-0 items-center justify-center gap-2 rounded-xl border border-[color-mix(in_srgb,var(--accent-line)_25%,transparent)] bg-[color-mix(in_srgb,var(--accent)_22%,transparent)] text-[11.5px] font-medium text-[var(--text-strong)] hover:bg-[color-mix(in_srgb,var(--accent)_30%,transparent)]"
      >
        <Plus className="h-3.5 w-3.5" strokeWidth={2.4} />
        {t('nav.add')}
      </motion.button>

      <p className="mt-2 shrink-0 px-1.5 text-[10px] text-[var(--text-faint)]">
        {frame
          ? t('nav.footer', { v: frame.engine.version, d: frame.engine.driver })
          : live
            ? settings.lang === 'ar' ? 'المحرّك —' : 'Engine —'
            : t('nav.footer', { v: snapshot.engine.version, d: 'WinDivert' })}
        {gameMode ? ` · ${t('top.gameModeOn')}` : ''}
      </p>
    </motion.aside>
  );
}
