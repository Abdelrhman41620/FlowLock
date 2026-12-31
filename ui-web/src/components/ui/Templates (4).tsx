import { motion } from 'framer-motion';
import type { ReactNode } from 'react';
import { heroItem, lift, secondaryItem } from '../../lib/motion';
import AnimatedNumber from './AnimatedNumber';

// The three shapes the reference repeats. Every FlowLock tab is one of them, so
// the visual language is identical from screen to screen and only the numbers
// and the wording change.

export function Panel({
  children,
  className = '',
  variant = secondaryItem,
  edge = false,
}: {
  children: ReactNode;
  className?: string;
  variant?: typeof secondaryItem;
  // A light that crosses the top edge now and then. Only the screens that ask
  // for it get one; it is off entirely under reduced motion and game mode.
  edge?: boolean;
}) {
  return (
    <motion.div variants={variant} {...lift} className={`glass relative overflow-hidden ${className}`}>
      {edge ? (
        <div aria-hidden className="pointer-events-none absolute inset-x-0 top-0 h-px overflow-hidden">
          <span
            className="edge-light block h-px w-1/3"
            style={{ background: 'linear-gradient(90deg, transparent, rgba(255,240,235,0.6), transparent)' }}
          />
        </div>
      ) : (
        <div aria-hidden className="pointer-events-none absolute inset-x-0 top-0 h-px bg-gradient-to-r from-transparent via-[#fff4ea]/20 to-transparent" />
      )}
      {children}
    </motion.div>
  );
}

export function Kpi({
  label,
  value,
  unit,
  footer,
  tone = 'glass',
  ring,
}: {
  label: string;
  value: ReactNode;
  unit?: string;
  footer?: string;
  tone?: 'glass' | 'burgundy';
  ring?: number;
}) {
  const hot = tone === 'burgundy';
  return (
    <motion.div
      variants={heroItem}
      {...lift}
      className={`relative overflow-hidden rounded-2xl border p-4 ${
        hot ? 'burgundy' : 'border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.055] backdrop-blur-2xl shadow-glass'
      }`}
    >
      <div className="flex items-start justify-between gap-3">
        <div className="min-w-0">
          <p className={`text-[10.5px] uppercase tracking-[0.14em] ${hot ? 'text-[color-mix(in_srgb,var(--accent-ink)_80%,transparent)]' : 'text-[var(--text-dim)]'}`}>{label}</p>
          <div className="mt-1.5 flex items-baseline gap-1.5">
            <span className={`num text-[26px] font-semibold leading-none ${hot ? 'text-[var(--accent-ink-strong)]' : 'text-[var(--text-strong)]'}`}>{value}</span>
            {unit && <span className={`text-[10.5px] ${hot ? 'text-[color-mix(in_srgb,var(--accent-ink)_80%,transparent)]' : 'text-[var(--text-dim)]'}`}>{unit}</span>}
          </div>
          {footer && <p className={`mt-1.5 truncate text-[10.5px] ${hot ? 'text-[color-mix(in_srgb,var(--accent-ink)_70%,transparent)]' : 'text-[var(--text-dim)]'}`}>{footer}</p>}
        </div>
        {typeof ring === 'number' && <Ring value={ring} size={44} tone={hot ? 'light' : 'wine'} />}
      </div>
    </motion.div>
  );
}

export function Ring({ value, size = 120, tone = 'wine', label }: { value: number; size?: number; tone?: 'wine' | 'light'; label?: string }) {
  const r = size / 2 - 6;
  const c = 2 * Math.PI * r;
  const stroke = tone === 'light' ? 'var(--accent-ink)' : 'var(--accent-soft)';
  const track = tone === 'light' ? 'rgba(255,231,236,0.22)' : 'rgba(255,244,234,0.10)';
  return (
    <div className="relative grid place-items-center" style={{ width: size, height: size }}>
      <svg width={size} height={size} className="-rotate-90">
        <circle cx={size / 2} cy={size / 2} r={r} fill="none" stroke={track} strokeWidth={6} />
        <circle
          cx={size / 2}
          cy={size / 2}
          r={r}
          fill="none"
          stroke={stroke}
          strokeWidth={6}
          strokeLinecap="round"
          strokeDasharray={c}
          strokeDashoffset={c * (1 - Math.min(1, Math.max(0.001, value / 100)))}
          style={{ transition: 'stroke-dashoffset 900ms cubic-bezier(0.22, 1, 0.36, 1)' }}
        />
      </svg>
      <span className="absolute text-center">
        <span className={`num text-[13px] font-semibold ${tone === 'light' ? 'text-[var(--accent-ink-strong)]' : 'text-[var(--text-strong)]'}`}>
          <AnimatedNumber value={value} fromZero />%
        </span>
        {label && <span className="block text-[8.5px] uppercase tracking-wider text-[color-mix(in_srgb,var(--accent-ink)_70%,transparent)]">{label}</span>}
      </span>
    </div>
  );
}

