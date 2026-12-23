import { useEffect, useState } from "react";
import { api, type AudioInfo, type AudioOutput, type Layout } from "./api";
import { Icon } from "./Icons";
import { TextField } from "./Inspector";

// A level meter: two bars (left, right), -60..0 dBFS, red near the top.
function Meter({ db }: { db?: number[] }) {
  return (
    <div className="audio-meter" title={db ? `${db.join(" / ")} dBFS${db.length === 1 ? " (mono)" : ""}` : undefined}>
      {(db ?? [-100, -100]).map((_, i) => {
        const v = db?.[i] ?? -100;
        return (
          <span key={i}>
            <i className={v > -3 ? "hot" : v > -12 ? "warm" : ""} style={{ width: `${Math.max(0, Math.min(100, ((v + 60) / 60) * 100))}%` }} />
          </span>
        );
      })}
    </div>
  );
}

// Settings → Audio: the media server's sound outputs. Each plays one NDI source's audio on one of
// the PC's sound devices (a channel pair of it), delayed to match the wall, with its own volume.
export function AudioSection({ layout, onChanged, onError }: { layout: Layout; onChanged: () => void; onError: (e: unknown) => void }) {
  const [info, setInfo] = useState<AudioInfo | null>(null);
  const outputs = layout.audioOutputs ?? [];

  useEffect(() => {
    let alive = true;
    const load = () =>
      api
        .audio()
        .then((i) => alive && setInfo(i))
        .catch(() => {});
    load();
    const t = setInterval(load, 500);
    return () => {
      alive = false;
      clearInterval(t);
    };
  }, []);

  const save = (next: AudioOutput[]) => api.putLayout({ audioOutputs: next }).then(onChanged).catch(onError);
  const patch = (id: string, p: Partial<AudioOutput>) => save(outputs.map((o) => (o.id === id ? { ...o, ...p } : o)));

  // NDI sources to pick from: the layout's own, then anything else on the network.
  const named = layout.sources.filter((s) => s.type === "ndi" && s.ndiName);
  const sourceNames = [...new Set([...named.map((s) => s.ndiName!), ...(info?.ndiSources ?? [])])];
  const label = (ndi: string) => {
    const s = named.find((x) => x.ndiName === ndi);
    return s && s.name !== ndi ? `${s.name} (${ndi})` : ndi;
  };
  const inputs = info?.inputs ?? [];

  // What the other canvases play. Every canvas has its own sound outputs and they all play into
  // the same sound devices, so one left on elsewhere is heard mixed in with this canvas's.
  const defaultDevice = info?.devices.find((d) => d.default)?.id ?? "";
  const deviceOf = (o: AudioOutput) => o.device || defaultDevice;
  const jacks = (o: AudioOutput) => (o.monoChannel ? [o.monoChannel] : [o.channelPair * 2 + 1, o.channelPair * 2 + 2]);
  const jacksText = (o: AudioOutput) => (o.monoChannel ? `output ${o.monoChannel} (mono)` : `outputs ${o.channelPair * 2 + 1}-${o.channelPair * 2 + 2}`);
  const deviceName = (o: AudioOutput) => info?.devices.find((d) => d.id === deviceOf(o))?.name || o.deviceName || "the default device";
  const others = (info?.elsewhere ?? []).flatMap((c) => c.audioOutputs.filter((o) => o.enabled && o.source).map((o) => ({ c, o })));
  const clashes = (mine: AudioOutput) =>
    mine.enabled ? others.filter(({ o }) => deviceOf(o) === deviceOf(mine) && jacks(o).some((j) => jacks(mine).includes(j))) : [];
  const turnOff = (canvas: string, list: AudioOutput[], id: string) =>
    api
      .putLayoutOn(canvas, { audioOutputs: list.map((o) => (o.id === id ? { ...o, enabled: false } : o)) })
      .then(onChanged)
      .catch(onError);

  return (
    <section className="list">
      <div className="list-head">
        <h3>Audio</h3>
        <button
          onClick={() =>
            save([
              ...outputs,
              {
                id: "",
                name: `Audio ${outputs.length + 1}`,
                device: info?.devices.find((d) => d.default)?.id ?? "",
                source: named[0]?.ndiName ?? "",
                channelPair: 0,
                volumeDb: 0,
                mute: false,
                matchWall: true,
                delayMs: 0,
                enabled: true,
              },
            ])
          }
        >
          <Icon name="plus" size={13} /> Output
        </button>
      </div>
      <small className="muted">
        Plays an NDI source's sound, or a sound input such as a capture card's audio, on one of the media server's sound devices, delayed to match the wall
        {info ? ` (${Math.round(info.wallDelayMs)} ms now: the receivers' buffer plus the media server's and receivers' own delay)` : ""}. The TVs add their own
        processing on top: clap in front of the wall and adjust the trim until sound and picture line up.
      </small>
      {info?.devicesError && <small className="warn">{info.devicesError}</small>}
      {others.length > 0 && (
        <div className="audio-output">
          <small className="muted">Other canvases are playing sound too (every canvas has its own outputs, into the same sound devices):</small>
          {others.map(({ c, o }) => {
            const mixed = outputs.some((mine) => clashes(mine).some((x) => x.o === o));
            return (
              <div className="audio-row" key={`${c.canvas}-${o.id}`}>
                <small className={mixed ? "warn" : "muted"} style={{ flex: 1, whiteSpace: "normal", overflow: "visible" }}>
                  {c.name}: {label(o.source)} on {deviceName(o)}, {jacksText(o)}
                  {mixed ? " (mixed in with an output here)" : ""}
                </small>
                <button className="ghost" title={`Turn off "${o.name}" on the canvas "${c.name}"`} onClick={() => turnOff(c.canvas, c.audioOutputs, o.id)}>
                  Turn off
                </button>
              </div>
            );
          })}
        </div>
      )}
      {outputs.map((o) => {
        const st = info?.outputs.find((s) => s.id === o.id);
        const dev = info?.devices.find((d) => d.id === o.device);
        const pairs = Math.max(1, Math.floor((dev?.channels ?? 2) / 2));
        const mixedWith = clashes(o);
        const problem =
          st?.error ||
          st?.sourceError ||
          (mixedWith.length ? `mixed with ${mixedWith.map(({ c }) => c.name).join(" and ")}: the same ${o.monoChannel ? "output" : "outputs"} of this device` : "");
        return (
          <div className="audio-output" key={o.id}>
            <div className="audio-row">
              <TextField label="Name" value={o.name} onCommit={(name) => patch(o.id, { name })} />
              <label className="toggle" title="Plays when on">
                <input type="checkbox" checked={o.enabled} onChange={(e) => patch(o.id, { enabled: e.target.checked })} />
                On
              </label>
              <button className="icon-btn" title="Remove this output" onClick={() => save(outputs.filter((x) => x.id !== o.id))}>
                <Icon name="trash" size={14} />
              </button>
            </div>
            <label className="field wide">
              <span>Source</span>
              <select value={o.source} onChange={(e) => patch(o.id, { source: e.target.value })}>
                <option value="">Choose a source…</option>
                <optgroup label="NDI sources">
                  {sourceNames.map((n) => (
                    <option key={n} value={n}>
                      {label(n)}
                    </option>
                  ))}
                </optgroup>
                {inputs.length > 0 && (
                  <optgroup label="Sound inputs (capture card audio, line in)">
                    {inputs.map((d) => (
                      <option key={d.id} value={`input:${d.id}`}>
                        {d.name}
                      </option>
                    ))}
                  </optgroup>
                )}
                {o.source && !sourceNames.includes(o.source) && !inputs.some((d) => `input:${d.id}` === o.source) && (
                  <option value={o.source}>{o.source.startsWith("input:") ? "a sound input (not connected)" : `${o.source} (not seen)`}</option>
                )}
              </select>
            </label>
              <label className="field wide">
                <span>Device</span>
                <select
                  value={o.device}
                  onChange={(e) => patch(o.id, { device: e.target.value, deviceName: info?.devices.find((d) => d.id === e.target.value)?.name ?? "", channelPair: 0 })}
                >
                  <option value="">Windows default</option>
                  {info?.devices.map((d) => (
                    <option key={d.id} value={d.id}>
                      {d.name}
                      {d.channels > 2 ? ` (${d.channels} ch)` : ""}
                    </option>
                  ))}
                  {o.device && info && !dev && <option value={o.device}>{o.deviceName || "a device"} (not connected)</option>}
                </select>
              </label>
              {(
                <label className="field wide" title="Stereo on a pair of the device's outputs, or left and right mixed onto one output alone (a mono feed per connector, for a DSP's inputs).">
                  <span>Outputs</span>
                  <select
                    value={o.monoChannel ? `m${o.monoChannel}` : `p${o.channelPair}`}
                    onChange={(e) =>
                      patch(o.id, e.target.value[0] === "m" ? { monoChannel: +e.target.value.slice(1) } : { monoChannel: 0, channelPair: +e.target.value.slice(1) })
                    }
                  >
                    {Array.from({ length: Math.max(pairs, 1) }, (_, i) => (
                      <option key={`p${i}`} value={`p${i}`}>
                        {i * 2 + 1}–{i * 2 + 2} stereo
                      </option>
                    ))}
                    {Array.from({ length: Math.max(dev?.channels ?? 2, o.monoChannel ?? 0) }, (_, i) => (
                      <option key={`m${i + 1}`} value={`m${i + 1}`}>
                        {i + 1} mono
                      </option>
                    ))}
                  </select>
                </label>
              )}
            <div className="audio-row">
              <label className="field wide">
                <span title="Volume">{o.mute ? "Muted" : `${o.volumeDb > 0 ? "+" : ""}${o.volumeDb} dB`}</span>
                <input
                  type="range"
                  aria-label="Volume"
                  min={-60}
                  max={12}
                  step={1}
                  defaultValue={o.volumeDb}
                  key={`${o.id}-${o.volumeDb}`}
                  onPointerUp={(e) => patch(o.id, { volumeDb: +(e.target as HTMLInputElement).value })}
                  onKeyUp={(e) => patch(o.id, { volumeDb: +(e.target as HTMLInputElement).value })}
                />
              </label>
              <label className="toggle">
                <input type="checkbox" checked={o.mute} onChange={(e) => patch(o.id, { mute: e.target.checked })} />
                Mute
              </label>
            </div>
            <div className="audio-row">
              <label className="toggle grow" title="Delay it as much as the wall's picture, plus the trim">
                <input type="checkbox" checked={o.matchWall} onChange={(e) => patch(o.id, { matchWall: e.target.checked, delayMs: e.target.checked ? 0 : Math.round(st?.delayMs ?? info?.wallDelayMs ?? 0) })} />
                Match the wall
              </label>
              <label className="field">
                <span>{o.matchWall ? "Trim (ms)" : "Delay (ms)"}</span>
                <input
                  type="number"
                  step={5}
                  min={o.matchWall ? -1000 : 0}
                  max={5000}
                  defaultValue={o.delayMs}
                  key={`${o.id}-${o.delayMs}-${o.matchWall}`}
                  onBlur={(e) => +e.target.value !== o.delayMs && patch(o.id, { delayMs: +e.target.value })}
                  onKeyDown={(e) => e.key === "Enter" && (e.target as HTMLInputElement).blur()}
                />
              </label>
            </div>
            <div className="audio-row">
              <Meter db={st?.levelDb} />
              <small className={problem ? "warn" : "muted"} title={problem || undefined}>
                {!o.enabled
                  ? "off"
                  : !st
                    ? o.source
                      ? "starting…"
                      : "choose a source"
                    : problem
                      ? problem
                      : `${st.device || "default device"} · delayed ${Math.round(st.delayMs)} ms${st.jumps ? ` · ${st.jumps} skip(s)` : ""}`}
              </small>
            </div>
          </div>
        );
      })}
      {!outputs.length && <small className="muted">No audio outputs yet.</small>}
    </section>
  );
}
