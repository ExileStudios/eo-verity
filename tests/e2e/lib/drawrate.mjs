// The drawing rate (call:draw-rate, in game; docs/client/ADAPTATIONS.md A014): the settings gear's item switches
// between Classic and Modern, the choice is kept in the page's localStorage, and while the character walks Classic
// shows the original's rate (a new picture on every animation pass, about 8 a second) and Modern several times more.
// Each rate's count goes to NAME-drawrate.json; the check ends on Classic.
import { writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { keySchedule, playKeys } from './keys.mjs';

const WALK_MS = 2_400;
const CLASSIC_MOST = 12; // the original: 1000 / 120 = 8.3 pictures a second
const MODERN_TIMES = 2; // Modern shows at least this many times Classic's pictures

async function choose(page, rate) {
  const gear = page.locator('#overlay button[aria-label="Settings"]');
  const item = page.locator('#overlay button', { hasText: 'Drawing:' });
  if (!(await item.isVisible())) await gear.click();
  for (let tries = 0; tries < 2; tries++) {
    if ((await page.evaluate(() => Module.verityDrawRate)) === rate) break;
    await item.click();
  }
  const now = await page.evaluate(() => {
    let kept = null;
    try {
      kept = localStorage.getItem('verity-draw-rate');
    } catch {
      kept = 'unavailable';
    }
    return { rate: Module.verityDrawRate, kept };
  });
  // A fresh page keeps nothing until the item is first pressed, and draws at the site's default meanwhile.
  const siteDefault = await page.evaluate(async () => (await window.veritySite).drawing.default);
  const kept = now.kept === rate || (now.kept === null && rate === siteDefault);
  if (now.rate !== rate || !kept) throw new Error(`draw-rate: chose ${rate}, page has ${JSON.stringify(now)}`);
  await gear.click(); // closed again: the bar keeps clear of the game
}

// Pictures shown per second while the character walks down and back up.
async function walkRate(page) {
  const changed = () => page.evaluate(() => (Module.verityFrame && Module.verityFrame.changed) || 0);
  const before = await changed();
  const started = Date.now();
  await playKeys(page, keySchedule('ArrowDown', WALK_MS / 2));
  await playKeys(page, keySchedule('ArrowUp', WALK_MS / 2));
  const seconds = (Date.now() - started) / 1000;
  return (await changed() - before) / seconds;
}

export function drawRateHooks(outDir, name) {
  return {
    async 'draw-rate'(page) {
      await choose(page, 'classic');
      await page.waitForTimeout(500);
      const classic = await walkRate(page);
      await choose(page, 'modern');
      await page.waitForTimeout(500);
      const modern = await walkRate(page);
      await choose(page, 'classic');
      const result = { classic, modern };
      writeFileSync(join(outDir, `${name}-drawrate.json`), JSON.stringify(result, null, 1));
      console.log(`draw-rate: walking, Classic ${classic.toFixed(1)} and Modern ${modern.toFixed(1)} pictures a second`);
      if (!(classic > 0 && classic <= CLASSIC_MOST)) throw new Error(`draw-rate: Classic shows ${classic.toFixed(1)}/s`);
      if (!(modern >= MODERN_TIMES * classic)) throw new Error(`draw-rate: Modern shows only ${modern.toFixed(1)}/s`);
    },
  };
}
