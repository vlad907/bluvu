// ALL COPY FOR THE BLUVU CONTROL DOCS PAGE (control-docs.html) LIVES HERE.
// Edit this file, then run `node src/build-docs.mjs` from the site/ folder to rewrite control-docs.html.
// The marketing page, control.html, is src/control-page.mjs (node src/build-control.mjs).
// Every statement here comes from Bluvu Control's own README (the blue-vue project). Keep it in
// step with the product: don't add a device, a number or a price that isn't in there.

const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
// A code block with a Copy button. `label` is the small heading above it.
const pre = (label, code) => `<figure class="code glass"><figcaption class="mono"><span>${esc(label)}</span><button class="copy mono" type="button" aria-label="Copy the code">Copy</button></figcaption><pre><code>${esc(code.trim())}</code></pre></figure>`;
// A table. First row is the header. Cells may contain simple HTML.
const table = (rows, cls = "") => `<div class="dtable-wrap glass" tabindex="0"><table class="dtable ${cls}"><thead><tr>${rows[0].map((h) => `<th scope="col">${h}</th>`).join("")}</tr></thead><tbody>${rows.slice(1).map((r) => `<tr>${r.map((c, i) => (i ? `<td>${c}</td>` : `<th scope="row">${c}</th>`)).join("")}</tr>`).join("")}</tbody></table></div>`;
const note = (title, text) => `<aside class="note"><b>${title}</b><p>${text}</p></aside>`;
const list = (items) => `<ul class="dots">${items.map((i) => `<li>${i}</li>`).join("")}</ul>`;
const steps = (items) => `<ol class="nsteps">${items.map((i) => `<li>${i}</li>`).join("")}</ol>`;
// A screenshot of the touch panel. Files are in media/ (1920×1312 JPEG, captured from the demo venue).
const shot = (file, alt, caption) => `<figure class="shot"><img src="media/${file}" alt="${alt}" width="1920" height="1312" loading="lazy"><figcaption>${caption}</figcaption></figure>`;

// How the two parts of Bluvu connect. Boxes are [x, y, width, height, title, small line, extra class].
const box = (x, y, w, h, title, sub, cls = "") => `<g class="sys-box ${cls}"><rect x="${x}" y="${y}" width="${w}" height="${h}" rx="14"/><text x="${x + w / 2}" y="${y + h / 2 - 3}" class="st">${title}</text><text x="${x + w / 2}" y="${y + h / 2 + 18}" class="ss">${sub}</text></g>`;
const diagram = `<div class="sys glass" tabindex="0" aria-label="Diagram, scrolls sideways on small screens"><svg viewBox="0 0 860 400" role="img" aria-label="Tablets open Bluvu Control in a browser. Bluvu Control sends presets, streams, splits and sound to Bluvu Mosaic on the media server, which drives the video walls. Bluvu Control also sends power, inputs, channels and volume to TVs, cable boxes and the sound system.">
  <defs><marker id="sys-a" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0,0L10,5L0,10z"/></marker></defs>
  <path class="sys-wire" d="M180,200H262" marker-end="url(#sys-a)"/>
  <path class="sys-wire hot" d="M370,140V85H582" marker-start="url(#sys-a)" marker-end="url(#sys-a)"/>
  <path class="sys-wire" d="M370,260V315H582" marker-end="url(#sys-a)"/>
  <path class="sys-wire" d="M700,130V172" marker-end="url(#sys-a)"/>
  ${box(20, 160, 160, 80, "Tablets, phones", "any web browser")}
  ${box(270, 140, 200, 120, "Bluvu Control", "scenes · devices · TV guide", "ctl")}
  ${box(590, 40, 220, 90, "Bluvu Mosaic", "media server · port 8090", "mos")}
  ${box(590, 180, 220, 60, "Video walls", "every screen's picture")}
  ${box(590, 285, 220, 80, "The rest of the room", "TVs · cable boxes · sound")}
  <text x="462" y="68" class="sl hot">presets · streams · splits · sound</text>
  <text x="462" y="340" class="sl">power · inputs · channels · volume</text>
  <text x="221" y="188" class="sl">taps</text>
</svg></div>`;

