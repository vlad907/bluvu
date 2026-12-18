# Bluvu website

Static site. The home page (`index.html`) is generated from one content file; `products.html` is
hand-written and still uses the older `styles.css` + `main.js`.

## Run it

```bash
python3 -m http.server 8765
```

Then open http://localhost:8765. Any static server works; there is no dev server or bundler.

## Edit copy and pricing

All home-page text, prices, nav links, FAQ and the control-API examples live in
**`src/content.mjs`**. Edit it, then rebuild:

```bash
node src/build.mjs
```

That rewrites `index.html`. Don't edit `index.html` by hand; the next build overwrites it.
Pricing: `pricing.tiers` (price and `max` screens per tier). The slider picks the first tier whose
`max` covers the chosen screen count.

## Drop in real assets

Files go in `media/`. The full list with sizes is in [CONTENT.md](CONTENT.md).

- **Hero wall picture:** the wall shows a generated blue picture by default. To play a real clip
  across the twelve screens, set `site.heroVideo` in `src/content.mjs` to a 16:9 MP4 and rebuild.
- **"See it work" video:** `hero.video.src` and `.poster`.
- **Testimonials:** add objects to `testimonials` in `src/content.mjs`
  (`quote`, `name`, `role`, `venue`, `city`, optional `photo`). While the list is empty the page
  shows the founding-venue card instead, and no placeholder quotes.

## Intro animation

Plays once per browser session. To turn it off, set `site.intro: false` in `src/content.mjs` and
rebuild. To skip it for one visit, add `?nointro` to the address.

## Where things are

| File | What it is |
|---|---|
| `src/content.mjs` | All copy, pricing and links |
| `src/build.mjs` | The page template (HTML for every section) |
| `css/home.css` | Styles; colours and fonts are the variables at the top |
| `js/main.js` | Motion and interaction, one commented block per section |
| `js/hero.js` | The 3D hero wall (screen positions and tilts are the table at the top) |
| `vendor/` | GSAP 3.13 (+ ScrollTrigger, SplitText), Lenis 1.3, Three.js r170 |

Motion is off for visitors who ask for reduced motion (no pinning, no smooth scroll, one still
hero frame). Without JavaScript the page shows everything stacked.

## Hosting

Cloudflare Workers (static assets) at https://bluvu.video and www.bluvu.video, set up in
`wrangler.jsonc`. Deploy from this folder (needs `npx wrangler@4 login` to the Blue Arc Networks
Cloudflare account). Pushing to GitHub does not deploy by itself.

```bash
npx wrangler@4 deploy
```

`.assetsignore` keeps this README, CONTENT.md, `src/` and the config off the live site.

## Docs page

`docs.html` is written by `node src/build-docs.mjs` from `src/docs.mjs` (all its copy) plus the nav and footer in `src/content.mjs`. Styles are `css/docs.css` on top of `css/home.css`; its script is `js/docs.js`. To add a section, add an entry with an `id`, `title`, `lead` and `body` to a group in `src/docs.mjs` and rebuild: the contents list picks it up. Every statement there comes from `mosaic-engine/README.md` and `mosaic-engine/docs/`.

## Bluvu Mosaic page

`mosaic.html` is the marketing page for Mosaic, built by the same `node src/build-control.mjs` as `control.html` and sharing its layout, styles (`css/control.css`) and script (`js/control.js`). Its copy is `src/mosaic-page.mjs`. Every statement on it is already on the home page or in the docs; its two prices repeat the tiers in `src/content.mjs`, so change them in both places. Its animation (one picture on a canvas, each screen showing its piece, the tilted one kept level) is pure CSS and stands still with reduced motion. The clips play by themselves in view, never with reduced motion, and have controls when JavaScript is off.

## Bluvu Control pages

Two pages, both built from Bluvu Control's README (the `blue-vue` project). Don't add a device, a number or a price that isn't in there.

- `control.html`, the marketing page: `node src/build-control.mjs`, copy in `src/control-page.mjs`, styles in `css/control.css` on top of `css/home.css`, script `js/control.js` (menu and fade-in only). The tap-on-the-panel animation is pure CSS; with reduced motion it shows one still look, and the page reads in full without JavaScript.
- `control-docs.html`, the long version (equipment table, each screen, setup, admin, API): `node src/build-docs.mjs`, copy in `src/control.mjs`, docs layout, extra styles at the end of `css/docs.css`.

The touch-panel pictures (`media/control-home.jpg`, `-walls`, `-walls-split`, `-listen`, `-tvs`, 1920×1312) are Bluvu Control's simulator running its `config/example-site.json` at 1024×700, 2× scale, with the "Simulation" badge hidden. To retake them: in `blue-vue`, copy that file to `<scratch>/site.json`, and run `BLUEVUE_SIMULATE=1 BLUEVUE_DATA=<scratch> npx tsx src/index.ts` (port 3000 may be taken: set another in a copy of `config/system.json` and point `BLUEVUE_CONFIG` at it). The one change to the example data was the Open Venue scene's description, where a channel name was replaced by "sport". Don't use the TV guide screen: its sample listings put made-up programmes on real channel names.

The Control docs also use four pictures of the admin (`media/control-admin-devices.jpg`, `-walls`, `-scenes`, `-types`, 1920×1230): the same simulator at `/admin`, 1280×820 at 1.5× scale. The admin asks for a password on the first visit; use a throwaway one in the scratch data folder. A few lines in the docs come from the admin's own on-screen text rather than the README (the Touch panel page, the scene step names, the Backup page).

The home page's "Two products" section is `family` in `src/content.mjs`. No price is given for Bluvu Control anywhere on the site yet.
