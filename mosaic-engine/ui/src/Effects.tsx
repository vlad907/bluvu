import { useEffect, useMemo, useRef, useState } from "react";
import { api, type EffectInfo, type EffectLook, type EffectList } from "./api";

// Draws the animated backgrounds in the browser with the same code the media server runs, all on
// one hidden canvas whose picture is copied to each preview.
class EffectPainter {
  private canvas = document.createElement("canvas");
  private gl: WebGL2RenderingContext | null;
  private programs = new Map<string, WebGLProgram | null>();
  constructor(private list: EffectList) {
    this.gl = this.canvas.getContext("webgl2", { preserveDrawingBuffer: true, powerPreference: "low-power" });
  }
  private program(fx: EffectInfo): WebGLProgram | null {
    const known = this.programs.get(fx.id);
    if (known !== undefined) return known;
    const gl = this.gl!;
    const part = (type: number, text: string) => {
      const s = gl.createShader(type)!;
      gl.shaderSource(s, text);
      gl.compileShader(s);
      return s;
    };
    const p = gl.createProgram()!;
    gl.attachShader(p, part(gl.VERTEX_SHADER, "#version 300 es\nvoid main() { vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }"));
    gl.attachShader(p, part(gl.FRAGMENT_SHADER, this.list.prelude + fx.code + this.list.entry));
    gl.linkProgram(p);
    const ok = gl.getProgramParameter(p, gl.LINK_STATUS) ? p : null;
    this.programs.set(fx.id, ok);
    return ok;
  }
  // False if this browser can't draw it.
  paint(fx: EffectInfo, to: HTMLCanvasElement, time: number, colors: string[], brightness: number): boolean {
    const gl = this.gl;
    const p = gl && this.program(fx);
    const out = to.getContext("2d");
    if (!gl || !p || !out) return false;
    if (this.canvas.width !== to.width || this.canvas.height !== to.height) (this.canvas.width = to.width), (this.canvas.height = to.height);
    gl.viewport(0, 0, to.width, to.height);
    gl.useProgram(p);
    const at = (name: string) => gl.getUniformLocation(p, name);
    gl.uniform2f(at("uRes"), to.width, to.height);
    gl.uniform1f(at("uTime"), time);
    gl.uniform1f(at("uBrightness"), brightness);
    gl.uniform1f(at("uAlpha"), 1);
    ["uA", "uB", "uC"].forEach((n, i) => {
      const v = parseInt((colors[i] ?? "#ffffff").slice(1), 16);
      gl.uniform3f(at(n), (v >> 16) / 255, ((v >> 8) & 255) / 255, (v & 255) / 255);
    });
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    out.drawImage(this.canvas, 0, 0);
    return true;
  }
  close() {
    this.gl?.getExtension("WEBGL_lose_context")?.loseContext();
  }
}

// One effect's picture: still, and moving while it's pointed at or in use (the editor may be open
// on the media server itself, whose GPU has better things to do).
function Preview({ painter, fx, look, moving }: { painter: EffectPainter; fx: EffectInfo; look: EffectLook; moving: boolean }) {
  const ref = useRef<HTMLCanvasElement>(null);
  const clock = useRef(14);
  const colors = look.colors.length === 3 ? look.colors : fx.colors;
  useEffect(() => {
    const c = ref.current;
    if (!c) return;
    let last = performance.now();
    const draw = () => {
      const now = performance.now();
      if (moving) clock.current += Math.min(0.25, (now - last) / 1000) * look.speed;
      last = now;
      painter.paint(fx, c, clock.current, colors, look.brightness);
    };
    const first = window.setTimeout(draw, 0);
    const t = moving ? window.setInterval(draw, 50) : 0;
    return () => (window.clearTimeout(first), window.clearInterval(t));
  }, [painter, fx, moving, look.speed, look.brightness, colors.join()]);
  return <canvas ref={ref} width={208} height={92} />;
}

const plainLook = (id: string): EffectLook => ({ id, colors: [], speed: 1, brightness: 1, cycle: [], everyMinutes: 5 });

