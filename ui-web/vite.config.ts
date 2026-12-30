import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';

// The build is hosted by WebView2 from a local folder, so every asset path is
// relative. Nothing here talks to the network: no proxy, no remote fonts.
export default defineConfig({
  base: './',
  plugins: [react()],
  server: { host: '127.0.0.1', port: 4173, strictPort: true },
  preview: { host: '127.0.0.1', port: 4173, strictPort: true },
  build: { outDir: 'dist', assetsInlineLimit: 4096 },
});
