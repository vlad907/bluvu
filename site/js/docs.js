// Bluvu docs page: mobile menu, contents highlighting and filter, copy buttons. No libraries.
(function () {
  "use strict";

  /* ---------- NAV: mobile menu ---------- */
  var toggle = document.querySelector(".nav-toggle");
  var menu = document.getElementById("menu");
  var reduce = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  // The overlay grows out of the menu button and shrinks back into it.
  function setMenu(open) {
    var r = toggle.getBoundingClientRect();
    menu.style.setProperty("--ox", r.left + r.width / 2 + "px"); menu.style.setProperty("--oy", r.top + r.height / 2 + "px");
    menu.classList.remove("is-opening", "is-closing");
    if (open || reduce) menu.hidden = !open;
    if (!reduce) {
      menu.classList.add(open ? "is-opening" : "is-closing");
      if (!open) menu.addEventListener("animationend", function () { if (toggle.getAttribute("aria-expanded") !== "true") menu.hidden = true; menu.classList.remove("is-closing"); }, { once: true });
    }
    toggle.setAttribute("aria-expanded", open ? "true" : "false");
    document.documentElement.style.overflow = open ? "hidden" : "";
  }
  function isOpen() { return toggle.getAttribute("aria-expanded") === "true"; }
  toggle.addEventListener("click", function () { setMenu(!isOpen()); });
  menu.addEventListener("click", function (e) { if (e.target.closest("a")) setMenu(false); });
  document.addEventListener("keydown", function (e) { if (e.key === "Escape" && isOpen()) { setMenu(false); toggle.focus(); } });

  /* ---------- CONTENTS: folded on small screens, highlights the section being read ---------- */
  var box = document.querySelector(".toc-box");
  var small = window.matchMedia("(max-width: 960px)");
  function fold() { box.open = !small.matches; }
  fold();
  if (small.addEventListener) small.addEventListener("change", fold);

  var links = Array.prototype.slice.call(document.querySelectorAll(".toc-list a"));
  var byId = {};
  links.forEach(function (a) { byId[a.getAttribute("href").slice(1)] = a; });
  box.addEventListener("click", function (e) { if (e.target.closest(".toc-list a") && small.matches) box.open = false; });

  var sections = Array.prototype.slice.call(document.querySelectorAll(".doc"));
  function spy() {
    var line = 140, current = sections[0];
    for (var i = 0; i < sections.length; i++) {
      if (sections[i].getBoundingClientRect().top <= line) current = sections[i]; else break;
    }
    links.forEach(function (a) {
      var on = a === byId[current.id];
      a.classList.toggle("is-active", on);
      if (on) a.setAttribute("aria-current", "location"); else a.removeAttribute("aria-current");
    });
  }
  var queued = false;
  window.addEventListener("scroll", function () {
    if (queued) return; queued = true;
    requestAnimationFrame(function () { queued = false; spy(); });
  }, { passive: true });
  spy();

  /* ---------- FILTER: keeps the contents entries whose section mentions the words typed ---------- */
  var filter = document.getElementById("toc-filter");
  var text = {};
  sections.forEach(function (s) { text[s.id] = s.textContent.toLowerCase(); });
  filter.addEventListener("input", function () {
    var words = filter.value.toLowerCase().split(/\s+/).filter(Boolean);
    links.forEach(function (a) {
      var t = text[a.getAttribute("href").slice(1)] || "";
      a.parentNode.hidden = !words.every(function (w) { return t.indexOf(w) !== -1; });
    });
    document.querySelectorAll(".toc-list > li").forEach(function (g) {
      g.hidden = !g.querySelector("ul li:not([hidden])");
    });
  });

  // "/" jumps to the filter, which opens out from a small pill.
  document.addEventListener("keydown", function (e) {
    if (e.key !== "/" || e.metaKey || e.ctrlKey || e.altKey || /^(INPUT|TEXTAREA|SELECT)$/.test(document.activeElement.tagName)) return;
    e.preventDefault(); var box = document.querySelector(".toc-box"); if (box) box.open = true; filter.focus();
  });

  /* ---------- CODE: copy buttons ---------- */
  document.querySelectorAll(".code .copy").forEach(function (b) {
    b.addEventListener("click", function () {
      var code = b.closest(".code").querySelector("code").textContent;
      // The button fills while the text is copied, then confirms.
      if (!navigator.clipboard || !navigator.clipboard.writeText || b.classList.contains("busy")) return;
      var wait = new Promise(function (r) { setTimeout(r, reduce ? 0 : 420); });
      b.classList.add("busy");
      Promise.all([navigator.clipboard.writeText(code), wait]).then(function () {
        b.textContent = "Copied ✓"; b.classList.remove("busy"); b.classList.add("done");
        setTimeout(function () { b.textContent = "Copy"; b.classList.remove("done"); }, 1600);
      }, function () { b.classList.remove("busy"); });
    });
  });
})();

/* clips play while on screen, unless the visitor asked for less motion */
(function () {
  var vids = document.querySelectorAll("video[data-autoplay]");
  if (!vids.length || !("IntersectionObserver" in window)) return;
  if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) return;
  var io = new IntersectionObserver(function (entries) {
    entries.forEach(function (e) {
      if (e.isIntersecting) { var p = e.target.play(); if (p && p.catch) p.catch(function () {}); }
      else e.target.pause();
    });
  }, { threshold: 0.5 });
  vids.forEach(function (v) { io.observe(v); });
})();
