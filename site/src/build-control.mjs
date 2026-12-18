// Writes ../control.html from control-page.mjs and ../mosaic.html from mosaic-page.mjs: the two
// marketing pages, one per part of Bluvu (nav and footer come from content.mjs). Both share one layout.  Run from site/:  node src/build-control.mjs
// Styles: css/home.css + css/control.css.  Script: js/control.js (menu and reveal only).
import { writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import c from "./content.mjs";
import controlPage from "./control-page.mjs";
import mosaicPage from "./mosaic-page.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
const pad = (n) => String(n).padStart(2, "0");
const FONT = (f) => `https://api.fontshare.com/v2/css?f[]=${f}&display=swap`;
const FONTS = ["clash-display@500,600,700", "satoshi@400,500,700", "jet-brains-mono@400,500"];
const logo = `<svg class="logo-mark" viewBox="0 0 32 32" aria-hidden="true"><use href="#logo"/></svg>`;
const home = (h) => (h.startsWith("#") ? `index.html${h}` : h);
const demoHref = `mailto:${c.site.email}?subject=${encodeURIComponent(c.site.demoSubject)}`;
const arrow = `<svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3 8h10M9 4l4 4-4 4" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/></svg>`;
const tick = `<svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3 8.5l3 3 7-7" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/></svg>`;
const eyebrow = (n, text) => `<p class="eyebrow mono"><span class="idx">${n}</span>${esc(text)}</p>`;
const navLinkFor = (cur) => (n) => `<a href="${home(n.href)}"${n.href === cur ? ' aria-current="page" class="is-active"' : ""}>${esc(n.label)}</a>`;
// A picture of the touch panel in a tablet frame. Files are 1920×1312.
const tablet = (s, eager = false) => `<figure class="tablet"><img src="media/${s.file}" alt="${esc(s.alt)}" width="${s.w || 1920}" height="${s.h || 1312}"${eager ? ' fetchpriority="high"' : ' loading="lazy"'}></figure>`;
// A short silent clip in the same frame. It plays by itself in view (js/control.js) unless motion is reduced.
const clip = (v) => `<figure class="tablet"><video controls muted loop playsinline preload="metadata" poster="media/${v.poster}" width="${v.w}" height="${v.h}" data-autoplay aria-label="${esc(v.alt)}"><source src="media/${v.file}" type="video/mp4"></video></figure>`;

// Mosaic's demo: one moving picture on a canvas, and a wall of screens each showing its own piece of it.
// Screens are [left, top, width, height, tilt] in % of a 16:9 box. Pure CSS (css/control.css).
const CUT = [[27, 17, 22, 32], [50, 17, 22, 32], [27, 51, 22, 32], [50, 51, 22, 32], [4, 26, 18, 27, -16], [80, 20, 13, 60]];
const piece = ([x, y, w, h, a = 0]) => `<span class="cut-s" style="left:${x}%;top:${y}%;width:${w}%;height:${h}%;${a ? `transform:rotate(${a}deg);` : ""}"><i class="cut-pic" style="width:${(10000 / w).toFixed(2)}%;height:${(10000 / h).toFixed(2)}%;left:${(-100 * x / w).toFixed(2)}%;top:${(-100 * y / h).toFixed(2)}%;${a ? `transform-origin:${x + w / 2}% ${y + h / 2}%;transform:rotate(${-a}deg);` : ""}"></i></span>`;
const outline = ([x, y, w, h, a = 0]) => `<span class="cut-o" style="left:${x}%;top:${y}%;width:${w}%;height:${h}%;${a ? `transform:rotate(${a}deg);` : ""}"></span>`;
const cutDemo = (t) => `
<div class="tap cut glass" role="img" aria-label="${esc(t.demoLabel)}">
  <div class="cut-side" aria-hidden="true"><p class="mono tap-label">${esc(t.panelLabel)}</p><div class="cut-box cut-canvas"><i class="cut-pic"></i>${CUT.map(outline).join("")}</div></div>
  <div class="tap-wire mono" aria-hidden="true"><span>${esc(t.wire)}</span><i></i><b>${esc(t.wireTag)}</b></div>
  <div class="cut-side" aria-hidden="true"><p class="mono tap-label">${esc(t.wallLabel)}</p><div class="cut-box cut-wall">${CUT.map(piece).join("")}</div></div>
</div>`;


for (const p of [controlPage, mosaicPage]) {
const t = p.together, out = p.out || "control.html", navLink = navLinkFor(p.nav || "control.html");
// The demo: three buttons on a small panel, a wire, and a 2×2 wall that follows. Pure CSS (css/control.css).
const tapDemo = () => `
<div class="tap glass" role="img" aria-label="Animation: a look is tapped on the touch panel, the request travels to Bluvu Mosaic, and the video wall changes to that look">
  <div class="tap-panel" aria-hidden="true">
    <p class="mono tap-label">${esc(t.panelLabel)}</p>
    <div class="tap-btns">${t.looks.map((l, i) => `<span class="tap-btn b${i + 1}"><i class="ic ic-${l.key}"></i>${esc(l.label)}</span>`).join("")}</div>
    <i class="tap-finger"></i>
  </div>
  <div class="tap-wire mono" aria-hidden="true"><span>${esc(t.wire)}</span><i></i><b>HTTP / JSON</b></div>
  <div class="tap-wall" aria-hidden="true">
    <p class="mono tap-label">${esc(t.wallLabel)}</p>
    <div class="tap-screens">${[1, 2, 3, 4].map((k) => `<span class="ts ts${k}"><i class="l1"></i><i class="l2"></i><i class="l3"></i></span>`).join("")}</div>
  </div>
</div>`;
const demo = p.demo === "cut" ? cutDemo(t) : tapDemo();

const media = (r) => [...(r.clips || []).map(clip), ...(r.shots || []).map((x) => tablet(x))];
const row = (r, i) => `
<article class="ctl-row${i % 2 ? " flip" : ""}${media(r).length > 1 ? " wide" : ""}" data-reveal>
  <div class="ctl-copy">
    <p class="mono ctl-tag">${esc(r.tag)}</p>
    <h3 class="display">${esc(r.title)}</h3>
    <p>${esc(r.text)}</p>
    <ul class="ticks">${r.points.map((x) => `<li>${esc(x)}</li>`).join("")}</ul>
  </div>
  <div class="ctl-media${media(r).length > 1 ? " pair" : ""}">${media(r).length ? media(r).join("") : `<div class="scene-card glass"><p class="mono">Example scene</p><h4 class="display">${esc(r.scene.name)}</h4><ol>${r.scene.steps.map((s) => `<li>${esc(s)}</li>`).join("")}</ol></div>`}</div>
</article>`;

const html = `<!doctype html>
<!-- Generated by src/build-control.mjs from src/${out.replace(".html", "-page.mjs")}. Edit that, not this file. -->
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>${esc(p.site.title)}</title>
  <meta name="description" content="${esc(p.site.description)}">
  <meta property="og:title" content="${esc(p.site.title)}">
  <meta property="og:description" content="${esc(p.site.description)}">
  <meta property="og:image" content="${c.site.ogImage}">
  <meta property="og:url" content="${p.site.url}">
  <link rel="canonical" href="${p.site.url}">
  <meta property="og:type" content="website">
  <meta name="twitter:card" content="summary_large_image">
  <meta name="theme-color" content="#05070b">
  <link rel="icon" href="media/favicon.svg" type="image/svg+xml">
  <link rel="icon" href="media/favicon-32.png" sizes="32x32" type="image/png">
  <link rel="apple-touch-icon" href="media/apple-touch-icon.png">
  <link rel="preconnect" href="https://api.fontshare.com" crossorigin>
  <link rel="preconnect" href="https://cdn.fontshare.com" crossorigin>
  ${FONTS.map((f) => `<link rel="stylesheet" href="${FONT(f)}" media="print" onload="this.media='all'">`).join("\n  ")}
  <noscript>${FONTS.map((f) => `<link rel="stylesheet" href="${FONT(f)}">`).join("")}</noscript>
  <link rel="stylesheet" href="css/home.css">
  <link rel="stylesheet" href="css/control.css">
  <script>document.documentElement.classList.add("ctl-js")</script>
</head>
<body class="ctl-page">
<svg width="0" height="0" style="position:absolute" aria-hidden="true"><symbol id="logo" viewBox="0 0 32 32"><g transform="skewY(-8) translate(0 3)"><rect x="4" y="2" width="9" height="12" rx="2" fill="#2f7bff"/><rect x="4" y="16" width="9" height="12" rx="2" fill="#5b9dff"/><rect x="15" y="16" width="13" height="12" rx="2" fill="#00d4ff"/></g></symbol></svg>
<a class="skip" href="#main">Skip to content</a>
<div class="grain" aria-hidden="true"></div>

<header class="nav" id="nav">
  <div class="nav-pill">
    <a class="brand" href="index.html" aria-label="Bluvu home">${logo}<span class="brand-word">bluvu</span></a>
    <nav class="nav-links" aria-label="Main">${c.nav.map(navLink).join("")}</nav>
    <a class="btn btn-primary btn-sm" href="${demoHref}"><span class="btn-in">${esc(c.navCta)}</span></a>
    <button class="nav-toggle" type="button" aria-expanded="false" aria-controls="menu" aria-label="Menu"><span></span><span></span></button>
  </div>
</header>
<div class="menu" id="menu" hidden>
  <nav aria-label="Mobile">${c.nav.map((x, i) => `<a href="${home(x.href)}"><span class="mono">${pad(i + 1)}</span>${esc(x.label)}</a>`).join("")}<a class="btn btn-primary" href="${demoHref}"><span class="btn-in">${esc(c.navCta)}</span></a></nav>
</div>

<main id="main">
<section class="ctl-hero" aria-label="Introduction">
  <div class="wrap ctl-hero-grid">
    <div class="ctl-hero-copy">
      ${eyebrow("00", p.hero.eyebrow)}
      <h1 class="display ctl-title">${p.hero.headline.map((l) => `<span class="line">${l}</span>`).join(" ")}</h1>
      <p class="lede">${esc(p.hero.sub)}</p>
      <div class="hero-cta">
        <a class="btn btn-primary glow" href="${demoHref}"><span class="btn-in">${esc(p.hero.primary)}${arrow}</span></a>
        <a class="btn btn-ghost" href="${p.hero.secondaryHref || "#together"}"><span class="btn-in">${esc(p.hero.secondary)}</span></a>
      </div>
      <ul class="chips">${p.hero.chips.map((x) => `<li>${tick}${esc(x)}</li>`).join("")}</ul>
    </div>
    <div class="ctl-hero-media">${tablet(p.hero.shot, true)}</div>
  </div>
</section>

<section class="sec ctl-together" id="${t.id || "together"}">
  <div class="wrap">
    <header class="sec-head" data-reveal>${eyebrow("01", t.eyebrow)}<h2 class="display h2">${esc(t.title)}</h2><p class="sub">${esc(t.sub)}</p></header>
    <div data-reveal>${demo}</div>
    <div class="ctl-facts" data-reveal>${t.facts.map((f) => `<article class="glass"><h3 class="display">${esc(f.title)}</h3><p>${esc(f.text)}</p></article>`).join("")}</div>
    <div class="ctl-steps glass" data-reveal><h3 class="display">${esc(t.stepsTitle)}</h3><ol style="--n:${t.steps.length}">${t.steps.map((s, i) => `<li><span class="mono">${pad(i + 1)}</span><p>${s}</p></li>`).join("")}</ol></div>
  </div>
</section>

<section class="sec ctl-screens" id="${p.screens.id || "panel"}">
  <div class="wrap">
    <header class="sec-head" data-reveal>${eyebrow("02", p.screens.eyebrow)}<h2 class="display h2">${esc(p.screens.title)}</h2><p class="sub">${esc(p.screens.sub)}</p></header>
    ${p.screens.rows.map(row).join("")}
    <div class="ctl-extras" style="--n:${p.screens.extras.length}" data-reveal>${p.screens.extras.map((e) => `<article class="glass"><h3 class="display">${esc(e.title)}</h3><p>${esc(e.text)}</p></article>`).join("")}</div>
    <p class="ctl-caption mono">${esc(p.screens.caption)}</p>
  </div>
</section>

<section class="sec ctl-devices" id="${p.devices.id || "devices"}">
  <div class="wrap">
    <header class="sec-head" data-reveal>${eyebrow("03", p.devices.eyebrow)}<h2 class="display h2">${esc(p.devices.title)}</h2><p class="sub">${esc(p.devices.sub)}</p></header>
    <ul class="ctl-dev" data-reveal>${p.devices.items.map(([n, d]) => `<li class="glass"><b>${esc(n)}</b><span>${esc(d)}</span></li>`).join("")}</ul>
  </div>
</section>

<section class="sec ctl-both" id="both">
  <div class="wrap">
    <header class="sec-head" data-reveal>${eyebrow("04", p.both.eyebrow)}<h2 class="display h2">${esc(p.both.title)}</h2></header>
    <div class="ctl-facts" data-reveal>${p.both.cards.map((k) => `<article class="glass"><h3 class="display">${esc(k.name)}</h3><p>${esc(k.text)}</p><a class="link-arrow" href="${k.href}">${esc(k.link)}${arrow}</a></article>`).join("")}</div>
    <div class="ctl-price glass" data-reveal><div><h3 class="display">${esc(p.price.title)}</h3><p>${esc(p.price.text)}</p><a class="link-arrow" href="${p.price.href}">${esc(p.price.link)}${arrow}</a></div><dl>${p.price.rows.map(([k, v]) => `<div><dt>${esc(k)}</dt><dd class="mono">${esc(v)}</dd></div>`).join("")}</dl></div>
    <div class="ctl-cta glass" data-reveal>
      <div><h2 class="display">${esc(p.cta.title)}</h2><p class="sub">${esc(p.cta.text)}</p><a class="link-arrow" href="${p.cta.docsHref || "control-docs.html"}">${esc(p.cta.docs)}${arrow}</a></div>
      <a class="btn btn-primary glow" href="${demoHref}"><span class="btn-in">${esc(c.cta.button)}</span></a>
    </div>
  </div>
</section>
</main>

<footer class="footer" id="footer">
  <div class="wrap footer-cols">
    <div class="footer-brand"><a class="brand" href="index.html" aria-label="Bluvu home">${logo}<span class="brand-word">bluvu</span></a><p>Video wall and room control software.</p></div>
    ${c.footer.columns.map((col) => `<div><h3 class="mono">${esc(col.title)}</h3>${col.links ? `<ul>${col.links.map(([l, h]) => `<li><a href="${h === "#demo" ? demoHref : home(h)}">${esc(l)}</a></li>`).join("")}</ul>` : ""}${col.text ? col.text.map((x) => `<p>${esc(x)}</p>`).join("") : ""}</div>`).join("")}
  </div>
  <p class="wrap legal">${esc(c.footer.legal)}</p>
</footer>

<script src="js/control.js" defer></script>
</body>
</html>
`;

writeFileSync(join(here, "..", out), html);
console.log(out, "written:", (html.length / 1024).toFixed(1), "KB");
}
