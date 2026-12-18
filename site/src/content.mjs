// ALL COPY AND PRICING FOR THE HOME PAGE LIVES HERE.
// Edit this file, then run `node src/build.mjs` from the site/ folder to rewrite index.html.
// Text may contain simple HTML (<b>, <a>, <span class="grad">). Keep facts in step with the product.

export default {
  site: {
    url: "https://bluvu.video/",
    title: "Bluvu: video wall control from one browser tab",
    description:
      "Bluvu Mosaic turns one media server into the brain of every screen in the room. Map tilted and portrait screens, layer NDI, video and capture sources, keep the screens in step, and switch what's on from a Stream Deck, a touch panel or your control system. Bluvu Control adds one touch panel for the TVs, cable boxes and sound.",
    ogTitle: "Bluvu: video wall control from one browser tab",
    ogDescription: "Map any screen layout, layer any source, and switch it all from one place.",
    ogImage: "https://bluvu.video/media/og-image.jpg",
    email: "hello@bluvu.video",
    demoSubject: "Bluvu demo",
    // Set to false to switch the page-load intro off for everyone.
    intro: true,
    // Leave empty for the generated animation. Set to e.g. "media/hero-canvas.mp4" to play a video
    // across the hero wall instead (16:6.75 crop of it is used; H.264, no audio, loops).
    heroVideo: "",
  },

  nav: [
    { label: "Features", href: "#features" },
    { label: "How it works", href: "#how" },
    { label: "Mosaic", href: "mosaic.html" },
    { label: "Control", href: "control.html" },
    { label: "Pricing", href: "#pricing" },
    { label: "FAQ", href: "#faq" },
    { label: "Docs", href: "docs.html" },
    { label: "Products", href: "products.html" },
  ],
  navCta: "Book a demo",

  hero: {
    eyebrow: "Video wall software for NDI",
    // Each entry is one line of the headline.
    headline: ["Every screen", "in the room,", '<span class="grad">from one</span>', '<span class="grad">browser tab.</span>'],
    sub: "Bluvu Mosaic turns one media server into the brain of every screen you own. Lay out the wall the way it really hangs, put any source on it, and switch what's showing from a Stream Deck, a touch panel or your control system.",
    primary: "Book a demo",
    secondary: "See it work",
    chips: ["Runs on your Windows PCs", "No proprietary box", "Set up in a browser"],
    // Describes the animation on the page, so it carries a DEMO tag.
    ticker: ["SYNC ±0 frames", "12 outputs", "60.00 fps"],
    byline: 'Brought to you by <a href="#footer">Blue Arc Networks</a>',
    // "See it work" plays this file in a pop-up.
    video: { src: "media/hero-loop.mp4", poster: "media/hero-poster.jpg", caption: "A Bluvu wall running in a venue: one picture across the 2×2 and every side screen." },
  },

  marquee: {
    label: "Works with",
    rows: [
      ["NDI® 6", "Capture cards", "MP4 / MOV up to 8K", "Bitfocus Companion", "Crestron", "Q-SYS", "AMX", "Any HTTP client"],
      ["H.264 · HEVC · AV1", "HDMI / DisplayPort outputs", "REST / JSON on port 8090", "Windows 10 / 11", "PNG · JPEG · GIF", "Direct3D 11", "Stream Deck", "Touch panels"],
    ],
  },

  why: {
    eyebrow: "Why Bluvu",
    items: [
      { key: "box", title: "Software,<br>not a box.", text: "Bluvu Mosaic runs on an ordinary Windows PC with a GPU. Screens are driven by the media server's own outputs or by small receiving PCs over the network." },
      { key: "shape", title: "Any wall<br>shape.", text: "Grids, single screens, portrait panels, screens hung at an angle. Draw the room as it is, and Mosaic cuts the picture to match." },
      { key: "self", title: "Runs<br>itself.", text: "Starts at boot, restarts what stops, remembers every monitor and updates every PC from one button. Staff just pick what's on." },
    ],
  },

  features: {
    eyebrow: "Features",
    title: "Built for the people who run the room.",
    sub: "Everything here is done in the Bluvu Mosaic editor, in a web browser, while the wall is live.",
    items: [
      { key: "map", title: "Map the room, not a grid", text: "Place each screen exactly where it hangs: any position, any gap, any tilt. Bezel gaps go in as pixels or millimetres, so straight lines stay straight across the frames.", points: ["Wall tool builds a grid with bezel correction", "Tilt any screen to the angle it hangs at"] },
      { key: "editor", title: "An editor you already know", text: "Drag to move, pull a corner to resize. Frames snap to each other's edges and centres, and every output has a live preview.", points: ["Layers, exact crop, scale and rotation", "The last 50 versions of every layout, one click to restore"] },
      { key: "scenes", title: "Any source, layered", text: "Mix NDI streams, capture cards, video files, images and solid colour on one canvas. Save the look as a scene and crossfade between scenes.", points: ["MP4 and MOV (H.264, HEVC, AV1) up to 8K", "A fallback image per wall when a signal drops"] },
      { key: "setup", title: "Screens that set themselves up", text: "Install Bluvu Mosaic on a receiving PC and point it at the media server. It shows up in the editor with its screens listed. Click Set up and it's playing full screen.", points: ["Online and playing status for every PC and screen", "The player installs and updates itself"] },
      { key: "sync", title: "In step, and it shows you", text: "Every screen's picture is rendered from the same frame, in one GPU pass. The editor reports how far apart the screens really are, instead of leaving you to guess.", points: ["One stream split across a 2×2, always the same frame", "Built-in frame-counter test pattern"] },
      { key: "audio", title: "Sound that follows the picture", text: "Send the audio of any stream or sound input to the media server's sound devices. Each zone gets its own source, volume and mute, delayed to match the screens.", points: ["Per-zone source, volume, mute", "Controlled by the same API as the video"] },
      { key: "unattended", title: "Built to run unattended", text: "Mosaic starts hidden at boot, waits for the network, and restarts anything that stops. If a graphics driver resets, only that wall pauses, and it comes back on its own.", points: ["Each screen remembers its monitor", "Update everything from one button"] },
    ],
  },

  how: {
    eyebrow: "How it works",
    title: "One canvas in. Every screen out.",
    sub: "Sources land on a virtual canvas on the media server. Mosaic cuts each screen's piece out of that canvas and sends it on: over the network to a receiving PC, or straight out of the server's own graphics card.",
    steps: [
      { title: "Install", text: "on the media server and on each receiving PC. One double-click each." },
      { title: "Draw", text: "your walls in the editor, or build a grid with the wall tool." },
      { title: "Assign", text: "each receiving PC's screens as they check in." },
      { title: "Save presets", text: "and hand staff a Stream Deck, a touch panel or your control system." },
    ],
  },

  control: {
    eyebrow: "Control",
    title: "Staff press a button. The wall changes.",
    sub: "Save a preset per wall (the big game full screen, four games in quarters, the menu board) and recall it from anything that can send a web request. No login dance, no drivers, no plug-in to buy.",
    points: ["Presets, scenes, playlists and arrangements per wall", '"Show this stream on that wall" in a single request', "Sound zones: source, volume, mute", "Live status and stream thumbnails for touch panels"],
    foot: "Plain HTTP and JSON on port 8090. Bitfocus Companion, Crestron, Q-SYS and AMX can all send these.",
    // The first tab is the documented request. The others are illustrations and say so on the page.
    tabs: [
      {
        id: "curl", label: "curl", example: false,
        code: `# Big game, full wall, half-second fade
curl -X POST http://media-server:8090/api/walls/main-wall/presets/game-full/recall \\
  -H "Content-Type: application/json" \\
  -d '{"transitionMs": 500}'`,
      },
      {
        id: "companion", label: "Companion", example: true,
        code: `# Bitfocus Companion · "Generic: HTTP Requests" connection
Base URL   http://media-server:8090
Action     POST
URL        /api/walls/main-wall/presets/game-full/recall
Header     Content-Type: application/json
Body       {"transitionMs":500}`,
      },
      {
        id: "crestron", label: "Crestron", example: true,
        code: `# Crestron / Q-SYS / AMX · raw HTTP over a TCP client to port 8090
POST /api/walls/main-wall/presets/game-full/recall HTTP/1.1
Host: media-server:8090
Content-Type: application/json
Content-Length: 20

{"transitionMs":500}`,
      },
    ],
    response: `{ "group": "main-wall", "recalled": "game-full", "transitionMs": 500 }`,
    wallLabel: "main-wall",
    presetLabels: ["four-games", "game-full"],
  },

  // Bluvu is the product; Mosaic and Control are its two parts. How they meet. The full story is control.html (src/control.mjs).
  family: {
    eyebrow: "Two parts of Bluvu",
    title: "Mosaic runs the walls. Control runs the room.",
    sub: "Bluvu has two parts. Mosaic is the video wall software: everything above. Control is the touch panel that sits beside it: TV power, cable boxes, sound, and Mosaic itself, on one screen for staff.",
    products: [
      { key: "mosaic", name: "Bluvu Mosaic", tag: "The picture", text: "Puts every source on one canvas and sends each screen its piece, in step. Set up by the installer, in the editor.", points: ["Any wall shape, any source, layered", "Presets and scenes per wall", "HTTP API on port 8090"], link: "See Bluvu Mosaic", href: "mosaic.html" },
      { key: "control", name: "Bluvu Control", tag: "The room", text: "One touch panel for the TVs, the cable boxes, the sound and every Mosaic wall. Used by staff, on a tablet.", points: ["Scenes: Open Venue, Game Day, Close Venue", "TV power, inputs, TV guide and sound zones", "Opens in any browser, no app"], link: "See Bluvu Control", href: "control.html" },
    ],
    // The two lines of the link between the cards.
    link: { up: "walls · presets · streams", down: "recall · show · split · volume", label: "HTTP / JSON" },
    foot: "Control reads Mosaic's walls, presets and streams every few seconds, so a preset saved in the editor is a button on the touch panel by itself. Each part also works without the other.",
  },

  specs: {
    eyebrow: "Under the hood",
    title: "The specs integrators ask about.",
    rows: [
      ["Platform", "Windows 10 / 11, Direct3D 11. Any recent GPU."],
      ["Network video", "NDI 6 in and out, one connection per stream shared by every wall"],
      ["Output format", "UYVY 4:2:2 (BT.709) made on the GPU, or BGRA"],
      ["Canvases", "Several independent walls at once, each on the GPU you choose"],
      ["Direct outputs", "Full screen on the server's monitors, own resolution and refresh, 0–1000 ms delay"],
      ["Video files", "MP4 / MOV, H.264, HEVC, AV1, up to 8K"],
      ["Other sources", "Capture cards, PNG / JPEG / GIF with transparency, solid colour, test pattern"],
      ["Control API", "REST / JSON on port 8090 with live events, optional API key and editor PIN"],
    ],
  },

  useCases: {
    eyebrow: "Where it runs",
    title: "One tool, four kinds of room.",
    items: [
      { key: "bar", title: "Sports bars & restaurants", text: "Every game on the right screen, the sound in the right zone, switched from behind the bar." },
      { key: "worship", title: "Houses of worship", text: "Announcements, service content and live camera feeds across mixed screens, run by volunteers." },
      { key: "lobby", title: "Lobbies & retail", text: "Odd-shaped feature walls and signage that play by themselves all day." },
      { key: "events", title: "Events & control rooms", text: "Fast layout changes, live previews and a status page you can trust." },
    ],
  },

  // Real quotes only. While this list is empty the page shows the founding-venue card instead.
  // { quote: "...", name: "...", role: "...", venue: "...", city: "...", photo: "media/quote-1.jpg" }
  testimonials: [],
  founding: {
    eyebrow: "Founding venue program",
    title: "Be one of the first installs.",
    text: "We're setting up Bluvu's first venues by hand. Tell us about your screens and we'll map your room in the editor, help with the install and stay close while it beds in.",
    cta: "Ask about the program",
  },

  pricing: {
    eyebrow: "Pricing",
    title: "One license per media server.",
    sub: "A Bluvu Mosaic license is per media server, per year. Receivers are always free. A Bluvu Control license costs 25% less than Mosaic at the same size.",
    // Bluvu Control is its own license: 25% less than the Mosaic price of the same tier (`control` below,
    // rounded down to the dollar). Change both numbers together.
    controlLabel: "Bluvu Control",
    sliderLabel: "How many screens?",
    tiers: [
      { id: "starter", name: "Starter", price: 599, control: 449, max: 8, badge: "", blurb: "Up to 8 screens", points: ["One media server", "Every editor feature", "Receivers always free", "HTTP API included"] },
      { id: "venue", name: "Venue", price: 1499, control: 1124, max: 32, badge: "Best for venues", blurb: "Up to 32 screens", points: ["One media server", "Several walls, sound zones and capture cards", "Receivers always free", "HTTP API included"] },
    ],
    per: "per media server, per year",
    note: 'More than 32 screens, or several sites? <a href="#demo">Talk to us.</a>',
    hardware: { text: "Want it ready to plug in? Pre-built servers and receivers are a one-time purchase.", link: "See servers & receivers", href: "products.html" },
  },

  faq: {
    eyebrow: "FAQ",
    title: "Questions we get.",
    items: [
      ["What hardware do I need?", "One Windows PC with a GPU as the media server. Screens connect either directly to that PC's graphics outputs, or to small receiving PCs on the same network. Bluvu Mosaic doesn't need a dedicated video-wall processor."],
      ["Do I need NDI?", "For screens on receiving PCs, yes: Mosaic sends each screen's picture as an NDI stream. Screens cabled straight to the media server don't use the network at all. Sources can be NDI, capture cards, video files or images."],
      ["Will the screens be in sync?", "Every screen is rendered from the same frame. Screens on one PC running the Mosaic player are shown in step, and several PCs can be lined up with a shared buffer to within one refresh of each other. The editor shows the measured spread, so you can see it for yourself."],
      ["Can my control system drive it?", "Yes. Everything staff need (presets, streams per wall, sound zones) is a plain HTTP request with JSON. Bitfocus Companion, Crestron, Q-SYS, AMX or a script can all send them."],
      ["What happens when a PC reboots or a cable is pulled?", "Mosaic starts at logon, waits for the network, and restarts anything that stops. Each screen remembers which monitor it belongs to and waits for it to come back. A receiving PC keeps its last setup even if the media server is unreachable."],
      ["What's the difference between Bluvu Mosaic and Bluvu Control?", 'They are the two parts of Bluvu. Mosaic is the video wall software: it decides what every screen shows. Control is the touch panel for staff: it turns TVs on, tunes cable boxes, sets the sound, and tells Mosaic which preset or stream to show. Each works without the other. <a href="control.html">See how they fit together.</a>'],
      ["How is it priced?", 'A Bluvu Mosaic license is per media server, per year: Starter is $599 for up to 8 screens and Venue is $1,499 for up to 32. Receivers are free. Bluvu Control is its own license and costs 25% less: $449 and $1,124 a year. Ready-to-go servers and receivers are a one-time purchase. See <a href="products.html">products and pricing</a>.'],
    ],
  },

  cta: {
    // One word per screen.
    words: ["SEE", "BLUVU", "ON", "YOUR", "WALLS."],
    text: "Tell us about your screens and we'll show you a layout of your room in the editor.",
    button: "Book a demo",
    note: "We reply within one business day.",
  },

  footer: {
    wordmark: "BLUVU",
    columns: [
      { title: "Product", links: [["Features", "#features"], ["How it works", "#how"], ["Bluvu Mosaic", "mosaic.html"], ["Bluvu Control", "control.html"], ["API", "docs.html#api"], ["Pricing", "#pricing"], ["Servers & receivers", "products.html"], ["Docs", "docs.html"]] },
      { title: "Company", text: ["Blue Arc Networks LLC", "Chico, CA"] },
      { title: "Contact", links: [["hello@bluvu.video", "mailto:hello@bluvu.video"], ["Book a demo", "#demo"]] },
      { title: "Legal", text: ["Bluvu is a product of Blue Arc Networks LLC."] },
    ],
    legal: "© 2026 Blue Arc Networks LLC. NDI® is a registered trademark of Vizrt NDI AB. Other names are trademarks of their owners.",
  },
};