export function Hero({
  eyebrow,
  title,
  value,
  unit,
  ring,
  ringLabel,
  buttons,
  children,
}: {
  eyebrow: string;
  title: string;
  value?: ReactNode;
  unit?: string;
  ring?: number;
  ringLabel?: string;
  buttons?: { label: string; primary?: boolean; onClick?: () => void; disabled?: boolean }[];
  children?: ReactNode;
}) {
  return (
    <motion.div variants={heroItem} className="burgundy relative overflow-hidden rounded-2xl p-5">
      <div aria-hidden className="pointer-events-none absolute -right-16 -top-20 h-56 w-56 rounded-full bg-[#ffb3c4]/20 blur-3xl" />
      <div className="relative flex items-start justify-between gap-4">
        <div className="min-w-0">
          <p className="text-[10.5px] uppercase tracking-[0.16em] text-[color-mix(in_srgb,var(--accent-ink)_80%,transparent)]">{eyebrow}</p>
          <h2 className="mt-1 truncate text-[19px] font-semibold tracking-tight text-[var(--accent-ink-strong)]">{title}</h2>
          {value !== undefined && (
            <div className="mt-3 flex items-baseline gap-2">
              <span className="num text-[38px] font-semibold leading-none text-[var(--accent-ink-strong)]">{value}</span>
              {unit && <span className="text-[11px] text-[color-mix(in_srgb,var(--accent-ink)_85%,transparent)]">{unit}</span>}
            </div>
          )}
          {buttons && (
            <div className="mt-4 flex flex-wrap gap-2">
              {buttons.map((b) => (
                <motion.button
                  key={b.label}
                  type="button"
                  onClick={b.onClick}
                  disabled={b.disabled}
                  whileHover={b.disabled ? undefined : { y: -1 }}
                  whileTap={b.disabled ? undefined : { scale: 0.98 }}
                  className={`flex h-8 items-center rounded-lg px-3 text-[11.5px] font-medium disabled:cursor-not-allowed disabled:opacity-55 ${
                    b.primary
                      ? 'bg-[var(--accent-ink-strong)] text-[var(--accent-deep)] hover:bg-white'
                      : 'border border-[color-mix(in_srgb,var(--accent-ink)_30%,transparent)] bg-[#5e1a2a]/30 text-[var(--accent-ink)] hover:bg-[#5e1a2a]/45'
                  }`}
                >
                  {b.label}
                </motion.button>
              ))}
            </div>
          )}
          {children}
        </div>
        {typeof ring === 'number' && <Ring value={ring} size={104} tone="light" label={ringLabel} />}
      </div>
    </motion.div>
  );
}

export function Bars({ values, labels }: { values: number[]; labels?: string[] }) {
  const max = Math.max(1, ...values);
  return (
    <div dir="ltr" className="flex h-[190px] items-stretch gap-[6px]">
      {values.map((v, i) => {
        const hot = i % 3 === 1;
        return (
          <div key={i} className="group flex h-full flex-1 flex-col items-center justify-end gap-1.5">
            <motion.div
              initial={{ height: 0 }}
              animate={{ height: `${Math.max(4, (v / max) * 100)}%` }}
              transition={{ type: 'spring', stiffness: 260, damping: 24, mass: 0.9, delay: 0.02 * i }}
              className={`w-full max-w-[10px] rounded-full ${hot ? 'bg-[var(--accent-soft)]' : 'bg-[#fff4ea]/20'}`}
            />
            {labels && i % 4 === 0 && <span className="text-[8.5px] text-[var(--text-faint)]">{labels[i]}</span>}
          </div>
        );
      })}
    </div>
  );
}

export function Donut({
  value,
  caption,
  size = 148,
  draw = true,
}: {
  value: number;
  caption: string;
  size?: number;
  // The arc draws itself once when the page opens, so the number is arrived at
  // rather than snapped to. Off under reduced motion: it starts at its value.
  draw?: boolean;
}) {
  const r = size / 2 - 10;
  const c = 2 * Math.PI * r;
  const offset = c * (1 - Math.min(1, Math.max(0, value / 100)));
  return (
    <div className="relative grid place-items-center" style={{ width: size, height: size }}>
      <svg width={size} height={size} className="-rotate-90">
        <circle cx={size / 2} cy={size / 2} r={r} fill="none" stroke="rgba(255,244,234,0.09)" strokeWidth={12} />
        <motion.circle
          cx={size / 2}
          cy={size / 2}
          r={r}
          fill="none"
          stroke="var(--accent)"
          strokeWidth={12}
          strokeLinecap="round"
          strokeDasharray={c}
          initial={{ strokeDashoffset: draw ? c : offset }}
          animate={{ strokeDashoffset: offset }}
          transition={{ duration: draw ? 1.15 : 0, ease: [0.22, 1, 0.36, 1] }}
        />
      </svg>
      <span className="absolute text-center">
        <span className="num block text-[24px] font-semibold text-[var(--text-strong)]">
          <AnimatedNumber value={value} fromZero />%
        </span>
        <span className="block text-[9.5px] uppercase tracking-wider text-[var(--text-dim)]">{caption}</span>
      </span>
    </div>
  );
}

