import { useEffect, useRef, useState } from 'react';
import { useApp } from '../../lib/app-state';

type Props = {
  value: number;
  format?: (v: number) => string;
  className?: string;
  /** Count-up length in ms. Skipped entirely when motion is suppressed. */
  duration?: number;
};

const easeOut = (p: number) => 1 - Math.pow(1 - p, 3);

// A number that slides to its new value. In game mode (or with reduce motion)
// it lands instantly: no rAF, no count-up, nothing to cost a frame.
export default function AnimatedNumber({ value, format = (v) => v.toFixed(0), className = '', duration = 420 }: Props) {
  const { still, live } = useApp();
  const [shown, setShown] = useState(value);
  const fromRef = useRef(value);

  useEffect(() => {
    if (still || live) {
      fromRef.current = value;
      setShown(value);
      return;
    }
    const from = fromRef.current;
    const to = value;
    if (from === to) return;
    const t0 = performance.now();
    let raf = 0;
    const tick = (now: number) => {
      const p = Math.min(1, (now - t0) / duration);
      setShown(from + (to - from) * easeOut(p));
      if (p < 1) {
        raf = requestAnimationFrame(tick);
      } else {
        fromRef.current = to;
      }
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  }, [value, still, live, duration]);

  return <span className={className}>{format(shown)}</span>;
}
