// Draws the faceplate's white silkscreen as a high-resolution mask for Blender.
// Usage: node art/make_artwork.js <output.png>   (needs Playwright with Chromium)
//
// Coordinates are faceplate units: the plate is 1800 x 376, measured from a
// perspective-corrected photo of the unit.

const fs = require('fs');
const path = require('path');
const { chromium } = require('playwright');

const W = 1800, H = 376, SCALE = 4;
const out = process.argv[2] || 'artwork.png';
const font = fs.readFileSync(path.join(__dirname, 'fonts', 'Cabin.ttf')).toString('base64');

// Wordmark: condensed single-weight capitals, drawn as strokes in a 15 x 36 cell.
const STROKE = 4.4;
const glyphs = {
  A: 'M2.2 36 V8 Q2.2 2.2 7.5 2.2 Q12.8 2.2 12.8 8 V36 M2.2 20.5 H12.8',
  S: 'M12.4 10 V7.6 Q12.4 2.2 7.4 2.2 Q2.4 2.2 2.4 7.6 V9.4 Q2.4 12.6 4.6 15.4 L10.4 21.6 Q12.6 24.2 12.6 27.4 V28.6 Q12.6 33.8 7.5 33.8 Q2.2 33.8 2.2 28.6 V26.4',
  E: 'M11.6 2.2 H2.2 V33.8 H11.6 M2.2 17.4 H10.6',
  M: 'M2.2 36 V0 M15 36 V0 M2.2 2 L8.6 20 L15 2',
  B: 'M2.2 2.2 H7 Q12.4 2.2 12.4 7.4 V11.4 Q12.4 16.9 7 16.9 H2.2 M7 16.9 Q12.8 16.9 12.8 22.4 V28.4 Q12.8 33.8 7 33.8 H2.2 M2.2 0 V36',
  L: 'M2.2 0 V33.8 H12.6',
  G: 'M12.8 9.6 V7.6 Q12.8 2.2 7.5 2.2 Q2.2 2.2 2.2 7.6 V28.4 Q2.2 33.8 7.5 33.8 Q12.8 33.8 12.8 28.4 V20 H7.8',
};
const wordmark = [
  ['A', 614.5], ['S', 686], ['S', 757], ['E', 828.5], ['M', 897.5],
  ['B', 971.5], ['L', 1042], ['A', 1110.5], ['G', 1181], ['E', 1252],
].map(([c, x]) => `<path transform="translate(${x} 45.5)" d="${glyphs[c]}"/>`).join('');

const label = (x, text) => `<text x="${x}" y="257.3" text-anchor="middle" class="s">${text}</text>`;

let arcs = 0;
const arcLabel = (cx, cy, r, text, below = false) => {
  const id = `arc${arcs++}`;
  const d = below ? `M${cx - r} ${cy} A${r} ${r} 0 0 0 ${cx + r} ${cy}` : `M${cx - r} ${cy} A${r} ${r} 0 0 1 ${cx + r} ${cy}`;
  return `<path id="${id}" d="${d}" fill="none"/><text class="s arc"><textPath href="#${id}" startOffset="50%" text-anchor="middle">${text}</textPath></text>`;
};

const processor = [
  ['D', 1497], ['I', 1512], ['G', 1527], ['I', 1543], ['T', 1558], ['A', 1574], ['L', 1590],
  ['P', 1620], ['R', 1637], ['O', 1655.5], ['C', 1674.5], ['E', 1691.5], ['S', 1706.5], ['S', 1722], ['O', 1740], ['R', 1759.5],
].map(([c, x]) => `<text x="${x}" y="341" text-anchor="middle" class="p">${c}</text>`).join('');

const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}">
<g fill="none" stroke="#fff" stroke-width="${STROKE}" stroke-linejoin="round">${wordmark}</g>
<g fill="#fff">
  ${arcLabel(155, 268, 24, 'INPUT')}
  ${label(231, 'I<tspan dy="-2.6" font-size="6.5">2</tspan><tspan dy="2.6">S</tspan>')}
  ${label(273, 'ST')}${label(317, 'TOS')}${label(360, 'XLR')}${label(404, 'BNC')}${label(446, 'RCA')}
  ${arcLabel(523, 268, 24, 'PHASE')}
  ${label(596, '180\u00b0')}
  <path fill-rule="evenodd" d="M916 239 L948.5 295 H918.2 V280.8 A12 12 0 1 0 913.8 280.8 V295 H883.5 Z"/>
  ${label(1231, 'MUTE')}
  ${arcLabel(1303, 268, 24, 'MUTE')}
  ${label(1391, 'DE-EMPH')}${label(1479, 'LOCK')}
  <rect x="1549.5" y="247.5" width="35" height="13" rx="2.5"/>
  <text x="1567" y="257.6" text-anchor="middle" class="s" style="fill:#000;font-size:11px">HDCD</text>
  ${arcLabel(1650, 268, 24, 'ON')}
  <path d="M1661.8 248 L1665.6 242.4 L1670 250.4 Z"/>
  ${arcLabel(1650, 268, 33, 'OFF', true)}
  <rect x="-3.6" y="-3.6" width="7.2" height="7.2" transform="translate(1666.5 297) rotate(-25)"/>
  ${processor}
</g></svg>`;

const html = `<style>
@font-face{font-family:Cabin;src:url(data:font/ttf;base64,${font});font-weight:400 700;font-stretch:75% 100%}
body{margin:0;background:#000}svg{display:block}
.s{font:700 10.6px Cabin}
.arc{letter-spacing:.5px}
.p{font:600 17px Cabin}
</style>${svg}`;

(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: W, height: H }, deviceScaleFactor: SCALE });
  await page.setContent(html);
  await page.evaluate(() => document.fonts.ready);
  await page.screenshot({ path: out });
  await browser.close();
})();
