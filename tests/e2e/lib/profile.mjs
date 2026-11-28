// Where the main thread's time goes (call:profile): Chrome's sampling profiler over a stretch of play (standing still
// in game by default: the idle cost between ticks), then the functions by self time. A build linked with
// --profiling-funcs names its wasm functions; without it they show as wasm-function[N].
//
// Also the busy share over the same stretch (TaskDuration over the wall time) and, when the build reports it
// (Module.verityTiming), the timer ticks and frames per second.

import { keySchedule, playKeys } from './keys.mjs';

const WALK = ['ArrowRight', 'ArrowDown', 'ArrowLeft', 'ArrowUp'];

export async function profile(page, { seconds = 15, walk = false, top = 12, log = console.log }) {
  const cdp = await page.context().newCDPSession(page);
  await cdp.send('Performance.enable');
  await cdp.send('Profiler.enable');
  await cdp.send('Profiler.setSamplingInterval', { interval: 200 });
  const busy = async () => {
    const { metrics } = await cdp.send('Performance.getMetrics');
    return metrics.find((m) => m.name === 'TaskDuration')?.value ?? 0;
  };
  const timing = () => page.evaluate(() => ({ ...(window.Module?.verityTiming ?? {}) }));
  const busyBefore = await busy();
  const timingBefore = await timing();
  await cdp.send('Profiler.start');
  const started = Date.now();
  let step = 0;
  while (Date.now() - started < seconds * 1000) {
    if (walk) {
      await playKeys(page, keySchedule(WALK[step % 4], 600));
      step += 1;
    }
    await page.waitForTimeout(walk ? 200 : 1000);
  }
  const { profile: result } = await cdp.send('Profiler.stop');
  const wall = (Date.now() - started) / 1000;
  const busyShare = (await busy() - busyBefore) / wall;
  const timingAfter = await timing();

  // Self time per function: each sample is charged to the node it landed on.
  const byId = new Map(result.nodes.map((node) => [node.id, node]));
  const selfUs = new Map();
  const deltas = result.timeDeltas;
  for (let i = 0; i < result.samples.length; i += 1) {
    const node = byId.get(result.samples[i]);
    const frame = node.callFrame;
    const name = frame.functionName || `(${frame.url ? frame.url.split('/').pop() : 'anonymous'})`;
    const where = frame.url ? ` ${frame.url.split('/').pop()}:${frame.lineNumber + 1}` : '';
    const key = `${name}${name.startsWith('(') ? '' : where}`;
    if (key === '(idle)') continue; // the thread waiting: not a cost
    selfUs.set(key, (selfUs.get(key) ?? 0) + (deltas[i + 1] ?? 0));
  }
  const totalUs = [...selfUs.values()].reduce((a, b) => a + b, 0);
  const rows = [...selfUs.entries()].sort((a, b) => b[1] - a[1]).slice(0, top)
    .map(([name, us]) => ({ name, msPerSecond: Number((us / 1000 / wall).toFixed(2)),
      share: Number((us / totalUs).toFixed(3)) }));
  const rate = (key) => (timingAfter[key] !== undefined && timingBefore[key] !== undefined
    ? Number(((timingAfter[key] - timingBefore[key]) / wall).toFixed(2)) : null);
  const summary = { seconds: Number(wall.toFixed(1)), walk, busy: Number(busyShare.toFixed(3)),
    ticksPerSecond: rate('ticks'), framesPerSecond: rate('presents'), passesPerSecond: rate('passes'), rows };
  log(`profile ${walk ? 'walking' : 'standing'} ${summary.seconds} s: busy ${summary.busy}; ticks/s `
    + `${summary.ticksPerSecond} frames/s ${summary.framesPerSecond} passes/s ${summary.passesPerSecond}`);
  for (const row of rows) {
    log(`  ${row.msPerSecond.toFixed(2).padStart(7)} ms/s ${(row.share * 100).toFixed(1).padStart(5)}% ${row.name}`);
  }
  return summary;
}
