import type { Transition, Variants } from 'framer-motion';

// One place for the motion language. Gemini's spec, verbatim numbers.
// Nothing in this app eases linearly, and nothing animates blur: a card that
// carries backdrop-blur moves with transform, never with filter.

export const springBase: Transition = { type: 'spring', stiffness: 260, damping: 24, mass: 0.9 };
export const springButton: Transition = { type: 'spring', stiffness: 400, damping: 30 };

// The screen change, from the reference clip: the page blurs and grows a
// little, then the new screen comes back into focus. No sliding.
export const screenIn = {
  initial: { opacity: 0, scale: 1.02, filter: 'blur(14px)' },
  animate: { opacity: 1, scale: 1, filter: 'blur(0px)' },
  exit: { opacity: 0, scale: 1.008, filter: 'blur(10px)' },
  transition: { duration: 0.34, ease: [0.22, 1, 0.36, 1] },
} as const;

// A card arriving the way the clip's status card does: out of a heavy blur into
// focus, with a short rise. The blur is the movement.
export const focusPull = {
  hidden: { opacity: 0, scale: 0.97, filter: 'blur(18px)' },
  show: { opacity: 1, scale: 1, filter: 'blur(0px)', transition: { duration: 0.55, ease: [0.22, 1, 0.36, 1] } },
} as const;

// Every card lifts 5px under the pointer and settles back. No shadow change, no
// colour change: the lift is the whole answer.
export const lift = { whileHover: { y: -5 }, transition: { type: 'spring', stiffness: 380, damping: 28 } } as const;

// Fade / opacity only.
export const fade = { duration: 0.18, ease: [0.22, 1, 0.36, 1] } as const;

// Screen open: header and status bar at 0ms.
export const headerIn: Variants = {
  hidden: { opacity: 0 },
  show: { opacity: 1, transition: { ...fade } },
};

// Hero and KPI cards: 0.05 apart, each rising 12px.
export const heroGroup: Variants = {
  hidden: {},
  show: { transition: { staggerChildren: 0.05 } },
};

export const heroItem: Variants = {
  hidden: { opacity: 0, y: 12 },
  show: { opacity: 1, y: 0, transition: springBase },
};

// Charts and secondary lists: start after 0.15s, 0.04 apart.
export const secondaryGroup: Variants = {
  hidden: {},
  show: { transition: { delayChildren: 0.06, staggerChildren: 0.04 } },
};

export const secondaryItem: Variants = {
  hidden: { opacity: 0, y: 12 },
  show: { opacity: 1, y: 0, transition: springBase },
};

// A list that reveals row by row, used inside secondary cards.
export const rowGroup: Variants = {
  hidden: {},
  show: { transition: { staggerChildren: 0.04 } },
};

export const rowItem: Variants = {
  hidden: { opacity: 0, y: 8 },
  show: { opacity: 1, y: 0, transition: springBase },
};

// The press feel on every button.
export const press = {
  whileHover: { scale: 1.02 },
  whileTap: { scale: 0.97 },
  transition: springButton,
};
