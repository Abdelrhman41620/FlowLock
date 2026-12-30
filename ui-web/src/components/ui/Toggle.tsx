import { motion } from 'framer-motion';
import { springButton } from '../../lib/motion';

type Props = {
  checked: boolean;
  onChange: (next: boolean) => void;
  label: string;
  disabled?: boolean;
};

// The knob is a layout-animated element: it springs from one side to the other,
// and because the track is a flex row the direction follows the document (RTL
// included) with no separate code path.
export default function Toggle({ checked, onChange, label, disabled = false }: Props) {
  return (
    <button
      type="button"
      role="switch"
      aria-checked={checked}
      aria-label={label}
      disabled={disabled}
      onClick={() => onChange(!checked)}
      className={`flex h-6 w-11 shrink-0 items-center rounded-full border px-[3px] transition-colors duration-200 ${
        checked ? 'justify-end border-[color-mix(in_srgb,var(--accent-line)_40%,transparent)] bg-[color-mix(in_srgb,var(--accent)_30%,transparent)]' : 'justify-start border-[color-mix(in_srgb,var(--tint)_30%,transparent)] bg-[color-mix(in_srgb,var(--tint)_16%,transparent)]'
      } ${disabled ? 'cursor-not-allowed opacity-40' : 'cursor-pointer hover:border-[color-mix(in_srgb,var(--tint)_42%,transparent)]'}`}
    >
      <motion.span
        layout
        transition={springButton}
        className={`h-[18px] w-[18px] rounded-full shadow-[0_2px_6px_rgba(0,0,0,0.45)] ${
          checked ? 'bg-[var(--accent-soft)]' : 'bg-[color-mix(in_srgb,var(--tint)_70%,transparent)]'
        }`}
      />
    </button>
  );
}
