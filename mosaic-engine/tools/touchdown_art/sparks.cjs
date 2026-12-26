// Draws the 48 pictures of the spark fountain with Playwright's browser.
const { chromium } = require('playwright'), fs = require('fs'), path = require('path');
(async () => {
  const out = path.join(process.env.ART, 'sp');
  fs.mkdirSync(out, { recursive: true });
  const browser = await chromium.launch(), page = await browser.newPage();
  await page.goto('file://' + path.join(__dirname, 'sparks.html'));
  for (let i = 0; i < 48; i++) {
    const url = await page.evaluate(t => frame(t), (i + .7) / 24);
    fs.writeFileSync(path.join(out, String(i).padStart(2, '0') + '.png'), Buffer.from(url.split(',')[1], 'base64'));
  }
  await browser.close();
})();
