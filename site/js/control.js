// Bluvu Control page: mobile menu and fade-in on scroll. No libraries.
// The tap-to-wall animation is pure CSS (css/control.css) and needs none of this.
(function () {
  "use strict";
  var reduce = window.matchMedia("(prefers-reduced-motion: reduce)").matches;

  /* ---------- NAV: mobile menu, growing out of its button ---------- */
  var toggle = document.querySelector(".nav-toggle");
  var menu = document.getElementById("menu");
  function isOpen() { return toggle.getAttribute("aria-expanded") === "true"; }
  function setMenu(open) {
    var r = toggle.getBoundingClientRect();
    menu.style.setProperty("--ox", r.left + r.width / 2 + "px"); menu.style.setProperty("--oy", r.top + r.height / 2 + "px");
    menu.classList.remove("is-opening", "is-closing");
    if (open || reduce) menu.hidden = !open;
    if (!reduce) {
      menu.classList.add(open ? "is-opening" : "is-closing");
      if (!open) menu.addEventListener("animationend", function () { if (!isOpen()) menu.hidden = true; menu.classList.remove("is-closing"); }, { once: true });
    }
    toggle.setAttribute("aria-expanded", open ? "true" : "false");
    document.documentElement.style.overflow = open ? "hidden" : "";
  }
  toggle.addEventListener("click", function () { setMenu(!isOpen()); });
  menu.addEventListener("click", function (e) { if (e.target.closest("a")) setMenu(false); });
  document.addEventListener("keydown", function (e) { if (e.key === "Escape" && isOpen()) { setMenu(false); toggle.focus(); } });

  /* ---------- CLIPS: play while in view, never with reduced motion ---------- */
  var vids = document.querySelectorAll("video[data-autoplay]");
  if (!reduce && "IntersectionObserver" in window) {
    var vio = new IntersectionObserver(function (entries) {
      entries.forEach(function (e) { if (e.isIntersecting) { var pr = e.target.play(); if (pr && pr.catch) pr.catch(function () {}); } else e.target.pause(); });
    }, { threshold: 0.35 });
    vids.forEach(function (v) { vio.observe(v); });
  }

  /* ---------- REVEAL: sections fade up as they come into view ---------- */
  var items = document.querySelectorAll("[data-reveal]");
  if (reduce || !("IntersectionObserver" in window)) { items.forEach(function (el) { el.classList.add("in"); }); return; }
  var io = new IntersectionObserver(function (entries) {
    entries.forEach(function (e) { if (e.isIntersecting) { e.target.classList.add("in"); io.unobserve(e.target); } });
  }, { rootMargin: "0px 0px -8% 0px" });
  items.forEach(function (el) { io.observe(el); });
})();
