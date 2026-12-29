/* VYRON website - shared chrome + auth + content. English only.
   Same Firebase project as the VYRON app: same Google/Discord accounts,
   same Firestore profile docs, same super-admin (vyron.tvn@gmail.com). */
(function () {
    'use strict';

    var FIREBASE_CFG = {
        apiKey: 'AIzaSyCdN0ub-7delhWYpGCap2mrwgoNFM4mGps',
        authDomain: 'vyron-85e29.web.app',
        projectId: 'vyron-85e29',
        appId: '1:564364728740:web:a06cae98e01e542d0cc931'
    };
    var DISCORD_CLIENT_ID = '1576009616024666184';
    var ADMIN_EMAILS = ['vyron.tvn@gmail.com', 'abdulrhmanm.omar@gmail.com'];
    var SITE_URL = 'https://vyron-gg.web.app';
    var PHONE = '+201013881428';
    var PHONE_PRETTY = '+20\u00a0101\u00a0388\u00a01428';
    var APK_FALLBACK_VN = '1.6.12';
    var STORE_URL = '/store/';
    var WA_URL = 'https://wa.me/201013881428';
    var IS_HOME = document.body && document.body.classList.contains('fy-home');

    var SOCIALS = [
        { id: 'discord', name: 'Discord', url: 'https://discord.gg/wpJt8gT3Tk' },
        { id: 'whatsapp', name: 'WhatsApp', url: 'https://wa.me/201013881428' },
        { id: 'tiktok', name: 'TikTok', url: 'https://www.tiktok.com/@vyron.tvn' },
        { id: 'telegram', name: 'Telegram', url: 'https://t.me/vyron_tvn' },
        { id: 'youtube', name: 'YouTube', url: 'https://www.youtube.com/@vyron_tvn' },
        { id: 'twitch', name: 'Twitch', url: 'https://www.twitch.tv/vyron_47' },
        { id: 'kick', name: 'Kick', url: 'https://kick.com/vyron-47' },
        { id: 'instagram', name: 'Instagram', url: 'https://www.instagram.com/vyron_tvn' },
        { id: 'facebook', name: 'Facebook', url: 'https://www.facebook.com/profile.php?id=61550830561542' },
        { id: 'reddit', name: 'Reddit', url: 'https://www.reddit.com/u/vyron_47/s/Ehymg9uAGp' }
    ];

    // ---------- icons (inline SVG, stroke currentColor) ----------
    function svg(paths, vb) {
        return '<svg viewBox="' + (vb || '0 0 24 24') + '" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">' + paths + '</svg>';
    }
    var I = {
        menu: svg('<line x1="4" y1="7" x2="20" y2="7"/><line x1="4" y1="12" x2="20" y2="12"/><line x1="4" y1="17" x2="20" y2="17"/>'),
        check: svg('<path d="M5 12.5l4.5 4.5L19 7"/>'),
        user: svg('<circle cx="12" cy="8" r="4"/><path d="M4 21c0-4 3.6-6.5 8-6.5s8 2.5 8 6.5"/>'),
        search: svg('<circle cx="11" cy="11" r="7"/><line x1="21" y1="21" x2="16.5" y2="16.5"/>'),
        download: svg('<path d="M12 3v12"/><path d="M6 11l6 6 6-6"/><path d="M4 21h16"/>'),
        close: svg('<line x1="5" y1="5" x2="19" y2="19"/><line x1="19" y1="5" x2="5" y2="19"/>'),
        globe: svg('<circle cx="12" cy="12" r="9"/><path d="M3 12h18"/><path d="M12 3c2.5 2.6 3.9 5.7 3.9 9S14.5 18.4 12 21c-2.5-2.6-3.9-5.7-3.9-9S9.5 5.6 12 3z"/>'),
        phone: svg('<path d="M22 16.9v3a2 2 0 0 1-2.2 2 19.8 19.8 0 0 1-8.6-3 19.5 19.5 0 0 1-6-6 19.8 19.8 0 0 1-3-8.7A2 2 0 0 1 4.1 2h3a2 2 0 0 1 2 1.7c.1 1 .4 2 .7 2.8a2 2 0 0 1-.5 2.1L8.1 9.9a16 16 0 0 0 6 6l1.3-1.2a2 2 0 0 1 2.1-.5c.9.3 1.9.6 2.8.7a2 2 0 0 1 1.7 2z"/>'),
        discord: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M20.3 4.4A19.8 19.8 0 0 0 15.4 3l-.6 1.2a18.3 18.3 0 0 0-5.5 0L8.6 3a19.8 19.8 0 0 0-4.9 1.5A20.4 20.4 0 0 0 .2 18.1a19.9 19.9 0 0 0 6 3l1.2-2a12.9 12.9 0 0 1-2-1l.5-.4a14.2 14.2 0 0 0 12.2 0l.5.4a12.9 12.9 0 0 1-2 1l1.2 2a19.9 19.9 0 0 0 6-3 20.4 20.4 0 0 0-3.5-13.7zM8.7 15.3c-1.2 0-2.1-1-2.1-2.3s.9-2.3 2.1-2.3 2.2 1 2.1 2.3c0 1.3-.9 2.3-2.1 2.3zm6.6 0c-1.2 0-2.1-1-2.1-2.3s.9-2.3 2.1-2.3 2.2 1 2.1 2.3c0 1.3-.9 2.3-2.1 2.3z"/></svg>',
        google: '<svg viewBox="0 0 24 24" aria-hidden="true"><path fill="#4285F4" d="M23.5 12.3c0-.9-.1-1.5-.3-2.2H12v4.1h6.5c-.1 1.1-.8 2.7-2.4 3.8l3.7 2.9c2.3-2.1 3.7-5.1 3.7-8.6z"/><path fill="#34A853" d="M12 24c3.2 0 5.9-1.1 7.9-2.9l-3.7-2.9c-1 .7-2.4 1.2-4.2 1.2-3.2 0-5.9-2.1-6.8-5.1L1.3 17.2C3.3 21.2 7.3 24 12 24z"/><path fill="#FBBC05" d="M5.2 14.3c-.2-.7-.4-1.5-.4-2.3s.1-1.6.4-2.3L1.3 6.8C.5 8.4 0 10.2 0 12s.5 3.6 1.3 5.2l3.9-2.9z"/><path fill="#EA4335" d="M12 4.7c1.8 0 3 .8 3.7 1.4l3.3-3.2C17.9 1.1 15.2 0 12 0 7.3 0 3.3 2.8 1.3 6.8l3.9 3c.9-3 3.6-5.1 6.8-5.1z"/></svg>',
        gamepad: svg('<path d="M6 9h4M8 7v4M15 10h.01M18 8h.01M17.3 5H6.7a4.7 4.7 0 0 0-4.6 5.6l.9 5.6A3 3 0 0 0 6 18.6c.8 0 1.6-.4 2.2-1l1.3-1.3a2 2 0 0 1 1.4-.6h2.2a2 2 0 0 1 1.4.6l1.3 1.3c.6.6 1.4 1 2.2 1a3 3 0 0 0 3-2.4l.9-5.6A4.7 4.7 0 0 0 17.3 5z"/>'),
        mic: svg('<rect x="9" y="3" width="6" height="11" rx="3"/><path d="M5 11a7 7 0 0 0 14 0M12 18v3"/>'),
        trophy: svg('<path d="M8 21h8M12 17v4M7 4h10v6a5 5 0 0 1-10 0V4z"/><path d="M7 6H4a2 2 0 0 0 0 4h3M17 6h3a2 2 0 0 1 0 4h-3"/>'),
        calendar: svg('<rect x="3" y="5" width="18" height="16" rx="2"/><path d="M8 3v4M16 3v4M3 10h18"/>'),
        users: svg('<circle cx="9" cy="8" r="3.5"/><path d="M2.5 20c0-3.3 2.9-5.5 6.5-5.5s6.5 2.2 6.5 5.5"/><path d="M16 8.5a3 3 0 1 1 2 5.2M17.5 14.7c2.3.7 4 2.4 4 5.3"/>'),
        community: svg('<circle cx="7.5" cy="8.5" r="3"/><circle cx="17" cy="9.5" r="2.5"/><path d="M2 19.5c0-3.1 2.5-5.2 5.5-5.2s5.5 2.1 5.5 5.2"/><path d="M14.2 14.8c2.9.3 5.3 2.2 5.3 4.9"/><path d="M14.5 4.5a3.5 3.5 0 0 1 4.5 2"/>'),
        info: svg('<circle cx="12" cy="12" r="9"/><line x1="12" y1="11" x2="12" y2="16.5"/><circle cx="12" cy="7.6" r="0.6" fill="currentColor"/>'),
        home: svg('<path d="M3 11l9-8 9 8"/><path d="M5 10v10h14V10"/>'),
        settings: svg('<circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.7 1.7 0 0 0 .3 1.9l.1.1a2 2 0 1 1-2.9 2.9l-.1-.1a1.7 1.7 0 0 0-1.9-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.2a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.9.3l-.1.1a2 2 0 1 1-2.9-2.9l.1-.1a1.7 1.7 0 0 0 .3-1.9 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.2a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.9l-.1-.1a2 2 0 1 1 2.9-2.9l.1.1a1.7 1.7 0 0 0 1.9.3h.1a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.2a1.7 1.7 0 0 0 1 1.5h.1a1.7 1.7 0 0 0 1.9-.3l.1-.1a2 2 0 1 1 2.9 2.9l-.1.1a1.7 1.7 0 0 0-.3 1.9v.1a1.7 1.7 0 0 0 1.5 1h.2a2 2 0 1 1 0 4h-.2a1.7 1.7 0 0 0-1.5 1z"/>'),
        login: svg('<path d="M15 3h4a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2h-4"/><path d="M10 17l5-5-5-5"/><path d="M15 12H3"/>'),
        logout: svg('<path d="M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4"/><path d="M16 17l5-5-5-5"/><path d="M21 12H9"/>'),
        edit: svg('<path d="M17 3a2.8 2.8 0 1 1 4 4L7.5 20.5 2 22l1.5-5.5L17 3z"/>'),
        whatsapp: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M12 2a10 10 0 0 0-8.6 15L2 22l5.2-1.4A10 10 0 1 0 12 2zm0 18.2c-1.6 0-3.1-.4-4.4-1.2l-.3-.2-3.1.8.8-3-.2-.3A8.2 8.2 0 1 1 12 20.2zm4.6-6.1c-.3-.1-1.5-.7-1.7-.8-.2-.1-.4-.1-.6.1-.2.3-.7.8-.8 1-.1.2-.3.2-.5.1a6.7 6.7 0 0 1-3.4-3c-.3-.4 0-.5.2-.8l.4-.5c.1-.2.1-.4 0-.5l-.8-1.9c-.2-.5-.4-.4-.6-.4h-.5c-.2 0-.5.1-.7.3-.9.9-1.1 2.2-.2 3.9a11.6 11.6 0 0 0 4.5 4.2c1.7.8 2.4.9 3.2.7.5-.1 1.5-.6 1.7-1.2.2-.6.2-1.1.1-1.2 0-.1-.2-.2-.5-.3z"/></svg>',
        tiktok: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M16.6 2h3.1c.2 1.8 1.3 3.6 3.3 3.9v3.2c-1.2 0-2.4-.3-3.4-.9v6.9A6.1 6.1 0 1 1 12.4 9v3.3a2.9 2.9 0 1 0 4 2.7V2h.2z"/></svg>',
        telegram: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M23.9 3.6 20.3 20c-.3 1.2-1 1.5-1.9.9l-5.4-4-2.6 2.5c-.3.3-.5.5-1 .5l.4-5.5L19.7 6c.4-.4-.1-.6-.7-.2L6.8 12.9 1.5 11.2c-1.1-.4-1.2-1.1.2-1.7L22.6 2.4c1-.4 1.8.2 1.3 1.2z"/></svg>',
        youtube: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M23 7.2s-.2-1.6-.9-2.3c-.9-.9-1.9-.9-2.3-1C16.6 3.6 12 3.6 12 3.6s-4.6 0-7.8.3c-.4.1-1.4.1-2.3 1-.7.7-.9 2.3-.9 2.3S.8 9.1.8 11v1.8c0 1.9.2 3.8.2 3.8s.2 1.6.9 2.3c.9.9 2 .9 2.5 1 1.8.2 7.6.3 7.6.3s4.6 0 7.8-.4c.4-.1 1.4-.1 2.3-1 .7-.7.9-2.3.9-2.3s.2-1.9.2-3.8V11c0-1.9-.2-3.8-.2-3.8zM9.8 15.1V8.4l6.2 3.4-6.2 3.3z"/></svg>',
        twitch: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M4.3 1 1.5 5.5v15.7h5.6V24h3.1l2.8-2.8h4.3L23 15.4V1H4.3zm16.6 13.5-3.1 3.1h-5l-2.8 2.8v-2.8H5.4V2.9h15.5v11.6zM17.6 6.4h-1.9v5.6h1.9V6.4zm-5 0h-1.9v5.6h1.9V6.4z"/></svg>',
        kick: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M3 2h4.6v5.4h3.4V4h3.5V2H19v5.4h-3.4v2.4H19V12h3.5v3.5H19V21h-4.5v-3.5H11v-2.1H7.6V21H3V2z" transform="scale(0.9) translate(1.3,1)"/></svg>',
        instagram: svg('<rect x="3" y="3" width="18" height="18" rx="5"/><circle cx="12" cy="12" r="4"/><circle cx="17.5" cy="6.5" r="1.2" fill="currentColor" stroke="none"/>'),
        facebook: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M22 12a10 10 0 1 0-11.6 9.9v-7H7.9V12h2.5V9.8c0-2.5 1.5-3.9 3.8-3.9 1.1 0 2.2.2 2.2.2v2.5h-1.3c-1.2 0-1.6.8-1.6 1.6V12h2.8l-.4 2.9h-2.4v7A10 10 0 0 0 22 12z"/></svg>',
        reddit: '<svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M22 12a2.1 2.1 0 0 0-3.6-1.5 10.4 10.4 0 0 0-5.4-1.7l1-4.4 3.1.7a1.9 1.9 0 1 0 .2-1l-3.6-.8-1.2 5.4c-2 .1-3.9.7-5.4 1.7A2.1 2.1 0 1 0 3.6 14a4.2 4.2 0 0 0-.1.8c0 3 3.4 5.4 7.5 5.4s7.5-2.4 7.5-5.4a4.2 4.2 0 0 0-.1-.8A2.1 2.1 0 0 0 22 12zM8 13.6a1.4 1.4 0 1 1 1.4 1.4A1.4 1.4 0 0 1 8 13.6zm6.9 4.1a4.8 4.8 0 0 1-3.9 1.4 4.8 4.8 0 0 1-3.9-1.4.4.4 0 0 1 .6-.6 4 4 0 0 0 3.3 1.1 4 4 0 0 0 3.3-1.1.4.4 0 1 1 .6.6zm-.5-2.7a1.4 1.4 0 1 1 1.4-1.4 1.4 1.4 0 0 1-1.4 1.4z"/></svg>'
    };
    I.cart = svg('<circle cx="9" cy="20" r="1.4"/><circle cx="18" cy="20" r="1.4"/><path d="M2 3h3l2.6 12.2a1.5 1.5 0 0 0 1.5 1.2h8.7a1.5 1.5 0 0 0 1.5-1.1L21 8H6"/>');
    I.lock = svg('<rect x="5" y="11" width="14" height="9" rx="2"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/>');
    I.pc = svg('<rect x="2.5" y="4" width="19" height="12" rx="2"/><path d="M8 20h8M12 16v4"/>');
    I.android = svg('<rect x="6" y="2.5" width="12" height="19" rx="2.5"/><path d="M10.5 18.5h3"/>');
    I.bag = svg('<path d="M5 8h14l-1 12H6L5 8z"/><path d="M9 8V6a3 3 0 0 1 6 0v2"/>');
    I.chev = svg('<polyline points="9 5 16 12 9 19"/>');
    function icon(name) { return I[name] || I.globe; }

    // ---------- state ----------
    var S = {
        user: null,        // firebase user (non-anonymous) or null
        profile: null,     // Firestore profile doc (gamertag/avatar)
        siteText: {},      // content/site fields
        main: null,        // content/main (announcements, roster, socials)
        appmeta: null,
        firebaseReady: false
    };

    var DEFAULT_TEXT = {
        slide1h: 'Compete.', slide1t: 'Team VYRON on the big stage.',
        slide2h: 'Squad Up.', slide2t: 'Real players and LFG channels every day.',
        slide3h: 'Gear Up.', slide3t: 'The official VYRON store for gift cards and games.',
        slide4h: 'Play Together.', slide4t: 'Tournaments, events and a community that shows up.',
        aboutTitle: 'Who is VYRON?',
        aboutBody: 'VYRON is a gaming and esports community built by players, for players. What started as a small group of friends is now a home for hundreds of gamers who squad up, share clips, and compete together.\n\nOur Discord servers are the heart of the community: LFG channels, tournaments, events, and a place to hang out every day. The VYRON app keeps the community in your pocket, and VYRON lives on many platforms - Discord, YouTube, Twitch, Kick, TikTok, Instagram, Facebook, Reddit, WhatsApp and Telegram.',
        esportsTitle: 'Esports',
        esportsBody: 'Team VYRON competes across titles with one rule: discipline first. Rosters, scrims and results land here and in the app.',
        eventsTitle: 'Events',
        eventsBody: 'Community tournaments, watch parties and weekly events. New announcements land here, in the app, and on Discord.',
        teamTitle: 'Team VYRON',
        teamBody: 'Team VYRON is the competitive heart of the community: the players, captains and coaches who carry the VYRON name into matches and tournaments.\n\nFrom ranked grinders to LAN regulars, this is where the roster lives - who plays, what they play, and how to try out.',
        commTitle: 'Community',
        commBody: 'VYRON is first of all a community. Our Discord servers are the heart of it: LFG channels, tournaments, events, and people online every day.\n\nVYRON also lives on YouTube, Twitch, Kick, TikTok, Instagram, Facebook, Reddit, WhatsApp and Telegram - and the VYRON app itself hosts many communities inside it, so every squad and game can have its own home.\n\nWherever you play, there is a VYRON community waiting for you.',
        appTitle: 'About the app',
        appBody: 'The VYRON app puts the whole community in your pocket: global and community chats, squads, the gift-card store, esports, events and your player profile.\n\nFree on Android and Windows. Sign in with Google, Discord, or just browse as a guest - no account needed to look around.'
    };

    // ---------- i18n: English default, full Arabic + RTL on demand ----------
    var I18N = {
        en: {},
        ar: {
            tagline: 'مجتمع <b>الألعاب</b> والرياضات الإلكترونية',
            ctaTitle: 'تطبيق VYRON',
            ctaSub: 'سكوادات وستور وإسبورتس ومجتمع - في جيبك.',
            ctaGo: 'حمّل',
            dlTitle: 'حمّل التطبيق للأندرويد',
            dlNote: 'مجاني، ومش محتاج حساب عشان تتفرّج. سجّل دخولك بنفس حساب جوجل أو ديسكورد اللي بتستخدمه في التطبيق.',
            soon: 'قريبًا', dlWinTitle: 'حمّل التطبيق للويندوز', dlWebTitle: 'افتح نسخة الويب', dlWebSub: 'من غير تحميل - شغّالة في المتصفح',
            dlPrep: 'بنجهّز التحميل...', dlDown: 'بيحمّل',
            dlFail: 'التحميل فشل - دوس تاني للمحاولة',
            navHome: 'الرئيسية',
            navTeam: 'فريق VYRON',
            navEsports: 'الرياضات الإلكترونية',
            navEvents: 'الفعاليات',
            navCommunity: 'المجتمع',
            navFlowlock: 'FlowLock',
            navAdmin: 'الإدارة',
            navStore: 'المتجر',
            heroBadge: 'مجتمع الجيمنج والإسبورتس', espBadge: 'القسم التنافسي • VALORANT PREMIER', espHead: 'فريق VYRON للإسبورتس.', espOpen: 'التجارب: مفتوحة', espJoin: 'انضم للتجارب', espRoster: 'تشكيلة الفريق', espMatches: 'التدريبات ونتائج المباريات', espNoMatches: 'مفيش مباريات متسجلة لسه. التدريبات والنتائج هتظهر هنا.', espStd: 'معايير التنافس', espS1: 'الانضباط والتواصل', espS2: 'أقل رانك: Ascendant+', espS3: 'جدول التدريب الأسبوعي', espApply: 'قدّم على فريق VYRON ←', appT: 'التقديم على تجارب الفريق', appSoon: 'استمارة التقديم هتفتح قريب. لحد وقتها قدّم من خلال ديسكورد VYRON الرسمي.', appDisc: 'ادخل ديسكورد VYRON', appClose: 'إغلاق', appName: 'الاسم / IGN', appRiot: 'Riot ID (Name#TAG)', appRank: 'أعلى رانك حالي', appRole: 'الدور الأساسي', appAgents: 'الشخصيات الأساسية', appDiscU: 'يوزر ديسكورد', featTitle: 'عروض المتجر المميزة', viewAll: 'تصفح المتجر كامل ←', joinDiscord: 'ادخل ديسكورد VYRON الرسمي', tryouts: 'تجارب الإسبورتس ←', featNone: 'العروض بتتحدث قريب.', dlApp: 'حمّل التطبيق',
            slide1h: 'نافس.', slide1t: 'فريق VYRON على المسرح.',
            slide2h: 'كوّن سكوادك.', slide2t: 'لاعبين بجد وقنوات LFG كل يوم.',
            slide3h: 'جهّز عدّتك.', slide3t: 'متجر VYRON الرسمي لكروت الشحن والألعاب.',
            slide4h: 'العب مع المجتمع.', slide4t: 'بطولات وفعاليات وناس أونلاين.',
            heroStore: 'استكشف متجر VYRON 🛒', heroApp: 'حمّل تطبيق VYRON',
            hl1: 'مجتمع نشط وLFG', hl1s: 'سيرفرات ديسكورد وقنوات بحث عن فريق كل يوم.',
            hl2: 'إسبورتس تنافسي', hl2s: 'فريق VYRON وسكريمات وبطولات.',
            hl3: 'متجر رقمي رسمي', hl3s: 'كروت شحن وألعاب وشحن موبايل.',
            hl4: 'تطبيقات ويندوز وأندرويد', hl4s: 'نفس الحساب ونفس المجتمع على كل أجهزتك.',
            rosterTitle: 'تشكيلة الإسبورتس', eventsTitle2: 'الفعاليات',
            noRoster: 'التشكيلة قريبًا.', evLineups: 'التشكيلات والأجنتس والخريطة \u2193', evWatchLive: 'شاهد لايف / ستيج ديسكورد', evStory: 'قصة المواجهة وأهميتها', evNoIntel: 'تفاصيل المواجهة بتظهر هنا لما تنزل مواجهة مميزة.', evImport: 'استيراد التشكيلة الحالية', evIntel: 'تفاصيل المواجهة', evDesc: 'كؤوس VYRON التنافسية ولايفات مشاهدة عالمية لـ VALORANT وLeague of Legends.', evBadge: 'بطولات • لايفات مشاهدة • كؤوس المجتمع', evHead: 'الفعاليات والبطولات.', evBrowse: 'تصفح البطولات \u2193', evCreate: '+ إنشاء فعالية / بطولة', evTitle: 'الفعاليات', evPW: 'لايفات المشاهدة الاحترافية', evPWd: 'متابعة VCT و Masters و Champions و Premier و LoL Worlds و MSI و LEC في رومات ديسكورد VYRON الصوتية.', evRemind: 'ذكرني', evStage: 'افتح ستيج ديسكورد', evNewsT: 'إعلانات وأخبار المجتمع', evAll: 'كل الفعاليات', evVal: 'VALORANT', evLol: 'League of Legends', evCup: 'كؤوس VYRON', evWatch: 'لايفات المشاهدة', evNoCards: 'مفيش فعاليات منشورة لسه. البطولات واللايفات هتظهر هنا.', evNoSpot: 'مفيش فعالية مميزة دلوقتي', evNoSpotD: 'البطولات المثبتة والفعاليات المباشرة بتظهر هنا. ادخل ديسكورد عشان تعرف أول واحد.', evNoPW: 'مفيش لايف مشاهدة متحدد لسه.', evRegBtn: 'سجّل فريق / فردي', evJoinD: 'ادخل روم ديسكورد', evDetails: 'التفاصيل', evSpotBtn: 'سجّل فريقك / انضم', evRegT: 'تسجيل في الفعالية', evRegSoon: 'التسجيل هيفتح قريب. مفيش حاجة بتتحفظ من النموذج ده لسه.', evMgrT: 'مدير الفعاليات', evMgrSoon: 'مدير الفعاليات للأدمن لسه بيتوصل. مفيش حاجة بتتحفظ.', evF1: 'اسم الفريق / اللاعب', evF2: 'Game ID (Riot ID / Summoner Name)', evF3: 'ديسكورد', evF4: 'التشكيلة / الدور',
        noEvents: 'مفيش إعلانات لسه، تابعنا.',
            evNew: 'جديد', evOpen: 'مفتوح', evClose: 'إغلاق', edit: 'تعديل',
            pillWin: 'ويندوز PC', pillAnd: 'أندرويد APK',
            editRoster: 'تعديل التشكيلة', editEvents: 'تعديل الفعاليات', save: 'حفظ', cancel: 'إلغاء',
            navAboutApp: 'عن التطبيق',
            navSettings: 'الإعدادات',
            login: 'تسجيل الدخول',
            logout: 'تسجيل الخروج',
            searchPh: 'ابحث في VYRON: فرق وفعاليات وإسبورتس...',
            searchEmpty: 'اكتب عشان تدور على فرق وفعاليات وإسبورتس ولينكات...',
            searchNone: 'مفيش نتايج لـ',
            loginTitle: 'سجّل دخولك في VYRON',
            loginSub: 'نفس حساب تطبيق VYRON - بروفايلك معاك في كل حتة.',
            withDiscord: 'كمّل بحساب ديسكورد',
            withGoogle: 'كمّل بحساب جوجل',
            authNote: 'بالمتابعة إنت بتوافق على قواعد المجتمع.',
            signedTitle: 'تم تسجيل الدخول',
            signedSub: 'نفس حساب تطبيق VYRON.',
            stillConnecting: 'لسه بنتصل - جرّب تاني بعد ثانية.',
            settingsTitle: 'الإعدادات',
            settingsSub: 'بدّل من هنا - التغيير بيحصل فورًا وبيفضل متسجّل على جهازك.',
            oledTitle: 'ثيم أسود خالص',
            oledSub: 'أسود أعمق وأريح للعين بالليل.',
            langTitle: 'اللغة',
            appVer: 'نسخة التطبيق',
            websiteVer: 'الموقع',
            footerCopy: '© 2026 VYRON - مجتمع ألعاب ورياضات إلكترونية',
            aboutTitle: 'إيه هي VYRON؟',
            aboutBody: 'VYRON مجتمع جيمنج وإسبورتس معمول بلاعبين وعشان اللاعبين. بدأ كجروب صغير من صحاب، ودلوقتي بقى بيت لمئات الجيمرز اللي بيلعبوا مع بعض وبيشاركوا لقطاتهم وينافسوا سوا.\n\nسيرفرات الديسكورد هي قلب المجتمع: قنوات LFG وبطولات وفعاليات ومكان تتسهر فيه كل يوم. تطبيق VYRON حاطط المجتمع في جيبك، وVYRON موجودة على منصات كتير - ديسكورد ويوتيوب وتويتش وكيك وتيك توك وإنستجرام وفيسبوك وريديت وواتساب وتيليجرام.',
            esportsTitle: 'الرياضات الإلكترونية',
            esportsBody: 'فريق VYRON بينافس في ألعاب كتير بقاعدة واحدة: الانضباط الأول. التشكيلات والتدريبات والنتايج بتنزل هنا وفي التطبيق.',
            eventsTitle: 'الفعاليات',
            eventsBody: 'بطولات المجتمع ولايفات المشاهدة الجماعية والفعاليات الأسبوعية. أي إعلان جديد بينزل هنا وفي التطبيق وعلى الديسكورد.',
            teamTitle: 'فريق VYRON',
            teamBody: 'فريق VYRON هو قلب المنافسة في المجتمع: اللاعبين والكابتنز والكوتشز اللي شايلين اسم VYRON في الماتشات والبطولات.\n\nمن طلايع الرانكد لعيال الـ LAN، هنا مكان التشكيلة - مين بيلعب، وبيلعب إيه، وإزاي تجرّب حظك معانا.',
            commTitle: 'المجتمع',
            commBody: 'VYRON في الأول وقبل أي حاجة مجتمع. سيرفرات الديسكورد هي قلبه: قنوات LFG وبطولات وفعاليات وناس أونلاين كل يوم.\n\nوVYRON موجودة كمان على يوتيوب وتويتش وكيك وتيك توك وإنستجرام وفيسبوك وريديت وواتساب وتيليجرام - وتطبيق VYRON نفسه جواه مجتمعات كتير، فكل سكواد وكل لعبة ليها بيتها.\n\nمهما بتلعب فين، في مجتمع VYRON مستنيك.',
            appTitle: 'عن التطبيق',
            appBody: 'تطبيق VYRON حاطط المجتمع كله في جيبك: شات عام وشاتات مجتمعات وسكوادات وستور كروت الشحن وإسبورتس وفعاليات وبروفايل اللاعب بتاعك.\n\nمجاني على أندرويد وويندوز. سجّل بجوجل أو ديسكورد، أو اتفرّج كضيف - مش محتاج حساب عشان تشوف.'
        }
    };
    function getLang() { return getPrefs().lang === 'ar' ? 'ar' : 'en'; }
    function T(k) {
        var lang = getLang();
        if (lang !== 'en' && I18N[lang] && I18N[lang][k]) return I18N[lang][k];
        return I18N.en[k] || EN_FALLBACK[k] || k;
    }
    var EN_FALLBACK = {
        tagline: 'Gaming & <b>Esports</b> Community',
        ctaTitle: 'The VYRON app', ctaSub: 'Squads, store, esports and community - in your pocket.', ctaGo: 'Download',
        dlTitle: 'Download App for Android',
        dlNote: 'Free, no account needed to browse. Sign in with the same Google or Discord account you use in the app.',
        soon: 'Soon', dlWinTitle: 'Download App for Windows', dlWebTitle: 'Open Web App', dlWebSub: 'No download - runs in your browser', dlPrep: 'Preparing download...', dlDown: 'Downloading', dlFail: 'Download failed - tap to retry',
        navHome: 'Home', navTeam: 'Team VYRON', navEsports: 'Esports', navEvents: 'Events',
        navCommunity: 'Community',
            navFlowlock: 'FlowLock',
        navAdmin: 'Admin',
        navStore: 'Store',
        heroBadge: 'GAMING & ESPORTS COMMUNITY', espBadge: 'COMPETITIVE DIVISION \u2022 VALORANT PREMIER', espHead: 'Team VYRON Esports.', espOpen: 'TRYOUTS: OPEN', espJoin: 'Join Tryouts \u26A1', espRoster: 'Pro Roster', espMatches: 'Scrims & Match Results', espNoMatches: 'No matches posted yet. Scrims and results will appear here.', espStd: 'Competitive Standards', espS1: 'Discipline & Comms', espS2: 'Minimum Rank: Ascendant+', espS3: 'Weekly Scrim Schedule', espApply: 'Apply for Team VYRON \u2192', appT: 'Team VYRON Tryout Application', appSoon: 'The application form opens soon. Until then, apply through the official VYRON Discord.', appDisc: 'Join the VYRON Discord', appClose: 'Close', appName: 'Full Name / IGN', appRiot: 'Riot ID (Name#TAG)', appRank: 'Current Peak Rank', appRole: 'Primary Role', appAgents: 'Main Agents', appDiscU: 'Discord Username', featTitle: 'Featured Store Drops', viewAll: 'Browse Full Store \u2192', joinDiscord: 'Join Official Discord', tryouts: 'Esports Tryouts \u2192', featNone: 'Deals are updating soon.', dlApp: 'Download App',
        slide1h: 'Compete.', slide1t: 'Team VYRON on the big stage.',
        slide2h: 'Squad Up.', slide2t: 'Real players and LFG channels every day.',
        slide3h: 'Gear Up.', slide3t: 'The official VYRON store for gift cards and games.',
        slide4h: 'Play Together.', slide4t: 'Tournaments, events and a community that shows up.',
        heroStore: 'Explore VYRON Store 🛒', heroApp: 'Download VYRON App',
        hl1: 'Active Community & LFG', hl1s: 'Discord servers and squad-finding channels every day.',
        hl2: 'Competitive Esports', hl2s: 'Team VYRON, scrims and tournaments.',
        hl3: 'Official Digital Store', hl3s: 'Gift cards, game keys and mobile top-ups.',
        hl4: 'Windows & Android Apps', hl4s: 'Same account, same community, every device.',
        rosterTitle: 'Esports Roster', eventsTitle2: 'Events',
        noRoster: 'Roster drops soon.', evLineups: 'View Lineups, Agents & Map \u2193', evWatchLive: 'Watch Live / Discord Stage', evStory: 'Match Story & Stakes', evNoIntel: 'Matchup details appear here when a featured matchup is posted.', evImport: 'Import Current Pro Roster', evIntel: 'Matchup Intel', evDesc: 'VYRON competitive cups and global VALORANT & League of Legends watch parties.', evBadge: 'TOURNAMENTS \u2022 WATCH PARTIES \u2022 COMMUNITY CUPS', evHead: 'Events & Tournaments.', evBrowse: 'Browse Tournaments \u2193', evCreate: '+ Create Event / Tournament', evTitle: 'Events', evPW: 'Pro Scene Watch Parties', evPWd: 'VCT, Masters, Champions, Premier and LoL Worlds, MSI, LEC watch-alongs in the VYRON Discord voice channels.', evRemind: 'Set Reminder', evStage: 'Open Discord Stage', evNewsT: 'Community Announcements & News', evAll: 'All Events', evVal: 'VALORANT', evLol: 'League of Legends', evCup: 'VYRON Cups', evWatch: 'Watch Parties', evNoCards: 'No events posted yet. Tournaments and watch parties will appear here.', evNoSpot: 'No featured event right now', evNoSpotD: 'Pinned tournaments and live events show up here. Join Discord to be first to know.', evNoPW: 'No watch party scheduled yet.', evRegBtn: 'Register Team / Solo', evJoinD: 'Join Discord Room', evDetails: 'View Details', evSpotBtn: 'Register Squad / Join Event', evRegT: 'Event Registration', evRegSoon: 'Registration opens soon. Nothing is saved from this form yet.', evMgrT: 'Event Manager', evMgrSoon: 'Admin event manager is being connected. Nothing is saved yet.', evF1: 'Team / Player Name', evF2: 'Game ID (Riot ID / Summoner Name)', evF3: 'Discord Tag', evF4: 'Roster / Role',
        noEvents: 'No announcements yet - check back soon.',
        evNew: 'NEW', evOpen: 'OPEN', evClose: 'Close', edit: 'Edit',
        pillWin: 'Windows PC', pillAnd: 'Android APK',
        editRoster: 'Edit roster', editEvents: 'Edit events', save: 'Save', cancel: 'Cancel',
        navAboutApp: 'About App', navSettings: 'Settings',
        login: 'Log in', logout: 'Log out',
        searchPh: 'Search VYRON: teams, events, esports...',
        searchEmpty: 'Type to search teams, events, esports, links...', searchNone: 'Nothing found for',
        loginTitle: 'Log in to VYRON', loginSub: 'Same account as the VYRON app - your profile follows you.',
        withDiscord: 'Continue with Discord', withGoogle: 'Continue with Google',
        authNote: 'By continuing you agree to the community rules.',
        signedTitle: 'Signed in', signedSub: 'Same account as the VYRON app.',
        stillConnecting: 'Still connecting - try again in a second.',
        settingsTitle: 'Settings', settingsSub: 'Changes apply instantly and stay saved on this device.',
        oledTitle: 'Pure black theme', oledSub: 'Deeper blacks, easier on the eyes at night.',
        langTitle: 'Language', appVer: 'App version', websiteVer: 'Website',
        footerCopy: '© 2026 VYRON Gaming & Esports Community'
    };
    function applyLang() {
        var lang = getLang();
        document.documentElement.lang = lang;
        document.documentElement.dir = lang === 'ar' ? 'rtl' : 'ltr';
        document.querySelectorAll('[data-i18n]').forEach(function (n) { n.textContent = T(n.getAttribute('data-i18n')); });
        document.querySelectorAll('[data-i18n-html]').forEach(function (n) { n.innerHTML = T(n.getAttribute('data-i18n-html')); });
        var si = document.getElementById('fy-search-in');
        if (si) si.placeholder = T('searchPh');
        buildNav();
        buildFooter();
        syncWaFab();
        renderAuthState();
        renderCommunity();
        applySiteText();
        applyHomeSlides();
    }
    function setLang(lang) {
        var p = getPrefs();
        p.lang = lang;
        try { localStorage.setItem('fy.prefs', JSON.stringify(p)); } catch (e) {}
        closeSheet();
        applyLang();
        openSettings();
    }

    // ---------- small dom helpers ----------
    function el(tag, cls, html) {
        var e = document.createElement(tag);
        if (cls) e.className = cls;
        if (html != null) e.innerHTML = html;
        return e;
    }
    function esc(s) {
        return String(s == null ? '' : s).replace(/[&<>"]/g, function (c) {
            return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c];
        });
    }
    function toArr(x) {
        if (Array.isArray(x)) return x;
        if (x && typeof x === 'object') return Object.keys(x).map(function (k) { var v = x[k]; return (v && typeof v === 'object') ? v : { title: String(v) }; });
        return [];
    }

    // ---------- chrome (top bar, drawer, sheets, footer) ----------
    function buildChrome() {
        var bar = document.getElementById('fy-bar');
        if (!bar) return;
        bar.className = 'fy-bar';
        if (IS_HOME || document.body.classList.contains('fy-download') || window.innerWidth >= 1024) {
            bar.classList.add('fy-bar-home');
            bar.innerHTML =
                '<button class="fy-iconbtn fy-burger" id="fy-burger" aria-label="Menu">' + I.menu + '</button>' +
                '<a class="fy-brandl" href="/" aria-label="VYRON home"><img src="/assets/emblem.jpg" alt="" /><span>VYRON</span></a>' +
                '<nav class="fy-topnav" id="fy-topnav" aria-label="Main"></nav>' +
                '<div class="fy-bar-r">' +
                '<a class="fy-iconbtn fy-m-store" id="fy-storebtn" href="' + STORE_URL + '" aria-label="Store">' + I.cart + '</a>' +
                '<button class="fy-iconbtn" id="fy-searchbtn" aria-label="Search">' + I.search + '</button>' +
                '<a class="fy-dlnav" href="/download/"><span data-i18n="dlApp">' + T('dlApp') + '</span></a>' +
                '<button class="fy-iconbtn fy-lockbtn" id="fy-profile" aria-label="Profile"><span id="fy-profile-ic">' + I.lock + '</span></button>' +
                '</div>';
            buildTopNav();
        } else
        bar.innerHTML =
            '<button class="fy-iconbtn" id="fy-burger" aria-label="Menu">' + I.menu + '</button>' +
            '<button class="fy-iconbtn" id="fy-profile" aria-label="Profile"><span id="fy-profile-ic">' + I.user + '</span></button>' +
            '<a class="fy-brandbar" href="/"><span>VYRON</span></a>' +
            '<span class="fy-bar-spacer"></span>' +
            '<a class="fy-iconbtn fy-dl" href="/download/" aria-label="Download app">' + I.download + '</a>' +
            '<button class="fy-iconbtn" id="fy-searchbtn" aria-label="Search">' + I.search + '</button>';

        var drawer = el('aside', 'fy-drawer', '');
        drawer.id = 'fy-drawer';
        drawer.innerHTML =
            '<div class="fy-drawer-head"><img src="/assets/emblem.jpg" alt="" /><span>VYRON</span>' +
            '<button class="fy-iconbtn fy-drawer-close" id="fy-drawer-x" aria-label="Close menu">' + I.close + '</button></div>' +
            '<nav id="fy-nav"></nav>';
        document.body.appendChild(drawer);

        var scrim = el('div', 'fy-scrim'); scrim.id = 'fy-scrim';
        document.body.appendChild(scrim);

        buildNav();

        var search = el('div', 'fy-search'); search.id = 'fy-search';
        search.innerHTML =
            '<div class="fy-search-bar">' + I.search +
            '<input id="fy-search-in" type="search" autocomplete="off" />' +
            '<button class="fy-iconbtn" id="fy-search-x" aria-label="Close search">' + I.close + '</button></div>' +
            '<div class="fy-search-results" id="fy-search-res"></div>';
        document.body.appendChild(search);

        var sheetWrap = el('div', 'fy-sheet-wrap'); sheetWrap.id = 'fy-sheetwrap';
        sheetWrap.innerHTML = '<div class="fy-sheet" id="fy-sheet" role="dialog"></div>';
        document.body.appendChild(sheetWrap);

        document.getElementById('fy-burger').addEventListener('click', openDrawer);
        document.getElementById('fy-drawer-x').addEventListener('click', closeDrawer);
        scrim.addEventListener('click', function () { closeDrawer(); closeSheet(); });
        document.getElementById('fy-profile').addEventListener('click', openProfileSheet);
        document.getElementById('fy-searchbtn').addEventListener('click', openSearch);
        document.getElementById('fy-search-x').addEventListener('click', closeSearch);
        document.getElementById('fy-search-in').addEventListener('input', runSearch);
        sheetWrap.addEventListener('click', function (e) { if (e.target === sheetWrap) closeSheet(); });

        buildFooter();
    }

    function isCur(h) {
        var p = location.pathname.replace(/index\.html$/, '');
        if (!/\/$/.test(p)) p += '/';
        return h === p || (h !== '/' && p.indexOf(h) === 0);
    }
    function buildTopNav() {
        var n = document.getElementById('fy-topnav');
        if (!n) return;
        var items = [
            { l: T('navHome'), h: '/' },
            { l: T('navStore'), h: STORE_URL, store: 1 },
            { l: T('navEsports'), h: '/esports/' },
            { l: T('navEvents'), h: '/events/' },
            { l: T('navCommunity'), h: '/community/' }
        ];
        if (location.pathname.indexOf('/flowlock') === 0) items.push({ l: T('navFlowlock'), h: '/flowlock/' });
        var sig = getLang() + '|' + location.pathname;
        if (n.dataset.signature === sig) { syncAdminLinks(); return; }
        n.dataset.signature = sig;
        n.innerHTML = items.map(function (it) {
            return '<a href="' + it.h + '" class="fy-tn' + (isCur(it.h) ? ' cur' : '') + (it.store ? ' fy-tn-store' : '') + '"' + (isCur(it.h) ? ' aria-current="page"' : '') + '>' + it.l + '</a>';
        }).join('') + '<a href="/admin/" class="fy-tn fy-tn-admin' + (isCur('/admin/') ? ' cur' : '') + '" data-fy-admin hidden>' + T('navAdmin') + '</a>';
        syncAdminLinks();
    }

    function buildNav() {
        if (document.getElementById('fy-topnav')) buildTopNav();
        var nav = document.getElementById('fy-nav');
        if (!nav) return;
        if (nav.dataset.lang === getLang()) { syncAdminLinks(); return; }
        nav.dataset.lang = getLang();
        var items = [
            { icon: 'home', label: T('navHome'), href: '/' },
            { icon: 'users', label: T('navTeam'), href: '/esports/' },
            { icon: 'trophy', label: T('navEsports'), href: '/esports/' },
            { icon: 'calendar', label: T('navEvents'), href: '/events/' },
            { icon: 'community', label: T('navCommunity'), href: '/community/' },
            { icon: 'info', label: T('navAboutApp'), href: '/about-app/' },
            { icon: 'settings', label: T('navSettings'), act: 'settings' }
        ];
        items.splice(1, 0, { icon: 'bag', label: T('navStore'), href: STORE_URL });
        if (location.pathname.indexOf('/flowlock') === 0) items.splice(items.length - 1, 0, { icon: 'gamepad', label: T('navFlowlock'), href: '/flowlock/' });
        items.splice(items.length - 1, 0, { icon: 'settings', label: T('navAdmin'), href: STORE_URL, admin: 1 });
        nav.innerHTML = '';
        items.forEach(function (it) {
            var a = el(it.act ? 'button' : 'a', 'fy-navlink' + (it.href && IS_HOME && isCur(it.href) ? ' cur' : ''), icon(it.icon) + '<span>' + it.label + '</span>');
            if (it.href) a.href = it.href;
            if (it.admin) { a.setAttribute('data-fy-admin', ''); a.hidden = true; }
            if (it.act === 'settings') a.addEventListener('click', function () { closeDrawer(); openSettings(); });
            else a.addEventListener('click', closeDrawer);
            nav.appendChild(a);
        });
        var auth = el('button', 'fy-navlink fy-nav-auth', '');
        auth.id = 'fy-nav-auth';
        auth.addEventListener('click', function () {
            closeDrawer();
            if (S.user) { doSignOut(); } else { openProfileSheet(); }
        });
        nav.appendChild(auth);
        renderAuthState();
    }

    function buildFooter() {
        var foot = document.getElementById('fy-footer');
        if (!foot) return;
        var socials = (S.main && Array.isArray(S.main.socials) && S.main.socials.length)
            ? S.main.socials.filter(function (s) { return s && s.live && s.url; }).map(function (s) { return { id: s.id, name: s.name, url: s.url }; })
            : SOCIALS;
        var wanted = ['discord', 'youtube', 'tiktok'];
        if (IS_HOME) {
            var h = '<div class="fy-foot"><div class="fy-foot-brand">VYRON</div>';
            wanted.forEach(function (id) {
                var sc = socials.filter(function (x) { return x.id === id; })[0];
                if (sc) h += '<a class="fy-fline" href="' + esc(sc.url) + '" target="_blank" rel="noopener">' + icon(id) + '<span>' + esc(sc.name) + '</span></a>';
            });
            h += '<a class="fy-fline" href="' + WA_URL + '" target="_blank" rel="noopener">' + icon('whatsapp') + '<span>WhatsApp&nbsp;<bdi class="fy-fline-url" dir="ltr">\u200e' + PHONE_PRETTY + '</bdi></span></a>';
            h += '<a class="fy-fline" href="/policy/"><span>' + (getLang() === 'ar' ? 'كيف تشتري وسياسة المتجر' : 'How to buy and store policy') + '</span></a>';
            h += '<div class="fy-copy">' + T('footerCopy') + '</div></div>';
            foot.innerHTML = h;
            return;
        }
        var picks = wanted.map(function (id) {
            return socials.filter(function (s) { return s.id === id; })[0];
        }).filter(Boolean);
        var html = '<div class="fy-foot"><div class="fy-foot-brand">VYRON</div>';
        picks.forEach(function (s) {
            html += '<a class="fy-fline" href="' + esc(s.url) + '" target="_blank" rel="noopener">' + icon(s.id) + '<span>' + esc(s.name) + '</span></a>';
        });
        html += '<a class="fy-fline" href="' + (document.body.classList.contains('fy-download') ? WA_URL : 'tel:' + PHONE) + '">' + (document.body.classList.contains('fy-download') ? icon('whatsapp') : I.phone) + '<bdi dir="ltr">\u200e' + PHONE_PRETTY + '</bdi></a>';
        html += '<div class="fy-copy">' + T('footerCopy') + '</div></div>';
        foot.innerHTML = html;
    }

    function openDrawer() { document.getElementById('fy-drawer').classList.add('on'); document.getElementById('fy-scrim').classList.add('on'); }
    function closeDrawer() { document.getElementById('fy-drawer').classList.remove('on'); document.getElementById('fy-scrim').classList.remove('on'); }
    function openSheet(html) {
        var w = document.getElementById('fy-sheetwrap');
        var box = document.getElementById('fy-sheet');
        box.removeAttribute('data-fy-auth');
        box.innerHTML = '<div class="fy-sheet-grip"></div>' + html;
        w.classList.add('on');
    }
    function closeSheet() { document.getElementById('fy-sheetwrap').classList.remove('on'); }
    function openSearch() {
        document.getElementById('fy-search').classList.add('on');
        var inp = document.getElementById('fy-search-in');
        setTimeout(function () { inp.focus(); }, 60);
        runSearch();
    }
    function closeSearch() { document.getElementById('fy-search').classList.remove('on'); }

    // ---------- settings sheet ----------
    function openSettings() {
        var prefs = getPrefs();
        var svn = APK_FALLBACK_VN;
        var lang = getLang();
        openSheet(
            '<h3>' + T('settingsTitle') + '</h3><p class="fy-sub">' + T('settingsSub') + '</p>' +
            '<div class="fy-setrow" id="fy-set-oled"><div class="fy-setrow-t"><b>' + T('oledTitle') + '</b><span>' + T('oledSub') + '</span></div>' +
            '<button class="fy-switch' + (prefs.oled ? ' on' : '') + '" role="switch" aria-checked="' + !!prefs.oled + '" aria-label="' + T('oledTitle') + '"><span class="fy-knob"></span></button></div>' +
            '<div class="fy-setrow" id="fy-set-lang"><div class="fy-setrow-t"><b>' + T('langTitle') + '</b><span>' + (lang === 'ar' ? 'العربية' : 'English') + '</span></div>' +
            '<div class="fy-seg"><button type="button" data-lang="en" class="' + (lang === 'en' ? 'on' : '') + '">EN</button><button type="button" data-lang="ar" class="' + (lang === 'ar' ? 'on' : '') + '">عربي</button></div></div>' +
            '<div class="fy-setrow fy-info"><div class="fy-setrow-t"><b>' + T('appVer') + '</b><span>v' + esc(svn) + '</span></div></div>' +
            '<div class="fy-setrow fy-info"><div class="fy-setrow-t"><b>' + T('websiteVer') + '</b><span>v1.0</span></div></div>' +
            ''
        );
        wireSwitch('fy-set-oled', 'oled');
        document.querySelectorAll('#fy-set-lang .fy-seg button').forEach(function (b) {
            b.addEventListener('click', function (e) {
                e.stopPropagation();
                if (b.getAttribute('data-lang') !== getLang()) setLang(b.getAttribute('data-lang'));
            });
        });
    }

    function getPrefs() {
        try { return JSON.parse(localStorage.getItem('fy.prefs') || '{}'); } catch (e) { return {}; }
    }
    function applyPrefs() {
        var p = getPrefs();
        if (p.calm) { delete p.calm; try { localStorage.setItem('fy.prefs', JSON.stringify(p)); } catch (e) {} }
        document.body.classList.toggle('fy-oled', !!p.oled);
    }
    function wireSwitch(rowId, key) {
        var row = document.getElementById(rowId);
        row.addEventListener('click', function () {
            var p = getPrefs();
            p[key] = !p[key];
            try { localStorage.setItem('fy.prefs', JSON.stringify(p)); } catch (e) {}
            applyPrefs();
            var sw = row.querySelector('.fy-switch');
            sw.classList.toggle('on', !!p[key]);
            sw.setAttribute('aria-checked', String(!!p[key]));
        });
    }

    // ---------- auth ----------
    function isMobile() { return window.innerWidth < 768 || /Mobi|Android|iPhone|iPad/i.test(navigator.userAgent); }

    function openProfileSheet() {
        if (S.user) {
            var name = (S.profile && S.profile.gamertag) || S.user.displayName || S.user.email || 'Player';
            var ava = (S.profile && S.profile.avatar) || S.user.photoURL || '';
            openSheet(
                '<h3>' + T('signedTitle') + '</h3><p class="fy-sub">' + T('signedSub') + '</p>' +
                '<div class="fy-signed">' + (ava ? '<img src="' + esc(ava) + '" alt="" />' : '<img src="/assets/emblem.jpg" alt="" />') +
                '<div class="fy-who"><b>' + esc(name) + '</b><span>' + esc(S.user.email || '') + '</span></div></div>' +
                '<div class="fy-rowbtns"><button class="fy-btn fy-ghost" id="fy-so">' + T('logout') + '</button></div>'
            );
            document.getElementById('fy-so').addEventListener('click', function () { closeSheet(); doSignOut(); });
        } else {
            openSheet(
                '<h3>' + T('loginTitle') + '</h3><p class="fy-sub">' + T('loginSub') + '</p>' +
                '<button class="fy-authbtn fy-discord" id="fy-au-discord">' + I.discord + '<span>' + T('withDiscord') + '</span></button>' +
                '<button class="fy-authbtn" id="fy-au-google">' + I.google + '<span>' + T('withGoogle') + '</span></button>' +
                '<div class="fy-err" id="fy-au-err" style="display:none"></div>' +
                '<div class="fy-note">' + T('authNote') + '</div>'
            );
            document.getElementById('fy-au-discord').addEventListener('click', startDiscord);
            document.getElementById('fy-au-google').addEventListener('click', startGoogle);
            // Marked so a finished sign-in can clear this sheet instead of leaving it in front of him.
            document.getElementById('fy-sheet').setAttribute('data-fy-auth', 'login');
        }
        if (IS_HOME) { var box=document.getElementById('fy-sheet'), bt=el('button','fy-authbtn',I.settings+'<span>'+T('navSettings')+'</span>'); bt.id='fy-profile-settings';bt.onclick=openSettings;box.appendChild(bt); }
    }

    function authError(msg) {
        var e = document.getElementById('fy-au-err');
        if (e) { e.style.display = 'block'; e.textContent = msg; }
    }

    function startGoogle() {
        if (!S.firebaseReady) return authError(T('stillConnecting'));
        var provider = new firebase.auth.GoogleAuthProvider();
        provider.setCustomParameters({ prompt: 'select_account' });
        // Popup everywhere (no full-page round-trip: no blank interstitial);
        // fall back to redirect only when the popup is blocked.
        firebase.auth().signInWithPopup(provider).catch(function (err) {
            if (!err) return;
            if (err.code === 'auth/popup-closed-by-user' || err.code === 'auth/cancelled-popup-request') return;
            if (err.code === 'auth/popup-blocked' || err.code === 'auth/operation-not-supported-in-this-environment') {
                try { sessionStorage.setItem('fy.return', location.pathname); } catch (e) {}
                firebase.auth().signInWithRedirect(provider).catch(function (e2) { authError(e2 && e2.message ? e2.message : 'Google sign-in failed.'); });
                return;
            }
            authError(err.message ? err.message : 'Google sign-in failed.');
        });
    }

    function startDiscord() {
        var state = encodeURIComponent(location.pathname || '/');
        var url = 'https://discord.com/oauth2/authorize?client_id=' + DISCORD_CLIENT_ID +
            '&response_type=token&redirect_uri=' + encodeURIComponent(location.origin + '/') +
            '&scope=identify%20email&state=' + state;
        location.assign(url);
    }

    function consumeDiscordHash() {
        if (!location.hash || location.hash.indexOf('access_token') < 0) return null;
        var p = new URLSearchParams(location.hash.slice(1));
        var token = p.get('access_token');
        var state = p.get('state');
        try { history.replaceState(null, '', state ? decodeURIComponent(state) : location.pathname); } catch (e) {}
        return token;
    }

    function fetchDiscordUser(token) {
        return fetch('https://discord.com/api/users/@me', { headers: { Authorization: 'Bearer ' + token } })
            .then(function (r) { return r.ok ? r.json() : null; })
            .then(function (u) {
                if (!u) return null;
                return {
                    isAnonymous: false,
                    discord: true,
                    uid: 'discord:' + u.id,
                    displayName: u.global_name || u.username || 'Discord user',
                    email: u.email || null,
                    photoURL: u.avatar ? 'https://cdn.discordapp.com/avatars/' + u.id + '/' + u.avatar + '.png' : null
                };
            })
            .catch(function () { return null; });
    }

    function doSignOut() {
        try { localStorage.removeItem('fy.discord'); } catch (e) {}
        if (S.firebaseReady && firebase.auth().currentUser && !firebase.auth().currentUser.isAnonymous) {
            firebase.auth().signOut().catch(function () {});
        }
        S.user = null; S.profile = null;
        renderAuthState();
    }

    function renderAuthState() {
        var ic = document.getElementById('fy-profile-ic');
        var navAuth = document.getElementById('fy-nav-auth');
        if (S.user) {
            // Sign-in finished while the login sheet was open: get it out of the way.
            var sh = document.getElementById('fy-sheet');
            if (sh && sh.getAttribute('data-fy-auth') === 'login') closeSheet();
            var ava = (S.profile && S.profile.avatar) || S.user.photoURL || '';
            if (ic) ic.innerHTML = ava ? '<img class="fy-ava" src="' + esc(ava) + '" alt="" />' : I.user;
            if (navAuth) navAuth.innerHTML = I.logout + '<span>' + T('logout') + '</span>';
        } else {
            if (ic) ic.innerHTML = I.user;
            if (navAuth) navAuth.innerHTML = I.login + '<span>' + T('login') + '</span>';
        }
        syncAdminLinks();
        renderEditButtons();
        renderEditImages();
        try { window.dispatchEvent(new CustomEvent('fy-auth')); } catch (e) {}
    }
    function syncAdminLinks() {
        var a = isAdmin();
        document.querySelectorAll('[data-fy-admin]').forEach(function (n) { if (n.hidden !== !a) n.hidden = !a; });
    }

    function isAdmin() {
        return !!(S.user && S.user.email && ADMIN_EMAILS.indexOf(S.user.email.toLowerCase()) >= 0);
    }

    // ---------- firebase boot (race-safe, same contract as the app) ----------
    function loadScript(src) {
        return new Promise(function (res, rej) {
            var s = document.createElement('script');
            s.src = src; s.onload = res; s.onerror = rej;
            document.head.appendChild(s);
        });
    }

    function bootFirebase() {
        return loadScript('https://www.gstatic.com/firebasejs/10.12.2/firebase-app-compat.js')
            .then(function () { return Promise.all([loadScript('https://www.gstatic.com/firebasejs/10.12.2/firebase-auth-compat.js'),loadScript('https://www.gstatic.com/firebasejs/10.12.2/firebase-firestore-compat.js')]); })
            .then(function () {
                firebase.initializeApp(FIREBASE_CFG);
                var auth = firebase.auth();
                S.firebaseReady = true;

                // Anonymous identity for Firestore rules, only after persistence
                // has been read (never replace a restored real session).
                if (!auth.currentUser) {
                    var un = auth.onAuthStateChanged(function (u) {
                        try { un(); } catch (e) {}
                        if (!u) auth.signInAnonymously().catch(function () {});
                    });
                }

                auth.onAuthStateChanged(function (u) {
                    if (u && !u.isAnonymous) { S.user = u; loadProfile(u); renderAuthState(); }
                    else if (!u) {
                        // Discord sessions are site-local (no Firebase session).
                        var d = null;
                        try { d = JSON.parse(localStorage.getItem('fy.discord') || 'null'); } catch (e) {}
                        S.user = d;
                        if (d) loadProfile(d);
                        renderAuthState();
                    }
                });

                // Returning from a Google redirect sign-in.
                auth.getRedirectResult().then(function (res) {
                    if (res && res.user) {
                        S.user = res.user; loadProfile(res.user); renderAuthState();
                        var back = null;
                        try { back = sessionStorage.getItem('fy.return'); sessionStorage.removeItem('fy.return'); } catch (e) {}
                        if (back && back !== location.pathname) location.replace(back);
                    }
                }).catch(function (err) {
                    if (err && err.code && err.code !== 'auth/no-current-user') {
                        authError('Google sign-in failed: ' + (err.code || '') + ' ' + (err.message || ''));
                    }
                });

                return firebase.firestore();
            })
            .catch(function () { /* offline: static seeds already on the page */ });
    }

    function loadProfile(user) {
        var email = (user.email || '').toLowerCase();
        var key = email ? 'email:' + email : (user.discord ? user.uid : null);
        if (!key || !S.firebaseReady) { S.profile = null; return; }
        try {
            firebase.firestore().collection('profiles').doc(key).get().then(function (snap) {
                S.profile = snap.exists ? snap.data() : null;
                renderAuthState();
            }).catch(function () {});
        } catch (e) {}
    }

    // ---------- content (Firestore, live) ----------
    function saveCache(key, data) {
        try { localStorage.setItem(key, JSON.stringify(data)); } catch (e) {}
    }
    function readCache(key) {
        try { return JSON.parse(localStorage.getItem(key) || 'null'); } catch (e) { return null; }
    }
    // Restore the last known content instantly; live snapshots confirm or update once.
    function restoreContentCache() {
        var site = readCache('fy.cache.site.v1');
        if (site) { S.siteText = site; }
        var main = readCache('fy.cache.main.v1');
        if (main) { S.main = main; }
    }

    function watchContent() {
        if (!S.firebaseReady) return;
        try {
            firebase.firestore().collection('content').doc('site').onSnapshot(function (snap) {
                var d = snap.exists ? snap.data() : {};
                var same = JSON.stringify(d) === JSON.stringify(S.siteText || {});
                S.siteText = d;
                saveCache('fy.cache.site.v1', d);
                if (same) return;
                applySiteText();
                applyHeroEmblem();
                applyHomeSlides();
            }, function () {});
            firebase.firestore().collection('content').doc('main').onSnapshot(function (snap) {
                var d = snap.exists ? snap.data() : null;
                var same = JSON.stringify(d) === JSON.stringify(S.main || null);
                S.main = d;
                saveCache('fy.cache.main.v1', d);
                if (same) return;
                buildFooter();
                renderLiveLists();
                renderPageLists();
                renderFeatured();
            }, function () {});
            loadFeedDocs();
            firebase.firestore().collection('content').doc('appmeta').get().then(function (snap) {
                S.appmeta = snap.exists ? snap.data() : null;
                applyVersion();
            }).catch(function () {});
        } catch (e) {}
    }

    function field(key) {
        if (getLang() !== 'en' && I18N[getLang()] && I18N[getLang()][key]) return I18N[getLang()][key];
        var v = S.siteText && S.siteText[key];
        return (typeof v === 'string' && v.trim()) ? v : (DEFAULT_TEXT[key] || '');
    }

    function applySiteText() {
        document.querySelectorAll('[data-fy]').forEach(function (node) {
            var k = node.getAttribute('data-fy');
            if (node) {
                if (k.slice(-4) === 'Body') {
                    node.innerHTML = '';
                    field(k).split(/\n\s*\n/).forEach(function (para) {
                        node.appendChild(el('p', '', esc(para)));
                    });
                } else {
                    var edit = node.querySelector('.fy-edit');
                    node.textContent = field(k);
                    if (edit) node.appendChild(edit);
                }
            }
        });
        renderEditButtons();
        renderEditImages();
    }

    function applyVersion() {
        var vn = APK_FALLBACK_VN;
        document.querySelectorAll('[data-fy-version]').forEach(function (n) { n.textContent = 'v' + vn; });
        var wvn = (S.appmeta && S.appmeta.winVn) || null;
        if (wvn) document.querySelectorAll('[data-fy-winversion]').forEach(function (n) { n.textContent = 'v' + wvn; });
        var asz = '8.8 MB';
        if (asz) document.querySelectorAll('[data-fy-andsize]').forEach(function (n) { n.textContent = asz; });
        var wsz = (S.appmeta && S.appmeta.winSize) || null;
        if (wsz) document.querySelectorAll('[data-fy-winsize]').forEach(function (n) { n.textContent = wsz; });
    }

    function renderPageLists() {
        var ros = document.getElementById('fy-roster');
        if (ros) {
            var rs = toArr(S.main && S.main.roster);
            var ROLEC = { igl: '#FFD76A', duelist: '#9D4EDD', initiator: '#00F0FF', controller: '#00F0FF', sentinel: '#00F0FF' };
            var RANKC = { imm: '#E11D48', asc: '#10B981' };
            ros.innerHTML = rs.length
                ? rs.map(function (r) {
                    var role = String(r.role || ''), rk = String(r.rank || '');
                    var rc = ROLEC[role.toLowerCase()] || '#9D4EDD', kc = RANKC[rk.toLowerCase().slice(0, 3)] || '#9AA0B5';
                    var ava = r.photo || r.avatar || '/assets/emblem.jpg';
                    return '<div class="fy-pc" style="--rc:' + rc + '"><div class="fy-pc-top"><span class="fy-pc-role">' + esc(role) + '</span>' + (rk ? '<span class="fy-pc-rank" style="--kc:' + kc + '">' + esc(rk) + '</span>' : '') + '</div>' +
                        '<span class="fy-pc-ava"><img src="' + esc(ava) + '" alt="" decoding="async" loading="lazy" /></span><b>' + esc(r.gamertag || r.name || '') + '</b>' +
                        (r.agent ? '<span class="fy-pc-agent">' + esc(r.agent) + '</span>' : '') + '</div>';
                }).join('')
                : '<div class="fy-empty">Roster drops soon.</div>';
        }
        renderCommunity();
    }


    // ---------- Community page (hero, platform grid, ecosystem, admin editing -> content/main merge) ----------
    var CM = {
        en: { badge: 'DISCORD \u2022 LFG SQUADS \u2022 MULTI-PLATFORM HUB', head: 'VYRON Community', copy: 'Our Discord servers and the in-app game communities are where VYRON lives. Find a squad, jump in a voice room, and play with people who feel like family.', join: 'Join Official Discord \u26a1', edit: 'Edit', platT: 'Social & Streaming Platforms', platEdit: 'Add / Edit Platform', ecoT: 'Inside the VYRON Ecosystem',
            h1: '24/7 LFG Voice Channels', h2: 'Custom Lobbies & Scrims', h3: 'In-App Game Hubs',
            e1t: 'Instant LFG & Voice Rooms', e1: 'Need a fifth? Drop into an LFG channel on Discord, hop in a voice room and you are playing in minutes. Nobody plays alone here.',
            e2t: 'VYRON App Squad Hubs', e2: 'The VYRON app keeps your squads, chats and game communities in one place, so your people are always one tap away.',
            e3t: 'Respect-First Gaming Culture', e3: 'We are a family that is still growing. Good games, good vibes, and respect for everyone who joins.',
            act: { discord: 'Join Server', youtube: 'Subscribe', kick: 'Watch Live', twitch: 'Watch Live', instagram: 'Follow', tiktok: 'Follow', facebook: 'Follow', reddit: 'Follow', whatsapp: 'Message', telegram: 'Join' } },
        ar: { badge: 'ديسكورد \u2022 فرق LFG \u2022 مركز متعدد المنصات', head: 'مجتمع VYRON', copy: 'سيرفرات الديسكورد ومجتمعات الألعاب داخل التطبيق هي بيتنا. دوّر على فريق، ادخل غرفة صوت، والعب مع ناس زي العيلة.', join: 'انضم لديسكورد VYRON الرسمي \u26a1', edit: 'تعديل', platT: 'منصات التواصل والبث', platEdit: 'إضافة / تعديل منصة', ecoT: 'جوه عالم VYRON',
            h1: 'غرف صوت LFG على مدار الساعة', h2: 'لوبيهات خاصة وسكريمات', h3: 'مجتمعات الألعاب داخل التطبيق',
            e1t: 'LFG فوري وغرف صوت', e1: 'محتاج لاعب خامس؟ ادخل قناة LFG على ديسكورد وادخل غرفة صوت وتلعب في دقايق. محدش بيلعب لوحده هنا.',
            e2t: 'مراكز الفرق في تطبيق VYRON', e2: 'التطبيق بيجمع فرقك وشاتاتك ومجتمعات ألعابك في مكان واحد، وناسك دايمًا على بعد ضغطة.',
            e3t: 'ثقافة لعب أساسها الاحترام', e3: 'إحنا عيلة لسه بتكبر. ألعاب حلوة، جو حلو، واحترام لكل واحد بينضم.',
            act: { discord: 'انضم للسيرفر', youtube: 'اشترك', kick: 'شاهد لايف', twitch: 'شاهد لايف', instagram: 'تابع', tiktok: 'تابع', facebook: 'تابع', reddit: 'تابع', whatsapp: 'راسلنا', telegram: 'انضم' } }
    };
    var CM_DEFAULTS = [
        { id: 'discord', name: 'Discord', url: 'https://discord.gg/wpJt8gT3Tk', live: true },
        { id: 'youtube', name: 'YouTube', url: 'https://www.youtube.com/@vyron_tvn', live: true },
        { id: 'kick', name: 'Kick', url: 'https://kick.com/vyron-47', live: true },
        { id: 'twitch', name: 'Twitch', url: 'https://www.twitch.tv/vyron_47', live: true },
        { id: 'instagram', name: 'Instagram', url: 'https://www.instagram.com/vyron_tvn', live: true },
        { id: 'tiktok', name: 'TikTok', url: 'https://www.tiktok.com/@vyron.tvn', live: true }
    ];
    var CM_IDS = ['discord', 'youtube', 'kick', 'twitch', 'instagram', 'tiktok', 'facebook', 'reddit', 'whatsapp', 'telegram'];
    function cmHandle(sc) {
        var u = String(sc.url || ''), m;
        if (sc.id === 'discord') return 'VYRON Discord';
        if (sc.id === 'whatsapp') { m = u.match(/wa\.me\/(\d+)/); return m ? '\u200e+' + m[1] : sc.name; }
        if (sc.id === 'youtube' && (m = u.match(/youtube\.com\/(@[^\/?#]+)/))) return m[1];
        if (sc.id === 'kick' && (m = u.match(/kick\.com\/([^\/?#]+)/))) return '@' + m[1];
        if (sc.id === 'twitch' && (m = u.match(/twitch\.tv\/([^\/?#]+)/))) return '@' + m[1];
        if (sc.id === 'instagram' && (m = u.match(/instagram\.com\/([^\/?#]+)/))) return '@' + m[1];
        if (sc.id === 'tiktok' && (m = u.match(/tiktok\.com\/(@[^\/?#]+)/))) return m[1];
        if (sc.id === 'telegram' && (m = u.match(/t\.me\/([^\/?#]+)/))) return '@' + m[1];
        if (sc.id === 'reddit' && (m = u.match(/reddit\.com\/(?:u|user)\/([^\/?#]+)/))) return 'u/' + m[1];
        return 'VYRON';
    }
    function cmList() {
        var a = (S.main && Array.isArray(S.main.socials) && S.main.socials.length) ? S.main.socials : CM_DEFAULTS;
        return a.filter(function (x) { return x && x.live !== false && x.url && /^https:\/\//i.test(x.url) && CM_IDS.indexOf(x.id) >= 0; });
    }
    function renderCommunity() {
        var grid = document.getElementById('fy-cm-grid'); if (!grid) return;
        var L = CM[getLang() === 'ar' ? 'ar' : 'en'], admin = isAdmin();
        document.querySelectorAll('[data-cm]').forEach(function (n) { var v = L[n.getAttribute('data-cm')]; if (v != null) n.textContent = v; });
        var list = cmList();
        var dis = list.filter(function (x) { return x.id === 'discord'; })[0];
        var jb = document.getElementById('fy-cm-join'); if (jb && dis) jb.href = dis.url;
        grid.innerHTML = list.map(function (sc) {
            return '<div class="fy-cm-card"><span class="fy-cm-ic">' + icon(sc.id) + '</span><b>' + esc(sc.name || sc.id) + '</b><span class="fy-cm-h" dir="ltr">' + esc(cmHandle(sc)) + '</span>' +
                '<a class="fy-btn fy-primary" href="' + esc(sc.url) + '" target="_blank" rel="noopener">' + esc(L.act[sc.id] || 'Open') + '</a></div>';
        }).join('');
        var hl = document.getElementById('fy-cm-hl');
        if (hl) hl.innerHTML = [['mic', L.h1], ['trophy', L.h2], ['community', L.h3]].map(function (p) { return '<div class="fy-cm-hli">' + icon(p[0]) + '<span>' + esc(p[1]) + '</span></div>'; }).join('');
        var eco = document.getElementById('fy-cm-eco');
        if (eco) eco.innerHTML = [1, 2, 3].map(function (n) { return '<div class="fy-cm-ecc"><h3>' + esc(L['e' + n + 't']) + '</h3><p>' + esc(L['e' + n]) + '</p></div>'; }).join('');
        var cv = document.getElementById('fy-cm-cover'), cu = S.main && S.main.communityCover;
        if (cv) { if (cu && /^https:\/\//i.test(cu)) { cv.src = cu; cv.hidden = false; } else { cv.hidden = true; } }
        var eb = document.getElementById('fy-cm-edit'), pb = document.getElementById('fy-cm-plat');
        if (eb) eb.hidden = !admin; if (pb) pb.hidden = !admin;
    }
    function openCommEdit() {
        if (!isAdmin() || !S.main) return;
        openSheet('<h3>Edit Community</h3><p class="fy-sub">Saved live. Writes content/main.communityCover only.</p><label class="fy-sub">Showcase cover image URL (https, optional)</label><input class="fy-modal-in" id="cm-cover" value="' + esc(S.main.communityCover || '') + '" dir="ltr" />' +
            '<div class="fy-rowbtns"><button class="fy-btn fy-primary" id="cm-save">' + T('save') + '</button><button class="fy-btn fy-ghost" id="cm-x">' + T('cancel') + '</button></div>');
        document.getElementById('cm-x').addEventListener('click', closeSheet);
        document.getElementById('cm-save').addEventListener('click', function () {
            var v = document.getElementById('cm-cover').value.trim();
            if (v && !/^https:\/\//i.test(v)) { authError('Use an https image link.'); return; }
            firebase.firestore().collection('content').doc('main').set({ communityCover: v, updatedAt: Date.now() }, { merge: true }).then(closeSheet).catch(function () { authError('Save failed.'); });
        });
    }
    function openPlatEdit() {
        if (!isAdmin() || !S.main) return;
        var arr = (Array.isArray(S.main.socials) && S.main.socials.length ? S.main.socials : CM_DEFAULTS).map(function (x) { return { id: x.id, name: x.name || x.id, url: x.url || '', live: x.live !== false }; });
        function rows() {
            return arr.map(function (x, i) {
                return '<div class="fy-edrow"><select class="fy-modal-in" data-i="' + i + '" data-f="id">' + CM_IDS.map(function (k) { return '<option value="' + k + '"' + (k === x.id ? ' selected' : '') + '>' + k + '</option>'; }).join('') + '</select>' +
                    '<input class="fy-modal-in" data-i="' + i + '" data-f="name" value="' + esc(x.name) + '" placeholder="Name" />' +
                    '<input class="fy-modal-in" dir="ltr" data-i="' + i + '" data-f="url" value="' + esc(x.url) + '" placeholder="https://..." />' +
                    '<label class="fy-sub"><input type="checkbox" data-i="' + i + '" data-f="live"' + (x.live ? ' checked' : '') + ' /> Show</label>' +
                    '<button type="button" class="fy-btn fy-ghost" data-del="' + i + '">Remove</button></div>';
            }).join('');
        }
        function pull() { document.querySelectorAll('#fy-sheet [data-f]').forEach(function (n) { var o = arr[+n.getAttribute('data-i')]; if (!o) return; var f = n.getAttribute('data-f'); o[f] = f === 'live' ? n.checked : n.value.trim(); }); }
        function draw() {
            openSheet('<h3>Social & Streaming Platforms</h3><p class="fy-sub">Saved live. Writes content/main.socials only.</p><div class="fy-edlist">' + rows() + '</div><div class="fy-rowbtns"><button class="fy-btn fy-ghost" id="cm-add">+ Add platform</button><button class="fy-btn fy-primary" id="cm-psave">' + T('save') + '</button><button class="fy-btn fy-ghost" id="cm-px">' + T('cancel') + '</button></div>');
            document.getElementById('cm-px').addEventListener('click', closeSheet);
            document.getElementById('cm-add').addEventListener('click', function () { pull(); arr.push({ id: 'tiktok', name: 'TikTok', url: '', live: true }); draw(); });
            document.querySelectorAll('#fy-sheet [data-del]').forEach(function (b) { b.addEventListener('click', function () { pull(); arr.splice(+b.getAttribute('data-del'), 1); draw(); }); });
            document.getElementById('cm-psave').addEventListener('click', function () {
                pull();
                for (var i = 0; i < arr.length; i++) { if (arr[i].live && !/^https:\/\/[^\s]+$/i.test(arr[i].url)) { authError('Each shown platform needs an https link.'); return; } }
                firebase.firestore().collection('content').doc('main').set({ socials: arr, updatedAt: Date.now() }, { merge: true }).then(closeSheet).catch(function () { authError('Save failed.'); });
            });
        }
        draw();
    }
    document.addEventListener('click', function (e) {
        var t = e.target.closest ? e.target.closest('#fy-cm-edit,#fy-cm-plat') : null;
        if (!t) return; e.preventDefault(); if (t.id === 'fy-cm-edit') openCommEdit(); else openPlatEdit();
    });

    // ---------- Featured Store Drops (live Firestore, same price rule as the Store) ----------
    function markupEgp(b) { if (!(b > 0)) return b; return Math.round(b + Math.max(b * 0.05, 25)); } // selling margin applied once to base costs
    function loadFeedDocs() {
        var db = firebase.firestore();
        function pj(snap) { try { return JSON.parse(String((snap.data() || {}).data || 'null')); } catch (e) { return null; } }
        db.collection('content').doc('prices').get().then(function (d) { if (d.exists) { S.prices = pj(d); try { if (S.prices) localStorage.setItem('vyron.prices.v1', JSON.stringify(S.prices)); } catch (e) {} renderFeatured(); } }).catch(function () {});
        db.collection('content').doc('deals').get().then(function (d) { if (d.exists) { S.deals = pj(d); try { if (S.deals) localStorage.setItem('vyron.deals.v1', JSON.stringify(S.deals)); } catch (e) {} renderFeatured(); } }).catch(function () {});
    }
    // Same price rule as the Store: supplier list + 2.5% + 2 EGP, plus our flat 10 EGP service. Prices come from the live content/prices overlay (mx) first.
    function ourPrice(listEgp) { return Math.round(listEgp * 1.025 + 2) + 10; }
    function featuredList() {
        var rate = (S.prices && S.prices.rate) || 0;
        var mx = S.prices && S.prices.mx && S.prices.mx.v === 1 ? S.prices.mx : null;
        var P = (mx && mx.p) || {}, have = {}, cands = [];
        toArr(S.main && S.main.storeItems).forEach(function (x) {
            if (!x) return; have[String(x.id)] = 1;
            var e = P[x.id], base = null, pct = 0;
            if (e) { base = e[0]; if (e[1] > e[0]) { pct = Math.round((1 - e[0] / e[1]) * 100); } }
            else if (typeof x.price === 'number' && x.price > 0) { base = x.price; if (x.discount > 0 && x.discount < 100) { base = Math.round(base * (100 - x.discount)) / 100; pct = x.discount; } }
            if (!(base > 0)) return;
            cands.push({ x: x, art: x.cover || (e && e[3]), base: base, pct: pct, feat: x.featured === true });
        });
        ((mx && mx.add) || []).forEach(function (a) {
            if (!a || have[String(a.id)]) return;
            cands.push({ x: a, art: a.cover, base: a.e, pct: a.p > a.e ? Math.round((1 - a.e / a.p) * 100) : 0, feat: false });
        });
        var list = cands.filter(function (c) {
            var x = c.x; if (!c.art || x.requestOnly || x.soldOut || x.platform === 'gift' || x.platform === 'mobile') return false;
            return c.feat || (c.pct >= 20 && c.pct < 100);
        }).map(function (c) { c.egp = ourPrice(c.base); c.score = (c.feat ? 1e9 : 0) + (c.pct > 0 && c.pct < 100 ? c.egp * c.pct / (100 - c.pct) : 0); return c; })
          .sort(function (a, b) { return b.score - a.score; }).slice(0, 4);
        return list.map(function (c) {
            var x = c.x;
            return { id: x.id, name: x.name, art: c.art, plat: x.platform === 'pc' ? 'PC' : (x.platform === 'ps' ? 'PlayStation' : 'Mobile'), egp: c.egp, usd: rate ? c.egp / rate : null, pct: c.pct };
        });
    }
    var SKEL = '<span class="fy-ft fy-sk" aria-hidden="true"><span class="fy-ft-art"></span><span class="fy-ft-n"></span><span class="fy-ft-p"></span></span>';
    function primeFeatured() {
        try { if (!S.deals) { var d = JSON.parse(localStorage.getItem('vyron.deals.v1') || 'null'); if (d && d.items) S.deals = d; } } catch (e) {}
        try { if (!S.prices) { var p = JSON.parse(localStorage.getItem('vyron.prices.v1') || 'null'); if (p && p.items) S.prices = p; } } catch (e) {}
        renderFeatured();
    }
    function renderFeatured() {
        var host = document.getElementById('fy-feat-list');
        if (!host) return;
        var list = featuredList();
        S.featList = list;
        if (!list.length) { host.innerHTML = (S.deals || S.prices) ? '<div class="fy-empty-s">' + T('featNone') + '</div>' : SKEL + SKEL + SKEL + SKEL; return; }
        host.innerHTML = list.map(function (x, n) {
            return '<a class="fy-ft" data-n="' + n + '" href="' + STORE_URL + '"><span class="fy-ft-art"><img src="' + esc(x.art) + '" alt="" ' + (n < 4 ? 'fetchpriority="high" ' : '') + 'decoding="async" /><span class="fy-ft-plat">' + esc(x.plat) + '</span>' + (x.pct > 0 ? '<span class="fy-ft-off">-' + Math.round(x.pct) + '%</span>' : '') + '</span>' +
                '<span class="fy-ft-n">' + esc(x.name) + '</span>' +
                (x.egp ? '<span class="fy-ft-p"><b>' + Math.round(x.egp).toLocaleString('en-US') + ' EGP</b>' + (x.usd ? '<i>$' + x.usd.toFixed(2) + '</i>' : '') + '</span>' : '') + '</a>';
        }).join('');
        if (!host._fyClick) {
            host._fyClick = 1;
            // hand the clicked game to the Store (same hand-off the app uses); the Store opens that game's page on load
            host.addEventListener('click', function (e) {
                var a = e.target.closest ? e.target.closest('a[data-n]') : null; if (!a) return;
                var x = (S.featList || [])[+a.getAttribute('data-n')]; if (!x) return;
                try {
                    if (x.deal) sessionStorage.setItem('vyron.pendingDeal', JSON.stringify({ d: x.deal, rate: S.deals && S.deals.rate }));
                    else if (x.id) sessionStorage.setItem('vyron.openStore', x.id);
                } catch (err) {}
            });
        }
    }

    function pill(role) { return role ? '<span class="fy-pill">' + esc(role) + '</span>' : ''; }
    function renderLiveLists() {
        var ev = document.getElementById('fy-events-list');
        if (ev) {
            var list = S.main ? toArr(S.main.announcements).slice(0, 8) : [];
            S.evList = list;
            ev.innerHTML = list.length ? list.map(function (a, i) {
                var tag = String(a.status || a.tag || '').toUpperCase();
                var cls = tag === 'OPEN' ? 'open' : (tag === 'NEW' ? 'new' : 'other');
                var lbl = tag === 'NEW' ? T('evNew') : (tag === 'OPEN' ? T('evOpen') : tag);
                return '<button type="button" class="fy-evrow" data-ev="' + i + '"><span class="fy-ev-main"><b>' + esc(a.title || '') + '</b><span class="fy-ev-d">' + esc(a.date || a.time || '') + '</span></span>' +
                    (lbl ? '<span class="fy-badge ' + cls + '">' + esc(lbl) + '</span>' : '') + '</button>';
            }).join('') : '<div class="fy-empty-s">' + T('noEvents') + '</div>';
            ev.querySelectorAll('[data-ev]').forEach(function (b) {
                b.addEventListener('click', function () { openEventModal(S.evList[+b.getAttribute('data-ev')]); });
            });
        }
        renderEventsPage();
        var ro = document.getElementById('fy-roster-list');
        if (ro) {
            var rows = S.main ? toArr(S.main.roster).slice(0, 8) : [];
            ro.innerHTML = rows.length ? rows.map(function (r) {
                return '<div class="fy-rrow"><b>' + esc(r.gamertag || r.name || '') + '</b>' + pill(r.role) + (r.game ? '<span class="fy-gametag">' + esc(r.game) + '</span>' : '') + '</div>';
            }).join('') : '<div class="fy-empty-s">' + T('noRoster') + '</div>';
        }
    }

    // ---------- Events page (reads content/main.events if the admin has added any; no invented events) ----------
    var EV_FILTER = 'all';
    function evNorm(x) {
        var g = String(x.game || '').toUpperCase(), ty = String(x.type || '').toUpperCase().replace(/[_-]/g, ' ');
        var gk = g.indexOf('VAL') === 0 ? 'val' : (g.indexOf('LEAGUE') === 0 || g === 'LOL' ? 'lol' : 'cup');
        var tk = ty.indexOf('WATCH') >= 0 ? 'watch' : (ty.indexOf('NEWS') >= 0 || ty.indexOf('ANN') >= 0 ? 'news' : 'tour');
        var st = String(x.status || '').toUpperCase();
        var tgt = x.target || x.startsAt || x.date; var ms = typeof tgt === 'number' ? tgt : (tgt ? Date.parse(tgt) : NaN);
        return { raw: x, gk: gk, tk: tk, st: st, ms: ms, pin: !!x.pinned };
    }
    function evGameName(n) { return n.gk === 'val' ? 'VALORANT' : (n.gk === 'lol' ? 'League of Legends' : 'VYRON Cup'); }
    function evStatusLbl(n) { return n.st === 'OPEN' ? 'OPEN' : (n.st === 'LIVE' ? 'LIVE' : ((n.st === 'ENDED' || n.st === 'COMPLETED') ? 'COMPLETED' : 'UPCOMING')); }
    function evCd(ms) {
        var d = ms - Date.now(); if (!isFinite(d) || d <= 0) return null;
        var p = function (v) { return (v < 10 ? '0' : '') + v; };
        return p(Math.floor(d / 864e5)) + ':' + p(Math.floor(d % 864e5 / 36e5)) + ':' + p(Math.floor(d % 36e5 / 6e4));
    }
    function renderEventsPage() {
        var grid = document.getElementById('fy-ev-cards'); if (!grid) return;
        var all = S.main ? toArr(S.main.events).map(evNorm) : [];
        var tabs = document.getElementById('fy-ev-tabs');
        var TB = [['all', 'evAll'], ['val', 'evVal'], ['lol', 'evLol'], ['cup', 'evCup'], ['watch', 'evWatch']];
        tabs.innerHTML = TB.map(function (t) { return '<button type="button" class="fy-ev-tab' + (EV_FILTER === t[0] ? ' on' : '') + '" data-f="' + t[0] + '">' + T(t[1]) + '</button>'; }).join('');
        tabs.querySelectorAll('[data-f]').forEach(function (b) { b.addEventListener('click', function () { EV_FILTER = b.getAttribute('data-f'); renderEventsPage(); }); });
        var shown = all.filter(function (n) { return n.tk !== 'news' && (EV_FILTER === 'all' || (EV_FILTER === 'watch' ? n.tk === 'watch' : n.gk === EV_FILTER)); });
        var col = { val: '#E11D48', lol: '#FFD76A', cup: '#9D4EDD' };
        grid.innerHTML = shown.length ? shown.map(function (n) {
            var r = n.raw, i = all.indexOf(n), open = n.tk === 'tour' && (n.st === 'OPEN' || r.registration === true);
            var meta = [r.date ? esc(r.date) : '', r.time ? esc(r.time) + ' EET' : '', r.format ? esc(r.format) : ''].filter(Boolean).join(' \u00b7 ');
            return '<article class="fy-evc" style="--gc:' + col[n.gk] + '"><div class="fy-evc-img">' + (r.banner ? '<img src="' + esc(r.banner) + '" alt="" loading="lazy" />' : '<img src="/assets/emblem.jpg" alt="" class="fy-evc-ph" />') +
                '<span class="fy-evc-g">' + evGameName(n) + '</span><span class="fy-evc-s st-' + evStatusLbl(n).toLowerCase() + '">' + evStatusLbl(n) + '</span></div>' +
                '<div class="fy-evc-b"><h3>' + esc(r.title || '') + '</h3><div class="fy-evc-m">' + meta + '</div>' + ((r.prize || r.entry) ? '<span class="fy-evc-p">' + esc(r.prize || r.entry) + '</span>' : '') +
                '<button type="button" class="fy-btn ' + (open ? 'fy-primary' : 'fy-ghost') + '" data-evc="' + i + '" data-k="' + (open ? 'reg' : 'det') + '">' + (open ? T('evRegBtn') : (n.tk === 'watch' ? T('evJoinD') : T('evDetails'))) + '</button></div></article>';
        }).join('') : '<div class="fy-esp-empty fy-ev-wide">' + T('evNoCards') + '</div>';
        grid.querySelectorAll('[data-evc]').forEach(function (b) { b.addEventListener('click', function () { var n = all[+b.getAttribute('data-evc')]; if (b.getAttribute('data-k') === 'reg') openRegModal(n.raw); else if (n.raw.lineup || n.raw.map) openIntelModal(n.raw); else openEventModal(n.raw); }); });
        // spotlight: featured matchup (featured === true), else pinned/first upcoming
        var sp = document.getElementById('fy-ev-spot');
        var live = all.filter(function (n) { return n.tk !== 'news' && n.st !== 'ENDED' && n.st !== 'COMPLETED'; });
        var pick = live.filter(function (n) { return n.raw.featured === true; })[0] || live.filter(function (n) { return n.pin; })[0] || live[0];
        S.evPick = pick ? pick.raw : null;
        if (pick) {
            var r = pick.raw, cd = isFinite(pick.ms) ? evCd(pick.ms) : null, op = pick.tk === 'tour';
            var opp = r.opponent || {}, vs = !!(opp.name || r.opponentName);
            var oname = opp.name || r.opponentName || '', ologo = opp.logo || r.opponentLogo || '';
            var stTxt = pick.st === 'LIVE' ? 'LIVE' : evStatusLbl(pick);
            sp.innerHTML = (r.banner ? '<img class="fy-ev-bg" src="' + esc(r.banner) + '" alt="" />' : '') + '<div class="fy-ev-sp"><div class="fy-ev-sprow"><span class="fy-evc-g" style="--gc:' + col[pick.gk] + '">' + evGameName(pick) + '</span>' + (r.stage ? '<span class="fy-ev-stage">' + esc(r.stage) + '</span>' : '') + '<span class="fy-evc-s st-' + stTxt.toLowerCase() + '">' + stTxt + '</span></div>' +
                (vs ? '<div class="fy-ev-vs"><div class="fy-ev-tm"><img src="/assets/emblem.jpg" alt="" /><b>Team VYRON</b></div><span class="fy-ev-vsb">VS</span><div class="fy-ev-tm">' + (ologo ? '<img src="' + esc(ologo) + '" alt="" />' : '<i>' + esc(oname.charAt(0).toUpperCase()) + '</i>') + '<b>' + esc(oname) + '</b></div></div>' : '<h3>' + esc(r.title || '') + '</h3>') +
                '<div class="fy-ev-sprow">' + (cd ? '<div class="fy-ev-cd">' + cd + '<small>DD:HH:MM</small></div>' : '') + (r.map ? '<span class="fy-evc-p">MAP: ' + esc(String(r.map).toUpperCase()) + '</span>' : '') + (r.format ? '<span class="fy-evc-p">' + esc(r.format) + '</span>' : '') + '</div>' +
                '<div class="fy-ev-sprow"><a class="fy-btn fy-primary" href="#fy-ev-intel" id="fy-ev-spb">' + T('evLineups') + '</a><a class="fy-btn fy-ghost" target="_blank" rel="noopener" href="' + esc(r.url || 'https://discord.gg/wpJt8gT3Tk') + '">' + T('evWatchLive') + '</a></div></div>';
        } else {
            sp.innerHTML = '<div class="fy-ev-sp fy-ev-sp0"><h3>' + T('evNoSpot') + '</h3><p>' + T('evNoSpotD') + '</p><a class="fy-btn fy-primary" href="https://discord.gg/wpJt8gT3Tk" target="_blank" rel="noopener">' + T('appDisc') + '</a></div>';
        }
        renderIntel(S.evPick);
        var pw = document.getElementById('fy-ev-pw');
        if (pw) {
            var w = all.filter(function (n) { return n.tk === 'watch'; });
            pw.innerHTML = w.length ? w.map(function (n) { return '<div class="fy-rrow"><b>' + esc(n.raw.title || '') + '</b><span class="fy-ev-d">' + esc(n.raw.date || '') + '</span></div>'; }).join('') : '<div class="fy-esp-empty">' + T('evNoPW') + '</div>';
        }
    }
    var MAPCOL = { ascent: ['#3b1d6e', '#0e7490'], haven: ['#7c2d12', '#be123c'], bind: ['#92400e', '#7c3aed'], abyss: ['#0f172a', '#6d28d9'], sunset: ['#be185d', '#f59e0b'], lotus: ['#831843', '#10b981'], pearl: ['#0e7490', '#1d4ed8'], "summoner's rift": ['#065f46', '#1e3a8a'] };
    function intelHtml(r) {
        var lu = r.lineup || {}, v = toArr(lu.vyron), o = toArr(lu.opp), oname = (r.opponent && r.opponent.name) || r.opponentName || 'Opponent';
        var mc = MAPCOL[String(r.map || '').toLowerCase()] || ['#1b1038', '#0b3b4a'];
        var row = function (p, c) { return '<div class="fy-lu-p" style="--lc:' + c + '"><span class="fy-lu-n"><b>' + esc(p.ign || '') + '</b><em>' + esc(p.role || '') + '</em></span><span class="fy-lu-a"><i>' + esc(String(p.agent || '?').charAt(0)) + '</i>' + esc(p.agent || '') + '</span></div>'; };
        var h = '<div class="fy-in-map" style="background:linear-gradient(120deg,' + mc[0] + ',' + mc[1] + ')"><div class="fy-in-scrim"></div><div class="fy-in-mt"><b>' + esc(r.map || 'TBD') + '</b><span>' + esc([r.series, r.server].filter(Boolean).join(' \u00b7 ')) + '</span></div></div>';
        var vt = toArr(r.veto); if (vt.length) h += '<div class="fy-in-veto">' + vt.map(function (x) { return '<span class="fy-evc-p">' + esc(x.t || x.type || '') + (x.map ? ': ' + esc(x.map) : '') + '</span>'; }).join('') + '</div>';
        if (v.length || o.length) h += '<div class="fy-lu"><div class="fy-lu-c"><h4 style="color:#00F0FF">Team VYRON</h4>' + v.map(function (p) { return row(p, '#00F0FF'); }).join('') + '</div><div class="fy-lu-vs">VS</div><div class="fy-lu-c fy-lu-o"><h4 style="color:#FF4D6D">' + esc(oname) + '</h4>' + o.map(function (p) { return row(p, '#FF4D6D'); }).join('') + '</div></div>';
        if (r.story || r.stage) h += '<div class="fy-in-story"><h4>' + T('evStory') + '</h4>' + (r.stage ? '<span class="fy-ev-stage">' + esc(r.stage) + '</span>' : '') + (r.story ? '<p>' + esc(r.story) + '</p>' : '') + (r.score ? '<p><b>' + esc(r.score) + '</b></p>' : '') + '</div>';
        return h;
    }
    function renderIntel(r) {
        var box = document.getElementById('fy-ev-intel-b'); if (!box) return;
        box.innerHTML = r && (r.map || r.lineup || r.story || r.stage) ? intelHtml(r) : '<div class="fy-esp-empty">' + T('evNoIntel') + '</div>';
    }
    function openIntelModal(r) { openSheet('<h3>' + esc(r.title || '') + '</h3>' + intelHtml(r) + '<div class="fy-rowbtns"><button class="fy-btn fy-ghost" id="fy-ap-x">' + T('appClose') + '</button></div>'); var x = document.getElementById('fy-ap-x'); if (x) x.addEventListener('click', closeSheet); }
    // Matchup Builder (admin). Saving writes content/main.events (merge). Gated by EV_SAVE until the owner approves.
    var EV_SAVE = true;
    var PRO = [['ZIZO', 'Initiator', 'Vyse'], ['DISHA', 'Duelist', 'Reyna'], ['GLITCH', 'IGL', 'Chamber'], ['LUFFY', 'Duelist', 'Phoenix'], ['VENOM', 'Controller', 'Viper']];
    function openMgrModal() {
        if (!isAdmin()) return;
        var inp = function (id, l, ph) { return '<label class="fy-ap-l">' + l + '<input class="fy-modal-in" id="mb-' + id + '" placeholder="' + (ph || '') + '" /></label>'; };
        var sel = function (id, l, o) { return '<label class="fy-ap-l">' + l + '<select class="fy-modal-in" id="mb-' + id + '">' + o.map(function (x) { return '<option>' + x + '</option>'; }).join('') + '</select></label>'; };
        var slots = function (p, n) { var s = ''; for (var i = 0; i < 5; i++) s += '<div class="fy-mb-row"><input class="fy-modal-in" id="mb-' + p + i + 'n" placeholder="IGN" /><input class="fy-modal-in" id="mb-' + p + i + 'r" placeholder="Role" /><input class="fy-modal-in" id="mb-' + p + i + 'a" placeholder="Agent / Champion" /></div>'; return s; };
        openSheet('<h3>' + T('evMgrT') + '</h3>' + (EV_SAVE ? '' : '<p class="fy-sub">' + T('evMgrSoon') + '</p>') + '<div class="fy-ap-grid">' +
            sel('type', 'Event Type', ['Official Matchup (5v5 Lineup & Map)', 'Community Tournament / Cup', 'Pro Scene Watch Party', 'Announcement']) + sel('game', 'Game', ['VALORANT', 'League of Legends', 'Other']) +
            inp('title', 'Title') + inp('stage', 'Tournament Stage', 'VALORANT Premier \u2022 Playoff Match') + inp('opp', 'Opponent Team Name') + inp('logo', 'Opponent Logo URL') +
            sel('status', 'Status', ['UPCOMING', 'OPEN', 'LIVE', 'ENDED']) + sel('map', 'Map', ['', 'Ascent', 'Haven', 'Bind', 'Abyss', 'Sunset', 'Lotus', 'Pearl', "Summoner's Rift"]) + sel('series', 'Series', ['BO1', 'BO3', 'BO5']) + inp('server', 'Server', 'Bahrain / Frankfurt') +
            inp('veto', 'Veto notes', 'VYRON Pick: Ascent; Opponent Pick: Haven; Decider: Bind') + inp('date', 'Date label', 'Dec 20, 2026') + inp('time', 'Time (EET)', '20:00') + '<label class="fy-ap-l">Countdown target<input class="fy-modal-in" type="datetime-local" id="mb-target" /></label>' +
            inp('score', 'Final score (optional)', '13 - 8') + inp('url', 'Discord / Stream URL') + inp('banner', 'Banner image URL') + '<label class="fy-ap-l"><span><input type="checkbox" id="mb-feat" /> Pin as Featured</span></label>' +
            '<label class="fy-ap-l">Match Story<textarea class="fy-modal-in" id="mb-story" rows="3"></textarea></label></div>' +
            '<h4>Team VYRON lineup</h4><button type="button" class="fy-btn fy-ghost" id="mb-imp">' + T('evImport') + '</button>' + slots('v') + '<h4>Opponent lineup</h4>' + slots('o') +
            '<div class="fy-rowbtns"><button class="fy-btn fy-primary" id="mb-save"' + (EV_SAVE ? '' : ' disabled') + '>' + T('save') + '</button><button class="fy-btn fy-ghost" id="fy-ap-x">' + T('cancel') + '</button></div>');
        document.getElementById('fy-ap-x').addEventListener('click', closeSheet);
        document.getElementById('mb-imp').addEventListener('click', function () { PRO.forEach(function (p, i) { document.getElementById('mb-v' + i + 'n').value = p[0]; document.getElementById('mb-v' + i + 'r').value = p[1]; document.getElementById('mb-v' + i + 'a').value = p[2]; }); });
        document.getElementById('mb-save').addEventListener('click', function () {
            if (!EV_SAVE || !isAdmin() || !S.main) return;
            var g = function (id) { return (document.getElementById('mb-' + id) || {}).value || ''; };
            var tp = g('type'), ty = /Watch/.test(tp) ? 'Watch Party' : (/Announcement/.test(tp) ? 'News' : 'Tournament');
            var pl = function (p) { var a = []; for (var i = 0; i < 5; i++) { var n = g(p + i + 'n'); if (n) a.push({ ign: n, role: g(p + i + 'r'), agent: g(p + i + 'a') }); } return a; };
            var veto = g('veto').split(';').map(function (s) { var m = s.split(':'); return m[0].trim() ? { t: m[0].trim(), map: (m[1] || '').trim() } : null; }).filter(Boolean);
            var ev = { id: 'e' + Date.now(), title: g('title') || (g('opp') ? 'Team VYRON vs ' + g('opp') : ''), game: g('game'), type: ty, status: g('status'), stage: g('stage'), opponent: { name: g('opp'), logo: g('logo') }, map: g('map'), series: g('series'), server: g('server'), veto: veto, date: g('date'), time: g('time'), score: g('score'), url: g('url'), banner: g('banner'), featured: !!document.getElementById('mb-feat').checked, story: g('story'), lineup: { vyron: pl('v'), opp: pl('o') } };
            var t = g('target'); if (t) ev.target = Date.parse(t);
            var arr = toArr(S.main.events).concat([ev]);
            firebase.firestore().collection('content').doc('main').set({ events: arr, updatedAt: Date.now() }, { merge: true }).then(closeSheet).catch(function () { authError('Save failed.'); });
        });
    }
    function openRegModal(r) {
        var f = function (l) { return '<label class="fy-ap-l">' + T(l) + '<input class="fy-modal-in" disabled aria-label="' + T(l) + '" /></label>'; };
        openSheet('<h3>' + T('evRegT') + '</h3><p class="fy-sub">' + esc((r && r.title) || '') + '</p><p class="fy-sub">' + T('evRegSoon') + '</p><div class="fy-ap-grid">' + f('evF1') + f('evF2') + f('evF3') + f('evF4') + '</div>' +
            '<div class="fy-rowbtns"><a class="fy-btn fy-primary" href="https://discord.gg/wpJt8gT3Tk" target="_blank" rel="noopener">' + T('appDisc') + '</a><button class="fy-btn fy-ghost" id="fy-ap-x">' + T('appClose') + '</button></div>');
        var x = document.getElementById('fy-ap-x'); if (x) x.addEventListener('click', closeSheet);
    }
    (function () { var c = document.getElementById('fy-ev-create'); if (c) c.addEventListener('click', openMgrModal); })();
    setInterval(function () { if (document.getElementById('fy-ev-spot') && S.main) renderEventsPage(); }, 60000);

    function openEventModal(a) {
        if (!a) return;
        openSheet('<h3>' + esc(a.title || '') + '</h3><p class="fy-sub">' + esc(a.date || a.time || '') + (a.tag ? ' \u00b7 ' + esc(a.tag) : '') + '</p>' +
            '<div class="fy-ev-body">' + esc(a.body || '').split(/\n+/).map(function (x) { return '<p>' + x + '</p>'; }).join('') + '</div>' +
            '<div class="fy-rowbtns"><button class="fy-btn fy-ghost" id="fy-ev-x">' + T('evClose') + '</button></div>');
        document.getElementById('fy-ev-x').addEventListener('click', closeSheet);
    }

    // Tryout application (UI only for now: nothing is written anywhere until the data path is approved).
    function openApplyModal() {
        var f = function (id, lbl, ph) { return '<label class="fy-ap-l">' + T(lbl) + '<input class="fy-modal-in" disabled placeholder="' + ph + '" aria-label="' + T(lbl) + '" /></label>'; };
        openSheet('<h3>' + T('appT') + '</h3><p class="fy-sub">' + T('appSoon') + '</p><div class="fy-ap-grid">' +
            f('n', 'appName', '') + f('r', 'appRiot', 'Name#TAG') + f('k', 'appRank', 'Ascendant 2') + f('o', 'appRole', 'IGL / Duelist / Initiator / Controller / Sentinel') + f('a', 'appAgents', '') + f('d', 'appDiscU', '') + '</div>' +
            '<div class="fy-rowbtns"><a class="fy-btn fy-primary" href="https://discord.gg/wpJt8gT3Tk" target="_blank" rel="noopener">' + T('appDisc') + '</a><button class="fy-btn fy-ghost" id="fy-ap-x">' + T('appClose') + '</button></div>');
        var x = document.getElementById('fy-ap-x'); if (x) x.addEventListener('click', closeSheet);
    }
    document.addEventListener('click', function (e) { var b = e.target.closest ? e.target.closest('[data-fy-apply]') : null; if (b) { e.preventDefault(); openApplyModal(); } });

    // Admin-only: edit roster / events. Writes content/main (same doc the app dashboard edits).
    function openListEditor(kind) {
        if (!isAdmin() || !S.main) return;
        var isR = kind === 'roster';
        var arr = toArr(S.main[isR ? 'roster' : 'announcements']).map(function (x) { return JSON.parse(JSON.stringify(x)); });
        var html = '<h3>' + T(isR ? 'editRoster' : 'editEvents') + '</h3><div class="fy-edlist">';
        arr.forEach(function (x, i) {
            html += '<div class="fy-edrow">' + (isR
                ? '<input class="fy-modal-in" data-i="' + i + '" data-f="gamertag" value="' + esc(x.gamertag || x.name || '') + '" placeholder="IGN" />' +
                  '<input class="fy-modal-in" data-i="' + i + '" data-f="role" value="' + esc(x.role || '') + '" placeholder="IGL / Duelist / Initiator / Controller / Sentinel" />' +
                  '<input class="fy-modal-in" data-i="' + i + '" data-f="agent" value="' + esc(x.agent || '') + '" placeholder="Main agent" />' +
                  '<input class="fy-modal-in" data-i="' + i + '" data-f="rank" value="' + esc(x.rank || '') + '" placeholder="Rank (IMM / ASC)" />' +
                  '<input class="fy-modal-in" data-i="' + i + '" data-f="photo" value="' + esc(x.photo || '') + '" placeholder="Avatar URL (optional)" />' +
                  '<input class="fy-modal-in" data-i="' + i + '" data-f="game" value="' + esc(x.game || '') + '" placeholder="VALORANT" />'
                : '<input class="fy-modal-in" data-i="' + i + '" data-f="title" value="' + esc(x.title || '') + '" placeholder="Title" />' +
                  '<input class="fy-modal-in" data-i="' + i + '" data-f="date" value="' + esc(x.date || '') + '" placeholder="Date" />' +
                  '<input class="fy-modal-in" data-i="' + i + '" data-f="tag" value="' + esc(x.tag || '') + '" placeholder="NEW / OPEN" />' +
                  '<textarea class="fy-modal-ta" data-i="' + i + '" data-f="body" placeholder="Details">' + esc(x.body || '') + '</textarea>') + '</div>';
        });
        html += '</div><div class="fy-rowbtns"><button class="fy-btn fy-primary" id="fy-le-save">' + T('save') + '</button><button class="fy-btn fy-ghost" id="fy-le-x">' + T('cancel') + '</button></div>';
        openSheet(html);
        document.getElementById('fy-le-x').addEventListener('click', closeSheet);
        document.getElementById('fy-le-save').addEventListener('click', function () {
            document.querySelectorAll('#fy-sheet [data-f]').forEach(function (n) { arr[+n.getAttribute('data-i')][n.getAttribute('data-f')] = n.value; });
            var upd = {}; upd[isR ? 'roster' : 'announcements'] = arr; upd.updatedAt = Date.now();
            firebase.firestore().collection('content').doc('main').set(upd, { merge: true })
                .then(closeSheet).catch(function () { authError('Save failed.'); });
        });
    }

    // ---------- admin edit (super-admin only, like the app's dashboard) ----------
    function renderEditButtons() {
        var admin = isAdmin();
        renderCommunity();
        renderListEditButtons();
        document.querySelectorAll('[data-fy-edit]').forEach(function (anchor) {
            var keys = anchor.getAttribute('data-fy-edit').split(',');
            var host = anchor.querySelector('.fy-edit');
            if (admin && !host) {
                var btn = el('button', 'fy-edit', I.edit + '<span>Edit</span>');
                btn.addEventListener('click', function () { var m = keys[0].match(/^slide([1-4])h$/); if (IS_HOME && m) openSlideEditor(+m[1]-1); else openEditor(keys); });
                anchor.appendChild(btn);
            } else if (!admin && host) {
                host.remove();
            }
        });
    }

    function renderListEditButtons() {
        var admin = isAdmin();
        var cb = document.getElementById('fy-ev-create'); if (cb) cb.hidden = !admin;
        document.querySelectorAll('[data-fy-listedit]').forEach(function (host) {
            var has = host.querySelector('.fy-edit');
            if (admin && !has) {
                var kind = host.getAttribute('data-fy-listedit');
                var btn = el('button', 'fy-edit', I.edit + '<span>' + T('edit') + '</span>');
                btn.addEventListener('click', function () { openListEditor(kind); });
                host.appendChild(btn);
            } else if (!admin && has) has.remove();
        });
    }

    function applyHeroEmblem() {
        document.querySelectorAll('[data-fy-editimg]').forEach(function (anchor) {
            var img = anchor.querySelector('img');
            if (!img) return;
            if (!img.getAttribute('data-def')) img.setAttribute('data-def', img.getAttribute('src'));
            var v = S.siteText && S.siteText[anchor.getAttribute('data-fy-editimg')];
            img.src = (typeof v === 'string' && v.length > 64) ? v : img.getAttribute('data-def');
        });
    }

    function renderEditImages() {
        var admin = isAdmin();
        document.querySelectorAll('[data-fy-editimg]').forEach(function (anchor) {
            var key = anchor.getAttribute('data-fy-editimg');
            var host = anchor.querySelector('.fy-editimg');
            if (admin && !host) {
                var btn = el('button', 'fy-editimg', I.edit);
                btn.setAttribute('aria-label', 'Change picture');
                btn.addEventListener('click', function (ev) { ev.stopPropagation(); openImageEditor(key); });
                anchor.appendChild(btn);
                anchor.addEventListener('click', function () { anchor.classList.toggle('fy-show-edit'); });
            } else if (!admin && host) {
                host.remove();
                anchor.classList.remove('fy-show-edit');
            }
        });
    }

    function openImageEditor(key) {
        var wide = key !== 'heroEmblem';
        var inp = document.createElement('input');
        inp.type = 'file'; inp.accept = 'image/*';
        inp.addEventListener('change', function () {
            var f = inp.files && inp.files[0];
            if (!f) return;
            var rd = new FileReader();
            rd.onload = function () {
                var im = new Image();
                im.onload = function () {
                    var cv = document.createElement('canvas');
                    if (wide) {
                        var W = 1280, sc = Math.min(1, W / im.width);
                        cv.width = Math.round(im.width * sc); cv.height = Math.round(im.height * sc);
                        cv.getContext('2d').drawImage(im, 0, 0, cv.width, cv.height);
                    } else {
                        var S2 = 512, side = Math.min(im.width, im.height);
                        var sx = (im.width - side) / 2, sy = (im.height - side) / 2;
                        cv.width = S2; cv.height = S2;
                        cv.getContext('2d').drawImage(im, sx, sy, side, side, 0, 0, S2, S2);
                    }
                    var data = cv.toDataURL('image/jpeg', 0.84);
                    if (data.length > 900000) { authError('Picture too big - try a smaller one.'); return; }
                    var upd = {}; upd[key] = data; upd.updatedAt = Date.now();
                    firebase.firestore().collection('content').doc('site').set(upd, { merge: true })
                        .catch(function () { authError('Save failed.'); });
                };
                im.onerror = function () { authError('Could not read that picture.'); };
                im.src = rd.result;
            };
            rd.readAsDataURL(f);
        });
        inp.click();
    }

    function openEditor(keys) {
        var html = '<h3>Edit section</h3><p class="fy-sub">Saved live for every visitor.</p>';
        keys.forEach(function (k) {
            var isBody = k.slice(-4) === 'Body';
            html += '<label style="display:block;margin-top:10px;font-size:12px;color:var(--ink3);letter-spacing:1px;text-transform:uppercase">' + k + '</label>';
            html += isBody
                ? '<textarea class="fy-modal-ta" id="fy-ed-' + k + '">' + esc(field(k)) + '</textarea>'
                : '<input class="fy-modal-in" id="fy-ed-' + k + '" value="' + esc(field(k)) + '" />';
        });
        html += '<div class="fy-rowbtns"><button class="fy-btn fy-primary" id="fy-ed-save">Save</button><button class="fy-btn fy-ghost" id="fy-ed-cancel">Cancel</button></div>';
        openSheet(html);
        document.getElementById('fy-ed-cancel').addEventListener('click', closeSheet);
        document.getElementById('fy-ed-save').addEventListener('click', function () {
            var upd = {};
            keys.forEach(function (k) {
                var n = document.getElementById('fy-ed-' + k);
                if (n) upd[k] = n.value;
            });
            upd.updatedAt = Date.now();
            firebase.firestore().collection('content').doc('site').set(upd, { merge: true })
                .then(function () { closeSheet(); })
                .catch(function () { authError('Save failed.'); });
        });
    }

    // ---------- search ----------
    function searchIndex() {
        var idx = [
            { t: 'Team VYRON', s: 'Team', d: 'The competitive roster of VYRON - players, captains, tryouts.', href: '/esports/' },
            { t: 'Who is VYRON?', s: 'About', d: field('aboutBody').split('\n')[0], href: '/#about' },
            { t: 'Esports', s: 'Esports', d: field('esportsBody'), href: '/esports/' },
            { t: 'Events', s: 'Events', d: field('eventsBody'), href: '/events/' },
            { t: 'Download the app', s: 'Download', d: 'Get the VYRON app for Android. Windows version coming soon.', href: '/download/' },
            { t: 'Discord community', s: 'Community', d: 'Our community on Discord, other platforms, and inside the app.', href: '/community/' },
            { t: 'About the app', s: 'App', d: field('appBody').split('\n')[0], href: '/about-app/' },
            { t: 'Settings', s: 'Site', d: 'Theme, language and version info.', href: '/#', act: 'settings' }
        ];
        if (S.main) {
            toArr(S.main.announcements).forEach(function (a) {
                idx.push({ t: a.title || 'Announcement', s: 'Events', d: a.body || a.text || 'Community announcement', href: '/events/' });
            });
            toArr(S.main.roster).forEach(function (r) {
                idx.push({ t: r.name || 'Player', s: 'Esports roster', d: (r.role || '') + (r.game ? ' - ' + r.game : ''), href: '/esports/' });
            });
            toArr(S.main.recruiting).forEach(function (r) {
                idx.push({ t: 'Recruiting: ' + (r.role || r.title || ''), s: 'Esports', d: r.desc || r.body || 'Team VYRON is recruiting', href: '/esports/' });
            });
            toArr(S.main.freeGames).forEach(function (g) {
                idx.push({ t: g.title || 'Free game', s: 'Events', d: 'Free game pick from the community', href: '/events/' });
            });
        }
        SOCIALS.forEach(function (s) {
            idx.push({ t: s.name, s: 'Links', d: s.url.replace(/^https?:\/\//, ''), href: s.url });
        });
        idx.push({ t: 'Community', s: 'Links', d: 'Discord, WhatsApp groups, Twitch, YouTube, TikTok, Instagram, Telegram, Kick and Reddit', href: '/community/' });
        idx.push({ t: 'How to buy and store policy', s: 'Store', d: 'Orders, paying with Vodafone Cash or InstaPay, delivery and what to do if something goes wrong', href: '/policy/' });
        idx.push({ t: 'About the VYRON app', s: 'App', d: 'What the app does, Windows and Android, and how to download it', href: '/about-app/' });
        idx.push({ t: 'Community Code', s: 'Rules', d: 'The rules every VYRON member agrees to', href: '/community-code/' });
        idx.push({ t: 'Join the Discord', s: 'Links', d: 'Short link straight to the VYRON Discord server', href: '/join' });
        if (S.main && Array.isArray(S.main.storeItems)) {
            S.main.storeItems.forEach(function (g) {
                idx.push({ t: g.name || 'Store item', s: 'Store', d: ((g.detail || '') + (g.platform ? ' - ' + g.platform : '') + ' - in the VYRON Store').trim(), href: STORE_URL });
            });
        }
        return idx;
    }

    function runSearch() {
        var q = (document.getElementById('fy-search-in').value || '').trim().toLowerCase();
        var res = document.getElementById('fy-search-res');
        if (!q) { res.innerHTML = '<div class="fy-empty">' + T('searchEmpty') + '</div>'; return; }
        var hits = searchIndex().filter(function (it) {
            return (it.t + ' ' + it.d + ' ' + it.s).toLowerCase().indexOf(q) >= 0;
        }).slice(0, 20);
        if (!hits.length) {
            res.innerHTML = '<div class="fy-empty">' + T('searchNone') + ' "' + esc(q) + '".</div>'
                + '<a class="fy-hit" href="' + STORE_URL + '"><b>' + esc(T('navStore')) + ': ' + esc(q) + '</b>'
                + '<span>' + (getLang() === 'ar' ? 'دوّر على الصنف ده جوه المتجر' : 'Search the store for this item') + '</span>'
                + '<span class="fy-hit-sec">Store</span></a>';
            return;
        }
        res.innerHTML = '';
        hits.forEach(function (h) {
            var mark = function (txt) {
                var i = txt.toLowerCase().indexOf(q);
                if (i < 0) return esc(txt);
                return esc(txt.slice(0, i)) + '<em>' + esc(txt.slice(i, i + q.length)) + '</em>' + esc(txt.slice(i + q.length));
            };
            var a = el('a', 'fy-hit', '<b>' + mark(h.t) + '</b><span>' + mark(h.d.slice(0, 120)) + '</span><span class="fy-hit-sec">' + esc(h.s) + '</span>');
            a.href = h.href;
            a.addEventListener('click', function (e) {
                closeSearch();
                if (h.act === 'settings') { e.preventDefault(); openSettings(); }
            });
            res.appendChild(a);
        });
    }

    // ---------- download action ----------
    // Windows Setup: Spark hosting forbids .exe files, so the installer is
    // served as vyron-setup.bin and saved locally as a real .exe (same
    // proven pattern as the APK's base64 flow, without the 33% bloat).
    // Native browser download: same-origin URL + download attribute renames
    // the file, so the browser's own download UI starts INSTANTLY with its
    // own progress (no JS buffering of 81MB, no base64 decode).
    function startNativeDownload(href, filename, label, btn, old) {
        label.textContent = T('dlPrep');
        var a = document.createElement('a');
        a.href = href;
        a.download = filename;
        document.body.appendChild(a);
        a.click();
        a.remove();
        setTimeout(function () {
            label.textContent = old;
            btn.removeAttribute('data-busy');
        }, 2600);
    }
    function wireWinDownload() {
        var btn = document.getElementById('fy-dl-win');
        if (!btn) return;
        btn.addEventListener('click', function (ev) {
            if (btn.getAttribute('data-busy') === '1') return;
            btn.setAttribute('data-busy', '1');
            var rip = document.createElement('span');
            rip.className = 'fy-ripple';
            var rect = btn.getBoundingClientRect();
            var d = Math.max(rect.width, rect.height);
            rip.style.width = rip.style.height = d + 'px';
            var cx = (ev && ev.clientX) || (rect.left + rect.width / 2);
            var cy = (ev && ev.clientY) || (rect.top + rect.height / 2);
            rip.style.left = (cx - rect.left - d / 2) + 'px';
            rip.style.top = (cy - rect.top - d / 2) + 'px';
            btn.appendChild(rip);
            setTimeout(function () { rip.remove(); }, 620);
            var label = btn.querySelector('.fy-dlbtn-t');
            var old = label.textContent;
            var rel = S.siteText.releases || {}; var wvn = rel.windows && rel.windows.version || '1.0.9';
            startNativeDownload((rel.windows && /^https:\/\//.test(rel.windows.url) ? rel.windows.url : 'https://github.com/Abdelrhman41620/vyron-releases/releases/download/latest/VYRON-Setup.exe'), 'VYRON-Setup-' + wvn + '.exe', label, btn, old);
        });
    }
    function wireDownload() {
        wireWinDownload();
        var btn = document.getElementById('fy-dl-android');
        if (!btn) return;
        btn.addEventListener('click', function (ev) {
            if (btn.getAttribute('data-busy') === '1') return;
            btn.setAttribute('data-busy', '1');
            var rip = document.createElement('span');
            rip.className = 'fy-ripple';
            var rect = btn.getBoundingClientRect();
            var d = Math.max(rect.width, rect.height);
            rip.style.width = rip.style.height = d + 'px';
            var cx = (ev && ev.clientX) || (rect.left + rect.width / 2);
            var cy = (ev && ev.clientY) || (rect.top + rect.height / 2);
            rip.style.left = (cx - rect.left - d / 2) + 'px';
            rip.style.top = (cy - rect.top - d / 2) + 'px';
            btn.appendChild(rip);
            setTimeout(function () { rip.remove(); }, 620);
            var label = btn.querySelector('.fy-dlbtn-t');
            var old = label.textContent;
            var rel = S.siteText.releases || {}; var vn = rel.android && rel.android.version || APK_FALLBACK_VN;
            startNativeDownload((rel.android && /^https:\/\//.test(rel.android.url) ? rel.android.url : 'https://github.com/Abdelrhman41620/vyron-releases/releases/download/android-v1.6.12/VYRON-Android-1.6.12.apk'), 'vyron-' + vn + '.apk', label, btn, old);
        });
    }

    function applyHomeSlides() {
        document.querySelectorAll('.fy-home .fy-slide').forEach(function(slide, i) {
            var d = (S.siteText.homeSlides || {})[String(i)] || {}, im = slide.querySelector('img'), lg = getLang() === 'ar' ? 'ar' : 'en';
            if (!im.dataset.original) im.dataset.original = im.src;
            im.src = d.image || im.dataset.original;
            im.style.objectPosition = d.focal === 'top' ? 'center top' : 'center 25%';
            var h = slide.querySelector('h2'), p = slide.querySelector('p');
            if (d[lg] && d[lg].headline) h.textContent = d[lg].headline;
            if (d[lg] && d[lg].subtitle) p.textContent = d[lg].subtitle;
        });
    }
    function openSlideEditor(i) {
        if (!isAdmin()) return;
        var ar = getLang() === 'ar', d = (S.siteText.homeSlides || {})[String(i)] || {}, n = i + 1;
        function label(en, aa) { return ar ? aa : en; }
        var html = '<h3>' + label('Edit hero slide ', 'تعديل الشريحة ') + n + '</h3><p class="fy-sub">' + label('Website only. Compressed image saved without paid storage.', 'للموقع فقط. الصورة مضغوطة وبتتحفظ من غير تخزين مدفوع.') + '</p>';
        html += '<label>' + label('Image URL (HTTPS)', 'رابط الصورة (HTTPS)') + '<input class="fy-modal-in" id="hs-url" type="url" value="' + esc(/^https:/.test(d.image || '') ? d.image : '') + '" /></label>';
        html += '<label>' + label('Or upload from device', 'أو ارفع من جهازك') + '<input class="fy-modal-in" id="hs-file" type="file" accept="image/jpeg,image/png,image/webp" /></label><img id="hs-preview" alt="Preview" style="width:100%;aspect-ratio:16/9;object-fit:cover;border-radius:16px" />';
        ['en','ar'].forEach(function(l) { var v = d[l] || {}; html += '<label>' + l.toUpperCase() + ' ' + label('headline', 'العنوان') + '<input class="fy-modal-in" id="hs-h-' + l + '" maxlength="100" value="' + esc(v.headline || (l === 'en' ? DEFAULT_TEXT : I18N.ar)['slide'+n+'h']) + '" /></label><label>' + l.toUpperCase() + ' ' + label('subtitle', 'الوصف') + '<textarea class="fy-modal-ta" id="hs-t-' + l + '" maxlength="240">' + esc(v.subtitle || (l === 'en' ? DEFAULT_TEXT : I18N.ar)['slide'+n+'t']) + '</textarea></label>'; });
        html += '<label>' + label('Focal point', 'موضع التركيز') + '<select class="fy-modal-in" id="hs-focus"><option value="center">' + label('Center (25%)','المنتصف (25%)') + '</option><option value="top">' + label('Top','أعلى') + '</option></select></label><p id="hs-status" role="status"></p><div class="fy-rowbtns"><button class="fy-btn fy-primary" id="hs-save">' + T('save') + '</button><button class="fy-btn fy-ghost" id="hs-cancel">' + T('cancel') + '</button></div>';
        openSheet(html);
        var image = d.image || document.querySelectorAll('.fy-slide img')[i].src, preview = document.getElementById('hs-preview'), focus = document.getElementById('hs-focus'), status = document.getElementById('hs-status');
        preview.src=image; focus.value=d.focal || 'center';
        function focal(){preview.style.objectPosition=focus.value === 'top' ? 'center top' : 'center 25%';} focus.onchange=focal;focal();
        document.getElementById('hs-url').oninput=function(){if(/^https:\/\//i.test(this.value)){image=this.value.trim();preview.src=image;}};
        document.getElementById('hs-file').onchange=function(){var f=this.files[0];if(!f)return;if(f.size>15000000){status.textContent=label('Choose an image under 15 MB.','اختار صورة أقل من 15 ميجا.');return;}var rd=new FileReader();rd.onload=function(){var im=new Image();im.onload=function(){var c=document.createElement('canvas'),sc=Math.min(1,960/im.width);c.width=Math.round(im.width*sc);c.height=Math.round(im.height*sc);c.getContext('2d').drawImage(im,0,0,c.width,c.height);var q=.78;image=c.toDataURL('image/jpeg',q);while(image.length>180000&&q>.25){q-=.1;image=c.toDataURL('image/jpeg',q);}if(image.length>180000){status.textContent=label('Image too detailed. Try a smaller file.','الصورة كبيرة. جرّب صورة أصغر.');return;}preview.src=image;document.getElementById('hs-url').value='';status.textContent=label('Preview ready. Save to publish.','المعاينة جاهزة. احفظ للنشر.');};im.onerror=function(){status.textContent=label('Could not read image.','تعذر قراءة الصورة.');};im.src=rd.result;};rd.readAsDataURL(f);};
        document.getElementById('hs-cancel').onclick=closeSheet;
        document.getElementById('hs-save').onclick=function(){if(!isAdmin())return;if(!/^https:\/\//i.test(image)&&!/^data:image\/jpeg;base64,/.test(image)){status.textContent=label('Use an HTTPS image URL.','استخدم رابط صورة HTTPS.');return;}var btn=this;btn.disabled=true;status.textContent=label('Saving...','جارٍ الحفظ...');var next={image:image,focal:focus.value};['en','ar'].forEach(function(l){next[l]={headline:document.getElementById('hs-h-'+l).value.trim(),subtitle:document.getElementById('hs-t-'+l).value.trim()};});var upd={};upd[String(i)]=next;firebase.firestore().collection('content').doc('site').set({homeSlides:upd},{merge:true}).then(function(){closeSheet();}).catch(function(){btn.disabled=false;status.textContent=label('Save failed. Nothing published.','تعذر الحفظ. لم يتم النشر.');});};
    }

    // ---------- home card carousel ----------
    function initCarousel() {
        var root = document.getElementById('fy-carousel');
        if (!root) return;
        var track = document.getElementById('fy-track');
        var dots = document.getElementById('fy-dots');
        var N = track.children.length;
        var i = 0, timer = null, x0 = null, dx = 0, btns = [];
        for (var k = 0; k < N; k++) {
            (function (k) {
                var b = document.createElement('button');
                b.setAttribute('aria-label', 'Photo ' + (k + 1));
                b.addEventListener('click', function (e) { e.stopPropagation(); go(k); restart(); });
                dots.appendChild(b); btns.push(b);
            })(k);
        }
        function go(n) {
            i = ((n % N) + N) % N;
            track.style.transform = 'translateX(-' + (i * 100) + '%)';
            btns.forEach(function (b, j) { b.classList.toggle('on', j === i); });
        }
        function stop() { if (timer) { clearInterval(timer); timer = null; } }
        function restart() {
            stop();
            if (!document.body.classList.contains('fy-calm')) timer = setInterval(function () { go(i + 1); }, 4500);
        }
        track.addEventListener('pointerdown', function (e) {
            x0 = e.clientX; dx = 0; stop();
            track.style.transition = 'none';
        });
        window.addEventListener('pointermove', function (e) {
            if (x0 === null) return;
            dx = e.clientX - x0;
            track.style.transform = 'translateX(calc(-' + (i * 100) + '% + ' + dx + 'px))';
        });
        window.addEventListener('pointerup', function () {
            if (x0 === null) return;
            track.style.transition = '';
            if (Math.abs(dx) > 60) go(dx < 0 ? i + 1 : i - 1); else go(i);
            x0 = null; dx = 0; restart();
        });
        root.addEventListener('mouseenter', stop);
        root.addEventListener('mouseleave', restart);
        var pv = document.getElementById('fy-prev'), nx = document.getElementById('fy-next');
        if (pv) pv.addEventListener('click', function (e) { e.stopPropagation(); go(i - 1); restart(); });
        if (nx) nx.addEventListener('click', function (e) { e.stopPropagation(); go(i + 1); restart(); });
        document.addEventListener('visibilitychange', function () { if (document.hidden) stop(); else restart(); });
        go(0); restart();
    }

    function fillIcons() {
        document.querySelectorAll('[data-ic]').forEach(function (n) { if (!n.firstChild) n.innerHTML = icon(n.getAttribute('data-ic')); });
    }

    // Navigation stays visually still. Avoid root snapshot/reveal animations.
    // Warm the Store only when the visitor heads for it (hover, focus or tap on a Store link).
    // The bundle URL carries the store's own build hash, so read it from the store page instead of
    // hard-coding it. If that read or the parse fails, warm only the two page URLs and never guess.
    // Nothing here blocks or delays the click: no preventDefault, no await.
    function prefetchStore() {
        if (!IS_HOME || /\/store\/?$/.test(location.pathname)) return;
        try { var c = navigator.connection; if (c && (c.saveData || /2g/.test(c.effectiveType || ''))) return; } catch (e) {}
        function link(u, as) {
            var l = document.createElement('link'); l.rel = 'prefetch'; l.href = u;
            if (as) l.as = as; else if (/\.js$/.test(u)) l.as = 'script'; else if (/\.css$/.test(u)) l.as = 'style';
            document.head.appendChild(l);
        }
        function pages() { link('/store/'); link('/store/app/'); }
        try {
            fetch('/store/app/', { credentials: 'same-origin' }).then(function (r) {
                return r.ok ? r.text() : '';
            }).then(function (html) {
                var css = html && /main\.css\?v=([0-9a-f]+)/.exec(html);
                var js = html && /main\.js\?v=([0-9a-f]+)/.exec(html);
                if (css && js) {
                    link('/store/app/main.css?v=' + css[1], 'style');
                    link('/store/app/main.js?v=' + js[1], 'script');
                }
                pages();
            }).catch(pages);
        } catch (e) { pages(); }
    }
    var storeWarmed = false;
    function warmStore() { if (storeWarmed) return; storeWarmed = true; prefetchStore(); }
    function bindStoreWarm() {
        function hit(e) {
            var a = e.target && e.target.closest ? e.target.closest('a[href^="/store"]') : null;
            if (a) warmStore();
        }
        document.addEventListener('pointerover', hit, { passive: true });
        document.addEventListener('focusin', hit);
        document.addEventListener('touchstart', hit, { passive: true });
    }
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', bindStoreWarm); else bindStoreWarm();

    // ---------- boot ----------
    function buildWaFab() {
        return; // removed: floating WhatsApp button per owner request
        if (document.getElementById('fy-wa-fab') || document.body.classList.contains('fy-admin')) return;
        var a = el('a', 'fy-wa-fab', icon('whatsapp') + '<span></span>');
        a.id = 'fy-wa-fab'; a.href = WA_URL; a.target = '_blank'; a.rel = 'noopener';
        document.body.appendChild(a);
        syncWaFab();
    }
    function syncWaFab() {
        var a = document.getElementById('fy-wa-fab'); if (!a) return;
        var t = getLang() === 'ar' ? 'تواصل عبر واتساب' : 'Chat on WhatsApp';
        a.setAttribute('aria-label', t); a.title = t; a.lastChild.textContent = t;
    }
    document.addEventListener('DOMContentLoaded', function () {
        buildWaFab();
        buildChrome();
        fillIcons();
        applyPrefs();
        restoreContentCache();
        applyLang();
        initCarousel();
        primeFeatured();
        applyVersion();

        // A Discord OAuth return carries the token in the URL hash.
        var token = consumeDiscordHash();
        var discordP = token ? fetchDiscordUser(token) : Promise.resolve(null);

        bootFirebase().then(function () {
            watchContent();
            return discordP;
        }).then(function (du) {
            if (du) {
                try { localStorage.setItem('fy.discord', JSON.stringify(du)); } catch (e) {}
                S.user = du; loadProfile(du); renderAuthState();
            }
        });

        wireDownload();
        var ha = document.getElementById('fy-hero-app');
        if (ha) ha.addEventListener('click', function () {
            var t = document.getElementById('app');
            if (t) t.scrollIntoView({ behavior: 'smooth', block: 'center' });
        });
        var dj = document.getElementById('fy-q-discord');
        if (dj) dj.setAttribute('href', SOCIALS[0].url);
        var hs = document.getElementById('fy-hero-store');
        if (hs) hs.setAttribute('href', STORE_URL);
    });
    window.FYX = { S: S, isAdmin: isAdmin, T: T, getLang: getLang, esc: esc, applyLang: applyLang, signIn: function () { openProfileSheet(); } };
})();
