// ALL COPY FOR THE DOCS PAGE LIVES HERE.
// Edit this file, then run `node src/build-docs.mjs` from the site/ folder to rewrite docs.html.
// Every statement here comes from the product's own documentation (mosaic-engine/README.md and
// mosaic-engine/docs/). Keep it in step with the product: don't add a number that isn't in there.

const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
// A code block with a Copy button. `label` is the small heading above it.
const pre = (label, code) => `<figure class="code glass"><figcaption class="mono"><span>${esc(label)}</span><button class="copy mono" type="button" aria-label="Copy the code">Copy</button></figcaption><pre><code>${esc(code.trim())}</code></pre></figure>`;
// A table. First row is the header. Cells may contain simple HTML.
const table = (rows, cls = "") => `<div class="dtable-wrap glass" tabindex="0"><table class="dtable ${cls}"><thead><tr>${rows[0].map((h) => `<th scope="col">${h}</th>`).join("")}</tr></thead><tbody>${rows.slice(1).map((r) => `<tr>${r.map((c, i) => (i ? `<td>${c}</td>` : `<th scope="row">${c}</th>`)).join("")}</tr>`).join("")}</tbody></table></div>`;
const note = (title, text) => `<aside class="note"><b>${title}</b><p>${text}</p></aside>`;
const list = (items) => `<ul class="dots">${items.map((i) => `<li>${i}</li>`).join("")}</ul>`;
const steps = (items) => `<ol class="nsteps">${items.map((i) => `<li>${i}</li>`).join("")}</ol>`;

