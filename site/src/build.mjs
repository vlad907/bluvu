// Writes ../index.html from content.mjs.  Run from site/:  node src/build.mjs
import { writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import c from "./content.mjs";

const here = dirname(fileURLToPath(import.meta.url));
const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
const pad = (n) => String(n).padStart(2, "0");
const rep = (n, f) => Array.from({ length: n }, (_, i) => f(i)).join("");
const demoHref = `mailto:${c.site.email}?subject=${encodeURIComponent(c.site.demoSubject)}`;
const FONT = (f) => `https://api.fontshare.com/v2/css?f[]=${f}&display=swap`;

const logo = (cls = "") => `<svg class="logo-mark ${cls}" viewBox="0 0 32 32" aria-hidden="true"><use href="#logo"/></svg>`;
const eyebrow = (n, text) => `<p class="eyebrow mono"><span class="idx">${n}</span>${esc(text)}</p>`;
const arrow = `<svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3 8h10M9 4l4 4-4 4" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/></svg>`;
const btn = (label, href, kind = "primary", extra = "") =>
  `<a class="btn btn-${kind} magnetic" href="${href}" ${extra}><span class="btn-in">${esc(label)}${kind === "primary" ? arrow : ""}</span></a>`;

/* ---------- feature micro-animation stages (pure CSS/SVG, see css/home.css "FEATURE STAGES") ---------- */
const wave = (phase) => {
  let d = "";
  for (let x = 0; x <= 400; x += 8) d += `${x ? "L" : "M"}${x},${(40 + 22 * Math.sin((x + phase) / 26) * Math.exp(-Math.pow((x % 160) - 80, 2) / 9000)).toFixed(1)}`;
  return d;
};
const stage = {
  map: `<div class="fx fx-map"><i class="s s1"></i><i class="s s2"></i><i class="s s3"></i><i class="s s4"></i><i class="s s5"></i><b class="guide gx"></b><b class="guide gy"></b></div>`,
  editor: `<div class="fx fx-editor"><div class="ed-layers">${rep(4, (i) => `<i class="l${i}"></i>`)}</div><div class="ed-canvas"><i class="fr a"></i><i class="fr b"></i><b class="snap"></b></div><div class="ed-ver mono"><span class="ver-label"></span><div class="ver-track"><i></i></div></div></div>`,
  scenes: `<div class="fx fx-scenes"><div class="sc a"><span class="mono">Scene A</span></div><div class="sc b"><span class="mono">Scene B</span></div><div class="fade-bar"><i></i></div></div>`,
  setup: `<div class="fx fx-setup">${["BAR-CENTRE", "BAR-LEFT", "BAR-RIGHT", "PATIO-PC"].map((n, i) => `<div class="pc p${i}"><i class="dot"></i><span class="mono">${n}</span><em>✓</em></div>`).join("")}</div>`,
  sync: `<div class="fx fx-sync"><svg viewBox="0 0 320 120" preserveAspectRatio="none">${rep(3, (i) => `<path class="w w${i}" d="${wave(0)}"/>`)}</svg><div class="sync-read mono"><span class="a">aligning</span><span class="b">in step</span></div></div>`,
  audio: `<div class="fx fx-audio">${["Bar", "Patio", "Back room"].map((n, i) => `<div class="zone z${i}"><span class="mono">${n}</span><div class="meter">${rep(6, () => "<i></i>")}</div></div>`).join("")}</div>`,
  unattended: `<div class="fx fx-unatt"><div class="wall">${rep(6, () => "<i></i>")}</div><div class="cable"><i class="l"></i><i class="r"></i></div><div class="status mono"><i class="dot"></i><span class="s-on">online</span><span class="s-off">offline</span><span class="s-rec">recovered</span></div></div>`,
};

/* ---------- signal-flow diagram ---------- */
const node = (st, x, y, w, h, title, sub = "") =>
  `<g class="node" data-st="${st}"><rect x="${x}" y="${y}" width="${w}" height="${h}" rx="12"/><text x="${x + w / 2}" y="${y + h / 2 + (sub ? -4 : 5)}" class="nt">${title}</text>${sub ? `<text x="${x + w / 2}" y="${y + h / 2 + 16}" class="ns">${sub}</text>` : ""}</g>`;
const wire = (st, d, dur) => `<path class="wire-bg" d="${d}"/><path class="wire" data-st="${st}" pathLength="1" d="${d}"/><circle r="4" class="pkt" data-st="${st}"><animateMotion dur="${dur}s" repeatCount="indefinite" path="${d}"/></circle>`;
const scr = (st, x, y) => `<g class="node scr-ico" data-st="${st}"><rect x="${x}" y="${y}" width="74" height="44" rx="5"/></g>`;
const diagram = `<svg class="flow" viewBox="0 0 1200 460" role="img" aria-label="Sources feed one canvas on the media server's GPU. The canvas is cut into outputs: direct HDMI or DisplayPort to screens, and NDI over the network to receiver PCs and their screens.">
  ${wire(1, "M210,105 C290,105 290,205 370,205", 2.2)}${wire(1, "M210,230 L370,230", 1.8)}${wire(1, "M210,355 C290,355 290,255 370,255", 2.4)}
  ${wire(3, "M590,200 C650,200 640,95 700,95", 2)}${wire(3, "M590,260 C650,260 640,365 700,365", 2.2)}
  ${wire(4, "M880,95 L1100,95", 1.6)}${wire(4, "M880,365 L930,365", 1)}${wire(4, "M1070,365 L1100,365", 1)}
  ${node(1, 40, 70, 170, 70, "NDI 6 streams")}${node(1, 40, 195, 170, 70, "Capture cards")}${node(1, 40, 320, 170, 70, "Video files", "MP4 / MOV / images")}
  <g class="node canvas-node" data-st="2"><rect x="370" y="150" width="220" height="160" rx="14"/><path d="M370,230H590M443,150V310M517,150V310" class="cut"/><text x="480" y="340" class="nt">Canvas</text><text x="480" y="360" class="ns">rendered on the GPU</text></g>
  ${node(3, 700, 60, 180, 70, "Direct outputs", "HDMI / DisplayPort")}${node(3, 700, 330, 180, 70, "NDI", "over the network")}
  ${node(4, 930, 330, 140, 70, "Receiver PCs")}
  ${scr(4, 1100, 46)}${scr(4, 1100, 100)}${scr(4, 1100, 316)}${scr(4, 1100, 370)}
  <text x="125" y="40" class="lab" data-st="1">SOURCES</text><text x="480" y="130" class="lab" data-st="2">MEDIA SERVER</text><text x="790" y="40" class="lab" data-st="3">OUTPUTS</text><text x="1137" y="26" class="lab" data-st="4">SCREENS</text>
</svg>`;

/* ---------- sections ---------- */
const hero = `
<section class="hero" id="top" aria-label="Introduction">
  <div class="hero-stage" aria-hidden="true">
    <img class="hero-fallback" src="media/hero-wall.jpg" alt="" width="1920" height="1080" fetchpriority="high">
    <canvas id="hero-gl"></canvas>
  </div>
  <div class="hero-scrim" aria-hidden="true"></div>
  <div class="wrap hero-inner">
    ${eyebrow("00", c.hero.eyebrow)}
    <h1 class="display hero-title">${c.hero.headline.map((l) => `<span class="line"><span class="line-in">${l}</span></span>`).join(" ")}</h1>
    <p class="lede">${esc(c.hero.sub)}</p>
    <div class="hero-cta" data-fade>
      ${btn(c.hero.primary, "#demo", "primary glow")}
      <button class="btn btn-ghost magnetic" type="button" data-open-video data-cursor="Play"><span class="btn-in"><svg viewBox="0 0 16 16" aria-hidden="true"><path d="M5 3.5v9l7-4.5z" fill="currentColor"/></svg>${esc(c.hero.secondary)}</span></button>
    </div>
    <ul class="chips" data-fade>${c.hero.chips.map((t) => `<li><svg viewBox="0 0 16 16" aria-hidden="true"><path d="M3 8.5l3 3 7-7" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/></svg>${esc(t)}</li>`).join("")}</ul>
    <p class="byline" data-fade>${c.hero.byline}</p>
  </div>
  <p class="ticker mono" aria-label="Demo readout for the animation on this page"><span class="tick-tag">DEMO</span>${c.hero.ticker.map((t) => `<span>${esc(t)}</span>`).join("")}<i class="live"></i></p>
</section>`;

const marquee = `
<section class="marquee-sec" aria-label="${esc(c.marquee.label)}">
  <p class="eyebrow mono center"><span class="idx">·</span>${esc(c.marquee.label)}</p>
  ${c.marquee.rows.map((row, i) => `<div class="marquee ${i % 2 ? "rev" : ""}"><ul class="marquee-track">${[0, 1].map((k) => row.map((t) => `<li class="badge mono"${k ? ' aria-hidden="true"' : ""}>${esc(t)}</li>`).join("")).join("")}</ul></div>`).join("")}
</section>`;

const whyVis = {
  box: `<div class="why-vis vis-box" aria-hidden="true"><div class="bx">${rep(60, () => "<i></i>")}</div></div>`,
  shape: `<div class="why-vis vis-shape" aria-hidden="true">${rep(6, () => "<i></i>")}</div>`,
  self: `<div class="why-vis vis-self" aria-hidden="true"><svg class="pwr" viewBox="0 0 48 48"><path d="M24 6v16" /><path d="M14 12a16 16 0 1 0 20 0"/></svg><div class="wall">${rep(6, () => "<i></i>")}</div></div>`,
};
const why = `
<section class="why" id="why" aria-label="${esc(c.why.eyebrow)}">
  <div class="why-pin">
    <p class="eyebrow mono why-eyebrow"><span class="idx">01</span>${esc(c.why.eyebrow)}</p>
    ${c.why.items.map((it, i) => `<article class="why-item" data-why="${i}">${whyVis[it.key]}<div class="why-copy"><p class="mono why-n">${pad(i + 1)} / ${pad(c.why.items.length)}</p><h2 class="display why-title">${it.title}</h2><p class="why-text">${esc(it.text)}</p></div></article>`).join("")}
  </div>
</section>`;

const features = `
<section class="features" id="features">
  <div class="feat-pin">
    <header class="wrap feat-head">
      <div>${eyebrow("02", c.features.eyebrow)}<h2 class="display h2" data-split>${esc(c.features.title)}</h2></div>
      <div class="feat-meta"><p class="sub" data-fade>${esc(c.features.sub)}</p><p class="feat-count mono" aria-hidden="true"><b>01</b> / ${pad(c.features.items.length)}</p></div>
    </header>
    <div class="feat-viewport"><ol class="feat-track">
      ${c.features.items.map((f, i) => `<li class="feat-card glass"><div class="feat-stage" aria-hidden="true">${stage[f.key]}</div><div class="feat-body"><span class="mono feat-idx">${pad(i + 1)}</span><h3>${esc(f.title)}</h3><p>${esc(f.text)}</p><ul class="ticks">${f.points.map((p) => `<li>${esc(p)}</li>`).join("")}</ul></div></li>`).join("")}
    </ol></div>
    <div class="wrap"><div class="feat-progress" aria-hidden="true"><i></i></div></div>
  </div>
</section>`;

const how = `
<section class="how sec" id="how">
  <div class="wrap">
    <header class="sec-head">${eyebrow("04", c.how.eyebrow)}<h2 class="display h2" data-split>${esc(c.how.title)}</h2><p class="sub" data-fade>${esc(c.how.sub)}</p></header>
    <div class="flow-wrap glass" tabindex="0" aria-label="Signal flow diagram, scrolls sideways on small screens">${diagram}</div>
    <ol class="steps">${c.how.steps.map((s, i) => `<li data-step="${i + 1}"><span class="mono">${pad(i + 1)}</span><p><b>${esc(s.title)}</b> ${esc(s.text)}</p></li>`).join("")}</ol>
  </div>
</section>`;

const control = `
<section class="control sec" id="control">
  <div class="wrap control-grid">
    <div class="control-copy">
      ${eyebrow("05", c.control.eyebrow)}<h2 class="display h2" data-split>${esc(c.control.title)}</h2><p class="sub" data-fade>${esc(c.control.sub)}</p>
      <ul class="ticks" data-fade>${c.control.points.map((p) => `<li>${esc(p)}</li>`).join("")}</ul>
      <div class="mini-wall glass" data-fade aria-hidden="true"><div class="mw-screens" data-preset="0"><i></i><i></i><i></i><i></i></div><p class="mono mw-label">${esc(c.control.wallLabel)} · <span>${esc(c.control.presetLabels[0])}</span></p></div>
    </div>
    <div class="term glass" data-fade>
      <div class="term-bar"><span class="dots" aria-hidden="true"><i></i><i></i><i></i></span>
        <div class="term-tabs" role="tablist" aria-label="Request examples">${c.control.tabs.map((t, i) => `<button role="tab" type="button" id="tab-${t.id}" aria-controls="term-panel" aria-selected="${i === 0}" tabindex="${i === 0 ? 0 : -1}" data-tab="${i}">${esc(t.label)}</button>`).join("")}</div>
        <button class="copy mono" type="button" aria-label="Copy the code">Copy</button></div>
      <div id="term-panel" role="tabpanel" aria-labelledby="tab-${c.control.tabs[0].id}" tabindex="0">
        <p class="term-example mono" hidden>Example · adapt to your system</p>
        <pre class="term-code"><code>${esc(c.control.tabs[0].code)}</code></pre>
        <pre class="term-resp"><code>${esc(c.control.response)}</code></pre>
      </div>
      <p class="term-foot">${esc(c.control.foot)}</p>
    </div>
  </div>
</section>`;

const famIcon = {
  mosaic: `<div class="fam-vis fam-mosaic" aria-hidden="true">${rep(6, () => "<i></i>")}</div>`,
  control: `<div class="fam-vis fam-control" aria-hidden="true"><b></b><b></b><b></b>${rep(5, () => "<i></i>")}</div>`,
};
const family = `
<section class="family sec" id="family">
  <div class="wrap">
    <header class="sec-head">${eyebrow("03", c.family.eyebrow)}<h2 class="display h2" data-split>${esc(c.family.title)}</h2><p class="sub" data-fade>${esc(c.family.sub)}</p></header>
    <div class="fam-grid" data-fade>
      ${c.family.products.map((p, i) => `<article class="fam-card glass fam-${p.key}-card">${famIcon[p.key]}<p class="mono fam-tag">${esc(p.tag)}</p><h3 class="display">${esc(p.name)}</h3><p>${esc(p.text)}</p><ul class="ticks">${p.points.map((t) => `<li>${esc(t)}</li>`).join("")}</ul><a class="link-arrow" href="${p.href}">${esc(p.link)}${arrow}</a></article>${i === 0 ? `<div class="fam-link mono" aria-label="${esc(c.family.link.label)}: Control reads ${esc(c.family.link.up)} from Mosaic and sends ${esc(c.family.link.down)}"><span class="fl-row fl-up" aria-hidden="true">${esc(c.family.link.up)}<i></i></span><b aria-hidden="true">${esc(c.family.link.label)}</b><span class="fl-row fl-down" aria-hidden="true"><i></i>${esc(c.family.link.down)}</span></div>` : ""}`).join("")}
    </div>
    <p class="fam-foot" data-fade>${esc(c.family.foot)}</p>
  </div>
</section>`;

const specs = `
<section class="specs sec" id="specs">
  <div class="wrap">
    <header class="sec-head">${eyebrow("06", c.specs.eyebrow)}<h2 class="display h2" data-split>${esc(c.specs.title)}</h2></header>
    <dl class="spec glass mono">${c.specs.rows.map(([k, v]) => `<div class="spec-row"><dt>${esc(k)}</dt><dd data-scramble>${esc(v)}</dd></div>`).join("")}</dl>
  </div>
</section>`;

// Mock wall per venue: [left, top, width, height, tilt] in % of a 16:9 box.
const UC_WALLS = {
  bar: [[30, 28, 20, 22], [50, 28, 20, 22], [30, 50, 20, 22], [50, 50, 20, 22], [7, 20, 17, 19, -28], [76, 20, 17, 19, 28], [13, 50, 9, 32], [78, 50, 9, 32]],
  worship: [[22, 22, 56, 46], [3, 30, 16, 30], [81, 30, 16, 30], [40, 74, 20, 17]],
  lobby: [[16, 12, 14, 62], [33, 24, 14, 62], [50, 12, 14, 62], [70, 22, 22, 26, -16], [72, 58, 17, 22, 12]],
  events: [0, 1, 2, 3, 4, 5, 6, 7].map((i) => [6 + 22.3 * (i % 4), i < 4 ? 20 : 52, 20, 28]),
};
const ucWall = (key) => UC_WALLS[key].map(([l, t, w, h, r = 0]) => `<i style="left:${l}%;top:${t}%;width:${w}%;height:${h}%;transform:rotate(${r}deg)"></i>`).join("");
const useCases = `
<section class="uses sec" id="uses">
  <div class="wrap">
    <header class="sec-head">${eyebrow("07", c.useCases.eyebrow)}<h2 class="display h2" data-split>${esc(c.useCases.title)}</h2></header>
    <div class="bento">${c.useCases.items.map((u, i) => `<article class="uc uc-${u.key}" tabindex="0" data-cursor="View"><div class="uc-bg" aria-hidden="true"></div><div class="uc-wall" aria-hidden="true">${ucWall(u.key)}</div><div class="uc-copy"><span class="mono">${pad(i + 1)}</span><h3>${esc(u.title)}</h3><p>${esc(u.text)}</p></div></article>`).join("")}</div>
  </div>
</section>`;

const proof = c.testimonials.length
  ? `
<section class="proof sec" id="proof"><div class="wrap">
  ${eyebrow("08", "In the wild")}
  ${c.testimonials.map((t) => `<figure class="quote glass">${t.photo ? `<img src="${esc(t.photo)}" alt="${esc(t.venue)}" loading="lazy">` : ""}<blockquote class="display">“${esc(t.quote)}”</blockquote><figcaption><b>${esc(t.name)}${t.role ? `, ${esc(t.role)}` : ""}</b><span>${esc(t.venue)}${t.city ? `, ${esc(t.city)}` : ""}</span></figcaption></figure>`).join("")}
</div></section>`
  : `
<section class="proof sec" id="proof"><div class="wrap">
  <div class="founding glass" data-fade><div>${eyebrow("08", c.founding.eyebrow)}<h2 class="display h3">${esc(c.founding.title)}</h2><p class="sub">${esc(c.founding.text)}</p></div>${btn(c.founding.cta, demoHref.replace(encodeURIComponent(c.site.demoSubject), encodeURIComponent("Bluvu founding venue program")), "ghost")}</div>
</div></section>`;

const pricing = `
<section class="pricing sec" id="pricing">
  <div class="wrap">
    <header class="sec-head center">${eyebrow("09", c.pricing.eyebrow)}<h2 class="display h2" data-split>${esc(c.pricing.title)}</h2><p class="sub" data-fade>${esc(c.pricing.sub)}</p></header>
    <div class="slider glass" data-fade>
      <label for="screens" class="mono">${esc(c.pricing.sliderLabel)}</label>
      <input id="screens" type="range" min="1" max="${c.pricing.tiers.at(-1).max}" value="12" step="1" data-cursor="Drag">
      <output for="screens" class="mono"><b id="screens-out">12</b> screens</output>
    </div>
    <div class="tiers" data-fade>${c.pricing.tiers.map((t) => `<article class="tier glass${t.badge ? " tier-hot" : ""}" data-tier="${t.id}" data-max="${t.max}">${t.badge ? `<span class="tier-badge mono">${esc(t.badge)}</span>` : ""}<h3>${esc(t.name)}</h3><p class="tier-blurb mono">${esc(t.blurb)}</p><p class="price"><span class="cur">$</span><span class="price-num" data-price="${t.price}">${t.price.toLocaleString("en-US")}</span><span class="per mono">/ yr</span></p><p class="tier-per">${esc(c.pricing.per)}</p><ul class="ticks">${t.points.map((p) => `<li>${esc(p)}</li>`).join("")}</ul><p class="tier-ctl mono"><span>${esc(c.pricing.controlLabel)}</span><b>$${t.control.toLocaleString("en-US")}</b> / yr</p>${btn("Book a demo", "#demo", t.badge ? "primary" : "ghost")}</article>`).join("")}</div>
    <p class="price-note" data-fade>${c.pricing.note}</p>
    <p class="hardware glass" data-fade><span>${esc(c.pricing.hardware.text)}</span><a class="link-arrow" href="${c.pricing.hardware.href}">${esc(c.pricing.hardware.link)}${arrow}</a></p>
  </div>
</section>`;

const faq = `
<section class="faq sec" id="faq">
  <div class="wrap faq-grid">
    <header class="sec-head">${eyebrow("10", c.faq.eyebrow)}<h2 class="display h2" data-split>${esc(c.faq.title)}</h2></header>
    <div class="faq-list">${c.faq.items.map(([q, a], i) => `<div class="faq-item"><h3><button type="button" id="faq-q${i}" aria-expanded="false" aria-controls="faq-a${i}"><span>${esc(q)}</span><i class="pm" aria-hidden="true"></i></button></h3><div class="faq-panel" id="faq-a${i}" role="region" aria-labelledby="faq-q${i}"><div class="faq-inner"><p>${a}</p></div></div></div>`).join("")}</div>
  </div>
</section>`;

const cta = `
<section class="finale" id="demo">
  <div class="finale-glow" aria-hidden="true"></div>
  <div class="wrap">
    <h2 class="finale-wall" aria-label="${esc(c.cta.words.join(" "))}">${c.cta.words.map((w, i) => `<span class="scr scr-${i}" aria-hidden="true"><span>${esc(w)}</span></span>`).join("")}</h2>
    <p class="sub center" data-fade>${esc(c.cta.text)}</p>
    <p class="center" data-fade>${btn(c.cta.button, demoHref, "primary glow pulse")}</p>
    <p class="note center mono" data-fade>${esc(c.cta.note)} · <a href="mailto:${c.site.email}">${c.site.email}</a></p>
  </div>
</section>`;

const footer = `
<footer class="footer" id="footer">
  <div class="wrap footer-cols">
    <div class="footer-brand"><a class="brand" href="#top" aria-label="Bluvu home">${logo()}<span class="brand-word">bluvu</span></a><p>Video wall and room control software.</p></div>
    ${c.footer.columns.map((col) => `<div><h3 class="mono">${esc(col.title)}</h3>${col.links ? `<ul>${col.links.map(([l, h]) => `<li><a href="${h}">${esc(l)}</a></li>`).join("")}</ul>` : ""}${col.text ? col.text.map((t) => `<p>${esc(t)}</p>`).join("") : ""}</div>`).join("")}
  </div>
  <div class="wordmark display" aria-hidden="true"><span class="wm-outline">${esc(c.footer.wordmark)}</span><span class="wm-fill">${esc(c.footer.wordmark)}</span></div>
  <p class="wrap legal">${esc(c.footer.legal)}</p>
</footer>`;

const data = {
  intro: c.site.intro, heroVideo: c.site.heroVideo,
  control: { tabs: c.control.tabs, response: c.control.response, presetLabels: c.control.presetLabels },
  tiers: c.pricing.tiers.map(({ id, price, max }) => ({ id, price, max })),
  video: c.hero.video,
};

const html = `<!doctype html>
<!-- Generated by src/build.mjs from src/content.mjs. Edit those, not this file. -->
<html lang="en" class="no-js">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>${esc(c.site.title)}</title>
  <meta name="description" content="${esc(c.site.description)}">
  <meta property="og:title" content="${esc(c.site.ogTitle)}">
  <meta property="og:description" content="${esc(c.site.ogDescription)}">
  <meta property="og:image" content="${c.site.ogImage}">
  <meta property="og:url" content="${c.site.url}">
  <link rel="canonical" href="${c.site.url}">
  <meta property="og:type" content="website">
  <meta name="twitter:card" content="summary_large_image">
  <meta name="theme-color" content="#05070b">
  <link rel="icon" href="media/favicon.svg" type="image/svg+xml">
  <link rel="icon" href="media/favicon-32.png" sizes="32x32" type="image/png">
  <link rel="apple-touch-icon" href="media/apple-touch-icon.png">
  <link rel="preconnect" href="https://api.fontshare.com" crossorigin>
  <link rel="preconnect" href="https://cdn.fontshare.com" crossorigin>
  ${["clash-display@500,600,700", "satoshi@400,500,700", "jet-brains-mono@400,500"].map((f) => `<link rel="stylesheet" href="${FONT(f)}" media="print" onload="this.media='all'">`).join("\n  ")}
  <noscript>${["clash-display@500,600,700", "satoshi@400,500,700", "jet-brains-mono@400,500"].map((f) => `<link rel="stylesheet" href="${FONT(f)}">`).join("")}</noscript>
  <link rel="stylesheet" href="css/home.css">
  <script>
    // Runs before paint: marks JS as on, and decides whether the page-load intro plays.
    (function () {
      var d = document.documentElement; d.classList.remove("no-js"); d.classList.add("js");
      var reduce = window.matchMedia && matchMedia("(prefers-reduced-motion: reduce)").matches;
      if (reduce) d.classList.add("reduce");
      var seen = false; try { seen = sessionStorage.getItem("bluvu-intro") === "1"; } catch (e) {}
      if (${c.site.intro ? "true" : "false"} && !reduce && !seen && !/[?&]nointro/.test(location.search)) d.classList.add("intro-on");
      // Safety net: if the scripts never start, show everything anyway.
      setTimeout(function () { if (!d.classList.contains("ready")) d.classList.add("show-all"); }, 4000);
    })();
  </script>
</head>
<body>
<svg width="0" height="0" style="position:absolute" aria-hidden="true"><symbol id="logo" viewBox="0 0 32 32"><g transform="skewY(-8) translate(0 3)"><rect class="lm lm1" x="4" y="2" width="9" height="12" rx="2" fill="#2f7bff"/><rect class="lm lm2" x="4" y="16" width="9" height="12" rx="2" fill="#5b9dff"/><rect class="lm lm3" x="15" y="16" width="13" height="12" rx="2" fill="#00d4ff"/></g></symbol></svg>
<a class="skip" href="#main">Skip to content</a>
<div class="grain" aria-hidden="true"></div>
<div id="intro" aria-hidden="true"><i></i></div>
<div class="cursor is-hidden" aria-hidden="true"><span></span></div>

<header class="nav" id="nav">
  <div class="nav-pill">
    <a class="brand" href="#top" aria-label="Bluvu home">${logo()}<span class="brand-word">bluvu</span></a>
    <nav class="nav-links" aria-label="Main"><i class="nav-ind" aria-hidden="true"></i>${c.nav.map((n) => `<a href="${n.href}">${esc(n.label)}</a>`).join("")}</nav>
    <a class="btn btn-primary btn-sm magnetic" href="#demo"><span class="btn-in">${esc(c.navCta)}</span></a>
    <button class="nav-toggle" type="button" aria-expanded="false" aria-controls="menu" aria-label="Menu"><span></span><span></span></button>
  </div>
</header>
<div class="menu" id="menu" hidden>
  <nav aria-label="Mobile">${c.nav.map((n, i) => `<a href="${n.href}"><span class="mono">${pad(i + 1)}</span>${esc(n.label)}</a>`).join("")}<a class="btn btn-primary" href="#demo"><span class="btn-in">${esc(c.navCta)}</span></a></nav>
</div>

<main id="main">
${hero}
${marquee}
${why}
${features}
${family}
${how}
${control}
${specs}
${useCases}
${proof}
${pricing}
${faq}
${cta}
</main>
${footer}

<dialog class="video-modal" id="video-modal" aria-label="Bluvu running on a wall">
  <button class="modal-close" type="button" aria-label="Close video">✕</button>
  <video controls playsinline muted loop preload="none"></video>
  <p class="mono">${esc(c.hero.video.caption)}</p>
</dialog>

<script type="application/json" id="bluvu-data">${JSON.stringify(data).replace(/</g, "\\u003c")}</script>
<script src="vendor/gsap.min.js" defer></script>
<script src="vendor/ScrollTrigger.min.js" defer></script>
<script src="vendor/SplitText.min.js" defer></script>
<script src="vendor/lenis.min.js" defer></script>
<script src="js/main.js" defer></script>
</body>
</html>
`;

writeFileSync(join(here, "..", "index.html"), html);
console.log("index.html written:", (html.length / 1024).toFixed(1), "KB");
