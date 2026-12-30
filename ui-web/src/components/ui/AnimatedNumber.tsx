import { useEffect, useRef, useState } from 'react';
import { useApp } from '../../lib/app-state';

type Props = {
  value: number;
  format?: (v: number) => string;
  className?: string;
  /** Count-up length in ms. Skipped entirely when motion is suppressed. */
  duration?: number;
  /** Start at zero and count to the first value, the way the reference does. */
  fromZero?: boolean;
};

const easeOut = (p: number) => 1 - Math.pow(1 - p, 3);

// A number that slides to its new value. In game mode (or with reduce motion)
// it lands instantly: no rAF, no count-up, nothing to cost a frame.
export default function AnimatedNumber({
  value,
  format = (v) => v.toFixed(0),
  className = '',
  duration = 420,
  fromZero = false,
}: Props) {
  const { still, live } = useApp();
  const [shown, setShown] = useState(fromZero && !still ? 0 : value);
  const fromRef = useRef(fromZero && !still ? 0 : value);

  useEffect(() => {
    if (still || live) {
      fromRef.current = value;
      setShown(value);
      return;
    }
    const from = fromRef.current;
    const to = value;
    if (from === to) return;
    // A count-up from zero is longer than a value sliding to its next one: it
    // has the whole distance to cover and the eye is meant to follow it.
    const ms = from === 0 ? Math.max(duration, 700) : duration;
    const t0 = performance.now();
    let raf = 0;
    const tick = (now: number) => {
      const p = Math.min(1, (now - t0) / ms);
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
