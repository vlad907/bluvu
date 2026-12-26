// Small stroke icons (24 px grid, drawn at 18 px) for the navigation rail and toolbars.
const paths: Record<string, string> = {
  screens: "M3 4h8v7H3zM13 4h8v7h-8zM3 13h8v7H3zM13 13h8v7h-8z",
  inputs: "M12 3l9 5-9 5-9-5 9-5zM3 13l9 5 9-5M3 17l9 5 9-5",
  presets: "M6 3h12v18l-6-4-6 4z",
  endpoints: "M3 4h18v12H3zM8 20h8M12 16v4",
  monitor: "M3 12h4l3-8 4 16 3-8h4",
  magnet: "M6 3v8a6 6 0 0012 0V3M6 7h4M14 7h4",
  grid: "M3 3h18v18H3zM9 3v18M15 3v18M3 9h18M3 15h18",
  undo: "M8 5L4 9l4 4M4 9h10a5 5 0 010 10h-3",
  redo: "M16 5l4 4-4 4M20 9H10a5 5 0 000 10h3",
  minus: "M5 12h14",
  edit: "M4 20l1-4L16 5l3 3L8 19zM14 7l3 3",
  trash: "M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13",
  overwrite: "M20 12a8 8 0 11-2.3-5.7M20 3v4h-4",
  restart: "M4 12a8 8 0 102.3-5.7M4 3v4h4",
  ccw: "M4 4v5h5M4.6 9a8 8 0 111.7 8.7",
  cw: "M20 4v5h-5M19.4 9a8 8 0 10-1.7 8.7",
  up: "M6 15l6-6 6 6",
  down: "M6 9l6 6 6-6",
  pause: "M8 5v14M16 5v14",
  open: "M9 6h9v9M18 6L6 18",
  grip: "M9 6h.01M15 6h.01M9 12h.01M15 12h.01M9 18h.01M15 18h.01",
  plus: "M12 5v14M5 12h14",
  more: "M5 12h.01M12 12h.01M19 12h.01",
  update: "M12 3v12M7 10l5 5 5-5M4 20h16",
  close: "M6 6l12 12M18 6L6 18",
  play: "M8 5l11 7-11 7z",
  settings:
    "M12 15a3 3 0 100-6 3 3 0 000 6zM19.4 15a1.65 1.65 0 00.33 1.82l.06.06a2 2 0 11-2.83 2.83l-.06-.06a1.65 1.65 0 00-1.82-.33 1.65 1.65 0 00-1 1.51V21a2 2 0 11-4 0v-.09A1.65 1.65 0 009 19.4a1.65 1.65 0 00-1.82.33l-.06.06a2 2 0 11-2.83-2.83l.06-.06A1.65 1.65 0 004.68 15a1.65 1.65 0 00-1.51-1H3a2 2 0 110-4h.09A1.65 1.65 0 004.6 9a1.65 1.65 0 00-.33-1.82l-.06-.06a2 2 0 112.83-2.83l.06.06A1.65 1.65 0 009 4.68a1.65 1.65 0 001-1.51V3a2 2 0 114 0v.09a1.65 1.65 0 001 1.51 1.65 1.65 0 001.82-.33l.06-.06a2 2 0 112.83 2.83l-.06.06A1.65 1.65 0 0019.4 9a1.65 1.65 0 001.51 1H21a2 2 0 110 4h-.09a1.65 1.65 0 00-1.51 1z",
  lock: "M5 11h14v10H5zM8 11V7a4 4 0 018 0v4",
};

export function Icon({ name, size = 18 }: { name: keyof typeof paths | string; size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth={1.8} strokeLinecap="round" strokeLinejoin="round" aria-hidden>
      <path d={paths[name] ?? ""} />
    </svg>
  );
}
