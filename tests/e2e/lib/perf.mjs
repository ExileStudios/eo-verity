// Frame pacing and cost under a slowed processor (call:perf): for each CPU throttle rate (Chrome's emulation: 4 means
// the page's main thread runs four times slower), walk in a square for a while and measure
//   - the page's animation frame intervals (p50, p95, p99, max) and the late ones (over 1.5 times the median: a
//     display refresh missed, the frame before shown twice);
//   - the frames the game made and the frames the page put on screen, per second;
//   - the main thread's busy share (Chrome's TaskDuration over the wall time) and its script share.
// It reads only what every build has (the page's stats when the build has its test hooks), so a build from before a
// change and one after it measure the same way.

import { keySchedule, playKeys } from './keys.mjs';

const WALK = ['ArrowRight', 'ArrowDown', 'ArrowLeft', 'ArrowUp'];

function quantiles(values) {
  const sorted = [...values].sort((a, b) => a - b);
  const at = (q) => (sorted.length ? sorted[Math.min(sorted.length - 1, Math.floor(q * sorted.length))] : 0);
  const p50 = at(0.5);
  return { count: sorted.length, p50, p95: at(0.95), p99: at(0.99), max: sorted.at(-1) ?? 0,
    late: sorted.filter((ms) => ms > p50 * 1.5).length };
}

const counters = () => ({
  made: window.Module?.verityFrame?.serial ?? window.verityPresentStats?.presented ?? 0,
  shown: window.verityPresentStats?.presented ?? 0,
  uploads: window.verityPresentStats?.uploads ?? null,
  convertMs: window.verityPresentStats?.convertMs ?? null,
  uploadMs: window.verityPresentStats?.uploadMs ?? window.verityPresentStats?.drawMs ?? 0,
  backdropMs: window.verityPresentStats?.backdropMs ?? 0,
});

export async function perf(page, { seconds = 20, rates = [1, 4, 6], log = console.log }) {
  const cdp = await page.context().newCDPSession(page);
  await cdp.send('Performance.enable');
  const metric = async () => {
    const { metrics } = await cdp.send('Performance.getMetrics');
    const value = (name) => metrics.find((m) => m.name === name)?.value ?? 0;
    return { task: value('TaskDuration'), script: value('ScriptDuration') };
  };
  await page.evaluate(() => {
    const state = { deltas: [], last: 0 };
    window.verityPerf = state;
    const tick = (now) => {
      if (state.last) state.deltas.push(now - state.last);
      state.last = now;
      requestAnimationFrame(tick);
    };
    requestAnimationFrame(tick);
  });
  const rows = [];
  for (const rate of rates) {
    await cdp.send('Emulation.setCPUThrottlingRate', { rate });
    await page.waitForTimeout(2000); // settle at the new rate
    await page.evaluate(() => { window.verityPerf.deltas = []; });
    const before = await page.evaluate(counters);
    const busyBefore = await metric();
    const started = Date.now();
    let step = 0;
    while (Date.now() - started < seconds * 1000) {
      await playKeys(page, keySchedule(WALK[step % 4], 600));
      await page.waitForTimeout(200);
      step += 1;
    }
    const wall = (Date.now() - started) / 1000;
    const busyAfter = await metric();
    const after = await page.evaluate(counters);
    const deltas = await page.evaluate(() => window.verityPerf.deltas);
    const shown = after.shown - before.shown;
    const row = {
      rate,
      seconds: Number(wall.toFixed(1)),
      raf: Object.fromEntries(Object.entries(quantiles(deltas)).map(([k, v]) => [k, Number(v.toFixed(2))])),
      madePerSecond: Number(((after.made - before.made) / wall).toFixed(1)),
      shownPerSecond: Number((shown / wall).toFixed(1)),
      busy: Number(((busyAfter.task - busyBefore.task) / wall).toFixed(3)),
      script: Number(((busyAfter.script - busyBefore.script) / wall).toFixed(3)),
      uploadMsPerFrame: Number(((after.uploadMs - before.uploadMs) / Math.max(1, after.uploads === null ? shown
        : after.uploads - before.uploads)).toFixed(3)),
      convertMsPerFrame: after.convertMs === null ? null
        : Number(((after.convertMs - before.convertMs) / Math.max(1, shown)).toFixed(3)),
      backdropMsPerSecond: Number(((after.backdropMs - before.backdropMs) / wall).toFixed(3)),
    };
    rows.push(row);
    log(`perf x${rate}: raf p50 ${row.raf.p50} p95 ${row.raf.p95} p99 ${row.raf.p99} max ${row.raf.max} `
      + `late ${row.raf.late}/${row.raf.count}; game ${row.madePerSecond}/s shown ${row.shownPerSecond}/s; `
      + `busy ${row.busy} script ${row.script}; upload ${row.uploadMsPerFrame} ms/frame`
      + `${row.convertMsPerFrame === null ? '' : ` convert ${row.convertMsPerFrame} ms/frame`}; `
      + `backdrop ${row.backdropMsPerSecond} ms/s`);
  }
  await cdp.send('Emulation.setCPUThrottlingRate', { rate: 1 });
  return rows;
}
