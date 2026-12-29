/* VYRON store: Steam review chips on game cards. Read-only; separate from the app bundle.
   Data: Firestore content/ratings (percent positive, review count, Steam label), exact name key only.
   No data, no chip. Safe to remove: delete the script tag. */
(function () {
  if (window.__vyRateChips) return; window.__vyRateChips = 1;
  var URL_ = 'https://firestore.googleapis.com/v1/projects/vyron-85e29/databases/(default)/documents/content/ratings?key=AIzaSyCdN0ub-7delhWYpGCap2mrwgoNFM4mGps';
  var st = document.createElement('style'); st.textContent = '.vy-rate{display:flex;width:fit-content;margin:2px 0;align-items:center;gap:3px;font-size:11px;font-weight:800;color:#ffd166;white-space:nowrap}.vy-rate b{font-size:11px;line-height:1}.vy-rate i{font-style:normal;font-weight:700;color:var(--vy-ink3,#8b8fa3);margin-inline-start:2px}'; (document.head||document.documentElement).appendChild(st);
  var map = null, busy = false, pending = false;
  function key(name) {
    var n = String(name || '').replace(/\s*(-\s*)?\bPC\b.*$/i, '').replace(/\s*\b(Steam|Xbox|PS\d)\b.*$/i, '').replace(/\s*-\s*$/, '').trim();
    return n.toLowerCase().replace(/[^a-z0-9]+/g, '');
  }
  function kfmt(n) { return n >= 1e6 ? (n / 1e6).toFixed(1).replace(/\.0$/, '') + 'M' : n >= 1e3 ? Math.round(n / 1e3) + 'K' : String(n); }
  function isAr() { return document.documentElement.dir === 'rtl' || /^ar/i.test(document.documentElement.lang || '') || !!document.querySelector('.vy-app[dir=rtl],[dir=rtl] .vy-app'); }
  function chip(r, ar) {
    var tip = (r[2] ? r[2] + ' \u00b7 ' : '') + r[0] + '% \u00b7 ' + Number(r[1]).toLocaleString('en-US') + (ar ? ' \u062a\u0642\u064a\u064a\u0645 \u0639\u0644\u0649 \u0633\u062a\u064a\u0645' : ' reviews on Steam');
    var s = document.createElement('span');
    s.className = 'vy-rate'; s.setAttribute('data-vyrate', '1'); s.title = tip; s.setAttribute('aria-label', tip);
    var b = document.createElement('b'); b.textContent = '\u2605'; s.appendChild(b);
    s.appendChild(document.createTextNode(' ' + (r[0] / 20).toFixed(1)));
    var i = document.createElement('i'); i.textContent = kfmt(r[1]); s.appendChild(i);
    s.setAttribute('data-k', '');
    return s;
  }
  function apply() {
    if (!map) return; busy = true;
    try {
      var ar = isAr();
      var titles = document.querySelectorAll('.vy-list-row-title, .vy-fd-name');
      for (var t = 0; t < titles.length; t++) {
        var el = titles[t];
        if (!el.classList.contains('vy-fd-name') && !el.closest('.vy-store-item')) continue;
        var name = el.textContent, k = key(name);
        var ex = el.nextElementSibling && el.nextElementSibling.hasAttribute('data-vyrate') ? el.nextElementSibling : null;
        var r = map[k];
        var ok = r && r[0] && r[1] >= 10;
        if (!ok) { if (ex) ex.remove(); continue; }
        if (ex && ex.getAttribute('data-k') === k + (ar ? 'a' : 'e')) continue;
        if (ex) ex.remove();
        var c = chip(r, ar); c.setAttribute('data-k', k + (ar ? 'a' : 'e'));
        el.insertAdjacentElement('afterend', c);
      }
    } catch (e) {} busy = false;
  }
  function schedule() { if (pending) return; pending = true; setTimeout(function () { pending = false; apply(); }, 150); }
  fetch(URL_).then(function (r) { return r.ok ? r.json() : null; }).then(function (j) {
    var d = j && j.fields && j.fields.data && j.fields.data.stringValue; if (!d) return;
    var p = JSON.parse(d); map = p && p.r || null; apply();
  }).catch(function () {});
  new MutationObserver(function () { if (!busy) schedule(); }).observe(document.documentElement, { childList: true, subtree: true });
})();

