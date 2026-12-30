import { useRef } from 'react';
import { Area, AreaChart, CartesianGrid, ReferenceLine, ResponsiveContainer, Tooltip, XAxis, YAxis } from 'recharts';
import { useApp } from '../../lib/app-state';

// First paint keeps its full draw; coming back to the screen redraws fast, so
// switching tabs never looks like a slow load.
let painted = false;

// Recharts draws in SVG, so the chart keeps its own animation switch: in game
// mode it is off, exactly like every rAF in the app.
export default function LatencyChart() {
  const { snapshot, gameMode, live } = useApp();
  const data = snapshot.ping.history;
  const max = Math.max(60, ...data.map((d) => d.ms));
  const duration = useRef(painted ? 350 : 450).current;
  painted = true;

  return (
    // Charts stay left-to-right in both languages: time reads the same way.
    <div dir="ltr" className="h-[200px] w-full">
      <ResponsiveContainer width="100%" height="100%">
        <AreaChart data={data} margin={{ top: 6, right: 18, bottom: 0, left: -18 }}>
          <defs>
            <linearGradient id="pingFill" x1="0" y1="0" x2="0" y2="1">
              <stop offset="0%" stopColor="#6ee7b7" stopOpacity={0.28} />
              <stop offset="100%" stopColor="#6ee7b7" stopOpacity={0} />
            </linearGradient>
          </defs>
          <CartesianGrid stroke="rgba(255,255,255,0.05)" vertical={false} />
          <XAxis
            dataKey="t"
            tickFormatter={(v: number) => `${Math.round((data[data.length - 1].t - v) / 1000)}s`}
            interval={11}
            tickLine={false}
            axisLine={false}
            tickMargin={8}
            reversed
          />
          <YAxis
            domain={[0, Math.ceil(max / 10) * 10]}
            tickLine={false}
            axisLine={false}
            width={44}
            tickFormatter={(v: number) => `${v}`}
          />
          <ReferenceLine y={snapshot.ping.baselineMs} stroke="rgba(217,199,163,0.45)" strokeDasharray="4 6" />
          <Tooltip
            cursor={{ stroke: 'rgba(255,255,255,0.18)', strokeWidth: 1 }}
            contentStyle={{
              background: 'rgba(9,9,11,0.92)',
              border: '1px solid rgba(255,255,255,0.12)',
              borderRadius: 12,
              padding: '8px 10px',
              fontSize: 11.5,
              color: '#e4e4e7',
              boxShadow: '0 20px 40px -24px rgba(0,0,0,0.9)',
            }}
            labelFormatter={() => ''}
            formatter={(value: number) => [`${value} ms`, '']}
          />
          <Area
            type="monotone"
            dataKey="ms"
            stroke="#6ee7b7"
            strokeWidth={2}
            fill="url(#pingFill)"
            dot={false}
            activeDot={{ r: 3.5, fill: '#6ee7b7', stroke: '#09090b', strokeWidth: 2 }}
            isAnimationActive={!gameMode && !live}
            animationDuration={duration}
          />
        </AreaChart>
      </ResponsiveContainer>
    </div>
  );
}