// Settings, Background: pick an animated background, its colours, speed and brightness, or let
// several take turns. `value` is what plays now (undefined = something else, or nothing).
export function EffectPicker({ value, onChange }: { value?: EffectLook; onChange: (look: EffectLook) => void }) {
  const [list, setList] = useState<EffectList | null>(null);
  const [hover, setHover] = useState("");
  // Sliders and colours answer at once and are sent when they rest.
  const [draft, setDraft] = useState<EffectLook | null>(null);
  const timer = useRef(0);
  useEffect(() => {
    api.effects().then(setList).catch(() => {});
    return () => window.clearTimeout(timer.current);
  }, []);
  const painter = useMemo(() => (list ? new EffectPainter(list) : null), [list]);
  useEffect(() => () => painter?.close(), [painter]);
  const sent = JSON.stringify(value ?? null);
  useEffect(() => setDraft(null), [sent]);
  if (!list || !painter) return null; // an older media server has none
  const look = draft ?? value;
  const turns = !!look && look.cycle.length > 1;
  const chosen = list.effects.find((e) => e.id === look?.id);
  const change = (patch: Partial<EffectLook>) => {
    if (!look) return;
    const next = { ...look, ...patch };
    setDraft(next);
    window.clearTimeout(timer.current);
    timer.current = window.setTimeout(() => onChange(next), 300);
  };
  const pick = (fx: EffectInfo) => {
    if (!look) return onChange(plainLook(fx.id));
    if (!turns) return onChange({ ...look, id: fx.id, colors: [] }); // each has colours of its own
    const cycle = look.cycle.includes(fx.id) ? look.cycle.filter((x) => x !== fx.id) : [...look.cycle, fx.id];
    if (cycle.length > 1) onChange({ ...look, id: cycle.includes(look.id) ? look.id : cycle[0], cycle });
  };
  const own = look && look.colors.length === 3 ? look.colors : (chosen?.colors ?? []);
  return (
    <div className="effects">
      <h3>Animated backgrounds</h3>
      <small className="muted">Drawn by the media server itself: no video file, no stream. Good when there is nothing better to show.</small>
      <div className="effect-grid">
        {list.effects.map((fx) => {
          const on = turns ? look.cycle.includes(fx.id) : look?.id === fx.id;
          return (
            <button key={fx.id} className={`effect ${on ? "on" : ""}`} title={fx.about} aria-pressed={on} onClick={() => pick(fx)} onMouseEnter={() => setHover(fx.id)} onMouseLeave={() => setHover("")}>
              <Preview painter={painter} fx={fx} look={on && look ? look : plainLook(fx.id)} moving={hover === fx.id || (on && !turns)} />
              <span>{fx.name}</span>
            </button>
          );
        })}
      </div>
      {look && (
        <>
          <label className="toggle">
            <input
              type="checkbox"
              checked={turns}
              onChange={(e) => onChange(e.target.checked ? { ...look, colors: [], cycle: list.effects.map((x) => x.id) } : { ...look, cycle: [] })}
            />
            Take turns (click the ones to include)
          </label>
          {turns && (
            <label className="field wide">
              <span>Change every</span>
              <select value={look.everyMinutes} onChange={(e) => onChange({ ...look, everyMinutes: +e.target.value })}>
                {[...new Set([1, 2, 5, 10, 15, 30, 60, look.everyMinutes])].sort((a, b) => a - b).map((m) => (
                  <option key={m} value={m}>
                    {m} minute{m === 1 ? "" : "s"}
                  </option>
                ))}
              </select>
            </label>
          )}
          {!turns && chosen && (
            <div className="effect-colors">
              <span>Colours</span>
              {own.map((c, i) => (
                <input key={i} type="color" aria-label={`Colour ${i + 1}`} value={c} onChange={(e) => change({ colors: own.map((x, k) => (k === i ? e.target.value : x)) })} />
              ))}
              {look.colors.length === 3 && (
                <button className="link" onClick={() => onChange({ ...look, colors: [] })}>
                  Its own colours
                </button>
              )}
            </div>
          )}
          <label className="field wide">
            <span>Speed {look.speed.toFixed(2)}×</span>
            <input type="range" min={0.25} max={2.5} step={0.05} value={look.speed} onChange={(e) => change({ speed: +e.target.value })} />
          </label>
          <label className="field wide">
            <span>Brightness {Math.round(look.brightness * 100)}%</span>
            <input type="range" min={0.2} max={1.3} step={0.05} value={look.brightness} onChange={(e) => change({ brightness: +e.target.value })} />
          </label>
        </>
      )}
    </div>
  );
}