export function BarRow({
  name,
  meta,
  value,
  tone = 'wine',
  icon,
  action,
}: {
  name: string;
  meta: ReactNode;
  value: number;
  tone?: 'wine' | 'sand';
  icon?: ReactNode;
  action?: ReactNode;
}) {
  return (
    <div className="py-2">
      <div className="flex items-center justify-between gap-3 text-[11.5px]">
        <span className="flex min-w-0 items-center gap-2">
          {icon && <span className="grid h-5 w-5 shrink-0 place-items-center">{icon}</span>}
          <span className="truncate text-[var(--text-2)]">{name}</span>
        </span>
        <span className="flex shrink-0 items-center gap-2">
          <span className="num text-[var(--text-dim)]">{meta}</span>
          {action}
        </span>
      </div>
      <div className="mt-1.5 h-[5px] w-full overflow-hidden rounded-full bg-[#fff4ea]/[0.07]">
        <motion.div
          initial={{ width: 0 }}
          animate={{ width: `${Math.min(100, value)}%` }}
          transition={{ type: 'spring', stiffness: 260, damping: 24, mass: 0.9 }}
          className={`h-full rounded-full ${tone === 'wine' ? 'bg-gradient-to-r from-[var(--accent-mid)] to-[var(--accent-soft)]' : 'bg-[#d9c7a3]/70'}`}
        />
      </div>
    </div>
  );
}

export function ClientCard({
  icon,
  name,
  primary,
  secondary,
  note,
  stack = false,
  iconBare = false,
}: {
  icon: ReactNode;
  name: string;
  primary: ReactNode;
  secondary: string;
  note?: string;
  stack?: boolean;
  // A program's own icon is drawn on the card's surface with nothing behind it.
  // The tile stays for the drawn glyphs the other screens use.
  iconBare?: boolean;
}) {
  const chip = (
    <span
      className={`grid h-9 w-9 shrink-0 place-items-center ${
        iconBare ? '' : 'rounded-xl border border-[#fff4ea]/10 bg-[color-mix(in_srgb,var(--sunken)_60%,transparent)] text-[#e9c9b6]'
      }`}
    >
      {icon}
    </span>
  );
  if (stack) {
    return (
      <motion.div
        variants={secondaryItem}
        {...lift}
        className="flex flex-col rounded-2xl border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] p-3.5 backdrop-blur-2xl"
      >
        <div className="flex items-start justify-between">
          {chip}
          <span className="num text-[15px] text-[var(--text-strong)]">{primary}</span>
        </div>
        <span className="mt-auto block min-w-0">
          <span className="block truncate text-[12px] text-[var(--text-2)]">{name}</span>
          <span className="block truncate text-[10.5px] text-[var(--text-dim)]">{secondary}</span>
          {note && <span className="mt-0.5 block truncate text-[10px] text-[var(--text-faint)]">{note}</span>}
        </span>
      </motion.div>
    );
  }
  return (
    <motion.div
      variants={secondaryItem}
      {...lift}
      className="flex items-center gap-3 rounded-2xl border border-[#fff4ea]/[0.10] bg-[#fff4ea]/[0.05] p-3 backdrop-blur-2xl"
    >
      {chip}
      <span className="min-w-0">
        <span className="block truncate text-[12px] text-[var(--text-2)]">{name}</span>
        <span className="block truncate text-[10.5px] text-[var(--text-dim)]">{secondary}</span>
        {note && <span className="block truncate text-[10px] text-[var(--text-faint)]">{note}</span>}
      </span>
      <span className="num ms-auto shrink-0 text-[12px] text-[var(--text-2)]">{primary}</span>
    </motion.div>
  );
}

export function SectionCard({
  title,
  hint,
  action,
  children,
  className = '',
  bodyClassName = '',
  edge = false,
}: {
  title: string;
  hint?: string;
  action?: ReactNode;
  children: ReactNode;
  className?: string;
  bodyClassName?: string;
  edge?: boolean;
}) {
  return (
    <Panel edge={edge} className={`p-5 ${className}`}>
      <div className="flex items-start justify-between gap-3">
        <div className="min-w-0">
          <h3 className="text-[12.5px] font-medium text-[var(--text-strong)]">{title}</h3>
          {hint && <p className="mt-0.5 text-[10.5px] text-[var(--text-dim)]">{hint}</p>}
        </div>
        {action}
      </div>
      <div className={`mt-3 ${bodyClassName}`}>{children}</div>
    </Panel>
  );
}
