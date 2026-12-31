import { Area, AreaChart, CartesianGrid, ReferenceLine, ResponsiveContainer, Tooltip, XAxis, YAxis } from 'recharts';
import { useApp } from '../../lib/app-state';

// One measured line, drawn from readings a page actually collected from the
// engine's own frames. It has no mock data of its own: give it fewer than two
// readings and it draws nothing, and the page says why.
export type PingSample = { t: number; ms: number };

// Charts stay left-to-right in both languages: time reads the same way.
export default function LatencyChart({
  data,
  baseline,
  height = 200,
}: {
  data: PingSample[];
  baseline: number;
  height?: number | string;
}) {
  const { still } = useApp();
  if (data.length < 2) return null;
  // The window hugs the readings instead of starting at zero: a line that sits
  // flat against the top of a 0-based axis shows nothing about the line.
  const lo = Math.min(baseline, ...data.map((d) => d.ms));
  const hi = Math.max(baseline, ...data.map((d) => d.ms));
  const floor = Math.max(0, Math.floor((lo - 3) / 5) * 5);
  const ceiling = Math.ceil((hi + 2) / 5) * 5;

  return (
    <div dir="ltr" className="w-full" style={{ height }}>
      <ResponsiveContainer width="100%" height="100%">
        <AreaChart data={data} margin={{ top: 6, right: 18, bottom: 0, left: -18 }}>
          <defs>
            <linearGradient id="pingFill" x1="0" y1="0" x2="0" y2="1">
              <stop offset="0%" stopColor="var(--accent)" stopOpacity={0.30} />
              <stop offset="100%" stopColor="var(--accent)" stopOpacity={0} />
            </linearGradient>
          </defs>
          <CartesianGrid stroke="rgba(255,244,234,0.05)" vertical={false} />
          <XAxis
            dataKey="t"
            tickFormatter={(v: number) => {
              const sec = (v - data[0].t) / 1000;
              return sec < 20 ? `${sec.toFixed(1)}s` : `${Math.round(sec)}s`;
            }}
            interval="preserveStartEnd"
            minTickGap={48}
            tickLine={false}
            axisLine={false}
            tickMargin={8}
            tick={{ fill: 'var(--text-faint)', fontSize: 9.5 }}
          />
          <YAxis
            domain={[floor, ceiling]}
            tickCount={4}
            allowDecimals={false}
            tickLine={false}
            axisLine={false}
            width={44}
            tick={{ fill: 'var(--text-faint)', fontSize: 9.5 }}
            tickFormatter={(v: number) => `${v}`}
          />
          <ReferenceLine y={baseline} stroke="rgba(217,199,163,0.45)" strokeDasharray="4 6" />
          <Tooltip
            cursor={{ stroke: 'rgba(255,244,234,0.18)', strokeWidth: 1 }}
            contentStyle={{
              background: 'rgba(22,17,15,0.94)',
              border: '1px solid rgba(255,244,234,0.12)',
              borderRadius: 12,
              padding: '8px 10px',
              fontSize: 11.5,
              color: 'var(--text-strong)',
              boxShadow: '0 20px 40px -24px rgba(0,0,0,0.9)',
            }}
            labelFormatter={() => ''}
            formatter={(value: number) => [`${value} ms`, '']}
          />
          <Area
            type="monotone"
            dataKey="ms"
            stroke="var(--accent-soft)"
            strokeWidth={2}
            fill="url(#pingFill)"
            dot={false}
            activeDot={{ r: 3.5, fill: 'var(--accent-soft)', stroke: 'var(--bg)', strokeWidth: 2 }}
            isAnimationActive={!still}
            animationDuration={350}
          />
        </AreaChart>
      </ResponsiveContainer>
    </div>
  );
}
