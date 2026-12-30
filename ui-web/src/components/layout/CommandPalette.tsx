import { useEffect, useMemo, useRef, useState } from 'react';
import { AnimatePresence, motion } from 'framer-motion';
import { CornerDownLeft, Search } from 'lucide-react';
import { useApp } from '../../lib/app-state';
import { SCREEN_META, type ScreenId } from '../../screens/meta';
import type { StringKey } from '../../lib/i18n';

// Ctrl+K, from any screen: one field over the three things a person actually
// looks for - the tabs, the programs on the line, and the settings rows. Every
// entry goes somewhere real; nothing here is a decoration.
//
// The list is built from what the app already holds, so a program that appears
// in the engine's frame is searchable the moment it appears, in whichever
// language the app is speaking.

type Hit = { id: string; title: string; sub: string; group: string; go: () => void };

// The settings rows, by the words the settings screen itself uses.
const SETTING_KEYS: StringKey[] = [
  'set.language',
  'set.startup',
  'set.detect',
  'set.notify',
  'set.overlay',
  'set.behaviour',
  'set.tray',
  'set.hotkey',
  'set.delay',
  'set.theme',
  'set.palette',
  'set.accent',
  'set.reduceMotion',
  'set.engine',
];

export default function CommandPalette() {
  const { setScreen, snapshot, frame, settings, t, still } = useApp();
  const ar = settings.lang === 'ar';
  const [open, setOpen] = useState(false);
  const [q, setQ] = useState('');
  const [active, setActive] = useState(0);
  const inputRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'k') {
        e.preventDefault();
        setOpen((o) => !o);
        setQ('');
        setActive(0);
        return;
      }
      if (e.key === 'Escape') setOpen(false);
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  useEffect(() => {
    if (open) inputRef.current?.focus();
  }, [open]);

  const hits = useMemo<Hit[]>(() => {
    const go = (screen: ScreenId) => () => {
      setScreen(screen);
      setOpen(false);
    };
    const tabs: Hit[] = SCREEN_META.map((m) => ({
      id: `tab:${m.id}`,
      title: ar ? m.ar.title : m.en.title,
      sub: ar ? m.ar.subtitle : m.en.subtitle,
      group: ar ? 'التبويبات' : 'Tabs',
      go: go(m.id),
    }));
    const apps: Hit[] = (frame ? frame.apps.map((a) => ({ id: a.name, name: a.name })) : snapshot.apps).map((a) => ({
      id: `app:${a.id}`,
      title: a.name,
      sub: ar ? 'برنامج على الخط' : 'A program on the line',
      group: ar ? 'التطبيقات' : 'Apps',
      go: go('apps'),
    }));
    const settingsHits: Hit[] = SETTING_KEYS.map((k) => ({
      id: `set:${k}`,
      title: t(k),
      sub: ar ? 'في الإعدادات' : 'In settings',
      group: ar ? 'الإعدادات' : 'Settings',
      go: go('settings'),
    }));
    const all = [...tabs, ...apps, ...settingsHits];
    const needle = q.trim().toLowerCase();
    if (!needle) return all.slice(0, 8);
    return all
      .filter((h) => `${h.title} ${h.sub} ${h.group}`.toLowerCase().includes(needle))
      .slice(0, 10);
  }, [q, ar, frame, snapshot, t, setScreen]);

  useEffect(() => setActive(0), [q]);

  const run = (h: Hit | undefined) => {
    if (h) h.go();
  };

  return (
    <AnimatePresence>
      {open && (
        <motion.div
          className="fixed inset-0 z-[60] flex items-start justify-center bg-black/45 pt-[12vh] backdrop-blur-[2px]"
          initial={still ? { opacity: 1 } : { opacity: 0 }}
          animate={{ opacity: 1 }}
          exit={{ opacity: 0 }}
          transition={{ duration: still ? 0 : 0.14 }}
          onClick={() => setOpen(false)}
        >
          <motion.div
            initial={still ? false : { opacity: 0, y: -8, scale: 0.99 }}
            animate={{ opacity: 1, y: 0, scale: 1 }}
            exit={{ opacity: 0 }}
            transition={{ duration: still ? 0 : 0.18, ease: [0.22, 1, 0.36, 1] }}
            onClick={(e) => e.stopPropagation()}
            className="w-[560px] overflow-hidden rounded-2xl border border-[#fff4ea]/[0.12] bg-[color-mix(in_srgb,var(--bg)_92%,#fff4ea)] shadow-2xl"
          >
            <div className="flex items-center gap-2 border-b border-[#fff4ea]/[0.08] px-4">
              <Search className="h-4 w-4 shrink-0 text-[var(--text-dim)]" strokeWidth={2} />
              <input
                ref={inputRef}
                value={q}
                onChange={(e) => setQ(e.target.value)}
                onKeyDown={(e) => {
                  if (e.key === 'ArrowDown') {
                    e.preventDefault();
                    setActive((i) => Math.min(hits.length - 1, i + 1));
                  } else if (e.key === 'ArrowUp') {
                    e.preventDefault();
                    setActive((i) => Math.max(0, i - 1));
                  } else if (e.key === 'Enter') {
                    e.preventDefault();
                    run(hits[active]);
                  }
                }}
                placeholder={ar ? 'ابحث في التبويبات والتطبيقات والإعدادات' : 'Search tabs, apps and settings'}
                className="h-12 flex-1 bg-transparent text-[13px] text-[var(--text-strong)] outline-none placeholder:text-[var(--text-faint)]"
              />
              <span className="rounded-md border border-[#fff4ea]/10 px-1.5 py-0.5 text-[9.5px] text-[var(--text-dim)]">Esc</span>
            </div>

            <div className="scroll-thin max-h-[46vh] overflow-y-auto py-1.5">
              {hits.length === 0 && (
                <p className="px-4 py-6 text-center text-[12px] text-[var(--text-dim)]">
                  {ar ? 'لا شيء بهذا الاسم' : 'Nothing by that name'}
                </p>
              )}
              {hits.map((h, i) => (
                <button
                  key={h.id}
                  type="button"
                  onMouseEnter={() => setActive(i)}
                  onClick={() => run(h)}
                  className={`flex w-full items-center gap-3 px-3 py-2 text-start ${
                    i === active ? 'bg-[#fff4ea]/[0.07]' : ''
                  }`}
                >
                  <span className="w-[86px] shrink-0 text-[9.5px] uppercase tracking-[0.12em] text-[var(--text-faint)]">{h.group}</span>
                  <span className="min-w-0 flex-1">
                    <span className="block truncate text-[12.5px] text-[var(--text-strong)]">{h.title}</span>
                    <span className="block truncate text-[10.5px] text-[var(--text-dim)]">{h.sub}</span>
                  </span>
                  {i === active && <CornerDownLeft className="h-3.5 w-3.5 shrink-0 text-[var(--text-dim)]" />}
                </button>
              ))}
            </div>
          </motion.div>
        </motion.div>
      )}
    </AnimatePresence>
  );
}
