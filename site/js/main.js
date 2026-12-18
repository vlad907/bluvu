/* Bluvu home page: motion and interaction. One block per section, in page order.
   Timings you may want to tweak are at the top of each block.
   Libraries (vendor/): GSAP 3 + ScrollTrigger + SplitText, Lenis. The hero's WebGL is js/hero.js.
   Reduced motion: no pinning, no smooth scroll, no parallax; things simply fade in. */
(() => {
  "use strict";
  const html = document.documentElement;
  const $ = (s, r = document) => r.querySelector(s);
  const $$ = (s, r = document) => [...r.querySelectorAll(s)];
  const pad = (n) => String(n).padStart(2, "0");
  const rand = (a, b) => a + Math.random() * (b - a);
  const clamp = (v, a = 0, b = 1) => Math.min(b, Math.max(a, v));
  const data = JSON.parse($("#bluvu-data").textContent);
  const reduce = matchMedia("(prefers-reduced-motion: reduce)").matches;
  const fine = matchMedia("(hover: hover) and (pointer: fine)").matches;
  const gsap = window.gsap;

  // Without GSAP (blocked or failed to load) the page still works: show everything, keep the UI parts.
  if (!gsap) { html.classList.add("show-all", "ready"); html.classList.remove("intro-on"); $$(".feat-card").forEach((c) => c.classList.add("play")); ui(null); return; }
  gsap.registerPlugin(ScrollTrigger, SplitText);
  const EXPO = "expo.out", P4 = "power4.inOut";
  const mm = gsap.matchMedia();

  /* ================= SMOOTH SCROLL (Lenis) ================= */
  let lenis = null;
  if (!reduce && window.Lenis) {
    lenis = new Lenis({ lerp: 0.1, anchors: { offset: -70 } });
    lenis.on("scroll", ScrollTrigger.update);
    gsap.ticker.add((t) => lenis.raf(t * 1000));
    gsap.ticker.lagSmoothing(0);
  }

  /* ================= TEXT + FADE REVEALS (used by every section) ================= */
  // Headlines: line by line, masked slide-up, blur to sharp.
  function splitReveal(el, { delay = 0, onScroll = true } = {}) {
    gsap.set(el, { autoAlpha: 1 });
    if (reduce) { gsap.from(el, { opacity: 0, duration: 0.5, delay, scrollTrigger: onScroll ? { trigger: el, start: "top 90%", once: true } : undefined }); return; }
    SplitText.create(el, { type: "lines", mask: "lines", linesClass: "sl", autoSplit: true,
      onSplit: (self) => gsap.from(self.lines, { yPercent: 115, opacity: 0, filter: "blur(12px)", duration: 1.15, ease: EXPO, stagger: 0.09, delay,
        scrollTrigger: onScroll ? { trigger: el, start: "top 88%", once: true } : undefined }) });
  }
  function fadeReveal(els, { delay = 0, onScroll = true } = {}) {
    if (!els.length) return;
    gsap.set(els, { autoAlpha: 0, y: reduce ? 0 : 28 });
    const go = (batch) => gsap.to(batch, { autoAlpha: 1, y: 0, duration: reduce ? 0.5 : 0.95, ease: EXPO, stagger: 0.08, delay, overwrite: true });
    if (onScroll) ScrollTrigger.batch(els, { start: "top 92%", once: true, onEnter: go }); else go(els);
  }

  /* ================= INTRO (pixel → scanline → opens), about 1.2 s ================= */
  function intro(done) {
    if (!html.classList.contains("intro-on")) return done();
    const dot = $("#intro i");
    try { sessionStorage.setItem("bluvu-intro", "1"); } catch (e) {}
    lenis && lenis.stop();
    gsap.timeline({ onComplete() { html.classList.remove("intro-on"); lenis && lenis.start(); } })
      .fromTo(dot, { scaleX: 0, scaleY: 0 }, { scaleX: 6 / innerWidth, scaleY: 6 / innerHeight, duration: 0.25, ease: "back.out(3)" })   // one pixel
      .to(dot, { scaleX: 1, scaleY: 2 / innerHeight, duration: 0.45, ease: P4 })                                                            // a scanline
      .to(dot, { scaleY: 1, opacity: 0.16, duration: 0.45, ease: P4 })                                                                      // opens to the page
      .add(done, "-=0.25")
      .to("#intro", { autoAlpha: 0, duration: 0.35, ease: "power2.out" }, "-=0.2");
  }

  /* ================= 1. HERO ================= */
  const hero = $(".hero");
  const heroState = { shatter: 0, scroll: 0, api: null };
  const HERO_HOLD = 2.4, HERO_APART = 5.2;   // seconds the wall shows one picture, then seconds it takes to come apart
  const pushHero = () => { if (heroState.api) { heroState.api.setShatter(heroState.shatter); heroState.api.setScroll(heroState.scroll); } };
  function heroIn() {
    // Headline: each line slides up from behind a mask, blur to sharp.
    if (reduce) gsap.from(".hero-title", { opacity: 0, duration: 0.5 });
    else gsap.from(".hero-title .line-in", { yPercent: 115, opacity: 0, filter: "blur(12px)", duration: 1.25, ease: EXPO, stagger: 0.1, delay: 0.1 });
    gsap.from(".hero .eyebrow", { autoAlpha: 0, y: 14, duration: 0.8, ease: EXPO });
    if (!reduce) gsap.from(".hero .lede", { y: 26, duration: 1.1, ease: EXPO, delay: 0.35 });   // slides only: never hidden, it is the first big text painted
    fadeReveal($$("[data-fade]", hero), { onScroll: false, delay: 0.55 });
    gsap.from(".ticker", { autoAlpha: 0, y: 20, duration: 0.9, ease: EXPO, delay: 1.2 });
    // The wall comes apart by itself shortly after load (delay / duration below).
    if (reduce) { heroState.shatter = 1; pushHero(); }
    else gsap.to(heroState, { shatter: 1, duration: HERO_APART, delay: HERO_HOLD, ease: "power2.inOut", onUpdate: pushHero });
  }
  // Scrolling on: the wall drifts back and the hero fades.
  if (!reduce) ScrollTrigger.create({ trigger: hero, start: "top top", end: "bottom top", scrub: 0.4,
    onUpdate(self) { heroState.scroll = self.progress; pushHero(); $(".hero-stage").style.opacity = String(1 - self.progress * 0.85); } });
  // WebGL is loaded on demand; the still image stays if it can't start.
  function loadHeroGL() {
    const canvas = $("#hero-gl");
    const ok = (() => { try { const c = document.createElement("canvas"); return !!(c.getContext("webgl2") || c.getContext("webgl")); } catch (e) { return false; } })();
    if (!ok) return;
    import("./hero.js").then((m) => {
      heroState.api = m.initHero({ canvas, section: hero, reduce, video: data.heroVideo, onReady: () => hero.classList.add("gl-on") });
      pushHero();
    }).catch(() => {});
  }

  /* ================= 3. WHY: three statements, pinned and scrubbed ================= */
  // Each statement gets SEG of timeline; the pin lasts PIN viewport-heights.
  function whySection() {
  const why = $(".why"), whyItems = $$(".why-item");
  mm.add("(min-width: 900px) and (min-height: 620px) and (prefers-reduced-motion: no-preference)", () => {
    const SEG = 1.8, PIN = 3.2;
    why.classList.add("pinned");
    gsap.set(whyItems.slice(1), { autoAlpha: 0 });
    const tl = gsap.timeline({ defaults: { ease: "none" }, scrollTrigger: { trigger: ".why-pin", pin: true, start: "top top", end: () => "+=" + innerHeight * PIN, scrub: 0.6 } });
    const SHAPES = [ // b. the wall morphs: grid (CSS) → portrait row → angled, like a real room
      [0, 1, 2, 3, 4, 5].map((i) => ({ left: 8 + 14.4 * i + "%", top: "26%", width: "11.5%", height: "48%", rotation: 0 })),
      [[32, 27, 18, 22, 0], [50, 27, 18, 22, 0], [32, 50, 18, 22, 0], [50, 50, 18, 22, 0], [8, 30, 19, 21, -28], [73, 30, 19, 21, 28]].map(([l, t, w, h, r]) => ({ left: l + "%", top: t + "%", width: w + "%", height: h + "%", rotation: r })),
    ];
    whyItems.forEach((it, i) => {
      const t0 = i * SEG, copy = $(".why-copy", it), vis = $(".why-vis", it);
      if (i > 0) tl.to(it, { autoAlpha: 1, duration: 0.3 }, t0).from(copy, { y: 110, duration: 0.5, ease: "power3.out" }, t0).from(vis, { scale: 0.82, duration: 0.5, ease: "power3.out" }, t0);
      if (i === 0) tl.to($$(".bx i", it), { x: () => rand(-300, 300), y: () => rand(-240, 240), rotation: () => rand(-200, 200), scale: () => rand(0.2, 1.4), opacity: 0, duration: 1, ease: "power2.in", stagger: { each: 0.006, from: "random" } }, 0.25);
      if (i === 1) { const s = $$(".vis-shape i", it); SHAPES.forEach((shape, k) => s.forEach((el, n) => tl.to(el, { ...shape[n], duration: 0.42, ease: "power2.inOut" }, t0 + 0.4 + k * 0.5))); }
      if (i === 2) { const w = $$(".wall i", it), p = $(".pwr", it);
        tl.to(w, { filter: "grayscale(1) brightness(0.18)", duration: 0.2 }, t0 + 0.4).to(p, { rotation: 360, stroke: "#ff5d6c", transformOrigin: "50% 50%", duration: 0.35 }, t0 + 0.4)
          .to(p, { stroke: "#00d4ff", duration: 0.2 }, t0 + 0.85).to(w, { filter: "grayscale(0) brightness(1)", duration: 0.25, stagger: 0.08 }, t0 + 0.85); }
      if (i < whyItems.length - 1) tl.to(it, { autoAlpha: 0, y: -70, duration: 0.3 }, t0 + SEG - 0.3);
    });
    tl.to({}, { duration: 0.3 });
    return () => why.classList.remove("pinned");
  });
  // Small screens / reduced motion: the three blocks just fade in, stacked.
  mm.add("(max-width: 899px), (max-height: 619px), (prefers-reduced-motion: reduce)", () => { fadeReveal(whyItems); });
  }

  /* ================= 4. FEATURES: horizontal gallery ================= */
  function featuresSection() {
  const feat = $(".features"), track = $(".feat-track"), cards = $$(".feat-card");
  mm.add("(min-width: 1021px) and (min-height: 700px) and (prefers-reduced-motion: no-preference)", () => {
    feat.classList.add("horizontal");
    const bar = $(".feat-progress i"), count = $(".feat-count b"), n = cards.length;
    const dist = () => Math.max(0, track.scrollWidth - innerWidth);
    gsap.to(track, { x: () => -dist(), ease: "none",
      scrollTrigger: { trigger: ".feat-pin", pin: true, start: "top top", end: () => "+=" + dist(), scrub: 0.5, invalidateOnRefresh: true,
        onUpdate(self) { bar.style.transform = `scaleX(${self.progress})`; count.textContent = pad(Math.min(n, Math.floor(self.progress * n * 0.999) + 1)); } } });
    gsap.from(cards, { y: 80, autoAlpha: 0, duration: 1.1, ease: EXPO, stagger: 0.08, scrollTrigger: { trigger: ".feat-pin", start: "top 60%", once: true } });
    return () => feat.classList.remove("horizontal");
  });
  mm.add("(max-width: 1020px), (max-height: 699px), (prefers-reduced-motion: reduce)", () => { fadeReveal(cards); });
  // The little loops only run while their card is on screen.
  const playIO = new IntersectionObserver((es) => es.forEach((e) => e.target.classList.toggle("play", e.isIntersecting)), { threshold: 0.25 });
  cards.forEach((c) => playIO.observe(c));
  }

  /* ================= 5. HOW IT WORKS: the diagram draws itself ================= */
  function howSection() {
    const flow = $(".flow"), steps = $$(".steps li"); if (!flow) return;
    if (reduce) { $$(".pkt", flow).forEach((p) => p.remove()); steps.forEach((s) => s.classList.add("on")); return; }
    flow.classList.add("is-live");
    const RANGE = { 1: [0.04, 0.3], 2: [0.3, 0.48], 3: [0.48, 0.74], 4: [0.74, 0.98] };   // share of the scroll each stage takes
    const parts = $$("[data-st]", flow).map((el) => ({ el, st: +el.dataset.st, wire: el.classList.contains("wire"), pkt: el.classList.contains("pkt") }));
    ScrollTrigger.create({ trigger: ".flow-wrap", start: "top 78%", end: "bottom 42%", scrub: 0.4,
      onUpdate(self) {
        const p = self.progress; let stage = 0; for (const k in RANGE) if (p >= RANGE[k][0]) stage = +k;
        for (const part of parts) {
          const [a, b] = RANGE[part.st], drawn = clamp((p - a) / (b - a));
          if (part.wire) part.el.style.strokeDashoffset = String(1 - drawn);
          part.el.classList.toggle("on", part.pkt ? drawn >= 1 : part.st <= stage);
        }
        steps.forEach((s) => s.classList.toggle("on", +s.dataset.step === stage));
      } });
  }

  /* ================= 7. SPECS: rows scan in and the values decode ================= */
  function specsSection() {
    const rows = $$(".spec-row"); if (!rows.length) return;
    if (reduce) return fadeReveal(rows);
    const CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/·#%<>", DURATION = 900, STAGGER = 110;
    const scramble = (dd) => {
      const text = dd.textContent, t0 = performance.now(); dd.setAttribute("aria-label", text);
      (function tick() {
        const k = (performance.now() - t0) / DURATION, shown = Math.floor(k * text.length);
        dd.textContent = k >= 1 ? text : text.slice(0, shown) + [...text.slice(shown)].map((ch) => (ch === " " ? " " : CHARS[(Math.random() * CHARS.length) | 0])).join("");
        if (k < 1) requestAnimationFrame(tick);
      })();
    };
    gsap.set(rows, { autoAlpha: 0 });
    ScrollTrigger.batch(rows, { start: "top 90%", once: true, onEnter: (batch) => batch.forEach((row, i) => setTimeout(() => {
      gsap.to(row, { autoAlpha: 1, duration: 0.3 }); row.classList.add("scan"); scramble($("dd", row)); }, i * STAGGER)) });
  }

  /* ================= 12. CLOSING CTA: the screens fly in and spell the line ================= */
  function finaleSection() {
  if (!reduce) gsap.from(".finale-wall .scr", { x: () => rand(-520, 520), y: () => rand(-320, 320), z: () => rand(-900, -300), rotationX: () => rand(-70, 70), rotationY: () => rand(-80, 80), rotation: () => rand(-40, 40), opacity: 0,
    duration: 1.5, ease: EXPO, stagger: 0.1, scrollTrigger: { trigger: ".finale-wall", start: "top 80%", once: true } });
  else fadeReveal($$(".finale-wall .scr"));
  }

  /* ================= 13. FOOTER: the wordmark fills with blue as you reach the bottom ================= */
  function footerSection() {
  if (reduce) gsap.set(".wordmark", { "--fill": "100%" });
  else gsap.to(".wordmark", { "--fill": "100%", ease: "none", scrollTrigger: { trigger: ".wordmark", start: "top 96%", end: "bottom bottom", scrub: 0.3 } });

  }

  /* ================= GENERIC REVEALS for every other section ================= */
  function reveals() {
  $$("[data-split]").filter((el) => !hero.contains(el)).forEach((el) => splitReveal(el));
  fadeReveal($$("[data-fade]").filter((el) => !hero.contains(el)));
  fadeReveal($$(".uc, .steps li, .faq-item, .flow-wrap, .spec"));

  }

  /* ================= START =================
     The hero starts first. The other sections are set up one per task, in page order (the order
     matters: each pinned section pushes the ones below it down), so the page never freezes. */
  const idle = (fn) => (window.requestIdleCallback ? requestIdleCallback(fn, { timeout: 1500 }) : setTimeout(fn, 200));
  reveals();                       // hides the below-the-fold text before .ready un-hides everything
  html.classList.add("ready");
  intro(() => { heroIn(); idle(loadHeroGL); });
  const queue = [() => ui(lenis), whySection, featuresSection, howSection, specsSection, finaleSection, footerSection, () => { ScrollTrigger.sort(); ScrollTrigger.refresh(); }];
  (function next() { const step = queue.shift(); if (!step) return; step(); setTimeout(next, 0); })();
  window.addEventListener("load", () => ScrollTrigger.refresh());
  if (document.fonts && document.fonts.ready) document.fonts.ready.then(() => ScrollTrigger.refresh());

  /* =====================================================================================
     UI THAT WORKS WITH OR WITHOUT GSAP: nav, cursor, buttons, terminal, pricing, FAQ, video
     ===================================================================================== */
  function ui(lenis) {
    /* ---------- NAV: shrinks, hides on the way down, shows on the way up; sliding active pill ---------- */
    const nav = $("#nav"), links = $$(".nav-links a"), ind = $(".nav-ind");
    let lastY = scrollY;
    addEventListener("scroll", () => {
      const y = scrollY; nav.classList.toggle("is-shrunk", y > 40);
      if (Math.abs(y - lastY) > 6) { nav.classList.toggle("is-hidden", y > lastY && y > 500 && !menuOpen()); lastY = y; }
    }, { passive: true });
    const moveInd = (a) => { links.forEach((l) => l.classList.toggle("is-active", l === a)); if (!a) { ind.style.opacity = "0"; return; }
      ind.style.opacity = "1"; ind.style.width = a.offsetWidth + "px"; ind.style.transform = `translateX(${a.offsetLeft}px)`; };
    const secIO = new IntersectionObserver((es) => es.forEach((e) => { if (e.isIntersecting) moveInd(links.find((l) => l.getAttribute("href") === "#" + e.target.id) || null); }), { rootMargin: "-45% 0px -50% 0px" });
    $$("main section[id]").forEach((s) => secIO.observe(s));
    addEventListener("resize", () => moveInd($(".nav-links a.is-active")));

    /* ---------- MOBILE MENU: full-screen overlay, links come in one by one ---------- */
    const toggle = $(".nav-toggle"), menu = $("#menu");
    const menuOpen = () => toggle.getAttribute("aria-expanded") === "true";
    // The overlay grows out of the menu button and shrinks back into it.
    const setMenu = (open) => {
      const r = toggle.getBoundingClientRect(); menu.style.setProperty("--ox", r.left + r.width / 2 + "px"); menu.style.setProperty("--oy", r.top + r.height / 2 + "px");
      menu.classList.remove("is-opening", "is-closing");
      if (open || reduce) menu.hidden = !open;
      if (!reduce) { menu.classList.add(open ? "is-opening" : "is-closing");
        if (!open) menu.addEventListener("animationend", () => { if (toggle.getAttribute("aria-expanded") !== "true") menu.hidden = true; menu.classList.remove("is-closing"); }, { once: true }); }
      toggle.setAttribute("aria-expanded", String(open)); document.body.style.overflow = open ? "hidden" : "";
      lenis && (open ? lenis.stop() : lenis.start());
      if (open && gsap && !reduce) gsap.from($$("a", menu), { y: 40, autoAlpha: 0, duration: 0.7, ease: "expo.out", stagger: 0.06 }); };
    toggle.addEventListener("click", () => setMenu(!menuOpen()));
    menu.addEventListener("click", (e) => { if (e.target.closest("a")) setMenu(false); });
    addEventListener("keydown", (e) => { if (e.key === "Escape" && menuOpen()) { setMenu(false); toggle.focus(); } });

    /* ---------- CUSTOM CURSOR + MAGNETIC BUTTONS (mouse only) ---------- */
    if (fine && !reduce && gsap) {
      html.classList.add("has-cursor");
      const cur = $(".cursor"), ring = $("span", cur);
      const qx = gsap.quickTo(cur, "x", { duration: 0.35, ease: "power3" }), qy = gsap.quickTo(cur, "y", { duration: 0.35, ease: "power3" });
      addEventListener("pointermove", (e) => { qx(e.clientX); qy(e.clientY); cur.classList.remove("is-hidden"); }, { passive: true });
      document.addEventListener("pointerover", (e) => {
        const lab = e.target.closest("[data-cursor]"), label = lab ? lab.dataset.cursor : "";
        ring.dataset.label = label; cur.classList.toggle("has-label", !!label);
        cur.classList.toggle("is-link", !label && !!e.target.closest("a, button, [role=tab], input, summary"));
      });
      document.addEventListener("pointerleave", () => cur.classList.add("is-hidden"));
      const PULL = 0.28, INNER = 0.14;   // how far the button and its label follow the mouse
      $$(".magnetic").forEach((b) => {
        const inner = $(".btn-in", b);
        const bx = gsap.quickTo(b, "x", { duration: 0.5, ease: "power3" }), by = gsap.quickTo(b, "y", { duration: 0.5, ease: "power3" });
        const ix = gsap.quickTo(inner, "x", { duration: 0.5, ease: "power3" }), iy = gsap.quickTo(inner, "y", { duration: 0.5, ease: "power3" });
        b.addEventListener("pointermove", (e) => { const r = b.getBoundingClientRect(), dx = e.clientX - (r.left + r.width / 2), dy = e.clientY - (r.top + r.height / 2); bx(dx * PULL); by(dy * PULL); ix(dx * INNER); iy(dy * INNER); });
        b.addEventListener("pointerleave", () => { bx(0); by(0); ix(0); iy(0); });
      });
    }
    // Ripple on press, any device.
    $$(".btn").forEach((b) => b.addEventListener("pointerdown", (e) => { if (reduce) return; const r = b.getBoundingClientRect(), s = document.createElement("span");
      s.className = "rip"; s.style.left = e.clientX - r.left + "px"; s.style.top = e.clientY - r.top + "px"; b.appendChild(s); s.addEventListener("animationend", () => s.remove()); }));

    /* ---------- MARQUEE: the rows lean with the speed of the scroll ---------- */
    if (gsap && !reduce) {
      const rows = $$(".marquee"); const MAX = 9, GAIN = 0.004;   // degrees at most, degrees per px/s
      if (rows.length) { const skew = rows.map((r, i) => gsap.quickTo(r, "skewX", { duration: 0.6, ease: "power3" })); let y0 = scrollY, t0 = performance.now();
        gsap.ticker.add(() => { const t = performance.now(), dt = t - t0; if (dt < 16) return; const v = ((scrollY - y0) / dt) * 1000; y0 = scrollY; t0 = t;
          const d = clamp(-v * GAIN, -MAX, MAX); skew.forEach((q, i) => q(i % 2 ? -d : d)); }); }
    }

    /* ---------- 6. CONTROL: the terminal types the request, then the mini wall switches ---------- */
    (function term() {
      const box = $(".term"); if (!box) return;
      const SPEED = 14, RESPONSE_DELAY = 380;   // ms per character, ms before the reply
      const tabs = $$("[role=tab]", box), code = $(".term-code code", box), resp = $(".term-resp", box), example = $(".term-example", box), panel = $("#term-panel");
      const wall = $(".mw-screens"), label = $(".mw-label span"), copy = $(".copy", box);
      let cur = 0, run = 0;
      // A pill glides to the chosen tab.
      const tabRow = $(".term-tabs", box), tabInd = document.createElement("i"); tabInd.className = "tab-ind"; tabInd.setAttribute("aria-hidden", "true"); tabRow.prepend(tabInd); tabRow.classList.add("has-ind");
      const moveTab = () => { const t = tabs[cur]; tabInd.style.width = t.offsetWidth + "px"; tabInd.style.transform = `translateX(${t.offsetLeft}px)`; requestAnimationFrame(() => tabInd.classList.add("is-live")); };
      addEventListener("resize", moveTab);
      const setWall = (p) => { wall.dataset.preset = String(p); label.textContent = data.control.presetLabels[p]; };
      function play(i) {
        cur = i; const my = ++run, text = data.control.tabs[i].code;
        tabs.forEach((t, k) => { t.setAttribute("aria-selected", String(k === i)); t.tabIndex = k === i ? 0 : -1; });
        moveTab(); panel.setAttribute("aria-labelledby", tabs[i].id); example.hidden = !data.control.tabs[i].example;
        if (reduce) { code.textContent = text; resp.classList.remove("is-wait"); setWall(1); return; }
        code.textContent = ""; resp.classList.add("is-wait"); setWall(0);
        let n = 0; (function type() { if (my !== run) return; n = Math.min(text.length, n + 2); code.textContent = text.slice(0, n);
          if (n < text.length) setTimeout(type, SPEED * 2); else setTimeout(() => { if (my !== run) return; resp.classList.remove("is-wait"); setWall(1); }, RESPONSE_DELAY); })();
      }
      tabs.forEach((t, i) => { t.addEventListener("click", () => play(i));
        t.addEventListener("keydown", (e) => { const d = e.key === "ArrowRight" ? 1 : e.key === "ArrowLeft" ? -1 : 0; if (!d) return; e.preventDefault(); const k = (i + d + tabs.length) % tabs.length; tabs[k].focus(); play(k); }); });
      // The button fills while the text is copied, then confirms.
      copy.addEventListener("click", () => { if (!navigator.clipboard || copy.classList.contains("busy")) return;
        const wait = new Promise((r) => setTimeout(r, reduce ? 0 : 420)); copy.classList.add("busy");
        Promise.all([navigator.clipboard.writeText(data.control.tabs[cur].code), wait]).then(() => { copy.textContent = "Copied ✓"; copy.classList.replace("busy", "done"); setTimeout(() => { copy.textContent = "Copy"; copy.classList.remove("done"); }, 1600); }, () => copy.classList.remove("busy")); });
      new IntersectionObserver((es, io) => { if (es[0].isIntersecting) { io.disconnect(); play(0); } }, { threshold: 0.4 }).observe(box);
    })();

    /* ---------- 10. PRICING: the slider picks the tier, the price counts up ---------- */
    (function pricing() {
      const input = $("#screens"); if (!input) return;
      const out = $("#screens-out"), wrap = $(".tiers"), tiers = $$(".tier");
      let picked = null;
      const count = (el) => { const to = +el.dataset.price, fmt = (v) => Math.round(v).toLocaleString("en-US");
        if (!gsap || reduce) { el.textContent = fmt(to); return; }
        const o = { v: 0 }; gsap.to(o, { v: to, duration: 0.9, ease: "expo.out", onUpdate: () => (el.textContent = fmt(o.v)) }); };
      function sync(animate) {
        const n = +input.value; out.textContent = String(n);
        input.style.setProperty("--p", ((n - input.min) / (input.max - input.min)) * 100 + "%");
        const tier = tiers.find((t) => n <= +t.dataset.max) || tiers[tiers.length - 1];
        wrap.classList.add("has-pick"); tiers.forEach((t) => t.classList.toggle("is-pick", t === tier));
        if (tier !== picked) { picked = tier; if (animate) count($(".price-num", tier)); }
      }
      input.addEventListener("input", () => sync(true)); sync(false);
      new IntersectionObserver((es, io) => { if (es[0].isIntersecting) { io.disconnect(); tiers.forEach((t) => count($(".price-num", t))); } }, { threshold: 0.3 }).observe(wrap);
    })();

    /* ---------- 11. FAQ: one answer open at a time ---------- */
    (function faq() {
      const btns = $$(".faq-item button");
      const set = (b, open) => { b.setAttribute("aria-expanded", String(open)); document.getElementById(b.getAttribute("aria-controls")).classList.toggle("open", open); };
      btns.forEach((b) => b.addEventListener("click", () => { const open = b.getAttribute("aria-expanded") !== "true"; btns.forEach((o) => set(o, false)); set(b, open);
        if (gsap) setTimeout(() => ScrollTrigger.refresh(), 650); }));
      if (btns[0]) set(btns[0], true);
    })();

    /* ---------- "SEE IT WORK" video pop-up ---------- */
    (function video() {
      const dlg = $("#video-modal"); if (!dlg || !dlg.showModal) return;
      const vid = $("video", dlg);
      const close = () => { dlg.close(); };
      $$("[data-open-video]").forEach((b) => b.addEventListener("click", () => { if (!vid.src) { vid.poster = data.video.poster; vid.src = data.video.src; } dlg.showModal(); lenis && lenis.stop(); vid.play().catch(() => {}); }));
      $(".modal-close", dlg).addEventListener("click", close);
      dlg.addEventListener("click", (e) => { if (e.target === dlg) close(); });
      dlg.addEventListener("close", () => { vid.pause(); lenis && lenis.start(); });
    })();
  }
})();
