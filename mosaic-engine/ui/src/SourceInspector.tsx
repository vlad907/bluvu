import { useEffect, useState } from "react";
import { api, wallBounds, type DownloadsInfo, type Layout, type Rect, type Source } from "./api";
import { Icon } from "./Icons";
import { NumberField, TextField } from "./Inspector";
import { MediaSelect } from "./Settings";

// A capture source: which device, what it delivers, and "send it as NDI" (instead of OBS).
function CaptureFields({ source, layout, onPatch }: { source: Source; layout: Layout; onPatch: (p: Partial<Source>) => void }) {
  const [devices, setDevices] = useState<{ name: string; kind: string }[]>([]);
  const [note, setNote] = useState("");
  useEffect(() => {
    api
      .capture()
      .then((c) => {
        setDevices(c.devices);
        if (c.error) setNote(c.error);
      })
      .catch(() => {});
  }, []);
  const st = source.status;
  const sendAsNdi = () => {
    const w = st?.width || 1920;
    const h = st?.height || 1080;
    const prefix = layout.ndiPrefix ?? "Mosaic_Output";
    api
      .addOutput({ name: `${source.name} (NDI)`, ndiName: `${prefix}_${source.name.replace(/[^A-Za-z0-9]+/g, "_")}`, source: source.id, crop: { x: 0, y: 0, w, h }, width: w, height: h })
      .then(() => setNote(`Sending as NDI: it's under Screens as "${source.name} (NDI)"; receiving PCs and OBS can pick it up.`))
      .catch((e) => setNote(String(e instanceof Error ? e.message : e)));
  };
  return (
    <>
      <label className="field wide">
        <span>Device</span>
        <select value={source.device ?? ""} onChange={(e) => onPatch({ device: e.target.value })}>
          <option value="">Choose a capture device…</option>
          {devices.map((d) => (
            <option key={d.name} value={d.name}>
              {d.name}
              {d.kind === "test" ? " (built-in test)" : ""}
            </option>
          ))}
          {source.device && !devices.some((d) => d.name === source.device) && <option value={source.device}>{source.device} (not found)</option>}
        </select>
      </label>
      {st && st.width > 0 && (
        <small className="muted">
          {st.width}×{st.height} · {(st.inputFps ?? 0).toFixed(1)} fps
        </small>
      )}
      <div className="row buttons">
        <button onClick={sendAsNdi} title="Adds an output that sends this capture card as its own NDI stream, at its own resolution (replaces OBS)">
          Send as NDI stream
        </button>
      </div>
      <small className="muted">A capture card can be open in one program at a time: close OBS first. Several canvases can show the same card.</small>
      {note && <small>{note}</small>}
    </>
  );
}

