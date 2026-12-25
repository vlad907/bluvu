import { useState } from "react";
import { dialog } from "./Dialogs";
import { api, type EndpointDisplay, type EndpointsInfo, type EndpointView, type Layout, type NdiReceiveMode, type Screen } from "./api";
import { NumberField, TextField } from "./Inspector";

const NDI_MODE_NAMES: Record<string, string> = { rudp: "Reliable UDP", multitcp: "Multi-TCP", udp: "UDP", tcp: "Single TCP" };

const screenLabel = (s: Screen) => `${s.short}${s.primary ? " (main)" : ""} · ${s.width}×${s.height}${s.monitor ? ` · ${s.monitor}` : ""}`;

// With "Take the inputs straight from the network": which screens do, and why the others don't.
function DirectNote({ endpoint }: { endpoint: EndpointView }) {
  const groups = new Map<string, number[]>();
  for (const d of endpoint.displays) {
    if (d.blank || !d.output) continue;
    const inputs = [...new Set((d.direct?.layers ?? []).map((l) => l.stream))].join(", ") || "black";
    const text = d.directWhy
      ? `on the media server's picture: ${d.directWhy}`
      : !d.direct
        ? "on the media server's picture"
        : d.source === "direct"
          ? `straight from ${inputs}`
          : d.source === "server" && d.sourceNote
            ? `on the media server's picture: ${d.sourceNote}`
            : endpoint.online && d.source === undefined
              ? "on the media server's picture until this PC's receiver is updated"
              : `changing over to ${inputs}…`;
    groups.set(text, [...(groups.get(text) ?? []), d.index]);
  }
  if (!endpoint.online || !groups.size) return null;
  return (
    <>
      {[...groups].map(([text, screens]) => (
        <small key={text} className="wide-note muted">
          Display{screens.length > 1 ? "s" : ""} {screens.join(", ")}: {text}
        </small>
      ))}
    </>
  );
}

function ago(s: number | null) {
  if (s == null) return "never";
  if (s < 60) return `${s}s ago`;
  if (s < 3600) return `${Math.round(s / 60)} min ago`;
  return `${Math.round(s / 3600)} h ago`;
}

const minutesLeft = (e: EndpointView) => Math.ceil((e.pausedSecondsLeft ?? 0) / 60);

// Sidebar list: endpoints with their health, and PCs that checked in but aren't set up yet.
// What held a freeze up, in plain words (the receiver's log has the details).
const freezeCause: Record<string, string> = {
  network: "no frames arriving from the media server",
  wait: "Windows / the GPU didn't take a new frame",
  upload: "copying pictures to the GPU was slow",
  present: "drawing was slow (GPU or driver busy)",
  screen: "the monitors skipped refreshes",
  loop: "the receiver didn't get CPU time",
};

export function EndpointList({
  info,
  selectedId,
  onSelect,
  onSetUp,
}: {
  info: EndpointsInfo | null;
  selectedId: string | null;
  onSelect: (id: string) => void;
  onSetUp: (host: string, screens: Screen[]) => void;
}) {
  return (
    <section className="list">
      <div className="list-head">
        <h3 title="Receiving PCs of this canvas: set up here which output goes on each of their screens">Endpoints</h3>
        <button onClick={() => onSetUp("", [])}>+ Add</button>
      </div>
      {info?.groupSync && info.groupSync.pcs >= 2 && info.groupSync.spreadMs !== undefined && (
        <small
          className={info.groupSync.spreadMs > 12 ? "warn" : "muted"}
          title={`Measured over ${info.groupSync.frames} frames on each PC's estimate of the engine's clock. Per PC (+ = later than the average): ${(info.groupSync.perPc ?? [])
            .map((p) => `${p.name} ${p.offsetMs > 0 ? "+" : ""}${p.offsetMs} ms`)
            .join(", ")}`}
        >
          {info.groupSync.pcs} PCs in step: {info.groupSync.spreadMs} ms apart (worst {info.groupSync.maxMs} ms)
          {info.groupSync.spreadMs > 12 ? " · set a Buffer so they show frames at the same time" : ""}
        </small>
      )}
      {!info?.endpoints.length && !info?.unassigned.length && (
        <small className="muted">
          A receiving PC appears here once its dashboard has this PC set as <i>Engine PC</i>.
        </small>
      )}
      {info?.endpoints.map((e) => {
        const ok = e.displays.filter((d) => d.ok).length;
        const paused = minutesLeft(e);
        const state = !e.online ? "off" : paused ? "warn" : ok === e.displays.length ? "on" : "warn";
        return (
          <div key={e.id} className={`list-item${e.id === selectedId ? " selected" : ""}`} onClick={() => onSelect(e.id)}>
            <span className={`dot ${state}`} />
            <div className="list-text">
              <div>{e.name}</div>
              <small>
                {paused ? `stopped for remote support · ${paused} min left` : e.online ? `${ok}/${e.displays.length} display(s) playing` : `offline · seen ${ago(e.lastSeenSecondsAgo)}`}
              </small>
            </div>
          </div>
        );
      })}
      {info?.unassigned.map((u) => (
        <div key={u.host} className="list-item new-pc">
          <span className={`dot ${u.online ? "on" : "off"}`} />
          <div className="list-text">
            <div>{u.host}</div>
            <small>
              not set up · {u.screens.length} screen(s) · {u.address}
            </small>
          </div>
          {u.address && (
            <button style={{ background: "transparent", color: "var(--muted)" }} onClick={() => openDashboard(u.address, u.dashboardPort)} title="Open this PC's own dashboard in a new tab">
              Dashboard ↗
            </button>
          )}
          <button onClick={() => onSetUp(u.host, u.screens)}>Set up</button>
        </div>
      ))}
      {!!info?.elsewhere?.length && (
        <small className="muted" title="A PC follows the canvas it's set up on. To move one here, remove it on that canvas first.">
          On other canvases: {info.elsewhere.map((x) => `${x.name || x.host} (${x.layout})`).join(", ")}
        </small>
      )}
    </section>
  );
}

