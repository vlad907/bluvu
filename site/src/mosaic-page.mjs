// ALL COPY FOR THE BLUVU MOSAIC PAGE (mosaic.html) LIVES HERE.
// Edit this file, then run `node src/build-control.mjs` from the site/ folder.
// Every statement here is already on the home page (src/content.mjs) or in the docs (src/docs.mjs),
// which come from the mosaic-engine documentation. Don't add a number or a feature that isn't there.
// Prices are the tiers in content.mjs: change them in both places.

export default {
  out: "mosaic.html",
  nav: "mosaic.html",
  demo: "cut",
  site: {
    url: "https://bluvu.video/mosaic",
    title: "Bluvu Mosaic: any wall shape, any source, one canvas",
    description: "Bluvu Mosaic is video wall software for a Windows PC. Lay out the wall the way it really hangs, put any source on it, keep every screen in step, and recall presets from a Stream Deck, a touch panel or your control system.",
  },

  hero: {
    eyebrow: "Bluvu Mosaic",
    headline: ["Any wall shape.", "Any source.", '<span class="grad">One canvas.</span>'],
    sub: "Bluvu Mosaic turns one media server into the brain of every screen you own. Lay out the wall the way it really hangs, put any source on it, and switch what's showing from a Stream Deck, a touch panel or your control system.",
    primary: "Book a demo",
    secondary: "How it works",
    secondaryHref: "#how",
    chips: ["Runs on your Windows PCs", "No proprietary box", "Set up in a browser"],
    shot: { file: "freeform-editor.jpg", w: 2560, h: 1440, alt: "The Bluvu Mosaic editor: a canvas with a 2 by 2 wall in the centre and tilted and portrait screens on each side, a list of outputs on the left and preset buttons underneath" },
  },

  // The animation: one picture on the canvas, each screen showing its own piece of it.
  together: {
    id: "how",
    eyebrow: "How it works",
    title: "One canvas in. Every screen out.",
    sub: "Sources land on a virtual canvas on the media server. Mosaic cuts each screen's piece out of that canvas and sends it on: over the network to a receiving PC, or straight out of the server's own graphics card.",
    panelLabel: "Canvas",
    wallLabel: "Screens",
    wire: "each screen's piece",
    wireTag: "NDI / HDMI",
    demoLabel: "Animation: one picture moves across the canvas, and each screen on the wall, including a tilted one, shows its own piece of it in step",
    facts: [
      { title: "Software, not a box", text: "Bluvu Mosaic runs on an ordinary Windows PC with a GPU. Screens are driven by the media server's own outputs or by small receiving PCs over the network." },
      { title: "Any wall shape", text: "Grids, single screens, portrait panels, screens hung at an angle. Draw the room as it is, and Mosaic cuts the picture to match." },
      { title: "Runs itself", text: "Starts at boot, restarts what stops, remembers every monitor and updates every PC from one button. Staff just pick what's on." },
    ],
    stepsTitle: "Set up in four steps",
    steps: [
      "<b>Install</b> on the media server and on each receiving PC. One double-click each.",
      "<b>Draw</b> your walls in the editor, or build a grid with the wall tool.",
      "<b>Assign</b> each receiving PC's screens as they check in.",
      "<b>Save presets</b> and hand staff a Stream Deck, a touch panel or your control system.",
    ],
  },

  // One row per part of the editor. `shots` are pictures and `clips` are short silent videos, in media/.
  screens: {
    id: "editor",
    eyebrow: "The editor",
    title: "Built for the people who run the room.",
    sub: "Everything here is done in the Bluvu Mosaic editor, in a web browser, while the wall is live.",
    rows: [
      {
        tag: "Mapping", title: "Map the room, not a grid.",
        text: "Place each screen exactly where it hangs: any position, any gap, any tilt. Bezel gaps go in as pixels or millimetres, so straight lines stay straight across the frames.",
        points: ["Wall tool builds a grid with bezel correction", "Tilt any screen to the angle it hangs at", "The picture stays level on a tilted screen"],
        clips: [
          { file: "docs-layout.mp4", poster: "docs-layout.jpg", w: 1280, h: 730, alt: "An 11-screen layout in the Bluvu Mosaic editor" },
          { file: "docs-tilt.mp4", poster: "docs-tilt.jpg", w: 1280, h: 730, alt: "Tilting a display's frame in the Bluvu Mosaic editor" },
        ],
      },
      {
        tag: "Sources", title: "Any source, layered.",
        text: "Mix NDI streams, capture cards, video files, images and solid colour on one canvas. Save the look as a scene and crossfade between scenes.",
        points: ["MP4 and MOV (H.264, HEVC, AV1) up to 8K", "A fallback image per wall when a signal drops", "Layers, exact crop, scale and rotation"],
        clips: [{ file: "sources-layers.mp4", poster: "sources-layers.jpg", w: 1920, h: 1080, alt: "Layers of sources being arranged on the canvas in the Bluvu Mosaic editor" }],
      },
      {
        tag: "Receiving PCs", title: "Screens that set themselves up.",
        text: "Install Bluvu Mosaic on a receiving PC and point it at the media server. It shows up in the editor with its screens listed. Click Set up and it's playing full screen.",
        points: ["Online and playing status for every PC and screen", "The player installs and updates itself", "Each screen remembers its monitor"],
        shots: [{ file: "endpoints.jpg", w: 2560, h: 1440, alt: "The editor's list of receiving PCs, with one selected and its displays and status shown" }],
      },
      {
        tag: "Sync", title: "In step, and it shows you.",
        text: "Every screen's picture is rendered from the same frame, in one GPU pass. The editor reports how far apart the screens really are, instead of leaving you to guess.",
        points: ["One stream split across a 2×2, always the same frame", "Built-in frame-counter test pattern"],
        shots: [{ file: "test-pattern.jpg", w: 1920, h: 1080, alt: "A wall of screens in a bar showing the numbered test pattern, with tilted screens on both sides" }],
      },
      {
        tag: "Sound", title: "Sound that follows the picture.",
        text: "Send the audio of any stream or sound input to the media server's sound devices. Each zone gets its own source, volume and mute, delayed to match the screens.",
        points: ["Per-zone source, volume, mute", "Controlled by the same API as the video"],
        shots: [{ file: "audio.jpg", w: 2400, h: 1350, alt: "The editor's sound settings, with two sound outputs and their source, device and volume" }],
      },
    ],
    extras: [
      { title: "An editor you already know", text: "Drag to move, pull a corner to resize. Frames snap to each other's edges and centres, and every output has a live preview. The last 50 versions of every layout are kept, one click to restore." },
      { title: "Staff press a button", text: "Save a preset per wall (the big game full screen, four games in quarters, the menu board) and recall it from anything that can send a web request. Plain HTTP and JSON on port 8090." },
      { title: "Built to run unattended", text: "Mosaic starts hidden at boot, waits for the network, and restarts anything that stops. If a graphics driver resets, only that wall pauses, and it comes back on its own." },
    ],
    caption: "Editor pictures show a demo layout.",
  },

  devices: {
    id: "specs",
    eyebrow: "Specs",
    title: "What it works with.",
    sub: "Bitfocus Companion, Crestron, Q-SYS and AMX can all send its requests, and so can any HTTP client.",
    items: [
      ["Platform", "Windows 10 / 11, Direct3D 11. Any recent GPU."],
      ["Network video", "NDI 6 in and out, one connection per stream shared by every wall"],
      ["Direct outputs", "Full screen on the server's monitors, own resolution and refresh"],
      ["Video files", "MP4 / MOV, H.264, HEVC, AV1, up to 8K"],
      ["Other sources", "Capture cards, PNG / JPEG / GIF with transparency, solid colour, test pattern"],
      ["Canvases", "Several independent walls at once, each on the GPU you choose"],
      ["Output format", "UYVY 4:2:2 (BT.709) made on the GPU, or BGRA"],
      ["HTTP API", "REST / JSON on port 8090 with live events, optional API key and editor PIN"],
      ["Control", "Stream Deck, touch panels, Bluvu Control"],
    ],
  },

  both: {
    eyebrow: "Two parts of Bluvu",
    title: "Do I need both?",
    cards: [
      { name: "Mosaic alone", text: "A complete video wall. Presets are recalled from a Stream Deck, Bitfocus Companion or a control system you already own, over its HTTP API.", link: "How Mosaic works", href: "#how" },
      { name: "Control alone", text: "Runs the TVs, cable boxes and sound system in a room that has no Mosaic video wall.", link: "See Bluvu Control", href: "control.html" },
      { name: "Together", text: "Staff never open the Mosaic editor. Everything Mosaic can show is a button on the touch panel, next to the TV power and the volume.", link: "How they connect", href: "control.html#together" },
    ],
  },

  price: { title: "What it costs", text: "A Bluvu Mosaic license is per media server, per year. Receivers are always free.", rows: [["Starter, up to 8 screens", "$599 / year"], ["Venue, up to 32 screens", "$1,499 / year"]], link: "See full pricing", href: "index.html#pricing" },

  cta: { title: "See it on your walls.", text: "Tell us about your screens and sources and we'll show you Mosaic set up for them.", docs: "Read the Bluvu Mosaic docs", docsHref: "docs.html" },
};
