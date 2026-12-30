# Drop-in for the flowlock path on vyron-gg.web.app

Nothing else on the site is generated or touched. Both destinations already exist on the live site:

  flowlock/index.html      ->  /flowlock/index.html
  downloads/FlowLock-2.0.4-setup.bin  ->  /downloads/FlowLock-2.0.4-setup.bin
  flowlock/version.json    ->  /flowlock/version.json
  downloads/SHA256SUMS.txt ->  /downloads/SHA256SUMS.txt

The page is the live page edited, not rewritten: same design, same assets it already loads from the site
(/assets/site.css, /assets/releases.css, /assets/site.js, /assets/flowlock-logo.png, the shared header and
footer), so those must stay exactly as they are. Its text is bilingual through the existing data-dlen/data-dlar
attributes.

Changed on the page: version, size and SHA-256 now come from the real installer; the download button points at
/downloads/FlowLock-2.0.4-setup.bin and offers the name FlowLock-2.0.4-setup.exe; the what's-new section describes 2.0.4; the install step names the
new file; the rollback links are 1.3.1 at /downloads/FlowLock-1.3.1-setup.bin, 1.3.0 at
/downloads/FlowLock-1.3.0-setup.bin and 1.2.0 at /downloads/FlowLock-Setup-1.2.0-8ba3214b.bin.

The .exe name is the publisher's job: its 302 from the .exe URL to the .bin with Content-Disposition is the POOF
pattern, so no headers are shipped here. The button also carries download="FlowLock-2.0.4-setup.exe".

Nothing in this artifact is published by CI. The gate is the VPN connect test on the app's own code.