export default {
  site: {
    url: "https://bluvu.video/docs",
    title: "Bluvu Mosaic docs: features, setup and use cases",
    description: "How Bluvu Mosaic works: mapping screens, sources and layers, presets, receiving PCs, sync, sound zones, the control API, and how venues use it.",
  },
  hero: {
    eyebrow: "Docs",
    title: "Everything Bluvu Mosaic does, and how to use it.",
    sub: "A guide for the people who install and run the wall: what each feature does, where it is in the editor, and how different kinds of room put it together.",
  },

  groups: [
    /* ======================= START HERE ======================= */
    {
      title: "Start here",
      sections: [
        {
          id: "overview", title: "How Bluvu Mosaic works",
          lead: "One media server holds a virtual canvas. Sources go onto the canvas, and each screen shows its own piece of it.",
          body: `
<p>Bluvu Mosaic is software for a Windows PC with a GPU. That PC is the <b>media server</b>. It takes in every source, composes them on a canvas on the GPU, cuts out the part each screen should show, and sends it on in one of two ways:</p>
${list([
  "<b>Over the network</b>, as an NDI stream, to a small <b>receiving PC</b> behind the screens.",
  "<b>Straight out of its own graphics card</b>, over HDMI or DisplayPort, with no network involved.",
])}
<p>Everything is set up in the <b>editor</b>, a web page served by the media server at <code>http://&lt;media-server&gt;:8090</code>. Changes apply to the live wall as you make them and are saved on the media server.</p>
<h3>The words used in the editor</h3>
${table([
  ["Word", "What it means"],
  ["Canvas", "The virtual surface that sources are placed on. A media server can run several canvases at once, one per separate wall or area."],
  ["Source (input)", "Something to show: an NDI stream, a capture card, a video file, an image, a solid colour or the test pattern."],
  ["Output", "One screen's picture: a region of the canvas with its own resolution, rotation and tilt."],
  ["Group", "One video wall or one display, made of one or more outputs. Presets and control requests work per group."],
  ["Endpoint", "A receiving PC, with the screens attached to it."],
  ["Preset", "A saved picture for one group: which streams it shows and where."],
  ["Scene", "A saved arrangement of every source on the canvas, all groups at once."],
  ["Layout", "The whole setup of a canvas: its outputs, groups, sources, endpoints and sound outputs."],
])}`,
        },
        {
          id: "requirements", title: "What you need",
          lead: "An ordinary Windows PC with a GPU, wired Ethernet, and either receiving PCs or the server's own video outputs.",
          body: `
${list([
  "<b>A media server:</b> a Windows 10 or 11 PC with a recent GPU. Mosaic renders with Direct3D 11.",
  "<b>Screens</b> connected one of two ways: to the media server's own HDMI / DisplayPort outputs, or to receiving PCs on the same network.",
  "<b>NDI</b> for the network path. Each screen fed over the network is its own NDI stream. Screens cabled to the media server don't use the network.",
  "<b>A wired network.</b> Plan on about 70% of a link: 1 GbE carries about 7 screens at 1080p30, 2.5 GbE about 17, 10 GbE about 70.",
])}
<p>Recommended parts for your own PCs, and the pre-built servers and receivers, are on the <a href="products.html#specs">products page</a>.</p>
${note("Video codecs", "HEVC files need the HEVC Video Extensions from the Microsoft Store, and AV1 needs the free AV1 Video Extension. For 8K, use HEVC or AV1: most GPUs decode H.264 only up to 4K.")}`,
        },
        {
          id: "setup", title: "Set up a room",
          lead: "Install, draw the walls, assign the receiving PCs, save presets.",
          body: `
${steps([
  "<b>Install on the media server.</b> The installer registers Mosaic to start hidden at logon, opens port 8090 and allows its NDI streams in Windows Firewall. Turn on automatic sign-in for the Windows account so it comes back after a power cut.",
  "<b>Install on each receiving PC</b> and enter the media server's name or IP. The PC then checks in with the media server every 5 seconds.",
  "<b>Open the editor</b> at <code>http://&lt;media-server&gt;:8090</code> from any browser on the network.",
  "<b>Draw the walls.</b> Add a group for each wall or single display (Outputs → <i>+ Group</i>), then drag the frames to where the screens really hang. See <a href=\"#mapping\">Map the screens</a>.",
  "<b>Assign the receiving PCs.</b> Each one appears under <i>Endpoints</i> with its screens listed. Click <i>Set up</i> and pick which output goes on which screen. See <a href=\"#receivers\">Receiving PCs</a>.",
  "<b>Add sources</b> and save a preset per look. See <a href=\"#presets\">Presets and scenes</a>.",
  "<b>Hand over control.</b> Give staff a Stream Deck, a touch panel or your control system. See <a href=\"#api\">Control API</a>.",
])}
${note("Two network adapters", "On a media server with two network adapters, limit NDI to the one on the video network, and set that adapter's network profile to Private in Windows. NDI discovery is blocked on a Public network.")}`,
        },
      ],
    },

    /* ======================= FEATURES ======================= */
    {
      title: "Features",
      sections: [
        {
          id: "mapping", title: "Map the screens",
          lead: "Grids with bezel gaps, single displays, portrait panels and screens hung at an angle, all on one canvas.",
          body: `
<h3>Wall groups</h3>
<p>A group is a wall or a single display. Give it a name, columns, rows, the panel resolution, the orientation and the bezel gap. The gap goes in as pixels or as millimetres: enter the picture width of one panel and Mosaic converts using its pixel pitch. The gaps are left out of the canvas, so a straight line stays straight across the frames.</p>
${list([
  "A layout can hold several groups: a 4 × 4 main wall, a 2 × 2 wall, a double-wide display and a single 1080p screen, each cut from its own part of the canvas.",
  "A single display is a 1 × 1 group. A double-wide screen is one 3840 × 1080 or 5120 × 1440 panel.",
  "Drag a group's tab to move the whole group. Drag one panel to move only that panel.",
  "Updating a group keeps its outputs' stream names, so receiving PCs don't need re-pointing.",
])}
<figure class="clip">
  <video controls muted loop playsinline preload="metadata" width="1280" height="730" poster="media/docs-layout.jpg" data-autoplay aria-label="An 11-screen layout in the Bluvu Mosaic editor">
    <source src="media/docs-layout.mp4" type="video/mp4">
  </video>
  <figcaption>Eleven screens on one canvas: a 4K centre wall, six screens hung at 45° and four portrait screens, each taking its own piece of the same picture. Clicking a frame shows what that screen receives.</figcaption>
</figure>
<h3>Angles and uneven gaps</h3>
<p>Each output is placed on its own, so gaps can be anything. For a tilted panel, drag the round handle above the selected frame, type the tilt in the inspector, or press <kbd>[</kbd> / <kbd>]</kbd>. The frame turns about its centre, and Mosaic counter-rotates the picture so that the content lines up with the neighbouring screens. Portrait panels use a rotation of 90° or 270°.</p>
<figure class="clip">
  <video controls muted loop playsinline preload="metadata" width="1280" height="730" poster="media/docs-tilt.jpg" data-autoplay aria-label="Tilting a display's frame in the Bluvu Mosaic editor">
    <source src="media/docs-tilt.mp4" type="video/mp4">
  </video>
  <figcaption>Tilting a display: select its frame, drag the round handle, then fine-tune with <kbd>Shift</kbd> + <kbd>[</kbd>. The preview at the top right is what that screen receives. The picture is turned the other way, so on the tilted panel it sits level.</figcaption>
</figure>
<h3>Bezel correction</h3>
<p>Select any set of displays in a grid (Shift-drag a box around them, or Shift-click). The right panel finds the rows and columns and shows the gap between them, in pixels or millimetres. Changing a gap moves every display's region live. <i>Show alignment pattern</i> puts a frozen test pattern over just those displays: adjust until its circle and lines run straight across the bezels on the real wall.</p>
<h3>Snapping and the grid</h3>
<p>While you drag or resize, a frame snaps to the edges and centres of the other frames and of the canvas, and a guide shows the line it snapped to. Hold <kbd>Alt</kbd> to place freely. The <i>Grid</i> setting rounds positions to a step, 10 px by default.</p>
<h3>Editor shortcuts</h3>
${table([
  ["Keys", "Does"],
  ["Mouse wheel / trackpad pinch", "Zoom at the pointer"],
  ["Drag empty space, Space + drag, middle-drag", "Pan"],
  ["Shift+1 / Shift+2", "Fit the canvas / zoom to the selection"],
  ["Shift-click, Ctrl-click, Shift-drag on empty space", "Select several displays (opens bezel correction)"],
  ["Ctrl/Cmd+A", "Select every display of the selected one's group"],
  ["Arrow keys (Shift: 10 px)", "Nudge the selection"],
  ["<kbd>[</kbd> / <kbd>]</kbd> (Shift: 1°)", "Tilt the selected output by 0.1°"],
  ["Ctrl/Cmd+Z, Ctrl/Cmd+Shift+Z", "Undo / redo"],
  ["Ctrl/Cmd+D", "Duplicate"],
  ["Delete / Backspace", "Remove the selected output or layer (asks first)"],
  ["Alt while dragging", "Place freely, without snapping"],
], "keys")}`,
        },
        {
          id: "sources", title: "Sources and layers",
          lead: "NDI streams, capture cards, video files, images and solid colour, stacked on one canvas.",
          body: `
${table([
  ["Source", "Notes"],
  ["NDI stream", "One connection per stream. A stream shown on several walls is received and decoded once and shared, so adding it to another wall costs no extra network or CPU."],
  ["Capture card", "PCIe and USB capture cards that Windows lists as video capture devices. The card's largest format is used, at up to 60 fps. <i>Send as NDI stream</i> also sends the card out on its own."],
  ["Video file", "MP4, MOV or M4V with H.264, HEVC or AV1, up to 8K. Play, pause, restart and loop. Video only: a file's sound track isn't played."],
  ["Image", "PNG, JPEG, BMP or GIF. Transparent areas show what's underneath."],
  ["Solid colour", "A flat fill, for backgrounds."],
  ["Test pattern", "Numbered tiles, corner markers, a grid, a circle and a frame counter. See <a href=\"#sync\">Staying in step</a>."],
])}
<h3>Layers</h3>
<p>Every source has a position, an optional crop and an opacity. <i>Edit sources</i> in the top bar lets you drag them on the canvas. The <b>Layers</b> list shows the top layer first: drag a layer up or down, or use <i>Bring to front</i> / <i>Send to back</i>. Translucent sources are blended over the ones below.</p>
<p>A <b>layer title</b> puts a name tag in the corner of any layer, to tell inputs apart on the screens.</p>
<h3>Video files</h3>
${list([
  "<b>Keeps time.</b> When the canvas renders slower than the video's frame rate, late frames are skipped, so the video stays at its real speed.",
  "<b>Decoded on the graphics card</b> on Windows, and the frames stay there, which is what makes 8K practical. If the GPU can't do it, Mosaic switches that video to software decoding and the inspector says so.",
  "<b>Big files.</b> Uploads stream straight to disk with no size limit. For multi-gigabyte files it's quicker to copy them into the media folder on the media server; they appear in the list right away.",
  "<b>Restart together.</b> A group's <i>Content</i> tab has <i>Restart videos</i>, which starts all its videos at the same moment.",
])}
<h3>When a signal drops</h3>
<p>When an NDI stream sends nothing for 2 seconds, Mosaic shows a chosen image in its area instead of a frozen last frame. Each group can choose its own (group → <i>Content</i> → <i>If a stream drops, show</i>). The status bar shows how many inputs are without signal.</p>
<h3>What arrives</h3>
<p>The Inputs panel shows, per stream, the frames received per second, what the sender says it sends, and the frames dropped on the media server. "45 of 60 sent" means the media server isn't keeping up with that stream; a low sent rate means the encoder itself sends less.</p>`,
        },
        {
          id: "presets", title: "Presets, arrangements and scenes",
          lead: "Save a look once, recall it with a button.",
          body: `
<h3>Group presets</h3>
<p>A preset is a saved picture for one group: which streams it shows and where, relative to the group, so it still fits after the group moves. Recalling a preset changes only that group, and its crossfade stays inside the group. Other walls keep playing untouched.</p>
${steps([
  "Click a group's name in the output list and open its <b>Content</b> tab.",
  "Choose <b>Show an NDI stream on the whole group</b>, or <b>Add a stream as another layer</b> for split layouts. Place a layer with <i>Left ½</i>, <i>Top-right ¼</i> and so on.",
  "Click <b>+ Save current as preset</b> and name it. Its id appears under the name; that id is what a control system sends.",
])}
<h3>Arrangements</h3>
<p>An arrangement divides a group into numbered slots, each playing one stream, playlist or video. Changing one slot leaves the others playing.</p>
${table([
  ["Arrangement", "Slots"],
  ["<code>full</code>", "1: the whole group"],
  ["<code>two</code>", "1 left, 2 right"],
  ["<code>quad</code>", "1 top left, 2 top right, 3 bottom left, 4 bottom right"],
  ["<code>five</code>", "1 main (the middle half, full height), 2 and 3 on the left, 4 and 5 on the right. On a 32:9 group all five pictures are 16:9."],
  ["<code>panels</code>", "One slot per panel, row by row, with the bezel gaps left out. Only for groups of several panels."],
])}
<h3>Scenes and layouts</h3>
${list([
  "A <b>scene</b> replaces everything on the canvas, all groups at once. Recall it with a cut or a crossfade.",
  "A <b>layout</b> includes the displays themselves, so switch layouts for a different room setup, not for changing content. It can crossfade when both layouts have the same canvas size.",
])}
<h3>Playlists and the background</h3>
${list([
  "A <b>playlist</b> is a folder of videos in the media folder. It plays them in name order, one after another, and starts over. Videos added while it plays join in. Use a playlist anywhere a stream goes. Playlists play without sound.",
  "The <b>background</b> is one stream, playlist or video under the whole canvas. Groups that are on cover it; switch a group's content off and it shows what lies under it.",
])}
<p>Crossfades run from 0 (a cut) to 10 seconds. Every change is saved on the media server and is still there after a restart.</p>`,
        },
        {
          id: "receivers", title: "Receiving PCs",
          lead: "Small PCs behind the screens that set themselves up from the editor.",
          body: `
<p>A receiving PC checks in with the media server every 5 seconds. It appears under <b>Endpoints</b> in the editor with its screens listed, and PCs that aren't set up yet have a <i>Set up</i> button.</p>
${steps([
  "Pick the output for each display, or use <b>+ Whole group…</b> to add one display per panel of a wall group.",
  "Pin a display to one of the PC's screens, or let it take the next free one.",
  "Within a few seconds the PC is playing each stream full screen on its screen.",
])}
${list([
  "<b>Status.</b> The editor shows each PC as online or offline, and whether each display is playing the stream it should.",
  "<b>Survives an outage.</b> A PC keeps its last setup if the media server is unreachable, and starts the same way after a reboot.",
  "<b>Replacement PCs.</b> Endpoints are matched by PC name, so a replacement with the same name picks up the same setup.",
])}
<h3>The Mosaic player</h3>
<p>Choose <b>Player: Mosaic Receiver</b> on an endpoint to use Mosaic's own player. One program shows all of the PC's displays in step and reports how far apart they are. The PC downloads the player from the media server and updates it by itself. If the download fails, the PC stays on its current player, so the screens never go black, and the endpoint panel says why.</p>
<h3>One stream across several screens</h3>
<p>A 2 × 2 of screens on one receiving PC can be fed by one stream that the player cuts into four. The four screens always show pieces of the same frame, so they can't drift apart, and the media server renders and encodes a quarter as much. Other cuts are 2 side by side, 2 stacked and 3 × 3.</p>
${list([
  "Give the canvas one output covering the whole 2 × 2. For four 4K panels fed a 3840 × 2160 stream, each panel shows a 1080p picture.",
  "Endpoints → the PC → <b>+ 2×2 from one output…</b>, then set each row's screen.",
  "<b>Bezel gap across / down</b> is the gap from the edge of one picture to the edge of the next, in pixels of the stream. That much of the picture is left out between the screens.",
])}
<h3>Tools on the endpoint panel</h3>
${table([
  ["Tool", "What it does"],
  ["Identify screens", "Every screen on the PC shows a big number, the PC's name, the screen's name and size, and what it's set up as. Turns itself off after 10 minutes."],
  ["Off (black)", "A screen shows black while the PC, its other screens and every stream carry on. It stays off through restarts until switched back on. The screen isn't powered down."],
  ["Flash test", "Every display flashes white twice a second, on the same frames. Film the wall in slow motion to check the screens against each other, including across PCs."],
  ["Sharpen enlarged pictures", "A stream smaller than its screen is enlarged bicubically so edges stay crisp. Untick it on a PC whose graphics card can't keep up."],
])}`,
        },
        {
          id: "direct", title: "Screens on the media server",
          lead: "Send an output full screen to a monitor on the server's own graphics card.",
          body: `
<p>Set an output's <b>Send to</b> to a monitor and it goes out over DisplayPort or HDMI instead of NDI. It's drawn at the monitor's resolution with no copy and no added frame.</p>
${list([
  "<b>Resolution.</b> Pick from the monitor's own modes, or leave it as Windows has it.",
  "<b>Delay</b>, 0 to 1000 ms. A directly cabled screen is earlier than screens that go through the network, so hold it back to line them up.",
  "<b>Send to monitors in order</b> on a group's <i>Displays</i> tab assigns its displays, row by row, to the GPU's monitors as arranged in Windows.",
  "<b>Stays with its monitor.</b> An output remembers the monitor by model and connector, follows it if Windows renumbers the displays, waits while it's off and starts again when it's back.",
  "A monitor is used by one canvas at a time.",
])}
${note("Two graphics cards", "Screens cabled to a GPU belong to the wall running on that GPU. Two GPUs means two separate walls, not one wall of 8.")}`,
        },
        {
          id: "sync", title: "Staying in step",
          lead: "Every screen is rendered from the same frame. How closely they show it depends on how they're fed, and the editor measures it.",
          body: `
<p>Each frame, the media server composes the canvas once, renders every output from it and submits them together. Every output of that frame carries the same frame number and timecode.</p>
${table([
  ["Setup", "How close the screens are"],
  ["One stream cut across a 2 × 2 by the Mosaic player", "Pieces of the same frame by construction; within one refresh on the glass"],
  ["Several streams on one PC, Mosaic player", "Shown in step by frame number; measured on the glass and reported in the Endpoints panel"],
  ["Several PCs on one canvas, with a Buffer", "Each frame shown at the media server's time plus the buffer: within one refresh of each other"],
  ["Screens cabled to the media server", "No network at all; earlier than network walls, so give them a Delay to line up"],
])}
${note("Where to put the seams", "Screens next to each other should share a PC and, for a 2 × 2, a stream. Separate PCs' monitors can't be locked to one refresh, so across PCs \"in step\" means within about one refresh. Differences between separate areas of a room are far less visible.")}
<h3>What the editor reports</h3>
${list([
  "<b>On screen, displays apart:</b> average and maximum, in milliseconds, between the first and the last display to show each frame. Under one refresh (16.7 ms at 60 Hz) is as close as separate monitors get.",
  "<b>Refreshes per second really presented.</b> Well under the monitors' rate means the PC can't keep up.",
  "<b>Freezes</b>, with what held each one up: the network, the GPU, the screen or a busy CPU.",
  "<b>PC health:</b> GPU load, memory and temperature, display-driver events and monitors dropping out.",
])}
<h3>Buffer</h3>
<p>On a busy network a stream sometimes stops for 100 to 300 ms and then catches up. With <b>Buffer</b> set (toolbar: Off, or 100 to 500 ms), every display shows each frame a fixed time after the media server made it, so displays stay on the same frame while one stream stalls, as long as the stall is shorter than the buffer.</p>
<p>The cost is that much extra delay. That's fine for sports and video playback. For live cameras of people in the room, keep it Off.</p>
<h3>The test pattern</h3>
<p>Every tile has a big number, its position in pixels, coloured corner markers, an up-arrow and a grid for checking scale. Across the whole pattern there's a circle, which is only round if the aspect ratio is right, a moving bar for spotting tearing, and the frame number as digits and as a binary strip. Every output rendered from one frame shows the same number.</p>`,
        },
        {
          id: "audio", title: "Sound zones",
          lead: "Play any stream's sound on the media server's sound devices, per zone, delayed to match the picture.",
          body: `
<p><b>Settings → Audio</b> adds sound outputs. Each one plays one source on one of the media server's sound devices: a USB interface, the graphics card's HDMI audio, the onboard output, or one channel pair of a multi-channel interface. Each has its own source, volume and mute, so the bar can play game 1 while the patio plays game 2.</p>
${list([
  "<b>Sources:</b> an NDI stream's audio, or a sound input of the media server such as a capture card's audio or a line in.",
  "<b>Matched to the wall.</b> By default an output is delayed as much as the picture. TVs add their own processing on top: clap in front of the wall and set the output's <b>trim</b> until sound and picture line up.",
  "<b>Stays in time.</b> Network stalls shorter than the delay aren't heard. Drift between the source's clock and the sound card's is corrected by nudging the playback rate by at most 0.2%, never by skipping.",
  "<b>Meters</b> show what each output plays, and a problem (device unplugged, no audio from the source) shows under it.",
  "<b>Mono feeds.</b> Left and right can be mixed onto one channel of a multi-output interface, for a DSP's inputs.",
])}
${note("Audio doesn't follow video by itself", "Recalling a preset changes the picture only. For \"this zone's speakers follow this wall\", send both requests from the same button.")}`,
        },
        {
          id: "canvases", title: "Several walls at once",
          lead: "One media server, several independent canvases, each on the GPU you choose.",
          body: `
<p>A canvas is a layout that runs at the same time as the others, on its own render thread: one per separate video wall or area. The editor's top bar picks the canvas you're editing, adds one or stops one.</p>
${list([
  "Everything in the editor is per canvas: displays, groups, presets, sources, endpoints, sound outputs and the buffer.",
  "A receiving PC follows the canvas whose layout lists it.",
  "Each canvas's streams are named after it, and two canvases sending the same name are flagged.",
  "<b>GPU per canvas</b> (Settings → Canvas → GPU): a canvas renders on any of the media server's GPUs.",
  "<b>If a graphics driver resets,</b> only that canvas stops. It starts again by itself after 3 seconds, and the other canvases carry on.",
])}`,
        },
        {
          id: "colour", title: "Colour matching",
          lead: "Match displays to each other from the editor.",
          body: `
<p>Each output has a <b>Colour</b> section: brightness, contrast, saturation, gamma and a red / green / blue gain for white balance. It's applied on the GPU in the output's own pass, so it costs nothing when neutral, and it works the same for network and directly cabled screens.</p>`,
        },
        {
          id: "unattended", title: "Running unattended",
          lead: "Starts at boot, restarts what stops, keeps a history, and updates from one button.",
          body: `
${table([
  ["", "What Mosaic does"],
  ["Start-up", "Starts hidden at Windows logon and waits up to 2 minutes for the network, so NDI finds its streams."],
  ["Watchdog", "Restarts the media server software if it exits or stops answering for 30 seconds. Each receiving PC restarts its player if it stops."],
  ["History", "Keeps the last 50 versions of every layout. <i>Restore</i> puts one back, and what was there goes into the history first. A deleted layout can be restored the same way."],
  ["Export / import", "Downloads a layout as a file, or loads one: a backup, or a copy for a spare server."],
  ["Updates", "Settings → <b>Updates</b> shows each PC's version and has <b>Update everything</b>. The receiving PCs update first with their screens up; the wall then pauses for a minute or two while the media server updates."],
  ["Access", "Set an editor PIN or an API key and any request that changes something needs it. Reading, previews and receiving-PC check-ins stay open."],
  ["Event history", "Records each time a screen freezes, an input loses its signal or changes resolution, a canvas falls behind or a PC goes offline, kept for 60 days."],
])}
<p>Undo steps back through the layout as the media server saved it, including changes made from another browser.</p>`,
        },
      ],
    },

    /* ======================= CONTROL ======================= */
    {
      title: "Control",
      sections: [
        {
          id: "api", title: "Control API",
          lead: "Plain HTTP and JSON on port 8090. Anything that can send a web request can switch the walls.",
          body: `
${table([
  ["", ""],
  ["Base URL", "<code>http://&lt;media-server&gt;:8090</code>"],
  ["Method", "<code>GET</code> to read, <code>POST</code> to change something (<code>PUT</code> for audio)"],
  ["Body", "JSON, or empty. Send <code>Content-Type: application/json</code> when there is a body."],
  ["Replies", "JSON. <code>200</code> / <code>201</code> on success; <code>400</code>, <code>401</code>, <code>404</code> or <code>500</code> with <code>{\"error\": \"...\"}</code>"],
  ["Key", "Only if an API key is set (Settings → Access): send <code>X-Api-Key</code> on every change. Reads work either way."],
], "kv")}
${note("Keep it on the AV network", "There is no login. Anyone who can reach port 8090 can change the walls unless a PIN or API key is set, so keep the media server on the AV network.")}
<h3>Quick reference</h3>
${table([
  ["What", "Request"],
  ["Everything a control system needs: groups, presets, what's on, streams", "<code>GET /api/control</code>"],
  ["Recall a preset on a group", "<code>POST /api/walls/{group}/presets/{preset}/recall</code>"],
  ["Show one NDI stream on a whole group", "<code>POST /api/walls/{group}/show</code>"],
  ["Divide a group into slots and fill them", "<code>POST /api/walls/{group}/arrange</code>"],
  ["Change what one slot plays", "<code>POST /api/walls/{group}/slots/{n}</code>"],
  ["Switch a group's content off or back on", "<code>POST /api/walls/{group}/content</code>"],
  ["Choose the background, switch it on or off", "<code>POST /api/background</code>"],
  ["Blank a group", "<code>POST /api/walls/{group}/clear</code>"],
  ["Restart a group's videos together", "<code>POST /api/walls/{group}/restart</code>"],
  ["Recall a scene (all groups)", "<code>POST /api/scenes/{scene}/recall</code>"],
  ["Switch layout", "<code>POST /api/layouts/{layout}/activate</code>"],
  ["Switch one screen of a receiving PC to black", "<code>POST /api/endpoints/{id}/displays/{n}/blank</code>"],
  ["A small live picture of any NDI stream", "<code>GET /api/streams/preview.jpg?name=…</code>"],
  ["Sound outputs: levels, delay, devices", "<code>GET /api/audio</code>"],
  ["Is it up?", "<code>GET /api/health</code>"],
], "ref")}
<h3>Recall a preset</h3>
${pre("curl", `curl -X POST http://media-server:8090/api/walls/main-wall/presets/game-full/recall \\
  -H "Content-Type: application/json" \\
  -d '{"transitionMs": 500}'`)}
${pre("Reply", `{ "group": "main-wall", "recalled": "game-full", "transitionMs": 500 }`)}
<p>Ids are lowercase forms of the names: "Main wall" becomes <code>main-wall</code>. The editor shows each preset's id under its name. When the new preset uses a stream the group was already showing, it switches instantly; a stream that wasn't on screen needs a moment to connect.</p>
<h3>Show a stream, or four</h3>
${pre("One stream on a whole group", `curl -X POST http://media-server:8090/api/walls/double-wide/show \\
  -H "Content-Type: application/json" \\
  -d '{"ndiName": "GFX-PC (Slides)", "transitionMs": 500}'`)}
${pre("Four streams in quarters", `curl -X POST http://media-server:8090/api/walls/main-wall/arrange \\
  -H "Content-Type: application/json" \\
  -d '{"arrangement": "quad", "streams": ["PC (Cam 1)", "PC (Cam 2)", "PC (Cam 3)", "PC (Cam 4)"]}'`)}
<p>The NDI name is the full name as NDI shows it, <code>MACHINE (Stream)</code>, and has to match exactly, including case and spaces. <code>GET /api/control</code> lists the streams the media server can see.</p>
<h3>Bitfocus Companion</h3>
${pre("\"Generic: HTTP Requests\" connection", `Base URL   http://media-server:8090
Action     POST
URL        /api/walls/main-wall/presets/game-full/recall
Header     Content-Type: application/json
Body       {"transitionMs":500}`)}
<p>One button per preset. For a stream picker, use <code>/api/walls/{group}/show</code> with an <code>ndiName</code>.</p>
<h3>Crestron, Q-SYS, AMX</h3>
<p>Any TCP client that can send raw HTTP works. Open a connection to port 8090 and send this, with CRLF line endings and an empty line before the body:</p>
${pre("Raw HTTP", `POST /api/walls/main-wall/presets/game-full/recall HTTP/1.1
Host: media-server:8090
Content-Type: application/json
Content-Length: 20
Connection: close

{"transitionMs":500}`)}
<p><code>Content-Length</code> must be the exact byte count of the body. Every <code>POST</code> needs either a body or <code>Content-Length: 0</code>. Look for <code>HTTP/1.1 200</code> in the reply.</p>
<h3>Other walls</h3>
<p>Requests go to the primary canvas unless they name another. Add <code>?canvas=canvas-2</code> to the URL, or send the header <code>X-Mosaic-Canvas: canvas-2</code>. <code>GET /api/canvases</code> lists them. One Companion connection serves every wall.</p>
<h3>Status for touch panels</h3>
${list([
  "<code>GET /api/control</code> lists each group's active preset and what it's showing, each stream without signal, and each receiving PC: online, and how many of its screens play the stream they should.",
  "<code>GET /api/streams/preview.jpg</code> returns a small JPEG of what a stream is sending right now, for showing a source before it's on a wall.",
  "<code>GET /api/events</code> is a live event stream. When its <code>layoutVersion</code> changes, read <code>/api/control</code> again.",
])}
<h3>Sound</h3>
<p>Sound outputs are the layout's <code>audioOutputs</code> list. Read it, change one value and send the whole list back with <code>PUT /api/layout</code>. A change of volume or mute is heard at once.</p>
${pre("PowerShell: mute the bar, patio follows game 2", `$B = "http://media-server:8090"
$outs = @((Invoke-RestMethod "$B/api/layout").audioOutputs)
($outs | Where-Object id -eq "bar").mute = $true
($outs | Where-Object id -eq "patio").source = "ENCODER-2 (Game 2)"
Invoke-RestMethod -Method Put -Uri "$B/api/layout" -ContentType application/json \`
  -Body (ConvertTo-Json @{ audioOutputs = $outs } -Depth 5)`)}`,
        },
      ],
    },

    /* ======================= USE CASES ======================= */
    {
      title: "Use cases",
      sections: [
        {
          id: "use-bar", title: "Sports bars and restaurants",
          lead: "Every game on the right screen, the sound in the right zone, switched from behind the bar.",
          body: `
<p><b>The room:</b> a feature wall behind the bar, side screens at angles around it, and separate speaker zones for the bar and the patio.</p>
${list([
  "<b>Feature wall:</b> a 2 × 2 on one receiving PC, fed by <a href=\"#receivers\">one stream cut in four</a>, so the four panels can never drift apart.",
  "<b>Side screens:</b> each tilted or portrait screen <a href=\"#mapping\">placed where it hangs</a> and made its own group, so staff can put any game on any screen.",
  "<b>Presets:</b> \"big game, full wall\" and \"four games in quarters\" with the <code>quad</code> <a href=\"#presets\">arrangement</a>. One button each.",
  "<b>Sound:</b> a <a href=\"#audio\">sound output</a> per zone. The bar plays game 1 while the patio plays game 2.",
  "<b>Control:</b> a Stream Deck through Bitfocus Companion, sending <a href=\"#api\">one request per button</a>.",
  "<b>Buffer:</b> on. Sports playback can take the extra delay, and it hides short network stalls.",
])}
<p>The inside-bar wall on the <a href=\"products.html\">products page</a> is laid out this way: a 2 × 2 of 98-inch panels sent as one 4K stream, with five tilted and portrait 43-inch and 24-inch screens on each side.</p>`,
        },
        {
          id: "use-worship", title: "Houses of worship",
          lead: "Announcements, service content and live cameras across mixed screens, run by volunteers.",
          body: `
<p><b>The room:</b> a centre screen or wall, side screens, and a confidence monitor, fed by cameras and a slides computer.</p>
${list([
  "<b>Sources:</b> cameras and the slides PC as NDI streams, or through a <a href=\"#sources\">capture card</a>.",
  "<b>Presets:</b> \"Camera 1 full\" and \"Camera + slides\" per group, made once in the editor.",
  "<b>Before and after the service:</b> a <a href=\"#presets\">playlist</a> of announcement videos, or as the background under everything.",
  "<b>If a camera drops:</b> the group shows its <a href=\"#sources\">fallback image</a> instead of a frozen frame.",
  "<b>Control:</b> a few labelled buttons for volunteers. Set an <a href=\"#unattended\">editor PIN</a> so the layout isn't changed by accident.",
  "<b>Buffer:</b> off. A buffer adds delay, which shows on live cameras of people in the room.",
])}`,
        },
        {
          id: "use-lobby", title: "Lobbies and retail",
          lead: "Odd-shaped feature walls and signage that play by themselves all day.",
          body: `
<p><b>The room:</b> a designed wall of portrait and tilted screens with uneven gaps, and nobody on site to look after it.</p>
${list([
  "<b>Mapping:</b> each screen <a href=\"#mapping\">dragged onto where its panel really is</a>, with its tilt typed in from a measurement or a photo.",
  "<b>Content:</b> one <a href=\"#sources\">video file</a> up to 8K across the whole canvas, or a playlist that starts over by itself.",
  "<b>Screens on the server:</b> a small wall can run from the media server's <a href=\"#direct\">own video outputs</a>, with no receiving PCs and no network.",
  "<b>Unattended:</b> <a href=\"#unattended\">starts at boot</a>, restarts what stops, and each screen waits for its monitor to come back.",
  "<b>Matching:</b> <a href=\"#colour\">colour correction</a> per output, when the panels aren't the same model.",
])}`,
        },
        {
          id: "use-events", title: "Events and control rooms",
          lead: "Fast layout changes, live previews and a status page you can trust.",
          body: `
<p><b>The room:</b> many sources, several walls, and an operator who needs to know what's on every screen.</p>
${list([
  "<b>Several walls:</b> a <a href=\"#canvases\">canvas</a> per wall on one media server, each on its own GPU if needed.",
  "<b>Layouts:</b> a saved layout per room setup, switched in one request.",
  "<b>Scenes:</b> the whole canvas changed at once, with a crossfade.",
  "<b>Operator panel:</b> live <a href=\"#api\">stream thumbnails</a> next to each source button, and which preset is on, from <code>/api/control</code>.",
  "<b>Status:</b> every receiving PC and screen, online and playing, plus <a href=\"#sync\">measured sync</a> and the event history when something goes wrong.",
  "<b>Show starts:</b> restart every video in a group at the same moment.",
])}`,
        },
      ],
    },

    /* ======================= REFERENCE ======================= */
    {
      title: "Reference",
      sections: [
        {
          id: "limits", title: "What Mosaic doesn't do",
          lead: "The limits worth knowing before you design a room around it.",
          body: `
${list([
  "<b>Windows only.</b> The media server and receiving PCs run Windows 10 or 11.",
  "<b>No edge blending or warping.</b> Mosaic maps flat screens; it isn't a projection blending tool.",
  "<b>Video files' sound tracks aren't played.</b> Sound comes from NDI streams and sound inputs.",
  "<b>Separate PCs are within one refresh of each other, not scan-line exact.</b> Exact lock across PCs needs framelock hardware. Put neighbouring screens on one PC.",
  "<b>Every screen on one receiving PC should run at the same refresh rate.</b> Mixed rates can't be aligned.",
  "<b>Split arrangements on a tilted screen appear turned,</b> because they're drawn level with the room. Use one stream on tilted screens.",
])}`,
        },
      ],
    },
  ],
};
