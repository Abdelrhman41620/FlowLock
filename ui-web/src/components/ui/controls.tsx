import type { ReactNode } from 'react';

// The document's controls, in one place, so a screen composes them instead of
// redrawing them. Geometry and colour are the spec's; nothing here decides
// layout, so the same control reads the same on every screen.

type Tone = 'accent' | 'accent2' | 'good' | 'danger' | 'dim';

const TONE: Record<Tone, string> = {
  accent: 'var(--accent)',
  accent2: 'var(--accent2)',
  good: 'var(--good)',
  danger: 'var(--danger)',
  dim: 'var(--dim)',
};

// Tag: 11px, 5/1 padding, radius 3, the tone at 12% fill and 35% border, text in
// the tone itself. Sits 6px after whatever it labels.
export function Tag({ children, tone = 'dim' }: { children: ReactNode; tone?: Tone }) {
  const c = TONE[tone];
  return (
    <span
      className="inline-flex items-center rounded-[var(--r-tag)] px-[5px] py-[1px] text-[length:var(--fs-tag)] leading-[1.5]"
      style={{
        color: c,
        background: `color-mix(in srgb, ${c} 12%, transparent)`,
        border: `1px solid color-mix(in srgb, ${c} 35%, transparent)`,
      }}
    >
      {children}
    </span>
  );
}

// Keycap badge: a mono chord such as Ctrl + Alt + G.
export function Keycap({ keys }: { keys: string[] }) {
  return (
    <span className="inline-flex items-center gap-1">
      {keys.map((k, i) => (
        <span key={k} className="inline-flex items-center gap-1">
          {i > 0 && <span className="text-[length:var(--fs-tag)] text-[var(--dim)]">+</span>}
          <kbd className="rounded-[var(--r-tag)] border border-[var(--border)] bg-[var(--card-hi)] px-[5px] py-[1px] font-mono text-[length:var(--fs-tag)] text-[var(--text)]">
            {k}
          </kbd>
        </span>
      ))}
    </span>
  );
}

// Meter: 6px tall, radius 2, chassis track, filled in the tone. Thresholds are
// the caller's business; this only draws what it is given.
export function Meter({ value, tone = 'accent', height = 6 }: { value: number; tone?: Tone; height?: number }) {
  return (
    <div className="w-full overflow-hidden rounded-[2px] bg-[var(--bg-chassis)]" style={{ height }}>
      <div
        className="h-full rounded-[2px]"
        style={{ width: `${Math.min(100, Math.max(0, value))}%`, background: TONE[tone] }}
      />
    </div>
  );
}

// Precision rail: a 4px track with the filled span from the origin to a
// rectangular grab, and the live value printed beside it rather than trapped
// inside the grab.
export function RailSlider({
  value,
  min = 0,
  max = 100,
  step = 1,
  onChange,
  suffix = '',
}: {
  value: number;
  min?: number;
  max?: number;
  step?: number;
  onChange: (v: number) => void;
  suffix?: string;
}) {
  const pct = ((value - min) / (max - min)) * 100;
  return (
    <span className="flex items-center gap-3">
      <span className="relative flex h-[18px] w-[280px] items-center">
        <span className="absolute inset-x-0 top-1/2 h-1 -translate-y-1/2 rounded-[2px] bg-[var(--border)]" />
        <span
          className="absolute start-0 top-1/2 h-1 -translate-y-1/2 rounded-[2px] bg-[var(--accent)]"
          style={{ width: `${pct}%` }}
        />
        <span
          className="absolute top-1/2 h-[18px] w-2.5 -translate-y-1/2 rounded-[2px] bg-[var(--text)]"
          style={{ insetInlineStart: `calc(${pct}% - 5px)` }}
        />
        <input
          type="range"
          min={min}
          max={max}
          step={step}
          value={value}
          onChange={(e) => onChange(Number(e.target.value))}
          className="absolute inset-0 h-full w-full cursor-pointer opacity-0"
          aria-label={suffix || 'value'}
        />
      </span>
      <span dir="ltr" className="font-mono text-[length:var(--fs-mono)] text-[var(--text)]">
        {value}
        {suffix}
      </span>
    </span>
  );
}

// Segmented control: one unified container, 2px inner pad, the active segment
// filled with the accent and its label in the contrast ink the palette chose.
export function Segmented<T extends string>({
  options,
  value,
  onChange,
  ariaLabel,
}: {
  options: { value: T; label: string }[];
  value: T;
  onChange: (v: T) => void;
  ariaLabel: string;
}) {
  return (
    <div
      role="tablist"
      aria-label={ariaLabel}
      className="inline-flex h-[30px] max-w-full items-center gap-[2px] overflow-x-auto rounded-[var(--r-control)] border border-[var(--border)] bg-[var(--bg-chassis)] p-[2px]"
    >
      {options.map((o) => {
        const on = o.value === value;
        return (
          <button
            key={o.value}
            type="button"
            role="tab"
            aria-selected={on}
            onClick={() => onChange(o.value)}
            className={`h-full shrink-0 rounded-[3px] px-2.5 text-[length:var(--fs-caption)] transition-colors duration-150 ${
              on
                ? 'bg-[var(--accent)] font-medium text-[var(--accent-text)]'
                : 'text-[var(--dim)] hover:text-[var(--text)]'
            }`}
          >
            {o.label}
          </button>
        );
      })}
    </div>
  );
}

export function PrimaryButton({ children, onClick, disabled }: { children: ReactNode; onClick?: () => void; disabled?: boolean }) {
  return (
    <button
      type="button"
      onClick={onClick}
      disabled={disabled}
      className="inline-flex h-8 items-center rounded-[var(--r-control)] bg-[var(--accent)] px-3 text-[length:var(--fs-caption)] font-medium text-[var(--accent-text)] transition-colors duration-150 hover:bg-[color-mix(in_srgb,var(--accent)_86%,#FFFFFF)] disabled:cursor-not-allowed disabled:opacity-45"
    >
      {children}
    </button>
  );
}

export function SecondaryButton({ children, onClick, disabled }: { children: ReactNode; onClick?: () => void; disabled?: boolean }) {
  return (
    <button
      type="button"
      onClick={onClick}
      disabled={disabled}
      className="inline-flex h-8 items-center rounded-[var(--r-control)] border border-[color-mix(in_srgb,var(--border)_75%,var(--dim))] bg-[var(--card-hi)] px-3 text-[length:var(--fs-caption)] text-[var(--text)] transition-colors duration-150 hover:bg-[color-mix(in_srgb,var(--card-hi)_80%,var(--accent))] disabled:cursor-not-allowed disabled:opacity-45"
    >
      {children}
    </button>
  );
}

export function DangerButton({ children, onClick, disabled }: { children: ReactNode; onClick?: () => void; disabled?: boolean }) {
  return (
    <button
      type="button"
      onClick={onClick}
      disabled={disabled}
      className="inline-flex h-8 items-center rounded-[var(--r-control)] bg-[var(--danger)] px-3 text-[length:var(--fs-caption)] font-medium text-[#F8F9FA] transition-opacity duration-150 hover:opacity-90 disabled:cursor-not-allowed disabled:opacity-45"
    >
      {children}
    </button>
  );
}
