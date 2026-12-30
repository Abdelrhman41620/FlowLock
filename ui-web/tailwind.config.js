/** @type {import('tailwindcss').Config} */
export default {
  content: ['./index.html', './src/**/*.{ts,tsx}'],
  theme: {
    extend: {
      colors: {
        // No pure black and no pure white anywhere: the darkest surface is
        // zinc-950, the brightest text is zinc-100.
        ink: '#09090b',
        accent: '#6ee7b7',
        sand: '#d9c7a3',
      },
      fontFamily: {
        sans: [
          'Segoe UI Variable Text',
          'Segoe UI',
          'Noto Sans Arabic',
          'Tahoma',
          'ui-sans-serif',
          'system-ui',
          'sans-serif',
        ],
      },
      boxShadow: {
        glass: 'inset 0 1px 0 0 rgba(255,255,255,0.06), 0 24px 48px -28px rgba(0,0,0,0.85)',
        lift: 'inset 0 1px 0 0 rgba(255,255,255,0.08), 0 30px 60px -30px rgba(0,0,0,0.9)',
      },
    },
  },
  plugins: [],
};
