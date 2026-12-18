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

// A screenshot of the admin (1920×1230 JPEG, from the simulator's example venue).
const ashot = (file, alt, caption) => `<figure class="shot"><img src="media/${file}" alt="${alt}" width="1920" height="1230" loading="lazy"><figcaption>${caption}</figcaption></figure>`;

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
    sub: "How Bluvu Control connects to Bluvu Mosaic, each screen of the touch panel, installing it, the admin page by page, and setting up each kind of equipment.",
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
<p>On an iPad, <b>Add to Home Screen</b> makes it run full screen. Parts of the panel this venue doesn't use can be unticked on the admin's <b>Touch panel</b> page; anything hidden there still works in scenes.</p>`,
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
${note("TVs need their network control switched on", "Each kind of TV has a setting or two to change first (for example, Fast TV start on a Roku TV). The steps for each are under <a href=\"#setup-roku\">Setting up equipment</a>.")}`,
        },
      ],
    },

    /* ======================= INSTALL AND FIRST SETUP ======================= */
    {
      title: "Install",
      sections: [
        {
          id: "install", title: "Where it runs",
          lead: "One control server for the venue, and a small agent on each video wall PC.",
          body: `
${list([
  "<b>The control server</b> is installed on the media server or a Windows mini PC. It starts with Windows, restarts if it stops, and serves the touch panel on port 3000.",
  "<b>A wall agent</b> runs on each video wall PC. It reaches the TVs, the iTach and the serial ports next to that wall, and keeps Mosaic's player running there.",
  "Agents connect <b>out</b> to the server, so the wall PCs need no inbound firewall rule.",
  "Each device is <b>reached from</b> the control server or from one wall PC. That is how TVs on a wall's own network, an iTach next to a wall, and RS-232 on a wall PC work.",
])}
<p>Everything about the venue (devices, rooms, video walls, scenes, channels and wall PCs) is kept as one site. Each save keeps the version before it.</p>`,
        },
        {
          id: "install-server", title: "Install the server",
          lead: "Unzip the package on the Windows PC and double-click Install. Nothing else needs installing.",
          body: `
${steps([
  "Copy the server zip to the PC and unzip it (right-click, <b>Extract All</b>).",
  "Double-click <b>Install</b> and say Yes when Windows asks for permission.",
  "When it finishes it opens the admin in the browser and puts an icon on the desktop.",
  "<b>Set the admin password straight away.</b> Whoever opens the admin first sets it.",
])}
<h3>What the installer does</h3>
${list([
  "Installs the server as a background task that starts with Windows and restarts if it stops.",
  "Puts the program in <code>C:\\Program Files</code> and the data in <code>C:\\ProgramData</code>, readable by Administrators only.",
  "Uses port 3000. If 3000 is taken it uses 3001, 3002 or 3003 and says so.",
  "Opens that port in Windows Firewall and prints the touch panel and admin addresses.",
  "Brings its own Node, so nothing else needs installing.",
])}
${pre("The same install from an elevated PowerShell, for options like -Port", `powershell -ExecutionPolicy Bypass -File .\\install-server.ps1`)}
<h3>Two network cards</h3>
<p>By default the server answers on every network. To answer on only some (say the AV network and not the office), open <b>Settings → Network cards</b> in the admin, choose <b>Only these</b> and tick the cards. It applies right away with no restart, and the admin warns you before you cut off the browser you're using. The PC itself can always open <code>http://localhost:3000</code>. On a first install on a PC with more than one card, the installer asks which to answer on.</p>
<p>Devices are still reached on whichever network they're on, and wake-on-LAN goes out on every network card.</p>
<h3>Updating</h3>
<p><b>Settings → Software update</b> shows the version running and the newest one, with <b>Check for updates</b> and <b>Update now</b>. Update now downloads the newest package, checks it against its published checksum and runs its installer. The server restarts, which takes about a minute, and the page reloads on the new version. Devices, scenes and the admin password are kept.</p>
<p>Running the installer from a newer zip does the same thing, and so does double-clicking <code>update.bat</code> on the server.</p>`,
        },
        {
          id: "open-panel", title: "Open the touch panel",
          lead: "The panel is a web page on the control server. No app is needed.",
          body: `
${table([
  ["Page", "Address"],
  ["Touch panel", "<code>http://&lt;control-pc&gt;:3000</code>"],
  ["Admin", "<code>http://&lt;control-pc&gt;:3000/admin</code>, or <b>Admin</b> on the touch panel"],
])}
${list([
  "Any tablet, phone or computer on the network opens it in a browser.",
  "On an iPad, <b>Add to Home Screen</b> makes it run full screen.",
  "The server pushes every change to the panels that are open.",
])}
<h3>Mac app</h3>
<p>An optional Mac app is a window onto the same pages. Type the server's address or press <b>Find servers</b>, which scans the Mac's local network for the server on port 3000. It remembers the server and reconnects on launch. ⌘1 shows the touch panel, ⌘2 the admin, and ⌘K switches servers. The app is signed for local use only, so the first time, right-click it and choose <b>Open</b>.</p>`,
        },
        {
          id: "first-setup", title: "First setup, in order",
          lead: "A typical venue, from an empty admin to a working touch panel.",
          body: `
${steps([
  "<b>Add Bluvu Mosaic.</b> On <b>Devices</b>, press <b>+ Add mosaic engine</b>, enter the media server's address, press <b>Read canvases</b> and tick the canvases. See <a href=\"#setup-mosaic\">Bluvu Mosaic</a>.",
  "<b>Install the agent</b> on each video wall PC, then approve it on <b>Wall PCs</b>. It connects within 10 seconds.",
  "<b>Add the TVs.</b> <b>+ Add TVs</b> finds them on the network or takes a range of addresses, and places them in a room and on a wall.",
  "<b>Save &amp; apply</b>, then work down the <b>TV pairing</b> page for the TVs that need a code.",
  "<b>Set up each wall</b> on <b>Video walls</b>: its panels in order, how many across, and its Mosaic wall.",
  "<b>Add the cable boxes and the sound system</b> with <b>+ Add device</b>.",
  "<b>Add the channel line-up</b> on <b>Channels</b>.",
  "<b>Build the scenes</b> on <b>Scenes</b> and try each one with its Run button.",
  "<b>Save &amp; apply</b>, and open the touch panel on a tablet.",
])}
${note("Nothing changes on the floor until Save & apply", "Edits are collected and applied together. The server checks the whole site first, including that every scene step's command and values fit its device, and lists any problems instead of saving. Devices that changed restart; nothing else does.")}`,
        },
      ],
    },

    /* ======================= THE ADMIN, PAGE BY PAGE ======================= */
    {
      title: "The admin",
      sections: [
        {
          id: "admin", title: "The admin's pages",
          lead: "Everything is set up in a browser, behind a password.",
          body: `
${ashot("control-admin-devices.jpg", "The admin's Devices page: a list of devices with their type, where each is reached from, its room and status, and buttons to add TVs, a mosaic engine or a device", "The Devices page. Each device shows where it is reached from and whether it is online.")}
${table([
  ["Page", "What it's for"],
  ["Devices", "Add, edit, test, move and remove devices."],
  ["TV pairing", "Every TV that pairs with a code or asks to be allowed, and which are still waiting."],
  ["Remote pictures", "The NDI stream that shows each Apple TV or cable box on the Remote tab."],
  ["Wall sources", "Which NDI streams staff can put on each canvas's walls."],
  ["Touch panel", "Which parts of the touch panel this venue shows."],
  ["Video walls", "Each wall's panels, shape, pause, input and Mosaic wall."],
  ["Rooms", "Rooms group device cards on the touch panel's Rooms tab."],
  ["Scenes", "Scenes, built step by step, each with a Run button."],
  ["Channels", "The channel line-up, with Gracenote lookup by ZIP code."],
  ["Wall PCs", "Approve a newly installed agent and see each wall PC's status."],
  ["Device types", "Profiles for kinds of equipment that aren't built in."],
  ["Backup", "Download or restore the whole site, and roll back to an earlier save."],
  ["Settings", "Venue name, network cards, software update and the admin password."],
])}`,
        },
        {
          id: "admin-devices", title: "Devices",
          lead: "Add a device by picking its type. Its settings form comes from that type's profile.",
          body: `
${list([
  "Choose whether the device is <b>reached from</b> the control server or a wall PC.",
  "<b>Test</b> sends any command and shows the device's live traffic.",
  "<b>+ Add TVs</b> adds many at once. <b>Find on the network</b> lists every TV of the chosen type that answers, from the server or a wall PC. You can also type addresses or ranges like <code>192.168.1.145-164</code>. Tick the TVs, choose a name pattern and a wall, and add them in one go.",
  "To remove or move many, tick them in the list (search or pick a type, then the top checkbox ticks everything shown) and use <b>Remove</b>, <b>Move to room</b> or <b>Add to wall</b>.",
  "Removed devices are also taken out of walls and scenes.",
])}`,
        },
        {
          id: "admin-walls", title: "Video walls",
          lead: "A wall is a group of TVs. Its card on the touch panel shows its screens, power, inputs and Mosaic presets.",
          body: `
${ashot("control-admin-walls.jpg", "The admin's Video walls page with one wall open: its name, pause between panels, panels across, input when turned on, its Mosaic wall and its four panels in order", "One wall open in the admin. The panels are listed in order.")}
${table([
  ["Setting", "What it does"],
  ["Panels, in order", "The TVs on the wall. A TV belongs to one wall, so adding it to another moves it. <b>+ Add panels…</b> ticks several at once."],
  ["Panels across", "The wall's width in panels, so the touch panel draws it in its real shape."],
  ["Pause between panels", "Power goes out panel by panel with this pause, without waiting for each TV to confirm."],
  ["Input when turned on", "Where a TV goes when it's turned on, until someone picks an input for it."],
  ["Mosaic wall", "The wall in Bluvu Mosaic that these TVs show. Its presets then appear on this wall's card. It can be a wall on any canvas."],
])}
<p>Inputs go to the whole wall at once. There is no button that sends every TV in the venue to one input, on purpose: walls use different inputs.</p>`,
        },
        {
          id: "admin-scenes", title: "Scenes",
          lead: "A scene runs its steps in order.",
          body: `
${ashot("control-admin-scenes.jpg", "The admin's Scenes page with the Open Venue scene open: steps that send Power on to two walls, wait 8 seconds, then recall a wall preset on the mosaic engine", "The example Open Venue scene. Each step is a command, a wait, or a wait for a device.")}
${table([
  ["Step", "What it does"],
  ["Send a command", "Sends one command to a device, or to every device on a wall."],
  ["Wait", "Pauses for a number of seconds."],
  ["Wait until a device reports…", "Waits for a device to report a state, with a timeout."],
])}
${list([
  "<b>Run</b> tries the scene from the admin.",
  "Scenes can use every Mosaic command the touch panel has, plus \"Save what a wall shows as a preset\" and \"Show screen numbers on a wall PC\".",
  "Audio doesn't follow video by itself. To make a zone's speakers follow a wall, put \"Recall wall preset\" and \"Sound output source\" in the same scene.",
  "Every step's command and values are checked against its device when you press Save &amp; apply.",
])}`,
        },
        {
          id: "admin-streams", title: "Wall sources and remote pictures",
          lead: "Two pages decide which NDI streams the touch panel uses.",
          body: `
<h3>Wall sources</h3>
<p>The media server lists every NDI stream on the network, its own outputs to the wall PCs included. On <b>Wall sources</b>, untick <b>Show every stream</b> for a canvas and tick only the streams that belong on its touch panel. <b>Use this list on every canvas</b> copies the choice.</p>
${list([
  "A stream already on a wall stays there, and still shows as chosen, until someone changes it.",
  "With a list, a new encoder box has to be ticked before it appears.",
])}
<h3>Remote pictures</h3>
<p>The touch panel's Remote tab shows a live picture beside each Apple TV's or cable box's remote. The picture is the NDI stream of the encoder box that device's HDMI output goes into. On <b>Remote pictures</b>, pick the stream for each device. A small live picture of the chosen stream shows it's the right one before you press Save &amp; apply.</p>
<p>The stream is read at NDI's low-bandwidth preview quality, and only while someone is looking at it.</p>`,
        },
        {
          id: "admin-backup", title: "Backup and earlier versions",
          lead: "The whole site is one file, and every save keeps the one before it.",
          body: `
${list([
  "<b>Download backup</b> saves the whole site plus your custom device types in one file. Keep a copy off the PC.",
  "<b>Restore</b> replaces the current site with a backup file. The current version is kept, so you can undo.",
  "<b>Earlier versions</b> rolls back to any of the last 50 saves.",
])}`,
        },
      ],
    },

    /* ======================= EACH KIND OF EQUIPMENT ======================= */
    {
      title: "Setting up equipment",
      sections: [
        {
          id: "setup-mosaic", title: "Bluvu Mosaic",
          lead: "Add one device per canvas the media server runs.",
          body: `
${steps([
  "On <b>Devices</b>, press <b>+ Add mosaic engine</b>.",
  "Enter the media server's address and press <b>Read canvases</b>. Each canvas is listed with its walls and how many presets they have.",
  "Tick the canvases to add.",
  "If an API key is set in the Mosaic editor (Settings → Access), enter it on the device.",
  "<b>Save &amp; apply</b>.",
])}
${list([
  "Each canvas's walls, presets, scenes, NDI streams and sound outputs are read every few seconds. Anything made in the Mosaic editor appears on the touch panel on its own, with the active preset highlighted.",
  "Each wall gets preset buttons, a \"show one stream\" picker, Blank, Restart videos, what's on screen, and which streams have no signal.",
  "On engines that offer them, a wall also gets <b>Split</b> (one stream, two, four, five, or one per panel), and the canvas gets a <b>Background</b> card. An older engine that doesn't report these doesn't show them.",
  "A canvas whose walls don't need sound can leave it out: tick <b>No sound on this canvas</b> on its device.",
  "Each sound output gets volume (−60 to +12 dB), mute and what it plays.",
  "A command for a canvas that has stopped is refused rather than landing on another wall.",
])}`,
        },
        {
          id: "setup-roku", title: "Roku TVs",
          lead: "Any brand of Roku TV, over the network, with no pairing.",
          body: `
<p>On each TV:</p>
${list([
  "Turn on <b>Fast TV start</b>. Power-on over the network needs it.",
  "Set <b>Control by mobile apps</b> to <b>Enabled</b>. On Limited the TV still reports its status but refuses On, Off and inputs, and the panel says so.",
  "Turn off Auto power off, and set Power on to Last used input.",
])}
<p><b>+ Add TVs</b> with the Roku TV type finds them on the network with their names and MAC addresses. On, Off and HDMI 1 to 4 are separate keys. The TV reports power, model and the app on screen, and the panel shows the last input sent.</p>`,
        },
        {
          id: "setup-fire", title: "Fire TVs",
          lead: "Fire TV smart TVs, Sticks and Cubes, over the network. Nothing needs installing on the server.",
          body: `
${steps([
  "On each TV: Settings → My Fire TV → About, and press the device name 7 times.",
  "Then Developer options → <b>ADB debugging: On</b>.",
  "Add the TVs and press <b>Save &amp; apply</b>.",
  "Each TV asks <b>Allow debugging?</b> Tick <b>Always allow from this computer</b> and press Allow. That's once per TV.",
])}
${list([
  "On and Off use the wake and sleep keys, and the TV reports whether it's awake and which app is on screen.",
  "HDMI 1 to 4 use the standard Android HDMI keys, so check them on your model.",
  "A Stick or Cube has no inputs and switches its TV over HDMI-CEC.",
  "The <b>TV pairing</b> page lists which Fire TVs are still waiting for Allow.",
])}`,
        },
        {
          id: "setup-google", title: "TCL Google TVs",
          lead: "Network control with the same protocol the Google TV phone app uses. Paired once per TV.",
          body: `
${steps([
  "Give each TV a DHCP reservation, so its address doesn't change.",
  "Add the TVs with <b>+ Add TVs</b> and press <b>Save &amp; apply</b>.",
  "On <b>TV pairing</b>, press <b>Pair</b> on each TV and type the 6-character code it shows.",
])}
${table([
  ["", "What to expect"],
  ["Power state", "The TV reports on or off. The protocol only has a power key that toggles, so On and Off press it only when the TV reports the other state, then wait for the TV to confirm."],
  ["Power-on", "Works only if the TV keeps its network up in standby. Leave the TV off for at least 15 minutes and try On. If it shows offline while off, fill in its MAC address so On tries wake-on-LAN first. If that fails too, the TV needs IR for power-on."],
  ["HDMI inputs", "Use the standard Android HDMI 1 to 4 keys. Whether a TV acts on them is up to its firmware, so check each input on your model. <b>Open the input menu</b> is the fallback."],
  ["Input shown", "The panel shows the last input sent, because the TV doesn't report its input."],
])}
<p>Pairing is done from wherever the TV is reached, the control server or a wall PC, and that machine keeps what the TV learned.</p>`,
        },
        {
          id: "setup-appletv", title: "Apple TV",
          lead: "Remote keys, real sleep and wake, opening apps, and what's playing, over the network.",
          body: `
${steps([
  "On each Apple TV, set <b>Settings → AirPlay and HomeKit → Allow Access</b> to <b>Anyone on the Same Network</b>, and give it a fixed IP address.",
  "Add them with <b>+ Add TVs</b> (device type Apple TV) and press <b>Save &amp; apply</b>.",
  "On <b>TV pairing</b>, press <b>Pair</b>. The Apple TV shows a 4-digit code, then a second one. Type in both.",
])}
<p>The first code is what control needs. The second adds what's playing.</p>
${note("After a tvOS update", "A tvOS update can make an Apple TV forget the pairing. It then shows as \"not paired\" until it is paired again.")}`,
        },
        {
          id: "setup-cable", title: "Xfinity cable boxes",
          lead: "IR through a Global Caché iTach, with one iTach port per box.",
          body: `
${list([
  "Identical boxes respond to the same codes. If one emitter can reach two boxes, both will change channel.",
  "Any box can be tuned from the TV guide, and its remote is on the touch panel's Remote tab.",
  "The iTach can be reached from the control server or from the wall PC next to it.",
])}`,
        },
        {
          id: "setup-atlas", title: "AtlasIED Atmosphere",
          lead: "Zones, sources and the DSP's own scenes.",
          body: `
${list([
  "Enable third-party control in Atmosphere.",
  "Zones, sources and scenes are numbered from 0, in Atmosphere's order.",
  "Changes made from Atmosphere wall panels show up live on the touch panel.",
])}`,
        },
        {
          id: "setup-other", title: "Something not built in",
          lead: "A device type describes how to talk to a kind of device. Make one per model, then add as many devices of it as you have.",
          body: `
${ashot("control-admin-types.jpg", "The admin's Device types page: the built-in types, each with View and Duplicate, and buttons to import a file or make a new device type", "The built-in device types. Duplicate one to adapt it.")}
${list([
  "New device types are made in forms on the <b>Device types</b> page, with no code.",
  "<b>Try it</b> shows exactly what a command sends.",
  "<b>Test</b> checks a reply rule against a sample.",
  "<b>Learn</b> captures IR codes from a remote through an iTach, from the server or any wall PC.",
  "Built-in types are read-only. <b>Duplicate</b> one to adapt it.",
])}
<p>Built in: Bluvu Mosaic, AtlasIED Atmosphere, Xfinity cable box, Roku TV, Fire TV, Apple TV, TCL Google TV, a generic IR TV, and any PJLink projector.</p>`,
        },
        {
          id: "tv-power-behaviour", title: "How turning a TV on behaves",
          lead: "The same from a wall card, a room card, a remote or a scene.",
          body: `
${list([
  "<b>A TV comes back on the input it was left on.</b> The server remembers the input each TV was last switched to through Control, and that survives a restart.",
  "A TV nobody has switched yet uses its own <b>Input when turned on</b> setting, else its wall's.",
  "Control can't see an input changed with the TV's own remote, so the TV returns to the last one chosen through Control.",
  "<b>Turning on keeps trying</b> for about 20 seconds, because a TV in standby drops its connection for a few seconds at a time.",
  "Some Fire TV sets leave the network for most of each hour while off. A TV that still isn't answering is tried again every 10 seconds for up to an hour, and turned on when it answers. The panel says so instead of showing a bare failure. Turning the TV off cancels it.",
])}`,
        },
        {
          id: "setup-guide", title: "TV guide",
          lead: "Listings come from Gracenote and need a key and the venue's line-up.",
          body: `
${list([
  "The installer stores the key with <code>install-server.ps1 -GracenoteKey &lt;key&gt;</code>.",
  "On <b>Channels</b>, <b>Import from Gracenote</b> looks up the line-up by ZIP code. Each channel's Gracenote station id adds its listings.",
  "Without a key or line-up, the guide shows sample data.",
  "Any device that can tune can be tuned from the guide.",
])}`,
        },
      ],
    },

    /* ======================= API ======================= */
    {
      title: "API",
      sections: [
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
${table([
  ["Method", "Path", "What it does"],
  ["GET", "<code>/api/ui</code>", "Everything the panel needs: devices, controls, rooms, walls, scenes, channels"],
  ["GET", "<code>/api/state</code>, <code>/api/guide</code>", "Live state, and the guide listings"],
  ["GET", "<code>/api/v2/site</code>, <code>/api/v2/profiles</code>, <code>/api/v2/devices</code>, <code>/api/v2/agents</code>", "The site, device types, devices and wall PCs"],
  ["GET", "<code>/api/v2/devices/:id/log</code>", "One device's traffic"],
  ["POST", "<code>/api/v2/devices/:id/commands/:command</code>", "Send a command, with <code>{ \"params\": { … } }</code>"],
  ["POST", "<code>/api/v2/devices/:id/capabilities/:cap/:action</code>", "For example <code>tuner/tune</code> or <code>power/on</code>, with <code>{ \"value\": 206 }</code>"],
  ["POST", "<code>/api/v2/groups/:id/commands/:command</code>", "Send a command to every device on a wall"],
  ["POST", "<code>/api/v2/groups/:id/capabilities/:cap/:action</code>", "For example <code>power/on</code> for a whole wall of mixed TVs"],
  ["POST", "<code>/api/v2/scenes/:id</code>", "Run a scene"],
  ["POST", "<code>/api/v2/agents/:id/apps/:name/restart</code>", "Restart a program on a wall PC"],
  ["WebSocket", "<code>/ws</code>", "Pushes the state on every change"],
])}
<p>Bad requests return 400 or 404 with an error message. A command to a device whose wall PC is offline returns 503.</p>`,
        },
      ],
    },
  ],
};
