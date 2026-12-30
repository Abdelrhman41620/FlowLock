import { useState, type ReactNode } from 'react';
import { motion } from 'framer-motion';
import { Archive, Check, FolderOpen, HardDrive, Palette, RotateCcw, Server, Sparkles } from 'lucide-react';
import GlassCard from '../components/ui/GlassCard';
import Toggle from '../components/ui/Toggle';
import { PALETTES, useApp } from '../lib/app-state';
import { fade, secondaryGroup, secondaryItem } from '../lib/motion';
import type { StringKey } from '../lib/i18n';

type Tab = 'general' | 'themes' | 'system';

const THEMES = [
  { id: 'signal-obsidian', name: 'Signal Obsidian', dots: ['#E59445', '#56B6C2', '#0E1116'] },
  { id: 'eye-comfort', name: 'Eye Comfort', dots: ['#7FB5A0', '#70A2C9', '#191B1F'] },
  { id: 'pure-light', name: 'Pure Light', dots: ['#A85414', '#257A85', '#F4F2ED'] },
  { id: 'pitch-black', name: 'Pitch Black', dots: ['#E08C3E', '#58B0C2', '#060709'] },
  { id: 'slate-gray', name: 'Slate Gray', dots: ['#83B2D4', '#E0A365', '#23272E'] },
  { id: 'nebula-rainbow', name: 'Nebula Rainbow', dots: ['#A58BE0', '#E091BC', '#161421'] },
  { id: 'aqua-mint', name: 'Aqua Mint', dots: ['#5CC4A9', '#66A6D6', '#101D21'] },
  { id: 'midnight-cyber', name: 'Midnight Cyber', dots: ['#50BDD1', '#E59445', '#0B111C'] },
];

const ACCENTS = ['emerald', 'sand', 'sky', 'rose', 'violet'];
const ACCENT_HEX: Record<string, string> = {
  emerald: '#6ee7b7',
  sand: '#d9c7a3',
  sky: '#7dd3fc',
  rose: '#fda4af',
  violet: '#c4b5fd',
};

function Row({ title, desc, control }: { title: string; desc?: string; control: ReactNode }) {
  return (
    <div className="flex items-center justify-between gap-6 border-t border-white/[0.06] py-2.5 first:border-0 first:pt-0">
      <div className="min-w-0">
        <p className="text-[12.5px] text-[var(--text-2)]">{title}</p>
        {desc && <p className="mt-0.5 text-[11px] leading-relaxed text-[var(--text-dim)]">{desc}</p>}
      </div>
      <div className="shrink-0">{control}</div>
    </div>
  );
}

function Segmented<T extends string>({
  value,
  options,
  onChange,
  layoutId,
}: {
  value: T;
  options: { id: T; label: string }[];
  onChange: (v: T) => void;
  layoutId: string;
}) {
  return (
    <div className="flex items-center gap-px rounded-[var(--r-control)] border border-[var(--border)] bg-[var(--bg-chassis)] p-[2px]">
      {options.map((o) => (
        <button
          key={o.id}
          type="button"
          onClick={() => onChange(o.id)}
          className={`relative h-[26px] rounded-[3px] px-3 text-[length:var(--fs-caption)] transition-colors duration-150 ${
            value === o.id ? 'text-[var(--accent-text)]' : 'text-[var(--dim)] hover:text-[var(--text)]'
          }`}
        >
          {value === o.id && (
            <motion.span layoutId={layoutId} transition={fade} className="absolute inset-0 rounded-[3px] bg-[var(--accent)]" />
          )}
          <span className="relative">{o.label}</span>
        </button>
      ))}
    </div>
  );
}


