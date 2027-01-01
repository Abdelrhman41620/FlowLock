import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import { readFileSync } from 'node:fs';

// The interface names its own build on the About page. It used to be a literal
// in the source, which meant the page shipped inside 2.1.3 still called itself
// 2.1.2: a number that can go stale is taken from package.json instead, and the
// release bumps that file with the app's version.
const pkg = JSON.parse(readFileSync(new URL('./package.json', import.meta.url), 'utf-8'));

// The build is hosted by WebView2 from a local folder, so every asset path is
// relative. Nothing here talks to the network: no proxy, no remote fonts.
export default defineConfig({
  base: './',
  define: { __UI_BUILD__: JSON.stringify(pkg.version) },
  plugins: [react()],
  server: { host: '127.0.0.1', port: 4173, strictPort: true },
  preview: { host: '127.0.0.1', port: 4173, strictPort: true },
  build: { outDir: 'dist', assetsInlineLimit: 4096 },
});
