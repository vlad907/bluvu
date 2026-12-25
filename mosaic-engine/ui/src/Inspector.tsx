import { useEffect, useState } from "react";
import { api, NEUTRAL_COLOR, type ColorAdjust, type DisplayMode, type GpuInfo, type Layout, type Output, type Rect } from "./api";
import { COLORS } from "./CanvasEditor";
import { Icon } from "./Icons";
import { LivePreview } from "./LivePreview";

// One colour-correction slider: commits when released (each change re-renders the output).
function ColorSlider({ label, value, min, max, step, onCommit }: { label: string; value: number; min: number; max: number; step: number; onCommit: (v: number) => void }) {
  const [v, setV] = useState(value);
  useEffect(() => setV(value), [value]);
  const commit = () => v !== value && onCommit(v);
  return (
    <label className="color-slider" title="Double-click to reset">
      <span>{label}</span>
      <input
        type="range"
        min={min}
        max={max}
        step={step}
        value={v}
        onChange={(e) => setV(+e.target.value)}
        onPointerUp={commit}
        onKeyUp={commit}
        onDoubleClick={() => onCommit((NEUTRAL_COLOR as unknown as Record<string, number>)[label.toLowerCase()] ?? v)}
      />
      <output>{v.toFixed(2)}</output>
    </label>
  );
}
const RESOLUTIONS: [string, number, number][] = [
  ["1920 × 1080", 1920, 1080],
  ["3840 × 2160", 3840, 2160],
  ["1080 × 1920 (portrait)", 1080, 1920],
  ["2160 × 3840 (portrait)", 2160, 3840],
  ["1280 × 720", 1280, 720],
];

// Number field that commits on blur / Enter, so typing doesn't spam the engine.
export function NumberField({
  label,
  value,
  onCommit,
  min = 0,
  decimals = 0,
  wide = false,
}: {
  label: string;
  value: number;
  onCommit: (v: number) => void;
  min?: number;
  decimals?: number;
  wide?: boolean; // a row of its own, for a long label; otherwise the label sits inside the box
}) {
  const [text, setText] = useState(String(value));
  useEffect(() => setText(String(value)), [value]);
  const commit = () => {
    const f = 10 ** decimals;
    const v = Math.round(Number(text) * f) / f;
    if (Number.isFinite(v) && v >= min && v !== value) onCommit(v);
    else setText(String(value));
  };
  return (
    <label className={wide ? "field wide" : "field"}>
      {label && <span>{label}</span>}
      <input
        type="number"
        value={text}
        onChange={(e) => setText(e.target.value)}
        onBlur={commit}
        onKeyDown={(e) => e.key === "Enter" && commit()}
      />
    </label>
  );
}

export function TextField({ label, value, onCommit }: { label: string; value: string; onCommit: (v: string) => void }) {
  const [text, setText] = useState(value);
  useEffect(() => setText(value), [value]);
  const commit = () => (text.trim() && text !== value ? onCommit(text.trim()) : setText(value));
  return (
    <label className="field wide">
      <span>{label}</span>
      <input value={text} onChange={(e) => setText(e.target.value)} onBlur={commit} onKeyDown={(e) => e.key === "Enter" && commit()} />
    </label>
  );
}