// A receiving PC's own dashboard (videowall.py), at the address it last checked in from.
const dashboardUrl = (address: string, port?: number) => `http://${address.includes(":") ? `[${address}]` : address}:${port || 8080}/`;
const openDashboard = (address: string, port?: number) => window.open(dashboardUrl(address, port), "_blank", "noopener");

// One endpoint: which output each display slot shows, on which screen, and whether it's playing.
export function EndpointPanel({
  layout,
  endpoint,
  receiverVersion,
  onChanged,
  onError,
  onClose,
}: {
  layout: Layout;
  endpoint: EndpointView;
  receiverVersion?: string; // the version the engine hands out
  onChanged: () => void;
  onError: (e: unknown) => void;
  onClose: () => void;
}) {
  const [groupPick, setGroupPick] = useState("");
  const [pauseFor, setPauseFor] = useState(30);
  const paused = minutesLeft(endpoint);
  const pause = (on: boolean, minutes?: number) => api.pauseEndpoint(endpoint.id, on, minutes).then(onChanged).catch(onError);
  const slots: EndpointDisplay[] = endpoint.displays.map(({ screen, output, part, blank, hold }) => ({ screen, output, ...(part ? { part } : {}), ...(blank ? { blank: true } : {}), ...(hold !== undefined ? { hold } : {}) }));
  // Ways to cut one stream across several screens: [label, cols, rows].
  const GRIDS: [string, number, number][] = [
    ["2×2", 2, 2],
    ["2 side by side", 2, 1],
    ["2 stacked", 1, 2],
    ["3×3", 3, 3],
  ];
  const cellName = (cols: number, rows: number, index: number) => {
    const col = (index - 1) % cols;
    const row = Math.floor((index - 1) / cols);
    const v = rows === 1 ? "" : rows === 2 ? ["top", "bottom"][row] : `row ${row + 1}`;
    const h = cols === 1 ? "" : cols === 2 ? ["left", "right"][col] : `column ${col + 1}`;
    return [v, h].filter(Boolean).join(" ");
  };
  const save = (displays: EndpointDisplay[]) => api.putEndpoint(endpoint.id, { displays }).then(onChanged).catch(onError);
  const setSlot = (i: number, p: Partial<EndpointDisplay>) => save(slots.map((d, j) => (j === i ? { ...d, ...p } : d)));
  // Bezel correction belongs to the whole grid: set it on every screen showing a cell of the same cut of the same output.
  const setGap = (of: EndpointDisplay, gap: { gapX?: number; gapY?: number }) =>
    save(slots.map((d) => (d.part && of.part && d.output === of.output && d.part.cols === of.part.cols && d.part.rows === of.part.rows ? { ...d, part: { ...d.part, ...gap } } : d)));
  const used = new Set(slots.map((d) => d.output));
  const nextFree = () => layout.outputs.find((o) => !used.has(o.id))?.id ?? layout.outputs[0]?.id ?? "";

  const outputOptions = (
    <>
      <option value="">— nothing —</option>
      {layout.walls.map((w) => (
        <optgroup key={w.id} label={w.name}>
          {layout.outputs
            .filter((o) => o.group === w.id)
            .map((o) => (
              <option key={o.id} value={o.id}>
                {o.name} · {o.ndiName}
              </option>
            ))}
        </optgroup>
      ))}
      <optgroup label="Standalone">
        {layout.outputs
          .filter((o) => !layout.walls.some((w) => w.id === o.group))
          .map((o) => (
            <option key={o.id} value={o.id}>
              {o.name} · {o.ndiName}
            </option>
          ))}
      </optgroup>
    </>
  );

  return (
    <div className="inspector">
      <div className="inspector-head">
        <h2>
          <span className={`dot ${endpoint.online ? "on" : "off"}`} /> {endpoint.name}
        </h2>
        <span style={{ display: "flex", gap: 6, flex: "none" }}>
          {endpoint.address && (
            <button onClick={() => openDashboard(endpoint.address, endpoint.dashboardPort)} title={`Open this PC's own dashboard (${dashboardUrl(endpoint.address, endpoint.dashboardPort)}) in a new tab`}>
              Dashboard ↗
            </button>
          )}
          <button onClick={onClose}>Close</button>
        </span>
      </div>
      <small className="muted">
        {endpoint.online
          ? `Online · ${endpoint.address} · checked in ${ago(endpoint.lastSeenSecondsAgo)} · ${endpoint.screens.length} screen(s)`
          : `Offline · last seen ${ago(endpoint.lastSeenSecondsAgo)}. Its dashboard needs this PC as Engine PC.`}
      </small>

      <div className="group">
        <h3>Remote support</h3>
        {paused > 0 ? (
          <>
            <small className={`wide-note ${endpoint.playerStopped && endpoint.online ? "" : "warn"}`}>
              {!endpoint.online
                ? `Stopped for ${paused} more min. The PC is offline just now; it stays stopped if it's restarting.`
                : endpoint.playerStopped
                  ? `Stopped. Nothing from Mosaic covers its screens or starts by itself, so you can work on it. Starts again by itself in ${paused} min.`
                  : "Stopping… wait for this to say Stopped before working on the PC."}
            </small>
            <div className="row buttons">
              <button className="primary" onClick={() => pause(false)}>
                Start again now
              </button>
              <button disabled={paused >= 240} onClick={() => pause(true, Math.min(240, paused + 30))}>
                + 30 min
              </button>
            </div>
          </>
        ) : (
          <>
            <div className="row buttons">
              <button
                disabled={!endpoint.online || !endpoint.canPause}
                title="Closes the player on this PC and keeps it closed, so you can work on its desktop. The PC keeps listening for Start again."
                onClick={async () =>
                  (await dialog.confirm(`Stop ${endpoint.name}?`, {
                    message: `Its ${endpoint.displays.length} display(s) stop showing the wall and show the PC's own desktop until you start it again, or for ${pauseFor} minutes at most. Other PCs carry on.`,
                    okLabel: "Stop",
                    danger: true,
                  })) && pause(true, pauseFor)
                }
              >
                Stop for remote support
              </button>
              <select value={pauseFor} title="It starts again by itself after this long" onChange={(e) => setPauseFor(+e.target.value)}>
                <option value={15}>15 min</option>
                <option value={30}>30 min</option>
                <option value={60}>1 hour</option>
                <option value={120}>2 hours</option>
                <option value={240}>4 hours</option>
              </select>
            </div>
            {endpoint.online && !endpoint.canPause && <small className="wide-note muted">This PC needs updating before it can be stopped from here.</small>}
          </>
        )}
      </div>

      <div className="group">
        <TextField label="Name" value={endpoint.name} onCommit={(name) => api.putEndpoint(endpoint.id, { name }).then(onChanged).catch(onError)} />
        <TextField label="PC name" value={endpoint.host} onCommit={(host) => api.putEndpoint(endpoint.id, { host }).then(onChanged).catch(onError)} />
        <label className="field wide">
          <span>Player</span>
          <select
            value={endpoint.player ?? "studio_monitor"}
            onChange={(e) => api.putEndpoint(endpoint.id, { player: e.target.value as "studio_monitor" | "mosaic" }).then(onChanged).catch(onError)}
          >
            <option value="studio_monitor">NDI Studio Monitor (one window per display)</option>
            <option value="mosaic">Mosaic Receiver (displays in step)</option>
          </select>
        </label>
        {endpoint.player === "mosaic" && (
          <label
            className="toggle"
            style={{ gridColumn: "1 / -1" }}
            title="When a stream is smaller than the screen showing it, this PC enlarges it with a bicubic filter: edges stay crisp instead of going soft. Turn it off if the PC's GPU runs too hot or drops frames; the picture is then enlarged plainly (bilinear)."
          >
            <input
              type="checkbox"
              checked={!endpoint.plainScaling}
              onChange={(e) => api.putEndpoint(endpoint.id, { plainScaling: !e.target.checked }).then(onChanged).catch(onError)}
            />
            Sharpen enlarged pictures
          </label>
        )}
        {endpoint.player === "mosaic" && (
          <label
            className="toggle"
            title="The receiver measures how much later Windows shows each of this PC's screens and holds the sooner ones back by whole refreshes, so all show a frame together. Switch it off if some of this PC's screens look a frame behind the others (a tear along the seam when something moves across it): then every screen is given each frame at once. Takes effect within seconds, without a restart."
          >
            <input
              type="checkbox"
              checked={endpoint.compensate !== false}
              onChange={(e) => api.putEndpoint(endpoint.id, { compensate: e.target.checked }).then(onChanged).catch(onError)}
            />
            Line up this PC's screens (hold back the sooner ones)
            {endpoint.displays.some((d) => (d.heldRefreshes ?? 0) > 0) && endpoint.compensate !== false
              ? ` · holding ${endpoint.displays.filter((d) => (d.heldRefreshes ?? 0) > 0).length} screen(s) back`
              : ""}
          </label>
        )}
        {endpoint.player === "mosaic" && (
          <label
            className="toggle"
            style={{ gridColumn: "1 / -1" }}
            title="Where this PC's screens show nothing but NDI inputs (a 2×2 on one input, or on four), it takes those inputs from the network itself instead of the picture the media server makes of them: less work for the server and the network. It goes back to the server's picture by itself whenever something else shows on those screens (a video, a name tag, the rest of the mosaic) or an input stops. The PC decodes the inputs, so keep an eye on its GPU below."
          >
            <input
              type="checkbox"
              checked={!!endpoint.direct}
              onChange={(e) => api.putEndpoint(endpoint.id, { direct: e.target.checked }).then(onChanged).catch(onError)}
            />
            Take the inputs straight from the network when it can
          </label>
        )}
        {endpoint.player === "mosaic" && endpoint.direct && <DirectNote endpoint={endpoint} />}
        {endpoint.player === "mosaic" && (
          <label title="How this PC takes its streams from the media server. Reliable UDP is NDI's default and resends what gets lost. Changing it restarts this PC's receiver once: its screens go black for a few seconds. Only the receiver is set; the PC's own NDI settings (NDI Access Manager) are left as they are.">
            <span>NDI receive mode</span>
            <select
              value={endpoint.ndiReceive ?? ""}
              onChange={(e) => api.putEndpoint(endpoint.id, { ndiReceive: e.target.value as NdiReceiveMode }).then(onChanged).catch(onError)}
            >
              <option value="">As this PC is set{endpoint.ndi?.pcMode ? ` (${NDI_MODE_NAMES[endpoint.ndi.pcMode] ?? endpoint.ndi.pcMode})` : ""}</option>
              <option value="rudp">Reliable UDP (NDI's default)</option>
              <option value="multitcp">Multi-TCP</option>
              <option value="udp">UDP (no resending)</option>
              <option value="tcp">Single TCP</option>
            </select>
          </label>
        )}
        {endpoint.player === "mosaic" && endpoint.ndi && (endpoint.ndi.error || (endpoint.ndi.receiverMode ?? "") !== (endpoint.ndiReceive ?? "")) && (
          <small className={`wide-note ${endpoint.ndi.error ? "warn" : "muted"}`}>
            {endpoint.ndi.error
              ? `NDI receive mode: ${endpoint.ndi.error}`
              : `NDI receive mode: the receiver is still running with ${endpoint.ndi.receiverMode ? NDI_MODE_NAMES[endpoint.ndi.receiverMode] ?? endpoint.ndi.receiverMode : "this PC's own setting"}; it restarts with the new one at its next check-in.`}
          </small>
        )}
        {endpoint.player === "mosaic" && endpoint.receiver && (
          <small className={`wide-note ${endpoint.receiver.error || endpoint.receiver.spreadMax10s > 1 ? "warn" : "muted"}`}>
            {endpoint.receiver.error
              ? `Receiver: ${endpoint.receiver.error}`
              : `In step ${(endpoint.receiver.alignedRatio * 100).toFixed(1)}% of refreshes · at most ${endpoint.receiver.spreadMax10s} frame(s) apart (last 10 s) · presenting ${Math.round(endpoint.receiver.presentFps ?? 0)} of ${Math.round(endpoint.receiver.refreshHz)} Hz · upload ${(endpoint.receiver.uploadMs ?? 0).toFixed(1)} ms · ${endpoint.receiver.presenter}`}
          </small>
        )}
        {endpoint.player === "mosaic" && endpoint.receiver && (
          <div className="wide-note sync-box">
            <div className="sync-line">
              <span>On screen, displays apart</span>
              <b className={(endpoint.receiver.screenSpreadNowMs ?? endpoint.receiver.screenSpreadMs ?? 0) > 4 ? "warn" : ""}>
                {endpoint.receiver.timing === "measured"
                  ? `${(endpoint.receiver.screenSpreadNowMs ?? endpoint.receiver.screenSpreadMs ?? 0).toFixed(1)} ms now · ${(endpoint.receiver.screenSpreadMaxMs ?? 0).toFixed(1)} ms max (10 s)`
                  : "not measurable on this PC"}
              </b>
            </div>
            {endpoint.online && endpoint.displays.some((d) => d.timed === false && !d.blank) && (
              <small className="warn">
                Windows doesn't say when display{endpoint.displays.filter((d) => d.timed === false && !d.blank).length > 1 ? "s" : ""}{" "}
                {endpoint.displays.filter((d) => d.timed === false && !d.blank).map((d) => d.index).join(", ")} show a picture, so this PC's screens can't be lined up by
                measuring. If some look a refresh behind, hold the others back under Displays.
              </small>
            )}
            {(() => {
              // Displays Windows shows a refresh later (composited) and the hold-back that matches them.
              const late = endpoint.displays.filter((d) => (d.windowsLateMs ?? 0) > 8).map((d) => d.index);
              const held = endpoint.displays.filter((d) => (d.heldRefreshes ?? 0) > 0).map((d) => d.index);
              if (!late.length) return null;
              return (
                <small className="muted">
                  Windows shows display{late.length > 1 ? "s" : ""} {late.join(", ")} a refresh late (it composites {late.length > 1 ? "them" : "it"}: HDR on, an
                  overlay, the taskbar…).{" "}
                  {held.length
                    ? `The receiver holds display${held.length > 1 ? "s" : ""} ${held.join(", ")} back to match, so all show each frame together.`
                    : endpoint.receiver?.compensate === false
                      ? "Compensation is off."
                      : "Matching it in a few seconds…"}
                </small>
              );
            })()}
            {!!endpoint.receiver.bufferMs && (
              <div className="sync-line">
                <span>Buffer</span>
                <b className={endpoint.receiver.bufferReady ? "" : "warn"}>
                  {endpoint.receiver.bufferReady
                    ? `${endpoint.receiver.bufferMs} ms · frames held ${Math.round(endpoint.receiver.heldMs ?? 0)} ms · ${endpoint.receiver.gapsAbsorbed ?? 0} network stall(s) hidden`
                    : `${endpoint.receiver.bufferMs} ms · waiting for the media server's clock…`}
                </b>
              </div>
            )}
            {endpoint.receiver.freezesTotal !== undefined && (
              <>
                <div className="sync-line">
                  <span>Freezes (screens held a picture)</span>
                  <b className={(endpoint.receiver.freezesLastMinute ?? 0) > 0 ? "warn" : ""}>
                    {endpoint.receiver.freezesLastMinute ?? 0} in the last minute · {endpoint.receiver.freezesTotal} since start
                  </b>
                </div>
                {(endpoint.receiver.freezes ?? []).slice(0, 5).map((f, i) => (
                  <small key={i} className="muted">
                    {f.at.slice(11, 19)} · {Math.round(f.ms)} ms · {freezeCause[f.cause] ?? f.cause}
                  </small>
                ))}
              </>
            )}
            {endpoint.diagnostics?.gpu && (
              <div className="sync-line">
                <span>GPU</span>
                {endpoint.diagnostics.gpu.error ? (
                  <b className="muted">{endpoint.diagnostics.gpu.error}</b>
                ) : (
                  <b className={(endpoint.diagnostics.gpu.utilMax60 ?? 0) >= 95 || endpoint.diagnostics.gpu.throttle60?.length ? "warn" : ""}>
                    {endpoint.diagnostics.gpu.util}% now · {endpoint.diagnostics.gpu.utilMax60}% max (1 min) ·{" "}
                    {((endpoint.diagnostics.gpu.memUsedMB ?? 0) / 1024).toFixed(1)}/{((endpoint.diagnostics.gpu.memTotalMB ?? 0) / 1024).toFixed(1)} GB ·{" "}
                    {endpoint.diagnostics.gpu.tempC} °C
                    {endpoint.diagnostics.gpu.throttle60?.length ? ` · slowed: ${endpoint.diagnostics.gpu.throttle60.join(", ")}` : ""}
                  </b>
                )}
              </div>
            )}
            {endpoint.diagnostics && (
              <>
                <div className="sync-line">
                  <span>Display driver (last hour)</span>
                  <b className={endpoint.diagnostics.driverEvents?.length || endpoint.diagnostics.screenChanges?.length ? "warn" : ""}>
                    {endpoint.diagnostics.driverEventsError
                      ? "can't read the Windows event log"
                      : `${endpoint.diagnostics.driverEvents?.length ?? 0} event(s) · ${endpoint.diagnostics.screenChanges?.length ?? 0} screen change(s)`}
                  </b>
                </div>
                {[
                  ...(endpoint.diagnostics.driverEvents ?? []).map((e) => ({ at: e.at, text: `${e.source} ${e.id}: ${e.message}` })),
                  ...(endpoint.diagnostics.screenChanges ?? []).map((c) => ({ at: c.at, text: `screens changed: ${c.change}` })),
                ]
                  .sort((a, b) => b.at.localeCompare(a.at))
                  .slice(0, 5)
                  .map((e, i) => (
                    <small key={i} className="muted">
                      {e.at.slice(11, 19)} · {e.text}
                    </small>
                  ))}
              </>
            )}
            {endpoint.screens.some((sc) => sc.hz) && (
              <>
                <div className="sync-line" title="Each screen's refresh rate now, the highest Windows offers at this resolution, and what the screen says about itself (its EDID). Screens of one PC at different rates make the slower-paced ones wait: set them all to the same rate in Windows (Display settings, Advanced display).">
                  <span>Screens</span>
                  <b className={new Set(endpoint.screens.map((sc) => sc.hz).filter(Boolean)).size > 1 ? "warn" : ""}>
                    {new Set(endpoint.screens.map((sc) => sc.hz).filter(Boolean)).size > 1
                      ? `different refresh rates: ${[...new Set(endpoint.screens.map((sc) => sc.hz).filter(Boolean))].sort((a, b) => a! - b!).join(" and ")} Hz`
                      : `all at ${endpoint.screens.find((sc) => sc.hz)?.hz} Hz`}
                  </b>
                </div>
                {endpoint.screens.map((sc) => (
                  <small key={sc.device} className="muted">
                    {sc.short} · {sc.edid?.name || sc.model || sc.monitor || "unknown screen"}
                    {sc.edid ? ` (${sc.edid.maker} ${sc.edid.product}, ${sc.edid.year})` : ""} · {sc.width}×{sc.height} at {sc.hz ?? "?"} Hz
                    {sc.rates?.length ? ` · Windows offers up to ${Math.max(...sc.rates)} Hz` : ""}
                    {sc.edid
                      ? ` · screen prefers ${sc.edid.preferred ? `${sc.edid.preferred.width}×${sc.edid.preferred.height} at ${sc.edid.preferred.hz} Hz` : "nothing stated"} · 4K at 60 Hz: ${sc.edid.uhd60}${
                          sc.edid.maxClockMHz ? ` · up to ${sc.edid.maxClockMHz} MHz` : ""
                        }${sc.edid.hdmi2 ? " · HDMI 2.0" : ""}${sc.edid.overridden ? " · EDID replaced on this PC" : ""}`
                      : " · EDID not readable"}
                  </small>
                ))}
              </>
            )}
            <label className="toggle">
              <input
                type="checkbox"
                checked={!!endpoint.flashTest}
                onChange={(e) => api.putEndpoint(endpoint.id, { flashTest: e.target.checked }).then(onChanged).catch(onError)}
              />
              Flash test: all displays flash white together twice a second; film it in slow motion
            </label>
          </div>
        )}
        {endpoint.player === "mosaic" && !paused && !endpoint.receiver && endpoint.online && !endpoint.receiverUpdate && (
          <small className="wide-note muted">Starting the Mosaic Receiver on the PC…</small>
        )}
        {endpoint.receiverUpdate ? (
          <small className="wide-note warn">Receiver: {endpoint.receiverUpdate}</small>
        ) : endpoint.online && receiverVersion ? (
          <small className="wide-note muted">
            {endpoint.receiverVersion === receiverVersion
              ? `Receiver up to date (${receiverVersion.slice(0, 8)})`
              : endpoint.receiverVersion
                ? `Receiver updating to ${receiverVersion.slice(0, 8)} (has ${endpoint.receiverVersion.slice(0, 8)})…`
                : "Receiver: downloading it from this media server…"}
          </small>
        ) : null}
      </div>

      <div className="group">
        <h3>Displays</h3>
        {endpoint.displays.length === 0 && <small className="muted wide-note">No displays yet. Add one, or a whole group at once.</small>}
        {endpoint.displays.map((d, i) => {
          const state = d.error
            ? d.error
            : !endpoint.online
              ? "PC offline"
              : paused
                ? "stopped for remote support"
              : d.ok
                ? "playing"
                : d.reachable === false
                  ? "Studio Monitor not answering"
                  : d.playing
                    ? `playing ${d.playing} instead`
                    : "starting…";
          return (
            <div key={i} className="endpoint-slot wide-note">
              <div className="slot-head">
                <span className={`dot ${d.ok ? "on" : endpoint.online ? "warn" : "off"}`} />
                <b>Display {d.index}</b>
                <small className="muted grow">
                  {state}
                  {d.fps !== undefined && endpoint.player === "mosaic" ? ` · ${d.fps.toFixed(0)} fps` : ""}
                  {endpoint.player === "mosaic" && endpoint.online && d.timed === false ? " · timing not measured" : ""}
                  {endpoint.player === "mosaic" && d.timed !== false && d.offsetMaxMs !== undefined && endpoint.receiver?.timing === "measured"
                    ? ` · +${(d.offsetMs ?? 0).toFixed(1)} ms (max ${d.offsetMaxMs.toFixed(1)})`
                    : ""}
                  {d.heldRefreshes ? ` · held back ${d.heldRefreshes} refresh${d.heldRefreshes > 1 ? "es" : ""}` : ""}
                  {d.missedRefreshes ? ` · ${d.missedRefreshes} repeated` : ""}
                  {d.shownFrameId ? ` · frame ${d.shownFrameId}` : ""}
                  {d.late ? ` · ${d.late} late` : ""}
                </small>
                <button title="Remove this display" onClick={() => save(slots.filter((_, j) => j !== i))}>
                  ✕
                </button>
              </div>
              <select value={d.output} onChange={(e) => setSlot(i, { output: e.target.value })}>
                {outputOptions}
              </select>
              <select
                value={d.part ? `${d.part.cols}x${d.part.rows}:${d.part.index}` : ""}
                title="One stream cut across several screens: each screen shows its piece of the same frame, so they can't drift apart, and the media server sends one stream instead of one per screen. Needs the Mosaic Receiver."
                onChange={(e) => {
                  const m = /^(\d+)x(\d+):(\d+)$/.exec(e.target.value);
                  // Keeps the grid's bezel correction when only the cell changes.
                  const same = m && d.part && d.part.cols === +m[1] && d.part.rows === +m[2];
                  setSlot(i, { part: m ? { cols: +m[1], rows: +m[2], index: +m[3], ...(same ? { gapX: d.part!.gapX, gapY: d.part!.gapY } : {}) } : undefined });
                }}
              >
                <option value="">Shows: the whole picture</option>
                {GRIDS.map(([label, cols, rows]) => (
                  <optgroup key={label} label={`One stream across ${label}`}>
                    {Array.from({ length: cols * rows }, (_, k) => (
                      <option key={k} value={`${cols}x${rows}:${k + 1}`}>
                        Shows: {cellName(cols, rows, k + 1)} of {label}
                      </option>
                    ))}
                  </optgroup>
                ))}
              </select>
              <select value={d.screen} onChange={(e) => setSlot(i, { screen: e.target.value })}>
                <option value="">Screen: next free one</option>
                {endpoint.screens.map((s) => (
                  <option key={s.device} value={s.device}>
                    Screen: {screenLabel(s)}
                  </option>
                ))}
                {d.screen && !endpoint.screens.some((s) => s.device === d.screen) && <option value={d.screen}>Screen: {d.screen} (not on this PC)</option>}
              </select>
              {endpoint.player === "mosaic" && (
                <label
                  className="toggle"
                  title="Shows black on this screen instead of its stream; the PC and its other screens carry on. For a monitor that can't be switched off by itself. Control panels switch it with POST /api/endpoints/<id>/displays/<n>/blank."
                >
                  <input
                    type="checkbox"
                    checked={!!d.blank}
                    onChange={(e) => api.blankEndpointDisplay(endpoint.id, i + 1, e.target.checked).then(onChanged).catch(onError)}
                  />
                  Off (black)
                </label>
              )}
              {endpoint.player === "mosaic" && (
                <select
                  value={d.hold ?? ""}
                  title="Some screens show each frame a refresh later than the others on the same PC. The receiver measures this and holds the sooner ones back. When it can't be measured (a tear along the seam while the numbers look right), hold the sooner screens back here by hand. One refresh is 1/60 of a second on a 60 Hz screen. Takes effect within seconds, without a restart."
                  onChange={(e) => setSlot(i, { hold: e.target.value === "" ? undefined : +e.target.value })}
                >
                  <option value="">Hold back: as measured</option>
                  <option value="0">Hold back: never</option>
                  <option value="1">Hold back: 1 refresh</option>
                  <option value="2">Hold back: 2 refreshes</option>
                </select>
              )}
              {d.part && (
                <div
                  className="row"
                  title="Bezel correction: the gap from the edge of one picture to the edge of the next (both bezels), in pixels of the stream. That much of the picture is left out between the screens, so lines run straight across them. Applies to every screen of this grid."
                >
                  {d.part.cols > 1 && <NumberField label="Bezel gap across (px)" value={d.part.gapX ?? 0} onCommit={(gapX) => setGap(d, { gapX })} />}
                  {d.part.rows > 1 && <NumberField label="Bezel gap down (px)" value={d.part.gapY ?? 0} onCommit={(gapY) => setGap(d, { gapY })} />}
                </div>
              )}
            </div>
          );
        })}
        {endpoint.player === "mosaic" && (
          <label
            className="toggle"
            title="For mapping: every screen on this PC shows its screen number (the DISPLAY number in the Screen lists here), its size, and which display it's set up as, instead of its picture. A white frame runs along the edges of each screen. Turns itself off after 10 minutes."
          >
            <input
              type="checkbox"
              checked={(endpoint.identifySecondsLeft ?? 0) > 0}
              onChange={(e) => api.identifyEndpoint(endpoint.id, e.target.checked).then(onChanged).catch(onError)}
            />
            Identify screens: each screen shows its number instead of its picture
            {(endpoint.identifySecondsLeft ?? 0) > 0 ? ` (on, ${Math.ceil((endpoint.identifySecondsLeft ?? 0) / 60)} min left)` : ""}
          </label>
        )}
        <div className="row buttons">
          <button onClick={() => save([...slots, { screen: "", output: nextFree() }])}>+ Display</button>
          <select
            value=""
            title="Four screens showing one output's picture as a 2×2: one stream, cut up by the receiver"
            onChange={(e) => {
              if (!e.target.value) return;
              save([...slots, ...[1, 2, 3, 4].map((index) => ({ screen: "", output: e.target.value, part: { cols: 2, rows: 2, index } }))]);
            }}
          >
            <option value="">+ 2×2 from one output…</option>
            {layout.outputs.map((o) => (
              <option key={o.id} value={o.id}>
                {o.name} ({o.width}×{o.height})
              </option>
            ))}
          </select>
          <select
            value={groupPick}
            onChange={(e) => {
              const w = layout.walls.find((x) => x.id === e.target.value);
              setGroupPick("");
              if (!w) return;
              // One display slot per panel of the group, in order (row by row).
              const add = layout.outputs.filter((o) => o.group === w.id).map((o) => ({ screen: "", output: o.id }));
              save([...slots, ...add]);
            }}
          >
            <option value="">+ Whole group…</option>
            {layout.walls.map((w) => (
              <option key={w.id} value={w.id}>
                {w.name} ({w.cols * w.rows})
              </option>
            ))}
          </select>
        </div>
        {endpoint.online && endpoint.screens.length > 0 && endpoint.displays.length > endpoint.screens.length && (
          <small className="warn wide-note">
            {endpoint.displays.length} displays but the PC has only {endpoint.screens.length} screen(s).
          </small>
        )}
      </div>

      <small className="muted">
        The PC sets itself up within a few seconds: one Studio Monitor per display, full screen on its screen, playing the
        output's stream. Its own dashboard then shows it as managed here.
      </small>
      <button className="danger" onClick={async () => (await dialog.confirm(`Remove endpoint "${endpoint.name}"?`, { message: "The PC keeps showing what it shows now, and goes back to manual setup.", okLabel: "Remove", danger: true })) && api.deleteEndpoint(endpoint.id).then(() => (onClose(), onChanged())).catch(onError)}>
        Remove endpoint
      </button>
    </div>
  );
}
