// The music check (call:music in a steps file): the synthesizer's bank has arrived and the music adds sound to the
// mix. Reads Module.verityMusic (test builds, platform/src/legacy/DirectMusic.cpp ShowMusic): bank 'none' | 'coming'
// | 'here' | 'failed', and the loudest sample the synthesizer added to the mix since the previous check (its peak
// is reset here, so each check hears music of its own). Each check is written to NAME-music.json.
import { writeFileSync } from 'node:fs';
import { join } from 'node:path';

const BANK_TIMEOUT_MS = 60_000;
const LISTEN_MS = 3_000;
const AUDIBLE_PEAK = 0.01; // -40 dBFS: music, not rounding noise

export function musicHooks(outDir, name) {
  const checks = [];
  return {
    async music(page) {
      const started = Date.now();
      let state = null;
      while (Date.now() - started < BANK_TIMEOUT_MS) {
        state = await page.evaluate(() => (window.Module && Module.verityMusic ? { ...Module.verityMusic } : null));
        if (state && state.bank !== 'coming') break;
        await page.waitForTimeout(250);
      }
      if (!state || state.bank !== 'here') {
        throw new Error(`music: the bank is ${state ? state.bank : 'not asked for'} after ${Date.now() - started} ms`);
      }
      await page.evaluate(() => { Module.verityMusic.peak = 0; Module.verityMusic.peaks = 0; });
      await page.waitForTimeout(LISTEN_MS);
      const heard = await page.evaluate(() => ({ ...Module.verityMusic }));
      const check = { at: checks.length, bankMs: Date.now() - started - LISTEN_MS, peak: heard.peak,
        reports: heard.peaks, playing: heard.playing };
      checks.push(check);
      writeFileSync(join(outDir, `${name}-music.json`), JSON.stringify(checks, null, 1));
      console.log(`music: bank here, peak ${heard.peak.toFixed(3)} over ${LISTEN_MS} ms (${heard.peaks} reports), `
        + `playing ${heard.playing}`);
      if (!(heard.peak >= AUDIBLE_PEAK)) throw new Error(`music: silent (peak ${heard.peak})`);
    },
  };
}
