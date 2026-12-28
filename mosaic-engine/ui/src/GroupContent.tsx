import { useEffect, useState } from "react";
import { dialog, toast } from "./Dialogs";
import { api, wallBounds, type Layout, type Wall } from "./api";
import { GroupArrangement } from "./Arrangement";
import { Icon } from "./Icons";
import { FADES } from "./Panels";
import { MediaSelect } from "./Settings";

// What a wall group shows: one NDI stream filling it, or a saved preset (any arrangement
// of sources inside the group). Control systems use the same calls (docs/CONTROL_API.md).
export function GroupContent({
  layout,
  wall,
  onChanged,
  onError,
  onEditSources,
}: {
  layout: Layout;
  wall: Wall;
  onChanged: () => void;
  onError: (e: unknown) => void;
  onEditSources: (sourceId: string) => void;
}) {
  const [streams, setStreams] = useState<string[]>([]);
  const [ndi, setNdi] = useState(true);
  const [fade, setFade] = useState(500);
  useEffect(() => {
    const load = () =>
      api
        .sources()
        .then((r) => (setStreams(r.ndi.discovered), setNdi(r.ndi.available)))
        .catch(() => {});
    load();
    const t = window.setInterval(load, 3000);
    return () => window.clearInterval(t);
  }, []);

  const run = (p: Promise<unknown>) => p.then(onChanged).catch(onError);
  const showing = layout.sources.filter((s) => s.group === wall.id);
  const area = wallBounds(wall);
  // Adds a layer to the group without replacing what it shows (to build a preset).
  const addLayer = (ndiName: string) =>
    api
      .addSource({ name: ndiName, type: "ndi", ndiName, group: wall.id, rect: area })
      .then((s) => (onChanged(), onEditSources(s.id)))
      .catch(onError);

  return (
    <>
      <GroupArrangement wall={wall} fade={fade} onChanged={onChanged} onError={onError} />
      <div className="group">
        <h3>Showing now</h3>
        {showing.length === 0 ? (
          <small className="muted">Nothing of its own: the group shows the canvas under it.</small>
        ) : (
          <div className="showing">
            {[...showing].reverse().map((s) => (
              <button key={s.id} className="link" onClick={() => onEditSources(s.id)} title="Edit this layer">
                {s.name}
                {s.type === "ndi" ? "" : ` (${s.type === "solid" ? "colour" : s.type === "image" ? "image" : s.type === "video" ? "video" : s.type === "capture" ? "capture" : s.type === "effect" ? "animation" : "pattern"})`}
              </button>
            ))}
          </div>
        )}
        <label className="field wide" title="Shows one NDI stream on the whole group">
          <span>Fill with</span>
          <select value="" disabled={!ndi} onChange={(e) => e.target.value && run(api.showOnGroup(wall.id, e.target.value, fade))}>
            <option value="">{ndi ? `Pick a stream (${streams.length} found)` : "NDI unavailable in this build"}</option>
            {streams.map((n) => (
              <option key={n} value={n}>
                {n}
              </option>
            ))}
          </select>
        </label>
        <label className="field wide" title="Adds a stream as another layer, which you then place under Inputs">
          <span>Add layer</span>
          <select value="" disabled={!ndi} onChange={(e) => e.target.value && addLayer(e.target.value)}>
            <option value="">Pick a stream</option>
            {streams.map((n) => (
              <option key={n} value={n}>
                {n}
              </option>
            ))}
          </select>
        </label>
        <div className="field wide">
          <span>Transition</span>
          <div className="cells">
            <select aria-label="Transition" value={fade} onChange={(e) => setFade(+e.target.value)}>
              {FADES.map(([label, ms]) => (
                <option key={ms} value={ms}>
                  {label}
                </option>
              ))}
            </select>
            <button disabled={!showing.length} onClick={() => run(api.clearGroup(wall.id, fade))}>
              Clear group
            </button>
          </div>
        </div>
        {showing.some((s) => s.type === "video") && (
          <button onClick={() => run(api.restartWall(wall.id))} title="Every video in this group from its first frame, together">
            <Icon name="restart" size={14} /> Restart videos
          </button>
        )}
      </div>

      <div className="group">
        <h3>If a stream drops</h3>
        <div className="field stack" title="What this group shows while a stream sends nothing">
          <MediaSelect
            value={wall.fallbackImage ?? ""}
            placeholder={layout.fallbackImage ? `The layout's default (${layout.fallbackImage})` : "The last frame (no image)"}
            onError={onError}
            onChange={(fallbackImage) => run(api.patchWall(wall.id, { fallbackImage }))}
          />
        </div>
      </div>

      <div className="group">
        <h3>Presets</h3>
        {wall.presets.length === 0 && (
          <small className="muted">Set up what the group should show, then save it as a preset to switch back to it with one click or one API call.</small>
        )}
        <div className="rows">
          {wall.presets.map((p) => (
            <div key={p.id} className={`list-item${p.id === wall.activePreset ? " selected" : ""}`}>
              <div className="list-text">
                <div>
                  {p.name} <small title="Its id, for control systems">{p.id}</small>
                </div>
                <small>
                  {p.sources.map((s) => s.name).join(", ") || "empty"}
                </small>
              </div>
              <button className="icon-btn" title="Show this preset" onClick={() => run(api.recallGroupPreset(wall.id, p.id, fade))}>
                <Icon name="play" size={14} />
              </button>
              <button className="icon-btn" title="Overwrite with what the group shows now" onClick={async () => (await dialog.confirm(`Overwrite "${p.name}"?`, { message: `It will hold what ${wall.name} shows now.`, okLabel: "Overwrite" })) && run(api.saveGroupPreset(wall.id, p.name).then(() => toast(`"${p.name}" updated`)))}>
                <Icon name="overwrite" size={14} />
              </button>
              <button className="icon-btn" title="Delete" onClick={async () => (await dialog.confirm(`Delete preset "${p.name}"?`, { message: "Control systems that recall it will get an error.", okLabel: "Delete", danger: true })) && run(api.deleteGroupPreset(wall.id, p.id))}>
                <Icon name="trash" size={14} />
              </button>
            </div>
          ))}
        </div>
        <button
          className="primary"
          onClick={async () => {
            const name = await dialog.prompt("Save preset", { message: `Saves what ${wall.name} shows now. The same name overwrites a preset.`, value: `Preset ${wall.presets.length + 1}` });
            if (name) run(api.saveGroupPreset(wall.id, name).then((p) => toast(`Preset saved · id ${p.id}`)));
          }}
        >
          <Icon name="plus" size={14} /> Save current as preset
        </button>
      </div>
    </>
  );
}
