// HERO WALL (WebGL, Three.js). Loaded on demand by main.js.
// One picture ("the canvas") is drawn by a shader. Twelve screens each show their own slice of
// it, so they are in step by construction. `shatter` 0 = one seamless canvas, 1 = twelve
// separate screens hung in 3D.
import * as THREE from "../vendor/three.module.min.js";

// ---- TWEAK HERE --------------------------------------------------------------------------
const CW = 16, CH = 6.75;               // canvas size in world units
// r: the slice [x, y, w, h] in canvas units (origin top-left)
// p: where the screen hangs once the wall is apart   q: its tilt there, degrees [x, y, z]
const TILES = [
  { r: [0, 0, 4, 2.25],     p: [-8.3, 4.2, -1.2],  q: [8, 24, 14] },
  { r: [4, 0, 4, 2.25],     p: [-2.8, 4.9, -2.0],  q: [14, 6, -4] },
  { r: [8, 0, 4, 2.25],     p: [2.8, 4.9, -2.0],   q: [14, -6, 4] },
  { r: [12, 0, 4, 2.25],    p: [8.3, 4.2, -1.2],   q: [8, -24, -14] },
  { r: [0, 2.25, 2, 4.5],   p: [-9.8, -1.3, 0.6],  q: [0, 34, 6] },
  { r: [2, 2.25, 2, 4.5],   p: [-6.7, -1.6, -0.4], q: [0, 22, -5] },
  { r: [4, 2.25, 4, 2.25],  p: [-2.06, 0.86, 1.0], q: [0, 0, 0] },
  { r: [8, 2.25, 4, 2.25],  p: [2.06, 0.86, 1.0],  q: [0, 0, 0] },
  { r: [4, 4.5, 4, 2.25],   p: [-2.06, -1.46, 1.0], q: [0, 0, 0] },
  { r: [8, 4.5, 4, 2.25],   p: [2.06, -1.46, 1.0],  q: [0, 0, 0] },
  { r: [12, 2.25, 2, 4.5],  p: [6.7, -1.6, -0.4],  q: [0, -22, 5] },
  { r: [14, 2.25, 2, 4.5],  p: [9.8, -1.3, 0.6],   q: [0, -34, -6] },
];
const ORDER = [5, 2, 3, 6, 8, 10, 0, 1, 7, 4, 11, 9]; // which screens leave first
const SERVER = new THREE.Vector3(0, -5.6, 2.2);       // where the NDI lines start
const ORBIT = { y: 6, x: 4 };                         // mouse orbit, degrees
const WALL = { w: 23, h: 12 };                        // rough size of the wall when apart (for framing)
// The picture that runs across every screen: big letters that travel along the whole wall, with
// streaks of light racing past them. They pass from screen to screen, joined or apart. text "" = colour only.
const ART = { text: "bluvu", font: '600 100px "Clash Display", "Satoshi", system-ui, sans-serif',
  band: [0.18, 0.82],   // top and bottom of the letters, as a share of the wall's height
  period: 1.5,          // wall widths from one logo to the next
  lead: 1.6,            // seconds after load at which the logo sits in the middle of the wall
  speed: 0.1 };         // wall widths per second
// The picture is mapped by where each screen hangs, the way Bluvu maps a real wall: a screen shows
// the part of the picture that is behind it, so lines stay straight across tilted and spread-out
// screens. APART is the picture's rectangle once the wall is apart: [centre x, centre y, width].
const APART = [0, 1.0, 23.6];
const SEAM = 0.022;                                   // thin bezel while the wall is still together, so it reads as 12 screens
// ------------------------------------------------------------------------------------------

const VERT = `varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }`;

