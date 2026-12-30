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
    <aside className="scroll-thin relative z-20 flex w-[148px] shrink-0 flex-col overflow-y-auto border-e border-[var(--border)] bg-[var(--bg-chassis)] py-1.5">
      {/* The brand sits at the top of the rail, on the same 44px rhythm as the
          header so the two read as one band. */}
      <div className="mb-1 flex h-8 items-center gap-2 px-3.5">
        <img src={appIcon} alt="" className="h-6 w-6 shrink-0 object-contain" />
        <span className="min-w-0 truncate text-[length:var(--fs-body)] font-semibold text-[var(--text)]">{t('app.name')}</span>
      </div>

      <nav className="shrink-0">
        {GROUP_ORDER.map((group) => (
          <div key={group} className="mb-1">
            <p className="truncate px-3.5 pb-1 text-[10px] uppercase tracking-[0.06em] text-[var(--text-faint)]">
              {settings.lang === 'ar' ? GROUP_LABEL[group].ar : GROUP_LABEL[group].en}
            </p>
            <div className="flex flex-col">
              {SCREEN_META.filter((m) => m.group === group).map((m) => {
                const active = screen === m.id;
                return (
                  <button
                    key={m.id}
                    type="button"
                    onClick={() => setScreen(m.id)}
                    // Selection is brightness and nothing else: no pill, no bar,
                    // no dot, no icon - the document is explicit about it.
                    className={`flex h-7 items-center px-3.5 text-start text-[length:var(--fs-body)] transition-colors duration-150 ${
                      active ? 'text-[var(--text)]' : 'text-[var(--dim)] hover:text-[color-mix(in_srgb,var(--dim)_50%,var(--text))]'
                    }`}
                  >
                    <span className="truncate">{settings.lang === 'ar' ? m.ar.label : m.en.label}</span>
                  </button>
                );
              })}
            </div>
          </div>
        ))}
      </nav>

      {/* The footer is its own band, below the list and outside it: a scrolled
          row can never be drawn under it, and the hairline says where the list
          stops. Text only, like every other row. */}
      <div className="shrink-0 border-t border-[var(--border)] pt-1">
        <button
          type="button"
          className="flex h-7 w-full items-center px-3.5 text-start text-[length:var(--fs-body)] text-[var(--accent)] hover:text-[color-mix(in_srgb,var(--accent)_60%,var(--text))]"
        >
          <span className="truncate">{t('nav.add')}</span>
        </button>

        <p className="truncate px-3.5 pb-0.5 text-[10px] text-[var(--text-faint)]">
        {frame
          ? t('nav.footer', { v: frame.engine.version, d: frame.engine.driver })
          : live
            ? settings.lang === 'ar' ? 'المحرّك —' : 'Engine —'
            : t('nav.footer', { v: snapshot.engine.version, d: 'WinDivert' })}
        </p>
      </div>
    </aside>
  );
}
