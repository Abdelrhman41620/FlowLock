import { motion } from 'framer-motion';

type Props = {
  checked: boolean;
  onChange: (next: boolean) => void;
  label: string;
  disabled?: boolean;
};

// The machined rocker from the document: 30 x 16, radius 3, a 10 x 10 thumb with
// a 2px radius, off is the chassis with a hairline, on is solid accent with the
// thumb in the contrast ink the palette chose. The 120ms ease-out stops ticking
// once it has settled - nothing here runs while the control is idle.
export default function Toggle({ checked, onChange, label, disabled = false }: Props) {
  return (
    <button
      type="button"
      role="switch"
      aria-checked={checked}
      aria-label={label}
      disabled={disabled}
      onClick={() => onChange(!checked)}
      className={`flex h-4 w-[30px] shrink-0 items-center rounded-[3px] border p-[2px] transition-colors duration-150 ${
        checked
          ? 'justify-end border-transparent bg-[var(--accent)]'
          : 'justify-start border-[color-mix(in_srgb,var(--border)_65%,var(--dim))] bg-[var(--bg-chassis)]'
      } ${disabled ? 'cursor-not-allowed opacity-40' : 'cursor-pointer'}`}
    >
      <motion.span
        layout
        transition={{ duration: 0.12, ease: 'easeOut' }}
        className="block h-2.5 w-2.5 rounded-[2px]"
        style={{ background: checked ? 'var(--accent-text)' : 'var(--dim)' }}
      />
    </button>
  );
}
