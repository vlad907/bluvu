import { useEffect, useState } from "react";
import { dialog, toast } from "./Dialogs";
import { api, type GpuInfo, type Layout, type Wall } from "./api";
import { GroupContent } from "./GroupContent";
import { Icon } from "./Icons";
import { NumberField } from "./Inspector";

const PANELS: [string, number, number][] = [
  ["1920 × 1080", 1920, 1080],
  ["3840 × 2160", 3840, 2160],
  ["3840 × 1080 (double-wide)", 3840, 1080],
  ["5120 × 1440 (double-wide)", 5120, 1440],
  ["1280 × 720", 1280, 720],
];

// Starting points for a new group: [label, name, cols, rows, panel width, panel height].
const PRESETS: [string, string, number, number, number, number][] = [
  ["Single 1080p", "Display", 1, 1, 1920, 1080],
  ["Single 4K", "4K display", 1, 1, 3840, 2160],
  ["Double-wide", "Double wide", 1, 1, 3840, 1080],
  ["2 × 2", "2x2 wall", 2, 2, 1920, 1080],
  ["4 × 4", "Main wall", 4, 4, 1920, 1080],
  ["3 × 3 of 4K", "4K wall", 3, 3, 3840, 2160],
];

const DEFAULT: Wall = {
  id: "",
  name: "Wall",
  cols: 2,
  rows: 2,
  outputWidth: 1920,
  outputHeight: 1080,
  rotation: 0,
  gapX: 0,
  gapY: 0,
  x: 0,
  y: 0,
  pixelFormat: "uyvy",
  fitCanvas: true,
  presets: [],
  activePreset: "",
};

// Where a new group goes: under everything already on the canvas, or to the right if that runs out of room.
function freeSpot(layout: Layout): { x: number; y: number } {
  const crops = layout.outputs.filter((o) => o.source === "canvas").map((o) => o.crop);
  if (!crops.length) return { x: 0, y: 0 };
  const bottom = Math.max(...crops.map((c) => c.y + c.h));
  if (bottom + 2160 <= 16384) return { x: 0, y: bottom };
  return { x: Math.max(...crops.map((c) => c.x + c.w)), y: 0 };
}

// Edits one wall group: one output per panel of a cols x rows grid, leaving canvas
// pixels out for the bezels so lines continue straight across panel edges.
// A 1 x 1 group is a single display (a double-wide screen is one 3840 x 1080 panel).
// A group's displays on monitors of the canvas's GPU (DisplayPort / HDMI) instead of NDI: assigns its
// outputs, row by row, to the monitors in desktop order (left to right, top to bottom), the way
// they're usually arranged in Windows' display settings to match the wall.
function GroupMonitors({ layout, wall, onChanged, onError }: { layout: Layout; wall: Wall; onChanged: () => void; onError: (e: unknown) => void }) {
  const [gpus, setGpus] = useState<GpuInfo[]>([]);
  useEffect(() => {
    api.gpus().then(setGpus).catch(() => {});
  }, []);
  const outputs = layout.outputs
    .filter((o) => o.group === wall.id)
    .sort((a, b) => +(a.id.match(/(\d+)$/)?.[1] ?? 0) - +(b.id.match(/(\d+)$/)?.[1] ?? 0));
  const monitors = gpus
    .filter((g) => layout.gpu === undefined || layout.gpu < 0 || g.index === layout.gpu)
    .flatMap((g) => g.outputs)
    .sort((a, b) => a.y - b.y || a.x - b.x);
  const label = (n: string) => n.replace(/^\\\\\.\\/, "");
  const onMonitors = outputs.filter((o) => o.display).length;
  const assign = async (toMonitors: boolean) => {
    if (toMonitors && monitors.length < outputs.length) {
      const ok = await dialog.confirm(`Only ${monitors.length} monitor(s) for ${outputs.length} displays`, {
        message: "The first ones go to the monitors; the rest stay NDI streams.",
        okLabel: "Go ahead",
      });
      if (!ok) return;
    }
    try {
      for (let i = 0; i < outputs.length; ++i) await api.patchOutput(outputs[i].id, { display: toMonitors ? (monitors[i]?.name ?? "") : "" });
      toast(toMonitors ? "Sent to the monitors" : "Back to NDI streams");
      onChanged();
    } catch (e) {
      onError(e);
    }
  };
  return (
    <div className="group">
      <h3>Monitors (DisplayPort)</h3>
      <small className="muted">
        {onMonitors
          ? `${onMonitors} of ${outputs.length} display(s) on monitors: ${outputs
              .filter((o) => o.display)
              .map((o) => `${o.name} → ${label(o.display!)}`)
              .join(", ")}`
          : monitors.length
            ? `This canvas's GPU has ${monitors.length} monitor(s): ${monitors.map((m) => `${label(m.name)} ${m.width}×${m.height}`).join(", ")}.`
            : "No monitors on this canvas's GPU (or this isn't Windows)."}
      </small>
      <div className="row-buttons">
        <button disabled={!monitors.length} onClick={() => assign(true)} title="Row by row, to the monitors left to right, top to bottom">
          Send to monitors in order
        </button>
        <button disabled={!onMonitors} onClick={() => assign(false)}>
          Back to NDI
        </button>
      </div>
    </div>
  );
}

