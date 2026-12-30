import { motion, type Variants } from 'framer-motion';
import type { ReactNode } from 'react';
import { springBase } from '../../lib/motion';

type Props = {
  children: ReactNode;
  className?: string;
  variants?: Variants;
  /** A card that reacts to the pointer: lifted a hair, never blurred. */
  interactive?: boolean;
};

// Every panel on every screen is this one surface. The blur lives on the
// element once and never animates; movement is transform only.
export default function GlassCard({ children, className = '', variants, interactive = false }: Props) {
  return (
    <motion.div
      variants={variants}
      whileHover={
        interactive
          ? { y: -2, boxShadow: 'inset 0 1px 0 0 rgba(255,255,255,0.08), 0 30px 60px -30px rgba(0,0,0,0.9)' }
          : undefined
      }
      transition={springBase}
      className={`glass relative overflow-hidden ${className}`}
    >
      <div
        aria-hidden
        className="pointer-events-none absolute inset-x-0 top-0 h-px bg-gradient-to-r from-transparent via-white/15 to-transparent"
      />
      {children}
    </motion.div>
  );
}
