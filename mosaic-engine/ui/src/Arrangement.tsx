import { useEffect, useRef, useState } from "react";
import { dialog, toast } from "./Dialogs";
import { Icon } from "./Icons";
import { EffectPicker } from "./Effects";
import { api, type ControlInfo, type Playlist, type SlotContent, type Wall } from "./api";

// The control summary (what control systems read), refreshed every few seconds.
export function useControl(): [ControlInfo | null, () => void] {
  const [info, setInfo] = useState<ControlInfo | null>(null);
  const load = () => {
    api.control().then(setInfo).catch(() => {});
  };
  useEffect(() => {
    load();
    const t = window.setInterval(load, 3000);
    return () => window.clearInterval(t);
  }, []);
  return [info, load];
}

const valueOf = (c: SlotContent) => (c.ndiName ? `ndi:${c.ndiName}` : c.playlist ? `playlist:${c.playlist}` : c.video ? `video:${c.video}` : c.effect ? `effect:${c.effect.id}` : "");
const contentOf = (v: string): SlotContent =>
  v.startsWith("ndi:") ? { ndiName: v.slice(4) } : v.startsWith("playlist:") ? { playlist: v.slice(9) } : v.startsWith("video:") ? { video: v.slice(6) } : {};

// Picks what a slot or the background plays: an NDI stream or a playlist.
export function ContentSelect({ value, info, empty, onChange }: { value: SlotContent; info: ControlInfo; empty: string; onChange: (c: SlotContent) => void }) {
  const v = valueOf(value);
  const known = info.ndi.streams.some((n) => `ndi:${n}` === v) || info.playlists.some((p) => `playlist:${p.id}` === v);
  return (
    <select value={v} onChange={(e) => onChange(contentOf(e.target.value))}>
      <option value="">{empty}</option>
      {v && !known && <option value={v}>{value.ndiName ? `${value.ndiName} (not on the network)` : value.playlist ? `Playlist: ${value.playlist} (missing)` : value.effect ? "Animated background" : `Video: ${value.video}`}</option>}
      <optgroup label="NDI streams">
        {info.ndi.streams.map((n) => (
          <option key={n} value={`ndi:${n}`}>
            {n}
          </option>
        ))}
      </optgroup>
      {info.playlists.length > 0 && (
        <optgroup label="Playlists">
          {info.playlists.map((p) => (
            <option key={p.id} value={`playlist:${p.id}`}>
              Playlist: {p.name} ({p.videos} video{p.videos === 1 ? "" : "s"})
            </option>
          ))}
        </optgroup>
      )}
    </select>
  );
}

// A little picture of an arrangement (the engine's: groupArrangements in core/layout.cpp).
function ArrangementPicture({ id, wall }: { id: string; wall: Wall }) {
  const W = 40;
  const H = 22;
  const grid = (cols: number, rows: number) => Array.from({ length: cols * rows }, (_, i) => [((i % cols) * W) / cols, (Math.floor(i / cols) * H) / rows, W / cols, H / rows]);
  const cells =
    id === "two"
      ? grid(2, 1)
      : id === "quad"
        ? grid(2, 2)
        : id === "five"
          ? [[10, 0, 20, H], [0, 0, 10, H / 2], [30, 0, 10, H / 2], [0, H / 2, 10, H / 2], [30, H / 2, 10, H / 2]]
          : id === "panels"
            ? grid(Math.min(8, wall.cols), Math.min(5, wall.rows))
            : grid(1, 1);
  return (
    <svg width={W} height={H} viewBox={`0 0 ${W} ${H}`} className={id} aria-hidden>
      {cells.map(([x, y, w, h], i) => (
        <rect key={i} x={x + 0.75} y={y + 0.75} width={w - 1.5} height={h - 1.5} rx={1.5} />
      ))}
    </svg>
  );
}

// How a group's area is divided, and the stream in each part. The same calls a control system
// makes (docs/CONTROL_API.md, "Arrangements").
export function GroupArrangement({ wall, fade, onChanged, onError }: { wall: Wall; fade: number; onChanged: () => void; onError: (e: unknown) => void }) {
  const [info, reload] = useControl();
  const g = info?.groups.find((x) => x.id === wall.id);
  if (!info || !g) return null;
  const run = (p: Promise<unknown>) => p.then(() => (reload(), onChanged())).catch(onError);
  return (
    <div className="group">
      <h3>Arrangement</h3>
      <label className="toggle" title="Off: the group shows what lies under it on the canvas (the rest of the mosaic, the background). On: its own streams come back.">
        <input type="checkbox" checked={g.on} disabled={!g.on && !g.canRestore} onChange={(e) => run(api.setGroupContentOn(wall.id, e.target.checked, fade))} />
        Shows its own content
      </label>
      {!g.on && <small className="muted">{g.canRestore ? "Off: it shows what's under it on the canvas. Switch it on to bring its content back." : "Nothing of its own yet: pick an arrangement."}</small>}
      {g.on && !g.arrangement && <small className="muted">Placed by hand. Pick one to divide the group evenly.</small>}
      <div className="arrangements">
        {g.arrangements.map((a) => (
          <button
            key={a.id}
            className={a.id === g.arrangement ? "on" : ""}
            aria-pressed={a.id === g.arrangement}
            aria-label={a.name}
            title={a.name}
            onClick={() => a.id !== g.arrangement && run(api.arrangeGroup(wall.id, a.id, fade))}
          >
            <ArrangementPicture id={a.id} wall={wall} />
          </button>
        ))}
      </div>
      {g.slots.map((s) => (
        <label key={s.slot} className="field wide">
          <span>
            {s.slot} {s.name}
            {s.signal === "lost" && <small className="warn"> no signal</small>}
          </span>
          <ContentSelect value={s} info={info} empty="Nothing" onChange={(c) => run(api.setGroupSlot(wall.id, s.slot, c, fade))} />
        </label>
      ))}
    </div>
  );
}