export function Inspector({
  layout,
  output,
  onPatch,
  onDelete,
  shownOn = [],
  onBezel,
  onMakeGroup,
}: {
  layout: Layout;
  output: Output;
  onPatch: (patch: Partial<Output>) => void;
  onDelete: () => void;
  shownOn?: string[]; // "Endpoint · Display N" for each endpoint display showing it
  onBezel?: () => void; // selects its whole group for bezel correction
  onMakeGroup?: () => void; // makes this one output a group of its own
}) {
  const crop = (k: keyof Rect) => (v: number) => onPatch({ crop: { ...output.crop, [k]: v } });
  const [gpus, setGpus] = useState<GpuInfo[]>([]);
  useEffect(() => {
    api.gpus().then(setGpus).catch(() => {});
  }, []);
  // Monitors this output can go to: those on the canvas's GPU (any GPU's while it's on the default one).
  const monitors = gpus.flatMap((g) => (layout.gpu === undefined || layout.gpu < 0 || g.index === layout.gpu ? g.outputs.map((o) => ({ gpu: g, ...o })) : []));
  const monitorLabel = (name: string) => name.replace(/^\\\\\.\\/, "");
  // The output's monitor: the one it remembers if it knows one, else whichever has its display name now.
  const current = output.display ? monitors.find((m) => (output.displayId ? m.id === output.displayId : m.name === output.display)) : undefined;
  const resKey = `${output.width}x${output.height}`;
  const preset = RESOLUTIONS.find(([, w, h]) => `${w}x${h}` === resKey);
  const fitCanvas = () => onPatch({ crop: { x: 0, y: 0, w: layout.canvas.width, h: layout.canvas.height } });
  const matchOutput = () => {
    // Make the crop the same pixel size as the output (1:1), keeping its centre.
    const sideways = output.rotation === 90 || output.rotation === 270;
    const w = sideways ? output.height : output.width;
    const h = sideways ? output.width : output.height;
    const cx = output.crop.x + output.crop.w / 2;
    const cy = output.crop.y + output.crop.h / 2;
    onPatch({ crop: { x: Math.round(cx - w / 2), y: Math.round(cy - h / 2), w, h } });
  };

  return (
    <div className="inspector">
      <div className="inspector-head">
        <h2>
          <span className="swatch" style={{ background: COLORS[layout.outputs.findIndex((o) => o.id === output.id) % COLORS.length] }} />
          <span>{output.name}</span>
        </h2>
        <label className="toggle">
          <input type="checkbox" checked={output.enabled} onChange={(e) => onPatch({ enabled: e.target.checked })} />
          Enabled
        </label>
      </div>

      <LivePreview target={output.id} className="output-preview" />
      <div className="line">
        <small className="muted">{shownOn.length ? `Shown on ${shownOn.join(", ")}` : "Not on an endpoint yet"}</small>
        {onBezel && (
          <button onClick={onBezel} title="Select all displays of this group and correct for their bezels">
            Bezel correction
          </button>
        )}
        {onMakeGroup && (
          <button onClick={onMakeGroup} title="So a control system can choose what this one screen shows. The output stays exactly as it is: its stream name, size, tilt and its place on a receiving PC.">
            Make its own group
          </button>
        )}
      </div>

      <div className="group">
        <h3>Output</h3>
        <TextField label="Name" value={output.name} onCommit={(name) => onPatch({ name })} />
        <label className="field wide" title="NDI: a stream receiving PCs show. A monitor: full screen on a connector of this canvas's GPU (DisplayPort / HDMI to a video wall or its controller).">
          <span>Send to</span>
          <select
            value={current ? current.name : output.display ? "(away)" : ""}
            onChange={(e) => {
              if (e.target.value === "(away)") return;
              const m = monitors.find((x) => x.name === e.target.value);
              onPatch({ display: e.target.value, displayId: m?.id ?? "" });
            }}
          >
            <option value="">NDI stream (PCs)</option>
            {monitors.map((m) => (
              <option key={m.name} value={m.name}>
                Monitor {monitorLabel(m.name)}
                {m.label ? ` · ${m.label}` : ""} · {m.width}×{m.height}
                {m.refreshHz ? ` ${m.refreshHz} Hz` : ""}
                {gpus.length > 1 ? ` · ${m.gpu.name}` : ""}
              </option>
            ))}
            {output.display && !current && <option value="(away)">Its monitor is off or unplugged (was {monitorLabel(output.display)}); waiting for it</option>}
          </select>
        </label>
        {output.display ? (
          <small className="muted">
            Drawn at the monitor's resolution, on every refresh of it. The output stays with this monitor: while it is off the output waits, and starts again
            by itself when it is back.
          </small>
        ) : (
          <TextField label="NDI name" value={output.ndiName} onCommit={(ndiName) => onPatch({ ndiName })} />
        )}
        {!output.display && (
          <>
            <label className="field wide">
              <span>Resolution</span>
              <select
                value={preset ? resKey : "custom"}
                onChange={(e) => {
                  const p = RESOLUTIONS.find(([, w, h]) => `${w}x${h}` === e.target.value);
                  if (p) onPatch({ width: p[1], height: p[2] });
                }}
              >
                {RESOLUTIONS.map(([label, w, h]) => (
                  <option key={label} value={`${w}x${h}`}>
                    {label}
                  </option>
                ))}
                <option value="custom">Custom</option>
              </select>
            </label>
            <div className="field wide">
              <span />
              <div className="cells">
                <NumberField label="W" value={output.width} min={16} onCommit={(width) => onPatch({ width })} />
                <NumberField label="H" value={output.height} min={16} onCommit={(height) => onPatch({ height })} />
              </div>
            </div>
          </>
        )}
      </div>

      {output.display && <DisplaySettings output={output} monitor={current} onPatch={onPatch} />}

      <div className="group">
        <h3 title="The part of the canvas, or of one source, that this output shows">Crop</h3>
        <label className="field wide">
          <span>Sample from</span>
          <select value={output.source} onChange={(e) => onPatch({ source: e.target.value })}>
            <option value="canvas">Canvas</option>
            {layout.sources.map((s) => (
              <option key={s.id} value={s.id}>
                Source: {s.name}
              </option>
            ))}
          </select>
        </label>
        <div className="row quad">
          <NumberField label="X" value={output.crop.x} min={-100000} onCommit={crop("x")} />
          <NumberField label="Y" value={output.crop.y} min={-100000} onCommit={crop("y")} />
          <NumberField label="W" value={output.crop.w} min={1} onCommit={crop("w")} />
          <NumberField label="H" value={output.crop.h} min={1} onCommit={crop("h")} />
        </div>
        <div className="field wide">
          <span />
          <div className="cells">
            <button onClick={matchOutput}>1:1 pixels</button>
            <button onClick={fitCanvas}>Whole canvas</button>
          </div>
        </div>
        <label
          className="toggle"
          title="When the output is larger than its part of the canvas, the picture is enlarged with a bicubic filter: edges stay crisp instead of going soft. Off = plain (bilinear) filtering. Makes no difference at 1:1 or when shrinking."
        >
          <input type="checkbox" checked={!output.smooth} onChange={(e) => onPatch({ smooth: !e.target.checked })} />
          Sharpen when enlarged
        </label>
      </div>

      <div className="group">
        <h3>Transform</h3>
        <div className="field wide" title="For portrait panels: how the panel is mounted">
          <span>Mount</span>
          <div className="seg">
            {([0, 90, 180, 270] as const).map((r) => (
              <button key={r} className={output.rotation === r ? "on" : ""} onClick={() => onPatch({ rotation: r })}>
                {r}°
              </button>
            ))}
          </div>
        </div>
        <div className="field wide" title="Matches a panel hung at an angle, in degrees clockwise">
          <span>Tilt</span>
          <div className="cells">
            <NumberField label="" value={+(output.angle ?? 0).toFixed(2)} min={-360} decimals={2} onCommit={(angle) => onPatch({ angle })} />
            <button title="Tilt half a degree anticlockwise" onClick={() => onPatch({ angle: Math.round(((output.angle ?? 0) - 0.5) * 100) / 100 })}>
              <Icon name="ccw" size={13} /> 0.5°
            </button>
            <button title="Tilt half a degree clockwise" onClick={() => onPatch({ angle: Math.round(((output.angle ?? 0) + 0.5) * 100) / 100 })}>
              <Icon name="cw" size={13} /> 0.5°
            </button>
          </div>
        </div>
        <div className="field wide" title="What happens when the crop and the output have different shapes">
          <span>Scale</span>
          <div className="seg">
            {(["stretch", "fit", "fill"] as const).map((m) => (
              <button key={m} className={output.scaleMode === m ? "on" : ""} onClick={() => onPatch({ scaleMode: m })}>
                {m[0].toUpperCase() + m.slice(1)}
              </button>
            ))}
          </div>
        </div>
      </div>

      <div className="group">
        <h3 title="Matches this display to the others. Double-click a slider to reset it. Applied in the engine, so it works for NDI and monitor outputs alike.">
          Colour
          <button className="quiet" disabled={!output.color} onClick={() => onPatch({ color: null as unknown as ColorAdjust })}>
            Reset
          </button>
        </h3>
        {(() => {
          const c: ColorAdjust = { ...NEUTRAL_COLOR, ...(output.color ?? {}) };
          const set = (k: keyof ColorAdjust) => (v: number) => onPatch({ color: { ...c, [k]: v } });
          return (
            <>
              <ColorSlider label="Brightness" value={c.brightness} min={-0.5} max={0.5} step={0.01} onCommit={set("brightness")} />
              <ColorSlider label="Contrast" value={c.contrast} min={0} max={2} step={0.01} onCommit={set("contrast")} />
              <ColorSlider label="Saturation" value={c.saturation} min={0} max={2} step={0.01} onCommit={set("saturation")} />
              <ColorSlider label="Gamma" value={c.gamma} min={0.5} max={2} step={0.01} onCommit={set("gamma")} />
              <ColorSlider label="Red" value={c.red} min={0} max={1.5} step={0.01} onCommit={set("red")} />
              <ColorSlider label="Green" value={c.green} min={0} max={1.5} step={0.01} onCommit={set("green")} />
              <ColorSlider label="Blue" value={c.blue} min={0} max={1.5} step={0.01} onCommit={set("blue")} />
            </>
          );
        })()}
      </div>

      <div className="group">
        <div className="field wide" title="UYVY is NDI's native format and halves readback bandwidth.">
          <span>Wire format</span>
          <div className="seg">
            {(["uyvy", "bgra"] as const).map((f) => (
              <button key={f} className={output.pixelFormat === f ? "on" : ""} onClick={() => onPatch({ pixelFormat: f })}>
                {f === "uyvy" ? "UYVY 4:2:2" : "BGRA"}
              </button>
            ))}
          </div>
        </div>
        <button className="danger" onClick={onDelete}>
          <Icon name="trash" size={14} /> Remove output
        </button>
      </div>
    </div>
  );
}