// The picture on the wall. Swap `canvasColor` for anything you like; `p` is 0..1 across the canvas.
const TILE_VERT = `uniform mat4 uLocal; varying vec2 vUv; varying vec2 vWall;
void main(){ vUv = uv; vWall = (uLocal * vec4(position, 1.0)).xy; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }`;
const FRAG = `
precision highp float;
varying vec2 vUv; varying vec2 vWall;
uniform vec4 uRect, uCanvas; uniform vec2 uSize; uniform float uTime, uApart, uUseVideo, uVScale, uUseArt, uSeam, uArtSpeed, uArtPeriod, uArtLead; uniform vec2 uBand; uniform sampler2D uVideo, uArt;
vec3 canvasColor(vec2 p){
  vec2 q = vec2(p.x * 2.37, p.y); float t = uTime * 0.18;
  float n = (sin(q.x*3.0 + t*2.0) + sin(q.y*4.0 - t*1.6 + sin(q.x*2.0 + t)) + sin((q.x+q.y)*2.5 + t*1.3)) / 3.0 * 0.5 + 0.5;
  vec3 col = mix(vec3(0.02,0.05,0.14), vec3(0.18,0.48,1.0), smoothstep(0.2,0.7,n));
  col = mix(col, vec3(0.0,0.83,1.0), smoothstep(0.62,0.95,n) * 0.8);
  col = mix(col, vec3(0.49,0.36,1.0), smoothstep(0.0,0.35, sin(q.x*1.7 - t*1.1 + q.y*2.0)*0.5+0.5) * 0.35);
  float sweep = exp(-pow((p.x - fract(uTime*0.11)*1.3 + 0.15) * 9.0, 2.0));   // light sweep crossing every screen
  col += vec3(0.5,0.8,1.0) * sweep * 0.55;
  vec2 g = abs(fract(q * 8.0) - 0.5); col += smoothstep(0.485,0.5,max(g.x,g.y)) * 0.05;   // faint grid
  for (int i = 0; i < 4; i++) {                                               // streaks of light racing along the wall
    float fi = float(i), y = 0.1 + 0.27 * fi + 0.04 * sin(fi * 5.1), sp = 0.16 + 0.05 * fi;
    float d = fract(uTime * sp + fi * 0.37) * 1.5 - 0.25 - p.x;                // distance behind the head
    float tail = d > 0.0 ? exp(-d * 9.0) : exp(d * 140.0);
    col += vec3(0.45,0.85,1.0) * tail * exp(-pow((p.y - y) * 120.0, 2.0)) * 0.9;
  }
  if (uUseArt > 0.5) {                                                         // the letters, travelling left to right
    float by = (p.y - uBand.x) / (uBand.y - uBand.x);
    float a = by > 0.0 && by < 1.0 ? texture2D(uArt, vec2((p.x - 0.5 - (uTime - uArtLead) * uArtSpeed) / uArtPeriod + 0.44, 1.0 - by)).r : 0.0;
    col = mix(col * 0.6, vec3(0.95,0.98,1.0) + vec3(0.2,0.3,0.4) * sweep, a);
  }
  return col;
}
void main(){
  vec2 c = vec2((vWall.x - uCanvas.x) / uCanvas.z + 0.5, 0.5 - (vWall.y - uCanvas.y) / uCanvas.w);   // where this pixel hangs on the wall
  vec3 col = uUseVideo > 0.5 ? texture2D(uVideo, vec2(c.x, 0.5 + (0.5 - c.y) * uVScale)).rgb : canvasColor(c);
  vec2 px = vUv * uSize; vec2 e = min(px, uSize - px); float edge = min(e.x, e.y);
  float bw = uSeam + (0.07 - uSeam) * uApart;                                 // bezel grows as the wall comes apart
  vec3 bezel = vec3(0.03,0.04,0.06) + vec3(0.22) * smoothstep(0.014, 0.0, edge) * uApart;
  col = mix(bezel, col, smoothstep(bw, bw + 0.015, edge));
  col += 0.07 * uApart * smoothstep(0.2,1.0,vUv.y) * smoothstep(1.0,0.0,abs(vUv.x - vUv.y*0.6 - 0.2) * 3.0);  // glass reflection
  gl_FragColor = vec4(col, 1.0);
}`;

