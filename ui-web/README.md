# FlowLock web UI (phase 1)

The new interface, built in web tech and drawn entirely from mock data. It does not
touch the shipping ImGui app, the engine, the installer or the release workflow. Phase 1
exists so the look, the motion and the Arabic layout can be reviewed before anything is
bound to the engine.

```
cd ui-web
npm install
npm run dev      # http://127.0.0.1:4173
npm run build    # dist/, relative asset paths, ready for WebView2
```

## What is here

| Path | What it is |
| --- | --- |
| `src/main.tsx` | Entry |
| `src/App.tsx` | `MotionConfig` (reducedMotion follows Game Mode) and the layout shell |
| `src/styles/index.css` | Tailwind plus the glass tokens: zinc-950 base, `border-white/10`, no pure black or white |
| `src/data/mockSnapshot.ts` | The mock payload, typed as the WebSocket feed the engine will send |
| `src/hooks/useEngineStream.ts` | Phase 1: mock file + local ticker. Phase 2: one `WebSocket` to `127.0.0.1`, same type, nothing else changes |
| `src/components/layout/Sidebar.tsx` | Three screens, update dot (frozen in Game Mode) |
| `src/components/layout/TopBar.tsx` | Engine status and the Game Mode button |
| `src/components/ui/GlassCard.tsx` | The one glass surface every panel is built from |
| `src/components/ui/AnimatedNumber.tsx` | Count-up; instant when motion is suppressed |
| `src/components/ui/Toggle.tsx` | `layoutId` spring knob, direction-aware for RTL |
| `src/components/charts/LatencyChart.tsx` | Recharts, `isAnimationActive={!gameMode}` |
| `src/pages/Dashboard.tsx` | Ping, loss, per-app usage, live chart, connection, game mode, ping guard |
| `src/pages/SpeedTest.tsx` | In-App and Router merged: Ping → Download → Upload → Results, then history |
| `src/pages/Settings.tsx` | Fixed tab bar over a scrolling container: General, Themes, System |
| `src/lib/i18n.ts`, `src/lib/app-state.tsx` | English/Arabic strings and the shared state (language, Game Mode, settings) |

Two files are beyond Gemini's list on purpose: `lib/i18n.ts` and `lib/app-state.tsx`.
Bilingual copy and the Game Mode flag have to live somewhere, and keeping them out of the
components is what lets every screen read from one place.

## Motion, as specified

- Cards and navigation: `{ type: 'spring', stiffness: 260, damping: 24, mass: 0.9 }`
- Buttons and hover: `{ type: 'spring', stiffness: 400, damping: 30 }`
- Fades: `0.18s`, `[0.22, 1, 0.36, 1]`. Nothing is linear.
- Screen open: header and status bar at 0ms; hero and KPI cards `staggerChildren 0.05`
  from `opacity 0, y 12`; charts and secondary lists after `0.15s`, `staggerChildren 0.04`.
- Only transform and opacity animate. The blur on a glass card is static; a card that
  moves, moves with `transform`.
- Game Mode: `MotionConfig reducedMotion="always"`, the mock ticker's rAF is cancelled,
  count-ups land instantly, the update dot stops pulsing, and the Recharts animation is off.

One deliberate exception: the speed-test ring animates `stroke-dashoffset`. It is a paint
property on a single small SVG stroke, not a filter or a layout change, and there is no
transform-only way to draw an arbitrary arc. Say the word and it becomes a stepped
transform instead.

## Local only

The UI makes no network request of any kind: no fonts fetched, no analytics, no polling.
The only timer is the local mock ticker, and it stops in Game Mode. When the binding phase
comes, the host pushes frames over `ws://127.0.0.1` and the UI still never calls the engine
synchronously.

## What the reference clip still has to settle

The 5-second "Dashboard V63" clip was not available, so these choices are mine and are the
first things to check against it:

1. **Glass density.** Fill is `white/4.5%` with a 24px radius and a 1px top highlight. The
   clip will say whether the glass should be milkier, tighter, or more transparent.
2. **Card radius and gaps.** 24px radius, 16px gutters. If V63 is squarer (12–16px) or
   airier, this is a token change in one file.
3. **Accent.** Emerald for download/live, sand for upload/baseline. The clip decides whether
   the accent is one colour or two.
4. **Sidebar width and type scale.** 236px rail, 13px labels, 15px screen title.
5. **Chart language.** A single area line with a dashed baseline and no grid fill. V63 may
   use bars, a stepped line, or a filled band.
6. **Gauge shape.** A 196px ring for the speed test; the clip may show an arc or a bar.
7. **Density of the app table.** Four columns now (app, rates, priority, block). V63 may show
   sparklines per row.
8. **Background.** Two soft radial washes (emerald, sand) over zinc-950. V63 may be flat or
   have a grain/noise layer.

## Screenshots

`screenshots/` holds all three screens in English and Arabic at 1440×900 (2× scale),
captured from the production build.

## Colour palettes

Every colour is a token declared on the root element in `src/styles/index.css`
(`--bg`, `--text`, `--text-strong`, `--text-2`, `--text-dim`, `--text-faint`,
`--tint`, `--sunken`, `--accent`, `--accent-deep`, `--accent-mid`,
`--accent-soft`, `--accent-line`, `--accent-ink`, `--accent-ink-strong`).
Four palettes ship: `burgundy` (default), `teal`, `indigo`, `cream`. Pick one
with `?palette=teal` on the URL or by setting `<html data-palette="teal">`;
layout, type and motion are identical in all four. `cream` is the only light
palette and carries its own glass override, because a light frosted tint
disappears on a light background.