// Settings: the background (one stream under the whole canvas) and the playlists.
export function BackgroundSettings({ onChanged, onError }: { onChanged: () => void; onError: (e: unknown) => void }) {
  const [info, reload] = useControl();
  const [lists, setLists] = useState<Playlist[]>([]);
  const [folder, setFolder] = useState("");
  const [busy, setBusy] = useState("");
  const picker = useRef<HTMLInputElement>(null);
  const target = useRef("");
  const loadLists = () => {
    api
      .playlists()
      .then((r) => (setLists(r.playlists), setFolder(r.folder)))
      .catch(() => {});
  };
  useEffect(loadLists, []);
  if (!info) return null;
  const bg = info.background;
  const run = (p: Promise<unknown>) => p.then(() => (reload(), loadLists(), onChanged())).catch(onError);
  const upload = async (files: FileList | null) => {
    for (const f of Array.from(files ?? [])) {
      try {
        await api.uploadMedia(f, (fraction) => setBusy(`${f.name} ${Math.round(fraction * 100)}%`), target.current);
      } catch (e) {
        onError(e);
      }
    }
    setBusy("");
    reload();
    loadLists();
  };
  return (
    <section className="list">
      <div className="list-head">
        <h3>Background</h3>
      </div>
      <small className="muted">One stream, playlist or animation under the whole canvas. Groups that are switched off, and gaps between groups, show it.</small>
      <label className="toggle">
        <input type="checkbox" checked={bg.on} disabled={!bg.chosen} onChange={(e) => run(api.setBackground({ on: e.target.checked, transitionMs: 500 }))} />
        Background on
      </label>
      <label className="field wide">
        <span>Plays</span>
        <ContentSelect value={bg} info={info} empty="Pick a stream or playlist…" onChange={(c) => (c.ndiName || c.playlist || c.video) && run(api.setBackground({ ...c, on: true, transitionMs: 500 }))} />
      </label>
      <EffectPicker value={bg.effect} onChange={(effect) => run(api.setBackground({ effect, on: true, transitionMs: bg.effect ? 0 : 1000 }))} />

      <div className="list-head">
        <h3>Playlists</h3>
        <button
          onClick={async () => {
            const name = await dialog.prompt("New playlist", { message: "A folder of videos that play one after another and start over.", value: "" });
            if (name) run(api.createPlaylist(name).then(() => toast(`Playlist "${name}" made`)));
          }}
        >
          <Icon name="plus" size={13} /> Playlist
        </button>
      </div>
      <input ref={picker} type="file" accept=".mp4,.mov,.m4v,video/*" multiple hidden onChange={(e) => (upload(e.target.files), (e.target.value = ""))} />
      {lists.length === 0 && <small className="muted">None yet. A playlist plays its videos in name order (01-intro.mp4, 02-…), and picks up videos added later.</small>}
      {lists.map((p) => (
        <div key={p.id} className="list-item">
          <div className="list-text">
            <div>{p.name}</div>
            <small>{(p.files ?? []).map((f) => f.name).join(", ") || "no videos yet"}</small>
          </div>
          <button title="Add videos (.mp4 .mov .m4v)" disabled={!!busy} onClick={() => ((target.current = p.id), picker.current?.click())}>
            <Icon name="plus" size={13} /> Videos
          </button>
          <button
            className="icon-btn"
            title="Delete the playlist and its videos"
            onClick={async () =>
              (await dialog.confirm(`Delete playlist "${p.name}"?`, { message: `Its ${p.videos} video(s) are deleted from the media server.`, okLabel: "Delete", danger: true })) && run(api.deletePlaylist(p.id))
            }
          >
            <Icon name="trash" size={14} />
          </button>
        </div>
      ))}
      {busy && <small className="muted">Uploading {busy}</small>}
      {folder && <small className="muted">Videos can also be copied straight into a folder inside {folder} on the media server.</small>}
    </section>
  );
}