const fmtTime = (s: number) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, "0")}`;

// Edits one source: where it sits on the canvas, what part of it is shown, and how opaque it is.
// Paste a YouTube link: the media server downloads the video into its media folder (with yt-dlp,
// which has to be installed there) and this layer plays it when it's done.
function YoutubeDownload({ onDone }: { onDone: (file: string) => void }) {
  const [url, setUrl] = useState("");
  const [quality, setQuality] = useState<"best" | "compatible">("best");
  const [info, setInfo] = useState<DownloadsInfo | null>(null);
  const [mine, setMine] = useState<number | null>(null); // the job started from here
  const [error, setError] = useState("");
  const job = info?.jobs.find((j) => j.id === mine) ?? null;
  const busy = job?.state === "queued" || job?.state === "downloading";
  useEffect(() => {
    let alive = true;
    const load = () =>
      api
        .downloads()
        .then((i) => alive && setInfo(i))
        .catch(() => {});
    load();
    const t = setInterval(load, busy ? 1000 : 5000);
    return () => {
      alive = false;
      clearInterval(t);
    };
  }, [busy]);
  useEffect(() => {
    if (job?.state === "done" && job.file) {
      onDone(job.file);
      setMine(null);
      setUrl("");
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [job?.state, job?.file]);
  const start = () => {
    setError("");
    api
      .startDownload(url, quality)
      .then((j) => (setMine(j.id), api.downloads().then(setInfo)))
      .catch((e) => setError(e instanceof Error ? e.message : String(e)));
  };
  return (
    <>
      <label className="field wide" title="The media server downloads the video, and this layer plays it">
        <span>YouTube</span>
        <input placeholder="Paste a link to download it" value={url} disabled={busy} onChange={(e) => setUrl(e.target.value)} onKeyDown={(e) => e.key === "Enter" && url && !busy && start()} />
      </label>
      <div className="row buttons">
        <select value={quality} disabled={busy} onChange={(e) => setQuality(e.target.value as "best" | "compatible")} title="Best is the highest resolution YouTube has; above 1080p that is AV1 or VP9, which older GPUs decode on the CPU. Compatible is H.264 at up to 1080p, which every GPU decodes.">
          <option value="best">Best quality (up to 4K)</option>
          <option value="compatible">Plays on any GPU (1080p)</option>
        </select>
        {busy ? (
          <button onClick={() => mine !== null && api.cancelDownload(mine).catch(() => {})}>Cancel</button>
        ) : (
          <button className="primary" disabled={!url.trim() || info?.available === false} onClick={start}>
            Download
          </button>
        )}
      </div>
      {busy && job && (
        <>
          <progress className="upload-progress" value={job.state === "queued" ? 0 : job.percent / 100} max={1} />
          <small className="muted">{job.state === "queued" ? "Waiting for another download…" : `${job.title || "Downloading"} · ${job.percent.toFixed(0)} %`}</small>
        </>
      )}
      {info?.available === false && <small className="warn">{info.why}</small>}
      {error && <small className="warn">{error}</small>}
      {job?.state === "failed" && <small className="warn">{job.error}</small>}
    </>
  );
}

export function SourceInspector({
  layout,
  source,
  onPatch,
  onReorder,
  onDelete,
}: {
  layout: Layout;
  source: Source;
  onPatch: (patch: Partial<Source>) => void;
  onReorder: (toIndex: number) => void; // 0 = bottom layer
  onDelete: () => void;
}) {
  const [mediaVersion, setMediaVersion] = useState(0); // remounts the video list when a download adds a file
  const { width: cw, height: ch } = layout.canvas;
  const rect = (k: keyof Rect) => (v: number) => onPatch({ rect: { ...source.rect, [k]: v } });
  const crop = (k: keyof Rect) => (v: number) => onPatch({ crop: { ...source.crop, [k]: v } });
  const index = layout.sources.findIndex((s) => s.id === source.id);
  // Placements are within the source's wall group when it has one, else the whole canvas.
  const wall = layout.walls.find((w) => w.id === source.group);
  const area = wall ? wallBounds(wall) : { x: 0, y: 0, w: cw, h: ch };
  const at = (fx: number, fy: number, fw: number, fh: number): Rect => {
    const x = Math.round(area.x + area.w * fx);
    const y = Math.round(area.y + area.h * fy);
    return { x, y, w: Math.round(area.x + area.w * (fx + fw)) - x, h: Math.round(area.y + area.h * (fy + fh)) - y };
  };
  const placements: [string, Rect][] = [
    ["Full", at(0, 0, 1, 1)],
    ["Left ½", at(0, 0, 0.5, 1)],
    ["Right ½", at(0.5, 0, 0.5, 1)],
    ["Top ½", at(0, 0, 1, 0.5)],
    ["Bottom ½", at(0, 0.5, 1, 0.5)],
    ["Top-left ¼", at(0, 0, 0.5, 0.5)],
    ["Top-right ¼", at(0.5, 0, 0.5, 0.5)],
    ["Bottom-left ¼", at(0, 0.5, 0.5, 0.5)],
    ["Bottom-right ¼", at(0.5, 0.5, 0.5, 0.5)],
    ["Centre ½", at(0.25, 0.25, 0.5, 0.5)],
  ];
  const cropped = source.crop.w > 0 && source.crop.h > 0;
  const natW = source.status?.width ?? 0;
  const natH = source.status?.height ?? 0;

  return (
    <div className="inspector">
      <div className="inspector-head">
        <h2>
          <span>{source.name}</span>
        </h2>
        <label className="toggle">
          <input type="checkbox" checked={source.enabled} onChange={(e) => onPatch({ enabled: e.target.checked })} />
          Enabled
        </label>
      </div>
      <small className="muted">
        {source.type === "ndi"
          ? source.ndiName
          : source.type === "solid"
            ? "solid colour"
            : source.type === "image"
              ? "image"
              : source.type === "video"
                ? "video file"
                : source.type === "capture"
                  ? `capture card · ${source.device ?? ""}`
                  : source.type === "effect"
                    ? "animated background"
                    : "test pattern"}
        {source.status ? ` · ${source.status.status}` : ""}
      </small>

      <div className="group">
        <TextField label="Name" value={source.name} onCommit={(name) => onPatch({ name })} />
        {source.type === "image" && (
          <label className="field wide">
            <span>Image</span>
            <MediaSelect value={source.image ?? ""} placeholder="Choose an image…" onError={() => {}} onChange={(image) => onPatch({ image })} />
          </label>
        )}
        {source.type === "capture" && <CaptureFields source={source} layout={layout} onPatch={onPatch} />}
        {source.type === "video" && (
          <>
            <label className="field wide">
              <span>Video</span>
              <MediaSelect key={mediaVersion} kind="video" value={source.video ?? ""} placeholder="Choose a video…" onError={() => {}} onChange={(video) => onPatch({ video })} />
            </label>
            <YoutubeDownload
              onDone={(file) => {
                setMediaVersion((v) => v + 1);
                onPatch({ video: file });
              }}
            />
            <div className="row buttons">
              <button className={source.playing === false ? "primary" : ""} onClick={() => onPatch({ playing: source.playing === false })}>
                <Icon name={source.playing === false ? "play" : "pause"} size={14} /> {source.playing === false ? "Play" : "Pause"}
              </button>
              <button onClick={() => api.restartSource(source.id).catch(() => {})} title="From the first frame">
                <Icon name="restart" size={14} /> Restart
              </button>
            </div>
            <label className="toggle" title="Otherwise it stops on the last frame">
              <input type="checkbox" checked={source.loop !== false} onChange={(e) => onPatch({ loop: e.target.checked })} />
              Loop
            </label>
            {source.status?.video && (
              <small
                className={`${source.status.video.decodeFps && source.status.video.decodeFps < source.status.video.fps * 0.9 ? "warn" : "muted"}`}
                title={source.status.video.decoder}
              >
                {source.status.video.width}×{source.status.video.height} · {source.status.video.codec} · {source.status.video.fps.toFixed(2)} fps ·{" "}
                {source.status.video.hdr ? `HDR ${source.status.video.bitDepth ?? 10}-bit (shown as SDR) · ` : ""}
                {source.status.video.hardware ? "GPU decoding" : "software decoding"} · {fmtTime(source.status.video.positionS)} / {fmtTime(source.status.video.durationS)}
                {source.status.video.decodeFps && source.status.video.decodeFps < source.status.video.fps * 0.9
                  ? ` · decoding only ${source.status.video.decodeFps.toFixed(1)} fps: the file is too heavy for this decoder`
                  : ""}
              </small>
            )}
          </>
        )}
      </div>

      <div className="group">
        <h3>Look</h3>
        <label className="color-slider">
          <span>Opacity</span>
          <input
            type="range"
            min={0}
            max={100}
            value={Math.round(source.opacity * 100)}
            onChange={(e) => onPatch({ opacity: +e.target.value / 100 })}
          />
          <output>{Math.round(source.opacity * 100)}%</output>
        </label>
        <label className="toggle" title="In the top-left corner of this layer">
          <input type="checkbox" checked={!!source.title} onChange={(e) => onPatch({ title: e.target.checked })} />
          Name tag on the screens
        </label>
        {source.title && (
          <>
            <label className="field wide">
              <span>Text</span>
              <input
                key={source.id + (source.titleText ?? "")}
                defaultValue={source.titleText ?? ""}
                maxLength={40}
                placeholder={source.name.split(" (")[0] || source.name}
                onBlur={(e) => e.target.value.trim() !== (source.titleText ?? "") && onPatch({ titleText: e.target.value.trim() })}
                onKeyDown={(e) => e.key === "Enter" && e.currentTarget.blur()}
              />
            </label>
            <small className="muted">
              Empty shows "{source.name.split(" (")[0] || source.name}". Capital letters, numbers and simple punctuation only.
            </small>
          </>
        )}
      </div>

      <div className="group">
        <h3>Position</h3>
        <label className="field wide" title="A layer in a group is saved in that group's presets, and placed inside the group">
          <span>In group</span>
          <select
            value={source.group ?? ""}
            onChange={(e) => {
              const g = layout.walls.find((w) => w.id === e.target.value);
              // Moving into a group starts by filling it.
              onPatch(g ? { group: g.id, rect: wallBounds(g) } : { group: "" });
            }}
          >
            <option value="">None (whole canvas)</option>
            {layout.walls.map((w) => (
              <option key={w.id} value={w.id}>
                {w.name}
              </option>
            ))}
          </select>
        </label>
        <div className="row quad">
          <NumberField label="X" value={source.rect.x} min={-100000} onCommit={rect("x")} />
          <NumberField label="Y" value={source.rect.y} min={-100000} onCommit={rect("y")} />
          <NumberField label="W" value={source.rect.w} min={1} onCommit={rect("w")} />
          <NumberField label="H" value={source.rect.h} min={1} onCommit={rect("h")} />
        </div>
        <div className="chips">
          {placements.map(([label, r]) => (
            <button key={label} onClick={() => onPatch({ rect: r })}>
              {label}
            </button>
          ))}
        </div>
      </div>

      <div className="group">
        <h3 title="Shows only part of this source">Crop</h3>
        {cropped ? (
          <>
            <div className="row quad">
              <NumberField label="X" value={source.crop.x} onCommit={crop("x")} />
              <NumberField label="Y" value={source.crop.y} onCommit={crop("y")} />
              <NumberField label="W" value={source.crop.w} min={1} onCommit={crop("w")} />
              <NumberField label="H" value={source.crop.h} min={1} onCommit={crop("h")} />
            </div>
            <button onClick={() => onPatch({ crop: { x: 0, y: 0, w: 0, h: 0 } })}>
              Show the whole source
            </button>
          </>
        ) : (
          <button
           
            onClick={() => onPatch({ crop: { x: 0, y: 0, w: natW || source.rect.w, h: natH || source.rect.h } })}
          >
            Crop the source…
          </button>
        )}
      </div>

      <div className="group">
        <h3>
          <span>
            Layer{" "}
            <small>
              {layout.sources.length - index} of {layout.sources.length}
              {index === layout.sources.length - 1 && layout.sources.length > 1 ? ", on top" : ""}
            </small>
          </span>
        </h3>
        <div className="row buttons">
          <button disabled={index >= layout.sources.length - 1} onClick={() => onReorder(layout.sources.length - 1)}>
            Bring to front
          </button>
          <button disabled={index <= 0} onClick={() => onReorder(0)}>
            Send to back
          </button>
        </div>
        <div className="row buttons">
          <button disabled={index >= layout.sources.length - 1} onClick={() => onReorder(index + 1)}>
            Bring forward
          </button>
          <button disabled={index <= 0} onClick={() => onReorder(index - 1)}>
            Send backward
          </button>
        </div>
        <button className="danger" onClick={onDelete}>
          <Icon name="trash" size={14} /> Remove source
        </button>
      </div>
    </div>
  );
}