/* VYRON store: branded tile for cards with no usable cover (no image, or the image failed to load).
   Read-only DOM fallback. Cards with a working cover are never touched. Safe to remove with the script tag. */
(function () {
  if (window.__vyTiles) return; window.__vyTiles = 1;
  var BR = [[/blizzard|battle\.net/i, '#0b6fd1', '#0a2a5c'], [/xbox|game pass/i, '#2fa84f', '#0d3b1c'], [/playstation|\bps\d?\b|psn/i, '#2a6fdb', '#0b1d4a'], [/steam/i, '#2a475e', '#10202c'], [/razer/i, '#2ecc40', '#0a2a10'], [/nintendo/i, '#e60012', '#4a0006'], [/riot|valorant|league/i, '#d13639', '#3a0d10'], [/google play|itunes|apple/i, '#34a853', '#10331a']];
  var PAL = [['#7c3aed', '#1e1b4b'], ['#0ea5e9', '#0c2a43'], ['#f97316', '#431407'], ['#ec4899', '#3b0a24'], ['#14b8a6', '#06302b'], ['#eab308', '#3d2f03']];
  function esc(s) { return String(s).replace(/[&<>"']/g, function (c) { return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]; }); }
  function tile(name) {
    var a, b, i, h = 0; for (i = 0; i < BR.length; i++) if (BR[i][0].test(name)) { a = BR[i][1]; b = BR[i][2]; break; }
    if (!a) { for (i = 0; i < name.length; i++) h = (h * 31 + name.charCodeAt(i)) >>> 0; var p = PAL[h % PAL.length]; a = p[0]; b = p[1]; }
    var words = name.replace(/\s+(PC|Key|Gift Card)\b.*$/i, '').split(/\s+/), lines = [], cur = '';
    words.forEach(function (w) { if ((cur + ' ' + w).trim().length > 16 && cur) { lines.push(cur); cur = w; } else cur = (cur + ' ' + w).trim(); }); if (cur) lines.push(cur);
    lines = lines.slice(0, 4);
    var y0 = 150 - (lines.length - 1) * 17, t = lines.map(function (l, k) { return '<text x="200" y="' + (y0 + k * 34) + '" text-anchor="middle" font-family="Arial,sans-serif" font-weight="800" font-size="28" fill="#fff">' + esc(l) + '</text>'; }).join('');
    var svg = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 400 300"><defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="' + a + '"/><stop offset="1" stop-color="' + b + '"/></linearGradient></defs><rect width="400" height="300" fill="url(#g)"/><circle cx="340" cy="40" r="90" fill="#fff" opacity=".07"/><circle cx="40" cy="280" r="110" fill="#fff" opacity=".06"/>' + t + '</svg>';
    return 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(svg);
  }
  function fix(th) {
    var card = th.closest('.vy-store-item'); if (!card) return;
    var tt = card.querySelector('.vy-list-row-title,.vy-fd-name'); var name = tt ? tt.textContent.trim() : ''; if (!name) return;
    var im = th.querySelector('img');
    if (im && im.dataset.vyTile) return;
    if (!im) { var f = th.querySelector('.vy-thumb-fallback'); if (!f) return; im = document.createElement('img'); im.alt = name; im.dataset.vyTile = '1'; im.src = tile(name); th.insertBefore(im, th.firstChild); f.style.display = 'none'; var ic = th.querySelector('svg'); if (ic) ic.style.display = 'none'; return; }
    if (im.complete && im.naturalWidth === 0 && im.src) { im.dataset.vyTile = '1'; im.src = tile(name); }
    else if (!im.complete && !im.dataset.vyWatch) { im.dataset.vyWatch = '1'; im.addEventListener('error', function () { if (!im.dataset.vyTile) { im.dataset.vyTile = '1'; im.src = tile(name); } }); }
  }
  var t = null;
  function scan() { t = null; try { document.querySelectorAll('.vy-store-thumb').forEach(fix); } catch (e) {} }
  function sched() { if (!t) t = setTimeout(scan, 400); }
  new MutationObserver(sched).observe(document.documentElement, { childList: true, subtree: true });
  setInterval(scan, 3000); sched();
})();
