// ALL COPY FOR THE BLUVU CONTROL PAGE (control.html) LIVES HERE.
// Edit this file, then run `node src/build-control.mjs` from the site/ folder.
// Every statement comes from Bluvu Control's own README (the blue-vue project) or from its touch
// panel as shown in the pictures. Don't add a device, a number or a price that isn't there.
// The long version (equipment table, setup, admin, API) is control-docs.html, from src/control.mjs.

export default {
  site: {
    url: "https://bluvu.video/control",
    title: "Bluvu Control: one touch panel for the whole room",
    description: "Bluvu Control is the touch panel for a venue: TV power and inputs, cable boxes with a TV guide, sound zones, and what every Bluvu Mosaic video wall shows. Scenes put all of it on one button.",
  },

  hero: {
    eyebrow: "Bluvu Control",
    // Each entry is one line of the headline.
    headline: ["One touch panel", "for everything", '<span class="grad">in the room.</span>'],
    sub: "Bluvu has two parts. Mosaic decides what's on the video walls. Control runs everything around them: the TVs, the cable boxes, the sound, and Mosaic itself. Staff get one screen on a tablet, and one button for opening, game day and closing.",
    primary: "Book a demo",
    secondary: "How it connects to Mosaic",
    chips: ["Opens in any browser, no app", "Works with Bluvu Mosaic", "Runs on a Windows PC"],
    shot: { file: "control-home.jpg", alt: "The Bluvu Control home screen: three scene buttons across the top, then Watch, Listen, Video walls, TV power and TV guide" },
  },

  // The animation: a tap on the panel becomes a change on the wall.
  together: {
    eyebrow: "With Bluvu Mosaic",
    title: "A tap on the panel. A change on the wall.",
    sub: "Bluvu Control treats Bluvu Mosaic as one more device in the room. It reads what Mosaic has, shows it as buttons, and sends Mosaic's own requests when one is tapped.",
    panelLabel: "Touch panel",
    wallLabel: "Video wall",
    wire: "recall preset",
    // Three looks the demo cycles through. `key` picks the drawing: one | four | two.
    looks: [
      { key: "one", label: "One stream" },
      { key: "four", label: "Four" },
      { key: "two", label: "Two side by side" },
    ],
    facts: [
      { title: "Control reads", text: "Every few seconds it asks each canvas for its walls, presets, scenes, NDI streams and sound outputs. A preset saved in the Mosaic editor becomes a button on the touch panel by itself, and the live one is highlighted." },
      { title: "Control sends", text: "Recall a preset, show one stream on a wall or on one piece of it, split a wall, set the background, blank it, and set a sound output's source, volume and mute." },
      { title: "Each works alone", text: "Mosaic runs a video wall without Control. The rest of what Control runs (TVs, cable boxes, sound) doesn't need Mosaic." },
    ],
    stepsTitle: "Connecting them takes three steps",
    steps: [
      "In Bluvu Control's admin, open <b>Devices</b> and press <b>+ Add mosaic engine</b>.",
      "Enter the media server's address once and press <b>Read canvases</b>.",
      "Tick the canvases to add, then <b>Save &amp; apply</b>.",
    ],
  },

  // One row per screen of the touch panel. `shots` are files in media/.
  screens: {
    eyebrow: "The touch panel",
    title: "One screen for staff.",
    sub: "The panel is a web page. Any tablet, phone or computer on the network opens it in a browser. No app is needed.",
    rows: [
      {
        tag: "Video walls", title: "Tap a piece, then tap what it shows.",
        text: "Each Mosaic wall is drawn as a screen cut into its pieces. Layout buttons change how the wall is cut, and the row underneath is everything that wall may show.",
        points: ["One stream, two side by side, four, or one main and four", "Saved looks are the wall's Mosaic presets", "A live picture behind every piece that shows a stream"],
        shots: [
          { file: "control-walls.jpg", alt: "The Video walls screen: a 2 by 2 wall split in four, each piece showing a cable box, with layout buttons above and the list of sources below" },
          { file: "control-walls-split.jpg", alt: "The same wall cut into one main picture with four smaller ones around it" },
        ],
      },
      {
        tag: "Scenes", title: "One button for opening, game day and closing.",
        text: "A scene combines every kind of equipment into one button on the home screen: walls, TVs, cable boxes and sound.",
        points: ["Built step by step in the admin, with a Run button to try it", "Every step is checked against its device before the site is saved", "A scene is how a zone's speakers follow a wall: recall the preset and set the sound in the same scene"],
        // An example scene, drawn as a card instead of a picture.
        scene: { name: "Open Venue", steps: ["Turn on the video walls", "Recall the full-wall preset in Mosaic", "Tune cable box 1 to the sports channel", "Turn on the house sound"] },
      },
      {
        tag: "TV power", title: "On, off and inputs for a screen, a wall or the venue.",
        text: "Each wall's card shows its screens, its inputs, its wall PC and whether Mosaic's player is running on it.",
        points: ["A TV comes back on the input it was left on", "On keeps trying while a TV in standby drops off the network", "Power goes out screen by screen, with a pause between"],
        shots: [{ file: "control-tvs.jpg", alt: "The TV power screen: two walls of four screens each, with All on, All off and HDMI input buttons, and the status of each wall's PC and Mosaic player" }],
      },
      {
        tag: "Sound", title: "Every zone: its source, its volume, mute.",
        text: "Sound zones from an AtlasIED Atmosphere DSP, and Bluvu Mosaic's own sound outputs, with the source, volume and mute for each.",
        points: ["Changes made from Atmosphere wall panels show up live", "Mosaic sound outputs from −60 to +12 dB", "Sound controls can be left off a canvas that doesn't need them"],
        shots: [{ file: "control-listen.jpg", alt: "The Listen screen: three sound zones, Main Room, Bar and Patio, each with source buttons, volume buttons and Mute" }],
      },
    ],
    // Two more screens, without pictures.
    extras: [
      { title: "TV guide", text: "Listings for the venue's channel line-up, from Gracenote. Any cable box can be tuned from the guide. It needs a Gracenote key and the venue's line-up." },
      { title: "Remote, with a live picture", text: "One Apple TV or cable box at a time: its remote keys beside a live picture of what it's showing, read from the NDI stream of the encoder it's plugged into." },
    ],
    caption: "Pictures are the touch panel running its example venue with simulated equipment.",
  },

  // What it controls. From the built-in profiles.
  devices: {
    eyebrow: "Equipment",
    title: "What it controls.",
    sub: "Each kind of equipment is described by a profile: its commands, how to read its state, and which buttons to show. The touch panel builds itself from those, and new kinds are added in the admin with no code.",
    items: [
      ["Bluvu Mosaic", "Presets, streams, splits, background, sound outputs"],
      ["Roku TVs, any brand", "Network control, no pairing"],
      ["Fire TV sets, Sticks and Cubes", "Network control, switched on once on each TV"],
      ["TCL Google TV sets", "Network control, paired once"],
      ["Apple TV", "Remote keys, sleep and wake, apps, what's playing. Paired with a code"],
      ["Xfinity cable boxes", "IR through a Global Caché iTach, one port per box"],
      ["Other TVs", "IR through an iTach, codes learned in the admin"],
      ["AtlasIED Atmosphere", "Zones, sources and the DSP's own scenes"],
      ["PJLink projectors", "Over the network"],
    ],
  },

  both: {
    eyebrow: "Two parts of Bluvu",
    title: "Do I need both?",
    cards: [
      { name: "Mosaic alone", text: "A complete video wall. Presets are recalled from a Stream Deck, Bitfocus Companion or a control system you already own, over its HTTP API.", link: "See Bluvu Mosaic", href: "mosaic.html" },
      { name: "Control alone", text: "Runs the TVs, cable boxes and sound system in a room that has no Mosaic video wall.", link: "Setup and equipment details", href: "control-docs.html" },
      { name: "Together", text: "Staff never open the Mosaic editor. Everything Mosaic can show is a button on the touch panel, next to the TV power and the volume.", link: "How they connect", href: "#together" },
    ],
  },

  // Bluvu Control is its own license, 25% less than the Mosaic price of the same tier (see pricing in content.mjs).
  price: { title: "What it costs", text: "A Bluvu Control license is per year and costs 25% less than Bluvu Mosaic at the same size.", rows: [["Starter, up to 8 screens", "$449 / year"], ["Venue, up to 32 screens", "$1,124 / year"]], link: "See Mosaic pricing", href: "index.html#pricing" },

  cta: { title: "See both on your walls.", text: "Tell us what's in the room (screens, boxes, sound) and we'll show you the touch panel set up for it.", docs: "Read the Bluvu Control docs" },
};
