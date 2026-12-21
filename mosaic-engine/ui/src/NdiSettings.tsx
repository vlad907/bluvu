import { useEffect, useState } from "react";
import { api, type NdiSettingsState } from "./api";

// Settings -> Media: how the engine shows NDI inputs' frames, and decodes NDI|HX inputs (H.264 / H.265
// from encoder boxes).
export function NdiSettings({ onError }: { onError: (e: unknown) => void }) {
  const [state, setState] = useState<NdiSettingsState | null>(null);
  useEffect(() => {
    api.ndiSettings().then(setState).catch(onError);
  }, []); // eslint-disable-line react-hooks/exhaustive-deps
  return (
    <section className="list">
      <div className="list-head">
        <h3>NDI inputs</h3>
      </div>
      <label className="toggle">
        <input
          type="checkbox"
          checked={state?.evenFrames !== false}
          disabled={!state}
          onChange={(e) => api.putNdiSettings({ evenFrames: e.target.checked }).then(setState).catch(onError)}
        />
        Show each input's frames one after another
      </label>
      <small className="muted">
        An input's frames arrive a few milliseconds early or late. With this on, each canvas holds them for a frame or two (about 30 ms at 60 fps) and shows
        them in order, one per frame of its own. Off, it shows whichever frame is newest each time it draws, which shows some frames twice and passes over
        others: a stutter in slow pans. It takes effect at once on every canvas. Turn it off only to compare.
      </small>
      <label className="toggle">
        <input
          type="checkbox"
          checked={!!state?.gpuDecode}
          disabled={!state}
          onChange={(e) => api.putNdiSettings({ gpuDecode: e.target.checked }).then(setState).catch(onError)}
        />
        Decode compressed NDI (NDI|HX, H.265) on the GPU
      </label>
      <small className="muted">
        Streams from encoder boxes are decoded on this PC's processor, which several 4K streams can fill. With this on, the graphics card's video decoder
        does it. Watch Task Manager: the processor should drop and the GPU's "Video Decode" rise within a few seconds; if not, restart the engine once. Turn
        it off again if an input goes black or stutters. Full NDI streams are not affected.
        {state && !state.available ? " (This engine runs without NDI, so it has no effect here.)" : ""}
      </small>
    </section>
  );
}