export function WallPanel({
  layout,
  wall,
  onApply,
  onRemove,
  onClose,
  onChanged,
  onError,
  onEditSources,
}: {
  layout: Layout;
  wall: Wall | null; // null = a new group
  onChanged: () => void;
  onError: (e: unknown) => void;
  onEditSources: (sourceId: string) => void;
  onApply: (w: Wall) => void;
  onRemove: (removeOutputs: boolean) => void;
  onClose: () => void;
}) {
  const [w, setW] = useState<Wall>(() => wall ?? { ...DEFAULT, ...freeSpot(layout), fitCanvas: true });
  const [unit, setUnit] = useState<"px" | "mm">("px");
  const [tab, setTab] = useState<"content" | "grid">("content");
  // mm mode: physical size of the picture area (long side) and of the gaps between pictures.
  const [imageMm, setImageMm] = useState(1210);
  const [gapMm, setGapMm] = useState({ x: 3.5, y: 3.5 });

  const set = (p: Partial<Wall>) => setW((cur) => ({ ...cur, ...p }));
  const pxPerMm = Math.max(w.outputWidth, w.outputHeight) / Math.max(1, imageMm);
  const gapX = unit === "mm" ? Math.round(gapMm.x * pxPerMm) : w.gapX;
  const gapY = unit === "mm" ? Math.round(gapMm.y * pxPerMm) : w.gapY;
  const sideways = w.rotation === 90 || w.rotation === 270;
  const cellW = sideways ? w.outputHeight : w.outputWidth;
  const cellH = sideways ? w.outputWidth : w.outputHeight;
  const totalW = w.x + w.cols * cellW + (w.cols - 1) * gapX;
  const totalH = w.y + w.rows * cellH + (w.rows - 1) * gapY;
  const count = w.cols * w.rows;
  // Output ids, as the engine makes them: out-N for the group "wall", else <group id>-N (the id comes from the name).
  const slug =
    w.name
      .toLowerCase()
      .replace(/[ .]/g, "-")
      .replace(/[^a-z0-9_-]/g, "")
      .slice(0, 64)
      .replace(/-+/g, "-")
      .replace(/-$/, "") || "group";
  const prefix = wall ? (wall.id === "wall" ? "out" : wall.id) : slug;

  const groupW = totalW - w.x;
  const groupH = totalH - w.y;
  const scale = 260 / Math.max(groupW, groupH * 1.6);

  const head = (
    <>
      <div className="inspector-head">
        <h2>
          <span>{wall ? wall.name : "New group"}</span>
        </h2>
        <button className="icon-btn" title="Close" aria-label="Close" onClick={onClose}>
          <Icon name="close" size={15} />
        </button>
      </div>
      {wall && (
        <div className="seg">
          <button className={tab === "content" ? "on" : ""} onClick={() => setTab("content")} title="Which streams or preset the group shows">
            Content
          </button>
          <button className={tab === "grid" ? "on" : ""} onClick={() => setTab("grid")} title="Displays, resolution, bezels and placement">
            Displays
          </button>
        </div>
      )}
    </>
  );
  if (wall && tab === "content")
    return (
      <div className="inspector">
        {head}
        <GroupContent layout={layout} wall={wall} onChanged={onChanged} onError={onError} onEditSources={onEditSources} />
      </div>
    );

  // A group made from one existing output: nothing to generate. It is that output's patch of the canvas.
  if (wall?.output) {
    const out = layout.outputs.find((o) => o.id === wall.output);
    return (
      <div className="inspector">
        {head}
        <small className="muted">
          This group is the output “{out?.name ?? wall.output}”: its patch of the canvas ({wall.areaWidth} × {wall.areaHeight} at {wall.x}, {wall.y}). The output keeps its own
          stream name, size, rotation and tilt; change those on the output. Showing one stream, the screen gets that stream itself at the output's full resolution, upright even on
          a tilted screen.
        </small>
        <div className="group">
          <h3>A stream of another shape</h3>
          <label className="field wide">
            <span>Is shown</span>
            <select
              value={wall.fit ?? "fill"}
              onChange={(e) =>
                api
                  .patchWall(wall.id, { fit: e.target.value as "stretch" | "fit" | "fill" })
                  .then(onChanged)
                  .catch(onError)
              }
            >
              <option value="fill">filling it (the edges are cut)</option>
              <option value="fit">whole (black bars)</option>
              <option value="stretch">stretched</option>
            </select>
          </label>
        </div>
        <div className="group">
          <button className="danger" onClick={() => onRemove(false)} title="The output carries on as a standalone output, showing what lies under it on the canvas">
            Back to a standalone output
          </button>
        </div>
      </div>
    );
  }

  return (
    <div className="inspector">
      {head}
      <small className="muted">
        One output per display ({count === 1 ? `${prefix}-1` : `${prefix}-1 … ${prefix}-${count}`}, row by row). Updating keeps their NDI streams.
      </small>

      {!wall && (
        <div className="group">
          <h3>Start from</h3>
          <div className="presets">
            {PRESETS.map(([label, name, cols, rows, outputWidth, outputHeight]) => (
              <button
                key={label}
                className={w.cols === cols && w.rows === rows && w.outputWidth === outputWidth && w.outputHeight === outputHeight ? "on" : ""}
                onClick={() => set({ name, cols, rows, outputWidth, outputHeight })}
              >
                {label}
              </button>
            ))}
          </div>
        </div>
      )}

      <div className="group">
        <label className="field wide">
          <span>Name</span>
          <input type="text" value={w.name} onChange={(e) => set({ name: e.target.value })} />
        </label>
      </div>

      {wall && <GroupMonitors layout={layout} wall={wall} onChanged={onChanged} onError={onError} />}
      <div className="group">
        <h3>Grid</h3>
        <NumberField label="Columns" value={w.cols} min={1} onCommit={(cols) => set({ cols: Math.min(16, cols) })} />
        <NumberField label="Rows" value={w.rows} min={1} onCommit={(rows) => set({ rows: Math.min(16, rows) })} />
      </div>

      <div className="group">
        <h3>Panel</h3>
        <select
          value={`${w.outputWidth}x${w.outputHeight}`}
          onChange={(e) => {
            const p = PANELS.find(([, pw, ph]) => `${pw}x${ph}` === e.target.value);
            if (p) set({ outputWidth: p[1], outputHeight: p[2] });
          }}
        >
          {PANELS.map(([label, pw, ph]) => (
            <option key={label} value={`${pw}x${ph}`}>
              {label}
            </option>
          ))}
          {!PANELS.some(([, pw, ph]) => pw === w.outputWidth && ph === w.outputHeight) && (
            <option value={`${w.outputWidth}x${w.outputHeight}`}>
              {w.outputWidth} × {w.outputHeight}
            </option>
          )}
        </select>
        <div className="seg">
          {([0, 90, 180, 270] as const).map((r) => (
            <button key={r} className={w.rotation === r ? "on" : ""} onClick={() => set({ rotation: r })} title={r === 90 || r === 270 ? "portrait" : "landscape"}>
              {r === 0 ? "Landscape" : r === 180 ? "180°" : "Portrait"}
              {(r === 90 || r === 270) && <Icon name={r === 90 ? "cw" : "ccw"} size={12} />}
            </button>
          ))}
        </div>
      </div>

      <div className="group">
        <h3>Bezel gap</h3>
        <div className="seg">
          {(["px", "mm"] as const).map((u) => (
            <button key={u} className={unit === u ? "on" : ""} onClick={() => setUnit(u)}>
              {u === "px" ? "Pixels" : "Millimetres"}
            </button>
          ))}
        </div>
        {unit === "px" ? (
          <div className="row">
            <NumberField label="Across (px)" value={w.gapX} onCommit={(gapX) => set({ gapX })} />
            <NumberField label="Down (px)" value={w.gapY} onCommit={(gapY) => set({ gapY })} />
          </div>
        ) : (
          <>
            <label className="field stack">
              <span>Picture width, long side (mm)</span>
              <input type="number" value={imageMm} onChange={(e) => setImageMm(+e.target.value)} />
            </label>
            <label className="field stack">
              <span>Gap between pictures, side by side (mm)</span>
              <input type="number" step="0.1" value={gapMm.x} onChange={(e) => setGapMm({ ...gapMm, x: +e.target.value })} />
            </label>
            <label className="field stack">
              <span>Gap, above / below (mm)</span>
              <input type="number" step="0.1" value={gapMm.y} onChange={(e) => setGapMm({ ...gapMm, y: +e.target.value })} />
            </label>
            <small className="muted">
              = {gapX} px × {gapY} px. Measure from the edge of one picture to the edge of the next (both bezels).
            </small>
          </>
        )}
      </div>

      <div className="group">
        <h3>Placement</h3>
        <NumberField label="Left (px)" value={w.x} onCommit={(x) => set({ x })} />
        <NumberField label="Top (px)" value={w.y} onCommit={(y) => set({ y })} />
        <label className="toggle">
          <input type="checkbox" checked={w.fitCanvas} onChange={(e) => set({ fitCanvas: e.target.checked })} />
          Resize the canvas to fit all groups
        </label>
        <div className="field wide">
          <span>Wire format</span>
          <div className="seg">
            {(["uyvy", "bgra"] as const).map((f) => (
              <button key={f} className={w.pixelFormat === f ? "on" : ""} onClick={() => set({ pixelFormat: f })}>
                {f === "uyvy" ? "UYVY 4:2:2" : "BGRA"}
              </button>
            ))}
          </div>
        </div>
      </div>

      <svg className="wall-diagram" viewBox={`0 0 ${Math.max(1, groupW * scale)} ${Math.max(1, groupH * scale)}`}>
        {Array.from({ length: count }, (_, i) => {
          const c = i % w.cols;
          const r = Math.floor(i / w.cols);
          return (
            <g key={i}>
              <rect
                x={c * (cellW + gapX) * scale}
                y={r * (cellH + gapY) * scale}
                width={cellW * scale}
                height={cellH * scale}
              />
              <text x={(c * (cellW + gapX) + cellW / 2) * scale} y={(r * (cellH + gapY) + cellH / 2) * scale}>
                {i + 1}
              </text>
            </g>
          );
        })}
      </svg>
      <small className="muted">
        {groupW} × {groupH} px on the canvas. Other groups and outputs stay as they are.
      </small>

      <button className="primary" onClick={() => onApply({ ...w, gapX, gapY })}>
        {wall ? "Update group" : "Create group"} ({count} output{count === 1 ? "" : "s"})
      </button>
      {wall && (
        <div className="row-buttons">
          <button onClick={() => onRemove(false)} title="Keeps the outputs as standalone outputs, forgets the group">
            Ungroup
          </button>
          <button className="danger" onClick={async () => (await dialog.confirm(`Delete "${wall.name}"?`, { message: `Its ${count} output(s) and their NDI streams are removed.`, okLabel: "Delete", danger: true })) && onRemove(true)}>
            Delete group
          </button>
        </div>
      )}
    </div>
  );
}