const LINE_VERT = `attribute float t; varying float vT; void main(){ vT = t; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }`;
const LINE_FRAG = `precision highp float; varying float vT; uniform float uTime, uApart, uPhase;
void main(){ float d = abs(fract(uTime*0.45 + uPhase) - vT); float pulse = smoothstep(0.07, 0.0, d);
  gl_FragColor = vec4(mix(vec3(0.18,0.48,1.0), vec3(0.0,0.83,1.0), pulse), (0.10 + pulse*0.9) * uApart); }`;

export function initHero({ canvas, section, reduce = false, video = "", onReady = () => {} }) {
  let renderer;
  try { renderer = new THREE.WebGLRenderer({ canvas, antialias: true, alpha: true, powerPreference: "high-performance" }); }
  catch (e) { return null; }
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
  renderer.setClearColor(0x000000, 0);

  const scene = new THREE.Scene();
  const camera = new THREE.PerspectiveCamera(32, 1, 0.1, 200);
  const rig = new THREE.Group(), wall = new THREE.Group();
  rig.add(wall); scene.add(rig);

  const shared = { uTime: { value: 0 }, uApart: { value: 0 }, uUseVideo: { value: 0 }, uVideo: { value: null }, uVScale: { value: CH / 9 },
    uUseArt: { value: 0 }, uArt: { value: null }, uSeam: { value: SEAM },
    uArtSpeed: { value: ART.speed }, uCanvas: { value: new THREE.Vector4(0, 0, CW, CH) }, uArtPeriod: { value: ART.period }, uArtLead: { value: ART.lead }, uBand: { value: new THREE.Vector2(...ART.band) } };
  let redraw = () => {};
  if (ART.text) {
    // One strip holding the logo once, `period` walls wide; the shader repeats it and slides it along.
    const bandH = (ART.band[1] - ART.band[0]) * CH, cv = document.createElement("canvas"); cv.width = 4096; cv.height = Math.round(4096 * bandH / (CW * ART.period));
    const tex = new THREE.CanvasTexture(cv); tex.colorSpace = THREE.NoColorSpace; tex.wrapS = THREE.RepeatWrapping; tex.anisotropy = 8;
    const draw = () => {
      const g = cv.getContext("2d"); g.fillStyle = "#000"; g.fillRect(0, 0, cv.width, cv.height); g.fillStyle = "#fff"; g.textAlign = "center"; g.textBaseline = "alphabetic";
      g.font = ART.font; const m0 = g.measureText(ART.text);   // as tall as the band allows, unless that makes it too wide
      const size = Math.min(100 * (cv.height * 0.98) / (m0.actualBoundingBoxAscent + m0.actualBoundingBoxDescent), 100 * (cv.width * 0.8) / m0.width);
      g.font = ART.font.replace("100px", size + "px"); const m = g.measureText(ART.text);
      g.fillText(ART.text, cv.width * 0.44, (cv.height - (m.actualBoundingBoxAscent + m.actualBoundingBoxDescent)) / 2 + m.actualBoundingBoxAscent);
      g.beginPath(); g.arc(cv.width * 0.93, cv.height / 2, cv.height * 0.07, 0, Math.PI * 2); g.fill();   // a dot between repeats
      tex.needsUpdate = true; shared.uArt.value = tex; shared.uUseArt.value = 1; redraw();
    };
    draw(); if (document.fonts && document.fonts.load) document.fonts.load(ART.font).then(draw, () => {});
  }
  if (video) {
    const v = document.createElement("video");
    Object.assign(v, { src: video, muted: true, loop: true, playsInline: true, crossOrigin: "anonymous" });
    v.play().then(() => { shared.uVideo.value = new THREE.VideoTexture(v); shared.uUseVideo.value = 1; }).catch(() => {});
  }

  // --- screens ---
  const tiles = TILES.map((t, i) => {
    const [x, y, w, h] = t.r;
    const mat = new THREE.ShaderMaterial({ vertexShader: TILE_VERT, fragmentShader: FRAG,
      uniforms: { ...shared, uLocal: { value: new THREE.Matrix4() }, uRect: { value: new THREE.Vector4(x / CW, y / CH, w / CW, h / CH) }, uSize: { value: new THREE.Vector2(w, h) } } });
    const mesh = new THREE.Mesh(new THREE.PlaneGeometry(w, h), mat);
    const home = new THREE.Vector3(x + w / 2 - CW / 2, CH / 2 - (y + h / 2), 0);
    const away = new THREE.Vector3(...t.p);
    const tilt = new THREE.Quaternion().setFromEuler(new THREE.Euler(...t.q.map(THREE.MathUtils.degToRad)));
    mat.uniforms.uLocal.value = mesh.matrix;   // the screen's own place on the wall, kept current by three
    wall.add(mesh);
    return { mesh, home, away, tilt, delay: ORDER.indexOf(i) * 0.035 };
  });

  // --- NDI lines from the server to each screen, with a pulse travelling along them ---
  const lines = new THREE.Group(); wall.add(lines);
  const lineMats = tiles.map((t, i) => {
    const mid = SERVER.clone().lerp(t.away, 0.5).add(new THREE.Vector3(0, -1.2, 2.2));
    const pts = new THREE.QuadraticBezierCurve3(SERVER, mid, t.away.clone().add(new THREE.Vector3(0, 0, -0.05))).getPoints(40);
    const geo = new THREE.BufferGeometry().setFromPoints(pts);
    geo.setAttribute("t", new THREE.Float32BufferAttribute(pts.map((_, k) => k / 40), 1));
    const mat = new THREE.ShaderMaterial({ vertexShader: LINE_VERT, fragmentShader: LINE_FRAG, transparent: true, depthWrite: false, blending: THREE.AdditiveBlending,
      uniforms: { uTime: shared.uTime, uApart: { value: 0 }, uPhase: { value: i * 0.37 } } });
    lines.add(new THREE.Line(geo, mat));
    return mat;
  });
  // --- the media server: a small glowing box ---
  const boxMat = new THREE.LineBasicMaterial({ color: 0x00d4ff, transparent: true, opacity: 0 });
  const box = new THREE.LineSegments(new THREE.EdgesGeometry(new THREE.BoxGeometry(2.4, 0.55, 1.3)), boxMat);
  box.position.copy(SERVER); wall.add(box);
  // --- soft blue bloom behind the wall ---
  const glow = new THREE.Mesh(new THREE.PlaneGeometry(46, 26), new THREE.ShaderMaterial({ transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, vertexShader: VERT,
    fragmentShader: `precision highp float; varying vec2 vUv; void main(){ float d = length((vUv - 0.5) * vec2(1.0, 1.25)); float a = smoothstep(0.5,0.0,d); gl_FragColor = vec4(0.18,0.42,1.0, a*a*a * 0.6); }` }));
  glow.position.z = -5; wall.add(glow);

  // --- state ---
  const s = { shatter: 0, scroll: 0, mx: 0, my: 0, rx: 0, ry: 0, running: false, visible: true, raf: 0, t0: performance.now() };
  const ease = (x) => (x < 0.5 ? 8 * x * x * x * x : 1 - Math.pow(-2 * x + 2, 4) / 2); // power4.inOut
  const qId = new THREE.Quaternion();

  function layout() {
    const w = section.clientWidth, h = section.clientHeight; if (!w || !h) return;
    renderer.setSize(w, h, false); camera.aspect = w / h;
    const wide = w >= 900, tan = Math.tan(THREE.MathUtils.degToRad(camera.fov / 2));
    const fw = wide ? 0.5 : 0.98, fh = wide ? 0.74 : 0.33;       // share of the view the wall may fill
    const z = Math.max(WALL.w / (fw * 2 * tan * camera.aspect), WALL.h / (fh * 2 * tan));
    camera.position.set(0, 0, z); camera.updateProjectionMatrix();
    const visH = 2 * tan * z, visW = visH * camera.aspect;
    rig.position.set(wide ? visW * (0.5 - fw / 2 - 0.02) : 0, wide ? 0.4 : visH * 0.25, 0); // wall sits right on desktop, top on phones
  }

  function frame() {
    const time = (performance.now() - s.t0) / 1000;
    shared.uTime.value = reduce ? 4 : time;
    shared.uApart.value = s.shatter;
    const g = ease(Math.min(1, s.shatter * 1.25)), cw = CW + (APART[2] - CW) * g;       // the picture spreads out with the screens
    shared.uCanvas.value.set(APART[0] * g, APART[1] * g, cw, cw * CH / CW);
    for (const t of tiles) {
      const k = ease(Math.min(1, Math.max(0, s.shatter * 1.4 - t.delay)));
      t.mesh.position.lerpVectors(t.home, t.away, k);
      if (!reduce) t.mesh.position.y += Math.sin(time * 0.6 + t.delay * 40) * 0.07 * k;   // idle float
      t.mesh.quaternion.slerpQuaternions(qId, t.tilt, k);
    }
    const a = Math.pow(s.shatter, 3);
    for (const m of lineMats) m.uniforms.uApart.value = a;
    boxMat.opacity = a * 0.9;
    s.ry += (s.mx * THREE.MathUtils.degToRad(ORBIT.y) - s.ry) * 0.05;                     // mouse orbit, eased
    s.rx += (-s.my * THREE.MathUtils.degToRad(ORBIT.x) - s.rx) * 0.05;
    wall.scale.setScalar(1 + 0.3 * (1 - ease(Math.min(1, s.shatter * 1.25))));          // the joined wall fills the space, then gives room
    wall.rotation.set(s.rx + s.scroll * 0.28, s.ry, 0);
    wall.position.z = -s.scroll * 9;                                                      // drifts away as you scroll on
    wall.position.y = s.scroll * 2.5;
    renderer.render(scene, camera);
  }
  function loop() { if (!s.running) return; frame(); s.raf = requestAnimationFrame(loop); }
  function update() { // run only while on screen and the tab is visible; reduced motion draws single frames
    const should = s.visible && !document.hidden && !reduce;
    if (should && !s.running) { s.running = true; loop(); }
    if (!should) { s.running = false; cancelAnimationFrame(s.raf); if (reduce) frame(); }
  }

  const ro = new ResizeObserver(() => { layout(); if (!s.running) frame(); }); ro.observe(section);
  const io = new IntersectionObserver(([e]) => { s.visible = e.isIntersecting; update(); }); io.observe(section);
  const onVis = () => update(); document.addEventListener("visibilitychange", onVis);
  const onMove = (e) => { s.mx = (e.clientX / innerWidth) * 2 - 1; s.my = (e.clientY / innerHeight) * 2 - 1; };
  if (!reduce) window.addEventListener("pointermove", onMove, { passive: true });
  canvas.addEventListener("webglcontextlost", (e) => { e.preventDefault(); section.classList.remove("gl-on"); });

  redraw = () => { if (!s.running) frame(); };
  layout(); frame(); update(); onReady();
  return {
    setShatter(v) { s.shatter = v; if (!s.running) frame(); },
    setScroll(v) { s.scroll = v; if (!s.running) frame(); },
    destroy() { s.running = false; cancelAnimationFrame(s.raf); ro.disconnect(); io.disconnect(); document.removeEventListener("visibilitychange", onVis); window.removeEventListener("pointermove", onMove); renderer.dispose(); },
  };
}