// A display output's monitor: the mode Windows puts it in, and how long the picture is held back.
function DisplaySettings({ output, monitor, onPatch }: { output: Output; monitor?: GpuInfo["outputs"][number]; onPatch: (p: Partial<Output>) => void }) {
  const mode = output.displayMode;
  const key = (m: DisplayMode) => `${m.width}x${m.height}@${m.refreshHz}`;
  const modes = monitor?.modes ?? [];
  const value = mode ? key(mode) : "";
  return (
    <div className="group">
      <h3>Monitor</h3>
      <label className="field wide" title="Windows' display mode for this monitor. Only the modes the monitor (or the box it's plugged into) offers are listed; NVIDIA Control Panel → Change resolution → Customize adds others.">
        <span>Resolution</span>
        <select
          value={value}
          onChange={(e) => {
            const m = modes.find((x) => key(x) === e.target.value);
            onPatch({ displayMode: m ?? null });
          }}
        >
          <option value="">As Windows has it{monitor ? ` (${monitor.width}×${monitor.height} ${monitor.refreshHz} Hz)` : ""}</option>
          {modes.map((m) => (
            <option key={key(m)} value={key(m)}>
              {m.width}×{m.height} · {m.refreshHz} Hz
            </option>
          ))}
          {mode && !modes.some((m) => key(m) === value) && (
            <option value={value}>
              {mode.width}×{mode.height} · {mode.refreshHz} Hz (not offered now)
            </option>
          )}
        </select>
      </label>
      <NumberField wide label="Delay (ms)" value={output.delayMs ?? 0} min={0} onCommit={(v) => onPatch({ delayMs: Math.min(1000, Math.max(0, Math.round(v))) })} />
      <small className="muted">
        Holds this monitor's picture back to line up with walls fed over NDI, which show it later (their receivers' buffer plus the network).
        Raise it until both show the same frame; up to 1000 ms.
      </small>
    </div>
  );
}
