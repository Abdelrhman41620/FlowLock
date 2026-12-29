/* VYRON app skin — chrome injection (top bar, icon rail, hero copy, ticker).
   Pure DOM layer on top of the app; it never touches app state or Firestore. */
(function () {
  if (window.__vxSkin) return;
  window.__vxSkin = 1;
  try{document.querySelectorAll('.vx-rail,.vx-top').forEach(function(n){n.remove()});}catch(e){}

  var ICON = {
    clip: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M5 4h14v16H5z"/><path d="M10 9l5 3-5 3z"/></svg>',
    bell: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M18 8a6 6 0 1 0-12 0c0 7-3 8-3 8h18s-3-1-3-8"/><path d="M13.7 21a2 2 0 0 1-3.4 0"/></svg>',
    users: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M17 21v-2a4 4 0 0 0-4-4H6a4 4 0 0 0-4 4v2"/><circle cx="9.5" cy="7" r="4"/><path d="M22 21v-2a4 4 0 0 0-3-3.9"/></svg>',
    mic: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M12 2a3 3 0 0 0-3 3v6a3 3 0 0 0 6 0V5a3 3 0 0 0-3-3z"/><path d="M19 10v1a7 7 0 0 1-14 0v-1"/><path d="M12 18v4"/></svg>',
    trophy: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M8 21h8"/><path d="M12 17v4"/><path d="M7 4h10v5a5 5 0 0 1-10 0z"/><path d="M17 5h3v2a3 3 0 0 1-3 3"/><path d="M7 5H4v2a3 3 0 0 0 3 3"/></svg>',
    play: '<svg viewBox="0 0 24 24" fill="currentColor"><path d="M6 3l15 9-15 9z"/></svg>',
    dl: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><path d="M12 3v12"/><path d="M7 11l5 5 5-5"/><path d="M4 21h16"/></svg>',
    search: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><circle cx="11" cy="11" r="7"/><path d="M20 20l-3.5-3.5"/></svg>'
  };

  var railEl = null, topEl = null, mo = null, pending = false;

  function $(s, r) { return (r || document).querySelector(s); }
  function $$(s, r) { return Array.prototype.slice.call((r || document).querySelectorAll(s)); }
  function desk() { return document.body.classList.contains('vy-desktop'); }
  function navItems() { return $$('.vy-dock-nav .vy-dock-item'); }
  function label(el) { var l = el && el.querySelector('.vy-dock-label'); return (l ? l.textContent : (el ? el.textContent : '')).trim(); }
  function clickNav(name) {
    var it = navItems().filter(function (b) { return new RegExp('^' + name + '$', 'i').test(label(b)); })[0];
    if (it) it.click();
    return !!it;
  }
  function el(tag, cls, html) {
    var e = document.createElement(tag);
    if (cls) e.className = cls;
    if (html != null) e.innerHTML = html;
    return e;
  }
  function sleep(ms) { return new Promise(function (r) { setTimeout(r, ms); }); }

  /* ---------- icon rail ---------- */
  function buildRail() {
    if (railEl && railEl.isConnected) return;
    var items = navItems();
    if (!items.length) return;
    var rail = el('aside', 'vx-rail');
    var top = el('div', 'vx-rail-group');
    items.forEach(function (it, i) {
      var b = el('button', 'vx-rail-btn');
      b.type = 'button';
      b.dataset.idx = String(i);
      var svg = it.querySelector('svg');
      if (svg) b.appendChild(svg.cloneNode(true));
      var nm = label(it);
      b.title = nm;
      b.setAttribute('aria-label', nm);
      b.addEventListener('click', function () { var cur = navItems()[i]; if (cur) cur.click(); });
      top.appendChild(b);
    });
    rail.appendChild(top);

    var bottom = el('div', 'vx-rail-group vx-rail-bottom');
    var avWrap = el('div', 'vx-rail-avwrap');
    var avBtn = el('button', 'vx-rail-av');
    avBtn.type = 'button';
    avBtn.setAttribute('aria-label', 'Profile');
    avBtn.title = 'Profile';
    avBtn.addEventListener('click', function () { var m = $('.vy-dock-user-main'); if (m) m.click(); });
    avWrap.appendChild(avBtn);
    bottom.appendChild(avWrap);

    var gear = $('.vy-dock-user-gear');
    if (gear) {
      var gb = el('button', 'vx-rail-btn');
      gb.type = 'button';
      gb.title = 'Settings';
      gb.setAttribute('aria-label', 'Settings');
      var gs = gear.querySelector('svg');
      if (gs) gb.appendChild(gs.cloneNode(true));
      gb.addEventListener('click', function () { var g = $('.vy-dock-user-gear'); if (g) g.click(); });
      bottom.appendChild(gb);
    }
    rail.appendChild(bottom);
    document.body.appendChild(rail);
    railEl = rail;
  }

  /* ---------- hero artwork state ---------- */
  function markHeroArt() {
    var card = document.querySelector('.vy-screen-home .vy-hero-card');
    if (!card) return;
    var img = card.querySelector('img.vy-hero-art');
    var has = !!(img && img.getAttribute('src'));
    if (has && img.complete && img.naturalWidth === 0) has = false;
    if (card.classList.contains('vx-hero-noart') === has) card.classList.toggle('vx-hero-noart', !has);
    if (img && !img.__vxHooked) {
      img.__vxHooked = 1;
      img.addEventListener('load', function () { card.classList.toggle('vx-hero-noart', !img.naturalWidth); });
      img.addEventListener('error', function () { card.classList.add('vx-hero-noart'); });
    }
  }
  function syncDir() {
    var app = document.querySelector('.vy-app');
    var d = (app && app.getAttribute('dir')) || document.documentElement.getAttribute('dir') || 'ltr';
    var r = document.querySelector('.vx-rail'), t = document.querySelector('.vx-top');
    if (r && r.getAttribute('dir') !== d) r.setAttribute('dir', d);
    if (t && t.getAttribute('dir') !== d) t.setAttribute('dir', d);
    var html = document.documentElement;
    if ((html.className.indexOf('vx-rtl') >= 0) !== (d === 'rtl')) html.classList.toggle('vx-rtl', d === 'rtl');
  }
  window.__vxMarkHeroArt = markHeroArt;
  markHeroArt(); syncDir();
  setInterval(function () { markHeroArt(); syncDir(); }, 1000);

  /* ---------- top bar ---------- */
  function buildTop() {
    if (topEl && topEl.isConnected) return;
    var items = navItems();
    if (!items.length) return;

    var top = el('header', 'vx-top');

    var brand = el('button', 'vx-brand');
    brand.type = 'button';
    var logo = $('.vy-dock-brand-logo');
    if (logo) { var im = el('img'); im.src = logo.getAttribute('src'); im.alt = 'VYRON'; brand.appendChild(im); }
    brand.appendChild(el('b', null, 'VYRON'));
    brand.addEventListener('click', function () { clickNav('Home'); });
    top.appendChild(brand);

    var nav = el('nav', 'vx-nav');
    items.slice(0, 5).forEach(function (it, i) {
      var b = el('button', 'vx-nav-btn');
      b.type = 'button';
      b.textContent = label(it);
      b.dataset.idx = String(i);
      b.addEventListener('click', function () { var cur = navItems()[i]; if (cur) cur.click(); });
      nav.appendChild(b);
    });
    top.appendChild(nav);

    var search = el('div', 'vx-search');
    search.innerHTML = ICON.search;
    var inp = el('input');
    inp.type = 'search';
    inp.placeholder = 'Search games, top-ups, gift cards...';
    inp.setAttribute('aria-label', 'Search the store');
    inp.addEventListener('keydown', function (ev) {
      if (ev.key !== 'Enter') return;
      ev.preventDefault();
      doSearch(inp.value);
    });
    search.appendChild(inp);
    top.appendChild(search);

    var right = el('div', 'vx-right');

    var bell = el('button', 'vx-bell');
    bell.type = 'button';
    bell.innerHTML = ICON.bell;
    bell.setAttribute('aria-label', 'Notifications');
    bell.addEventListener('click', function () {
      var src = $('.vy-mini-header .vy-icon-btn');
      if (src) { src.click(); return; }
      clickNav('Home');
      setTimeout(function () { var s2 = $('.vy-mini-header .vy-icon-btn'); if (s2) s2.click(); }, 500);
    });
    right.appendChild(bell);

    var avWrap = el('button', 'vx-avwrap');
    avWrap.type = 'button';
    avWrap.setAttribute('aria-label', 'Profile');
    var av = el('div', 'vx-av');
    avWrap.appendChild(av);
    avWrap.addEventListener('click', function () { var m = $('.vy-dock-user-main'); if (m) m.click(); });
    right.appendChild(avWrap);

    var dl = el('a', 'vx-dl', ICON.dl + '<span>Download app</span>');
    dl.href = 'https://vyron-gg.web.app/download/';
    dl.target = '_blank';
    dl.rel = 'noopener';
    right.appendChild(dl);

    top.appendChild(right);
    document.body.appendChild(top);
    topEl = top;
  }

  function setInput(node, value) {
    var setter = Object.getOwnPropertyDescriptor(window.HTMLInputElement.prototype, 'value').set;
    setter.call(node, value);
    node.dispatchEvent(new Event('input', { bubbles: true }));
    node.dispatchEvent(new Event('change', { bubbles: true }));
  }

  async function doSearch(q) {
    q = (q || '').trim();
    if (!q) return;
    clickNav('Store');
    for (var i = 0; i < 12; i++) {
      await sleep(120);
      var inp = $('.vy-sc-bar input[type="search"]') || $('.vy-store-search-wrap input') || $('.vy-sc-search input');
      if (inp) {
        inp.focus();
        setInput(inp, q);
        inp.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', code: 'Enter', keyCode: 13, which: 13, bubbles: true }));
        return;
      }
    }
  }

  /* ---------- hero copy ---------- */
  function ensureHero() {
    var card = $('.vy-screen-home .vy-hero-card');
    if (!card) return;
    if (card.querySelector('.vx-hero')) return;
    var box = el('div', 'vx-hero');
    var h = el('h1', null, 'Play. Compete.<span>Dominate.</span>');
    var p = el('p', null, 'The ultimate arena for gamers &amp; competitors.<br>Enter the VYRON universe.');
    var btns = el('div', 'vx-hero-btns');
    var b1 = el('button', 'vx-btn vx-btn-primary', ICON.play + '<span>Enter the arena</span>');
    b1.type = 'button';
    b1.addEventListener('click', function () {
      var pl = $('.vy-hero-card .vy-play-btn');
      if (pl) pl.click();
    });
    var b2 = el('button', 'vx-btn vx-btn-ghost', '<span>Explore store</span>');
    b2.type = 'button';
    b2.addEventListener('click', function () { clickNav('Store'); });
    btns.appendChild(b1);
    btns.appendChild(b2);
    box.appendChild(h);
    box.appendChild(p);
    box.appendChild(btns);
    card.appendChild(box);
  }

  /* ---------- ticker ---------- */
  function tickerData() {
    var out = [];
    var hero = $('.vy-hero-card .vy-hero-title');
    if (hero && hero.textContent.trim()) out.push({ i: 'clip', s: 'Featured clip \u2022 ' + hero.textContent.trim() });
    var duo = $$('.vy-home-duo .vy-wide-card');
    if (duo[0]) {
      var n = $('.vy-wide-title', duo[0]), s = $('.vy-wide-sub', duo[0]);
      if (n) out.push({ i: 'bell', s: n.textContent.trim() + (s && s.textContent.trim() ? ' \u2022 ' + s.textContent.trim() : '') });
    }
    if (duo[1]) {
      var s2 = $('.vy-wide-sub', duo[1]);
      if (s2 && s2.textContent.trim()) out.push({ i: 'users', s: $('.vy-wide-title', duo[1]).textContent.trim() + ' \u2022 ' + s2.textContent.trim() });
    }
    var rooms = $$('.vy-home-voice .vy-list-row').length;
    if (rooms) out.push({ i: 'mic', s: 'Live voice rooms \u2022 ' + rooms });
    out.push({ i: 'trophy', s: 'Team TVN \u2022 VALORANT' });
    return out;
  }

  function ensureTicker() {
    var home = $('.vy-screen-home');
    if (!home) return;
    var hero = $('.vy-hero-card', home);
    if (!hero) return;
    var tk = $('.vx-ticker', home);
    if (tk) return;
    var data = tickerData();
    if (!data.length) return;
    var box = el('div', 'vx-ticker');
    var track = el('div', 'vx-ticker-track');
    var build = function () {
      data.forEach(function (d) {
        var s = el('span', 'vx-tk');
        s.innerHTML = (ICON[d.i] || '') + '<span>' + d.s + '</span>';
        track.appendChild(s);
      });
    };
    build(); build();
    box.appendChild(track);
    hero.insertAdjacentElement('afterend', box);
  }

  /* ---------- section labels ---------- */
  function ensureLabels() {
    var home = $('.vy-screen-home');
    if (!home) return;
    var tk = $('.vx-ticker', home);
    if (tk && !$('.vx-sec-left')) {
      var l = el('div', 'vx-sec vx-sec-left', '<span>Latest in VYRON</span>');
      tk.insertAdjacentElement('afterend', l);
    }
    var rail = $('.vy-home-rail', home);
    if (rail && !$('.vx-sec-rail')) {
      var r = el('div', 'vx-sec vx-sec-rail', '<span>Live community &amp; events</span>');
      rail.insertBefore(r, rail.firstChild);
    }
  }

  /* ---------- state sync ---------- */
  function sync() {
    var items = navItems();
    var activeIdx = -1;
    items.forEach(function (it, i) { if (it.classList.contains('vy-dock-active')) activeIdx = i; });
    if (railEl) {
      $$('.vx-rail-btn[data-idx]', railEl).forEach(function (b) {
        b.classList.toggle('vx-on', Number(b.dataset.idx) === activeIdx);
      });
      var avSrc = $('.vy-dock-user-avatar');
      var avBtn = $('.vx-rail-av', railEl);
      if (avBtn && avSrc) {
        var img = avSrc.querySelector('img');
        var ini = avSrc.querySelector('.vy-dock-initial');
        avBtn.innerHTML = '';
        if (img) { var i2 = el('img'); i2.src = img.getAttribute('src'); avBtn.appendChild(i2); }
        else avBtn.textContent = ini ? ini.textContent : '';
        if (avSrc.querySelector('.vy-dock-user-dot')) avBtn.appendChild(el('span', 'vx-dot'));
      }
    }
    if (topEl) {
      $$('.vx-nav-btn', topEl).forEach(function (b) {
        b.classList.toggle('vx-on', Number(b.dataset.idx) === activeIdx);
      });
      var avSrc2 = $('.vy-dock-user-avatar');
      var topAv = $('.vx-av', topEl);
      if (topAv && avSrc2) {
        var img2 = avSrc2.querySelector('img');
        var ini2 = avSrc2.querySelector('.vy-dock-initial');
        topAv.innerHTML = '';
        if (img2) { var i3 = el('img'); i3.src = img2.getAttribute('src'); topAv.appendChild(i3); }
        else topAv.textContent = ini2 ? ini2.textContent : '';
        var wrap = topAv.parentElement;
        var hadDot = !!wrap.querySelector('.vx-dot');
        if (avSrc2.querySelector('.vy-dock-user-dot') && !hadDot) wrap.appendChild(el('span', 'vx-dot'));
        if (!avSrc2.querySelector('.vy-dock-user-dot') && hadDot) { var d = wrap.querySelector('.vx-dot'); if (d) d.remove(); }
      }
      var badge = $('.vy-mini-header .vy-nf-badge');
      var bell = $('.vx-bell', topEl);
      if (bell) {
        var old = bell.querySelector('.vx-bell-n');
        if (badge && badge.textContent.trim()) {
          if (!old) { old = el('span', 'vx-bell-n'); bell.appendChild(old); }
          old.textContent = badge.textContent.trim();
        } else if (old) old.remove();
      }
    }
  }

  function ensure() {
    pending = false;
    if (!desk()) { if (railEl) { railEl.remove(); railEl = null; } if (topEl) { topEl.remove(); topEl = null; } return; }
    buildRail();
    buildTop();
    sync();
    ensureHero();
    ensureTicker();
    ensureLabels();
  }
  function schedule() {
    if (pending) return;
    pending = true;
    setTimeout(ensure, 90);
  }

  function start() {
    ensure();
    if (mo) mo.disconnect();
    mo = new MutationObserver(schedule);
    mo.observe(document.body, { childList: true, subtree: true, attributes: true, attributeFilter: ['class'] });
    window.addEventListener('resize', schedule);
    new MutationObserver(function () { sync(); }).observe(document.body, { attributes: true, attributeFilter: ['class'] });
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start);
  else start();
})();