export default function Settings() {
  const { t, settings, set, snapshot } = useApp();
  const [tab, setTab] = useState<Tab>('general');

  return (
    <div className="flex h-full flex-col">
      {/* The tab bar stays put; only the container under it scrolls. */}
      <div className="shrink-0 px-6 pb-3 pt-4">
        <div className="flex w-fit rounded-2xl border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.04] p-1">
          {(['general', 'themes', 'system'] as const).map((id) => (
            <button
              key={id}
              type="button"
              onClick={() => setTab(id)}
              className={`relative h-9 rounded-xl px-4 text-[12px] font-medium transition-colors ${
                tab === id ? 'text-[var(--text-strong)]' : 'text-[var(--text-dim)] hover:text-[var(--text-2)]'
              }`}
            >
              {tab === id && (
                <motion.span
                  layoutId="settings-tab"
                  transition={{ type: 'spring', stiffness: 260, damping: 24, mass: 0.9 }}
                  className="absolute inset-0 rounded-xl border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.08]"
                />
              )}
              <span className="relative">{t(`tab.${id}` as StringKey)}</span>
            </button>
          ))}
        </div>
      </div>

      <div className="scroll-thin min-h-0 flex-1 overflow-y-auto px-6 pb-12">
        <motion.div key={tab} variants={secondaryGroup} initial="hidden" animate="show" className="space-y-4">
          {tab === 'general' && (
            <>
              <GlassCard variants={secondaryItem} className="p-5">
                <Row
                  title={t('set.language')}
                  desc={t('set.language.desc')}
                  control={
                    <Segmented
                      value={settings.lang}
                      layoutId="lang-pill"
                      onChange={(lang) => set('lang', lang)}
                      options={[
                        { id: 'en', label: t('set.english') },
                        { id: 'ar', label: t('set.arabic') },
                      ]}
                    />
                  }
                />
                <Row
                  title={t('set.startup')}
                  desc={t('set.startup.desc')}
                  control={<Toggle checked={settings.startup} onChange={(v) => set('startup', v)} label={t('set.startup')} />}
                />
                <Row
                  title={t('set.detect')}
                  desc={t('set.detect.desc')}
                  control={<Toggle checked={settings.detect} onChange={(v) => set('detect', v)} label={t('set.detect')} />}
                />
                <Row
                  title={t('set.notify')}
                  desc={t('set.notify.desc')}
                  control={<Toggle checked={settings.notify} onChange={(v) => set('notify', v)} label={t('set.notify')} />}
                />
                <Row
                  title={t('set.overlay')}
                  desc={t('set.overlay.desc')}
                  control={<Toggle checked={settings.overlay} onChange={(v) => set('overlay', v)} label={t('set.overlay')} />}
                />
              </GlassCard>

              <GlassCard variants={secondaryItem} className="p-5">
                <Row
                  title={t('set.behaviour')}
                  desc={t('set.behaviour.cut') + ' · ' + t('set.behaviour.slow')}
                  control={
                    <Segmented
                      value={settings.behaviour}
                      layoutId="behaviour-pill"
                      onChange={(v) => set('behaviour', v)}
                      options={[
                        { id: 'cut', label: t('set.behaviour.cut') },
                        { id: 'slow', label: t('set.behaviour.slow') },
                      ]}
                    />
                  }
                />
              </GlassCard>

              <GlassCard variants={secondaryItem} className="p-5">
                <Row
                  title={t('set.tray')}
                  desc={t('set.tray.desc')}
                  control={<Toggle checked={settings.tray} onChange={(v) => set('tray', v)} label={t('set.tray')} />}
                />
                <Row
                  title={t('set.hotkey')}
                  desc={t('set.hotkey.desc')}
                  control={
                    <Segmented
                      value={settings.hotkey}
                      layoutId="hotkey-pill"
                      onChange={(v) => set('hotkey', v)}
                      options={[
                        { id: 'f', label: 'Ctrl Shift F' },
                        { id: 'g', label: 'Ctrl Shift G' },
                        { id: 'none', label: t('set.none') },
                      ]}
                    />
                  }
                />
                <Row
                  title={t('set.delay')}
                  desc={t('set.delay.desc')}
                  control={
                    <Segmented
                      value={settings.delay}
                      layoutId="delay-pill"
                      onChange={(v) => set('delay', v)}
                      options={[
                        { id: 'none', label: t('set.none') },
                        { id: '10', label: '10 s' },
                        { id: '30', label: '30 s' },
                      ]}
                    />
                  }
                />
              </GlassCard>
            </>
          )}

          {tab === 'themes' && (
            <>
              <GlassCard variants={secondaryItem} className="p-5">
                <div className="flex items-center justify-between">
                  <div>
                    <p className="text-[12.5px] text-[var(--text-2)]">{t('set.theme')}</p>
                    <p className="mt-0.5 text-[11px] text-[var(--text-dim)]">{t('set.theme.desc')}</p>
                  </div>
                  <Sparkles className="h-4 w-4 text-[#f0b7c4]/70" />
                </div>
                <div className="mt-4 grid grid-cols-3 gap-3">
                  {THEMES.map((theme) => {
                    const active = settings.theme === theme.id;
                    const extra = theme.id === 'neon' ? 'col-span-3' : '';
                    return (
                      <motion.button
                        key={theme.id}
                        type="button"
                        onClick={() => set('theme', theme.id)}
                        whileHover={{ y: -2 }}
                        whileTap={{ scale: 0.985 }}
                        className={`relative overflow-hidden rounded-xl border p-3 text-start transition-colors ${extra} ${
                          active
                            ? 'border-[color-mix(in_srgb,var(--accent-line)_45%,transparent)] bg-[var(--accent)]/[0.14]'
                            : 'border-[color-mix(in_srgb,var(--tint)_20%,transparent)] bg-[color-mix(in_srgb,var(--tint)_5%,transparent)] hover:border-[color-mix(in_srgb,var(--tint)_32%,transparent)]'
                        }`}
                      >
                        <div className="flex gap-1.5">
                          {theme.dots.map((c) => (
                            <span key={c} className="h-3 w-3 rounded-full" style={{ backgroundColor: c }} />
                          ))}
                        </div>
                        <span className="mt-2.5 flex items-center justify-between gap-2 text-[11.5px] text-[var(--text-2)]">
                          {theme.name}
                          {active && <Check className="h-3.5 w-3.5 text-[#f0b7c4]" strokeWidth={3} />}
                        </span>
                      </motion.button>
                    );
                  })}
                </div>
              </GlassCard>

              <GlassCard variants={secondaryItem} className="p-5">
                <div className="flex items-center justify-between">
                  <div>
                    <p className="text-[12.5px] text-[var(--text-2)]">{t('set.palette')}</p>
                    <p className="mt-0.5 text-[11px] text-[var(--text-dim)]">{t('set.palette.desc')}</p>
                  </div>
                  <Palette className="h-4 w-4 text-[var(--accent-soft)]" />
                </div>
                <div className="mt-4 grid grid-cols-4 gap-3">
                  {PALETTES.map((pal) => {
                    const active = settings.palette === pal.id;
                    const extra = '';
                    return (
                      <motion.button
                        key={pal.id}
                        type="button"
                        onClick={() => set('palette', pal.id)}
                        whileHover={{ y: -2 }}
                        whileTap={{ scale: 0.985 }}
                        className={`relative overflow-hidden rounded-xl border p-3 text-start transition-colors ${extra} ${
                          active
                            ? 'border-[color-mix(in_srgb,var(--accent-line)_45%,transparent)] bg-[var(--accent)]/[0.14]'
                            : 'border-[color-mix(in_srgb,var(--tint)_20%,transparent)] bg-[color-mix(in_srgb,var(--tint)_5%,transparent)] hover:border-[color-mix(in_srgb,var(--tint)_32%,transparent)]'
                        }`}
                      >
                        <div className="flex gap-1.5">
                          {pal.dots.map((c) => (
                            <span key={c} className="h-3 w-3 rounded-full" style={{ backgroundColor: c }} />
                          ))}
                        </div>
                        <span className="mt-2.5 flex items-center justify-between gap-2 text-[11.5px] text-[var(--text-2)]">
                          {pal.name}
                          {active && <Check className="h-3.5 w-3.5 text-[var(--accent-soft)]" strokeWidth={3} />}
                        </span>
                      </motion.button>
                    );
                  })}
                </div>
              </GlassCard>

              <GlassCard variants={secondaryItem} className="p-5">
                <Row
                  title={t('set.accent')}
                  control={
                    <div className="flex gap-2">
                      {ACCENTS.map((a) => (
                        <button
                          key={a}
                          type="button"
                          onClick={() => set('accent', a)}
                          aria-label={a}
                          className={`h-6 w-6 rounded-full border-2 transition-transform ${
                            settings.accent === a
                              ? 'scale-110 border-[var(--text-strong)] outline outline-2 outline-offset-2 outline-[var(--text-strong)]'
                              : 'border-[color-mix(in_srgb,var(--tint)_30%,transparent)] outline outline-2 outline-offset-2 outline-transparent hover:scale-105'
                          }`}
                          style={{ backgroundColor: ACCENT_HEX[a] }}
                        />
                      ))}
                    </div>
                  }
                />
                <Row
                  title={t('set.reduceMotion')}
                  desc={t('set.reduceMotion.desc')}
                  control={
                    <Toggle checked={settings.reduceMotion} onChange={(v) => set('reduceMotion', v)} label={t('set.reduceMotion')} />
                  }
                />
              </GlassCard>
            </>
          )}

          {tab === 'system' && (
            <>
              <GlassCard variants={secondaryItem} className="p-5">
                <div className="flex items-center gap-2">
                  <Server className="h-4 w-4 text-[#f0b7c4]/80" />
                  <p className="text-[12.5px] text-[var(--text-2)]">{t('set.engine')}</p>
                </div>
                <dl className="mt-3 space-y-0 text-[11.5px]">
                  {[
                    [t('set.status'), t('set.running')],
                    [t('set.version'), snapshot.engine.version],
                    [t('set.driver'), snapshot.engine.driver],
                    [t('set.admin'), t('set.admin.yes')],
                    [t('set.host'), 'WebView2'],
                  ].map(([k, v]) => (
                    <div key={k} className="flex justify-between gap-3 border-t border-white/[0.06] py-2">
                      <dt className="text-[var(--text-dim)]">{k}</dt>
                      <dd className="text-[var(--text-2)]">{v}</dd>
                    </div>
                  ))}
                </dl>
              </GlassCard>

              <GlassCard variants={secondaryItem} className="p-5">
                <div className="flex items-center gap-2">
                  <HardDrive className="h-4 w-4 text-[var(--text-dim)]" />
                  <p className="text-[12.5px] text-[var(--text-2)]">{t('set.data')}</p>
                </div>
                <p className="mt-1 text-[11px] text-[var(--text-dim)]">{t('set.data.desc')}</p>
                <div className="mt-3 flex flex-wrap gap-2">
                  {[
                    { icon: FolderOpen, label: t('set.folder') },
                    { icon: Archive, label: t('set.backup') },
                    { icon: RotateCcw, label: t('set.restore') },
                  ].map((b) => (
                    <motion.button
                      key={b.label}
                      type="button"
                      whileHover={{ y: -1 }}
                      whileTap={{ scale: 0.98 }}
                      className="flex h-9 items-center gap-2 rounded-xl border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] px-3 text-[11.5px] text-[var(--text-2)] hover:bg-[#fff4ea]/[0.08]"
                    >
                      <b.icon className="h-3.5 w-3.5 text-[var(--text-dim)]" />
                      {b.label}
                    </motion.button>
                  ))}
                </div>
              </GlassCard>

              <GlassCard variants={secondaryItem} className="p-5">
                <p className="text-[12.5px] text-[var(--text-2)]">{t('set.about')}</p>
                <p className="mt-1 text-[11px] leading-relaxed text-[var(--text-dim)]">{t('set.noNetwork')}</p>
                <p className="mt-2 text-[11px] text-[var(--text-faint)]">FlowLock {snapshot.engine.version} · MIT</p>
              </GlassCard>
            </>
          )}
        </motion.div>
      </div>
    </div>
  );
}