export default {
  out: "control-docs.html",
  nav: "control.html",
  bodyClass: "control-page",
  site: {
    url: "https://bluvu.video/control-docs",
    title: "Bluvu Control docs: equipment, setup and how it connects to Bluvu Mosaic",
    description: "Bluvu Control is the touch panel for a venue: TV power and inputs, cable boxes with a TV guide, sound zones, and what every Bluvu Mosaic video wall shows. Scenes put all of it on one button.",
  },
  hero: {
    eyebrow: "Bluvu Control",
    title: "Bluvu Control docs.",
    back: ["Back to the Bluvu Control overview", "control.html"],
    sub: "The detail behind Bluvu Control: how it connects to Bluvu Mosaic, each screen of the touch panel, the equipment it controls, and setting it up.",
  },
  cta: { title: "See both on your walls.", text: "Tell us what's in the room (screens, boxes, sound) and we'll show you the touch panel set up for it." },

  groups: [
    /* ======================= THE TWO PRODUCTS ======================= */
    {
      title: "Two parts of Bluvu",
      sections: [
        {
          id: "two-products", title: "Mosaic and Control",
          lead: "Bluvu is two pieces of software. Each does one job, and each works without the other.",
          body: `
${table([
  ["", "Bluvu Mosaic", "Bluvu Control"],
  ["Its job", "The picture. Puts sources on a canvas and sends each screen its piece, in step.", "The room. Turns equipment on, switches it, and tells Mosaic what to show."],
  ["Who uses it", "The installer, in the editor: mapping screens, building presets.", "Staff, on a tablet: tapping a scene, a wall or a volume button."],
  ["Runs on", "The media server, a Windows PC with a GPU.", "The same media server or a small Windows PC. Opens in any web browser."],
  ["Talks to", "NDI streams, capture cards, video files, receiving PCs and its own video outputs.", "TVs, cable boxes, streaming players, the sound system, projectors, and Bluvu Mosaic."],
  ["Web address", "<code>http://&lt;media-server&gt;:8090</code>", "<code>http://&lt;control-pc&gt;:3000</code>"],
], "trio")}
<p>The rest of this site is about Bluvu Mosaic: the <a href="index.html#features">features</a>, the <a href="index.html#how">signal flow</a> and the <a href="docs.html">docs</a>. This page is about Bluvu Control, and how the two meet.</p>
<h3>Do I need both?</h3>
${list([
  "<b>Mosaic alone</b> is a complete video wall. Presets are recalled from a Stream Deck, Bitfocus Companion or a control system you already own, over its <a href=\"index.html#control\">HTTP API</a>.",
  "<b>Control alone</b> runs a room of ordinary TVs, cable boxes and a sound system, with no video wall software in it.",
  "<b>Together</b>, staff never open the Mosaic editor. Everything Mosaic can show is a button on the touch panel, next to the TV power and the volume.",
])}`,
        },
        {
          id: "together", title: "How they work together",
          lead: "Bluvu Control treats Bluvu Mosaic as one more device in the room: it reads what Mosaic has, shows it as buttons, and sends Mosaic's own requests when one is tapped.",
          body: `
${diagram}
<h3>Connecting them</h3>
${steps([
  "In Bluvu Control's admin, open <b>Devices</b> and press <b>+ Add mosaic engine</b>.",
  "Enter the media server's address once and press <b>Read canvases</b>. Each canvas is listed with its walls and how many presets they have.",
  "Tick the canvases to add, then <b>Save &amp; apply</b>. If the Mosaic editor has an API key set, enter it here too.",
])}
<p>That's the whole integration. There is nothing to export from Mosaic and nothing to rebuild in Control.</p>
<h3>What Control reads from Mosaic</h3>
<p>Every few seconds, Control asks each canvas for its walls, presets, scenes, NDI streams and sound outputs. So anything made in the Mosaic editor appears on the touch panel by itself:</p>
${list([
  "A new <b>preset</b> becomes a button on its wall, and the preset that's live is highlighted.",
  "A new <b>NDI stream</b> on the network shows up in the list of things a wall can show, with its live picture.",
  "A stream with <b>no signal</b> is marked, so staff see the problem before guests do.",
  "A wall PC that goes <b>offline</b>, or a player that has stopped, shows on its wall's card.",
])}
<h3>What Control sends to Mosaic</h3>
${table([
  ["On the touch panel", "What Mosaic does"],
  ["Tap a saved look", "Recalls that preset on that wall, with its crossfade."],
  ["Tap a piece of a wall, then a source", "Shows that stream, playlist or video on that piece."],
  ["Tap a layout: one stream, two, four, one main and four, one per panel", "Cuts the wall into those pieces."],
  ["Background on or off, and what it plays", "Sets the canvas background to a stream, a playlist or one video file."],
  ["Volume, mute, or what a sound output plays", "Changes that one sound output, from −60 to +12 dB."],
  ["Blank, or Restart videos", "Clears the wall, or starts its video files again from the top."],
])}
${note("Sound follows a wall when a scene says so", "Mosaic keeps picture and sound separate, so a preset doesn't move the audio. To make a zone's speakers follow a wall, put the wall's preset and the sound source in the same Control scene.")}
<h3>If one side stops</h3>
${list([
  "Mosaic keeps playing what it's showing whether or not Control is running. Control only sends changes.",
  "A request for a canvas that has stopped is refused by Mosaic, and Control says so, instead of the change landing on a different wall.",
  "An older Mosaic that doesn't offer splits or backgrounds simply doesn't get those buttons.",
])}`,
        },
      ],
    },

    /* ======================= THE TOUCH PANEL ======================= */
    {
      title: "The touch panel",
      sections: [
        {
          id: "panel", title: "One screen for staff",
          lead: "The panel is a web page. Any tablet, phone or computer on the network opens it in a browser, and no app is installed.",
          body: `
${shot("control-home.jpg", "The Bluvu Control home screen: three scene buttons across the top, then Watch, Listen, Video walls, TV power and TV guide", "The home screen. Scenes across the top, what's playing and All off along the bottom.")}
${table([
  ["Screen", "What staff do there"],
  ["Scenes", "Press one button that does many things: Open Venue, Game Day, Close Venue."],
  ["Watch", "Pick a wall, then pick what it shows."],
  ["Listen", "Pick what each sound zone plays, and how loud."],
  ["Video walls", "Change a wall's layout and what's on each piece, or recall a saved look."],
  ["TV power", "Turn a wall, one screen or every TV on or off, and switch inputs."],
  ["TV guide", "See what's on and tap a programme to tune a cable box to it."],
  ["Remote", "One Apple TV or cable box at a time: its remote, beside a live picture of what it's showing."],
], "kv")}
<p>On an iPad, <b>Add to Home Screen</b> makes it run full screen.</p>`,
        },
        {
          id: "walls", title: "Video walls on the panel",
          lead: "Each Mosaic wall is drawn as a screen cut into its pieces. Staff tap a piece, then tap what it should show.",
          body: `
${shot("control-walls.jpg", "The Video walls screen: a 2 by 2 wall split in four, each piece showing a cable box, with layout buttons above and the list of sources below", "A wall split in four. The row underneath is everything this wall is allowed to show.")}
${list([
  "<b>Layout</b> buttons above the drawing change how the wall is cut: one stream, two side by side, four, one main and four, or one per panel.",
  "<b>Saved looks</b> are the wall's Mosaic presets, one tap each.",
  "Every piece that shows a stream has that stream's <b>live picture</b> behind its name.",
  "<b>Wall sources</b>, in the admin, picks which streams each canvas offers, so a touch panel lists the eight boxes that matter and not every stream on the network.",
])}`,
        },
        {
          id: "scenes", title: "Scenes",
          lead: "A scene is a list of steps run in order, across every kind of equipment, from one button.",
          body: `
<p>An opening scene might read:</p>
${steps([
  "Turn on both video walls, screen by screen.",
  "Wait for the TVs to come up.",
  "Recall the full-wall preset in Mosaic.",
  "Tune cable box 1 to the sports channel.",
  "Set the bar's sound to box 1, at the usual volume.",
])}
<p>Scenes are built in the admin, step by step, with a <b>Run</b> button to try them. A step is a command to one device or a whole wall, a pause, or a wait for something to report back (for example, the TVs being on) with a time limit. Before a scene is saved, Control checks that each step's command and values fit its device.</p>`,
        },
        {
          id: "power", title: "TV power and inputs",
          lead: "On, off and inputs for one screen, one wall or the whole venue.",
          body: `
${shot("control-tvs.jpg", "The TV power screen: two walls of four screens each, with All on, All off and HDMI input buttons, and the status of each wall's PC and Mosaic player", "Each wall's card also shows its wall PC and whether Mosaic's player is running on it.")}
${list([
  "<b>A TV comes back on the input it was left on.</b> Control remembers the last input chosen for each TV and switches back to it after power-on, also after a restart of the server.",
  "<b>On keeps trying.</b> A TV in standby can drop off the network for seconds at a time. Control retries for about 20 seconds, then every 10 seconds for up to an hour, and the panel says it's still trying.",
  "<b>Power goes out screen by screen</b> with a short pause between, so a wall of TVs doesn't switch on all at once.",
  "There is no \"every TV to one input\" button, on purpose: walls use different inputs.",
])}`,
        },
        {
          id: "sound", title: "Sound zones",
          lead: "Each zone gets its source, volume and mute, whether the sound runs through a DSP or through Mosaic.",
          body: `
${shot("control-listen.jpg", "The Listen screen: three sound zones, Main Room, Bar and Patio, each with source buttons, volume buttons and Mute", "Three zones of an AtlasIED Atmosphere. Changes made at the venue's own wall panels show up here live.")}
${list([
  "<b>AtlasIED Atmosphere:</b> zones, sources and the DSP's own scenes.",
  "<b>Bluvu Mosaic sound outputs:</b> volume, mute and what each plays, with any problem Mosaic reports.",
  "A canvas whose walls don't need sound can have its sound controls switched off, so the panel doesn't show them.",
])}`,
        },
        {
          id: "guide", title: "TV guide and remotes",
          lead: "Staff find the game in a guide and tap it, instead of remembering channel numbers.",
          body: `
${list([
  "<b>TV guide:</b> listings for the venue's own channel line-up, from Gracenote, looked up by ZIP code. Tapping a programme tunes the chosen cable box.",
  "<b>Remote:</b> the keys of one Apple TV or cable box on the right, and a live picture of what it's showing on the left. The picture is the NDI stream of the encoder that device is plugged into, read at preview quality and only while someone is looking.",
])}
${note("The guide needs a Gracenote key", "Listings come from Gracenote. Set the key and the line-up in the config. Without them the guide shows sample data.")}`,
        },
      ],
    },

    /* ======================= WHAT IT CONTROLS ======================= */
    {
      title: "Equipment",
      sections: [
        {
          id: "devices", title: "What it controls",
          lead: "Each kind of equipment is described by a profile: its commands, how to read its state, and which buttons to show. The touch panel builds itself from those.",
          body: `
${table([
  ["Equipment", "How Control reaches it", "What it can do"],
  ["Bluvu Mosaic", "Network, to the media server", "Presets, streams, splits, background, sound outputs"],
  ["Roku TVs, any brand", "Network, no pairing", "On, off, HDMI 1–4; reports power and the app on screen"],
  ["Fire TV sets, Sticks and Cubes", "Network, allowed once on each TV", "On, off, HDMI 1–4; reports awake and the app on screen"],
  ["Google TV sets", "Network, paired once with a code on the TV", "On, off, HDMI 1–4; reports power"],
  ["Apple TV", "Network, paired once with a code", "Remote keys, sleep and wake, opening apps, what's playing"],
  ["Cable boxes", "IR, through a Global Caché iTach", "Channels, guide tuning, remote keys"],
  ["Other TVs", "IR, through an iTach", "The codes of its remote, learned in the admin"],
  ["AtlasIED Atmosphere", "Network", "Zone source, volume, mute, scenes"],
  ["Projectors", "Network, PJLink", "Power and inputs"],
])}
<h3>Something not on the list</h3>
<p>New device types are made in the admin's <b>Device types</b> editor, in forms, with no code: its commands over the network, IR or RS-232, how to read its replies, and which controls to show. <b>Try it</b> shows exactly what a command sends, and <b>Learn</b> captures IR codes from a remote.</p>
${note("TVs need their network control switched on", "Each kind of TV has a setting or two to change first (for example, Fast TV start on a Roku TV). We set these during install.")}`,
        },
      ],
    },

    /* ======================= SETUP ======================= */
    {
      title: "Setup",
      sections: [
        {
          id: "install", title: "Where it runs",
          lead: "One control server for the venue, and a small agent on each video wall PC.",
          body: `
${list([
  "<b>The control server</b> is installed on the media server or a Windows mini PC with one double-click. It starts with Windows, restarts if it stops, and serves the touch panel on port 3000.",
  "<b>A wall agent</b> runs on each video wall PC. It reaches the TVs, the iTach and the serial ports next to that wall, and keeps Mosaic's player running there.",
  "Agents connect <b>out</b> to the server, so the wall PCs need no firewall rule. A newly installed agent waits in the admin until it's approved.",
  "A server with <b>two network cards</b> (say, office and AV) can answer on both or only the ones you tick.",
])}
<p>An optional Mac app is a window onto the same pages, and can find the server on the network for you.</p>`,
        },
        {
          id: "admin", title: "The admin",
          lead: "Everything is set up in a browser, behind a password, and nothing changes on the floor until you press Save & apply.",
          body: `
${list([
  "<b>+ Add TVs</b> finds the TVs on the network, or takes a range of addresses, and adds them all at once, numbered and placed on a wall.",
  "<b>TV pairing</b> lists every TV that still needs its code typed in.",
  "<b>Save &amp; apply</b> checks the whole site first and lists any problems instead of saving. Only the devices that changed restart.",
  "<b>Backup</b> downloads or restores the whole site, and rolls back to any of the last 50 saves.",
  "<b>Software update</b> checks for a newer version and installs it from the page. Devices, scenes and the password are kept.",
])}`,
        },
        {
          id: "api", title: "API",
          lead: "The touch panel uses the same HTTP and JSON requests that are open to you.",
          body: `
<p>Run a scene, send a command to a device or a whole wall, or listen for changes over a WebSocket. A Stream Deck button can press a Control scene the same way it can recall a Mosaic preset.</p>
${pre("Run the Game Day scene", `curl -X POST http://control-pc:3000/api/v2/scenes/gameday`)}
${pre("Turn a whole wall on", `curl -X POST http://control-pc:3000/api/v2/groups/wall1/capabilities/power/on`)}
${pre("Tune a cable box", `curl -X POST http://control-pc:3000/api/v2/devices/box1/capabilities/tuner/tune \\
  -H "Content-Type: application/json" \\
  -d '{"value": 206}'`)}
<p>Bad requests come back with a plain error message, and a command for a device whose wall PC is offline says so.</p>`,
        },
      ],
    },
  ],
};
