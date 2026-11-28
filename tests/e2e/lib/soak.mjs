// A long play session in one page (call:soak): walking in a square, chatting and clicking on the map, with a sample
// every minute of what could build up: frame times on the page (requestAnimationFrame deltas, p50/p99/max), the
// frames the game presented, the JS heap, the wasm memory, DOM nodes, event listeners, canvases and the page's own
// logs. A rising row (heap, wasm memory, nodes, listeners) is the leak the soak is there to catch.
//
// assertSteady(rows) is the check: after a warm-up minute, nothing may keep growing.

import { keySchedule, playKeys, typeSchedule } from './keys.mjs';
import { gamePosition } from './session.mjs';

const WALK = ['ArrowRight', 'ArrowDown', 'ArrowLeft', 'ArrowUp'];
const TYPING = { holdMs: 60, gapMs: 40 };

async function act(page, canvas, step) {
  if (step % 10 === 9) {
    await playKeys(page, typeSchedule(`soak ${step}`, TYPING));
    await playKeys(page, keySchedule('Enter', 60));
    await page.waitForTimeout(500);
  } else if (step % 10 === 4) {
    await canvas.click({ position: await gamePosition(canvas, 300 + (step % 7) * 8, 180 + (step % 5) * 8) });
    await page.waitForTimeout(800);
  } else {
    await playKeys(page, keySchedule(WALK[step % 4], 600));
    await page.waitForTimeout(400);
  }
}

export async function soak(page, { minutes, log = console.log }) {
  const cdp = await page.context().newCDPSession(page);
  await cdp.send('Performance.enable');
  await page.evaluate(() => {
    const state = { deltas: [], last: 0 };
    window.veritySoak = state;
    const tick = (now) => {
      if (state.last) state.deltas.push(now - state.last);
      state.last = now;
      requestAnimationFrame(tick);
    };
    requestAnimationFrame(tick);
  });
  const canvas = page.locator('#canvas');
  const rows = [];
  const started = Date.now();
  let presented = await page.evaluate(() => window.verityPresentStats?.presented ?? 0);
  let step = 0;
  for (let minute = 1; minute <= minutes; minute += 1) {
    const end = started + minute * 60_000;
    while (Date.now() < end - 3000) {
      await act(page, canvas, step);
      step += 1;
    }
    await page.waitForTimeout(Math.max(0, end - Date.now()));
    // Garbage first: the heap and listener counts are then what is still alive, not what the collector has yet to
    // reach (a listener count otherwise climbs between collections and drops at one).
    await cdp.send('HeapProfiler.collectGarbage');
    const sample = await page.evaluate(() => {
      const deltas = window.veritySoak.deltas.splice(0).sort((a, b) => a - b);
      const at = (fraction) => (deltas.length
        ? deltas[Math.min(deltas.length - 1, Math.floor(fraction * deltas.length))] : 0);
      const memory = typeof wasmMemory !== 'undefined' ? wasmMemory : Module.wasmMemory;
      return {
        rafFrames: deltas.length, p50: at(0.5), p99: at(0.99), max: deltas.at(-1) ?? 0,
        heap: performance.memory ? performance.memory.usedJSHeapSize : 0,
        wasm: memory ? memory.buffer.byteLength : (Module.HEAPU8 ? Module.HEAPU8.length : 0),
        presented: window.verityPresentStats?.presented ?? 0,
        canvases: document.querySelectorAll('canvas').length,
        logs: (window.verityAskedLog?.length ?? 0) + (window.verityAssetLog?.length ?? 0)
          + (Module.verityPointerLog?.length ?? 0) + (window.verityTouchLog?.length ?? 0),
      };
    });
    const { metrics } = await cdp.send('Performance.getMetrics');
    const metric = Object.fromEntries(metrics.map((entry) => [entry.name, entry.value]));
    const row = {
      minute, ...sample, gameFrames: sample.presented - presented,
      nodes: metric.Nodes, listeners: metric.JSEventListeners, documents: metric.Documents,
      layouts: metric.LayoutCount, recalcs: metric.RecalcStyleCount,
    };
    presented = sample.presented;
    rows.push(row);
    log(`soak minute ${minute}: raf ${row.rafFrames} p50 ${row.p50.toFixed(1)} p99 ${row.p99.toFixed(1)} max `
      + `${row.max.toFixed(0)} ms; game frames ${row.gameFrames}; heap ${(row.heap / 1e6).toFixed(1)} MB; wasm `
      + `${(row.wasm / 1e6).toFixed(1)} MB; nodes ${row.nodes}; listeners ${row.listeners}; canvases ${row.canvases}; `
      + `logs ${row.logs}; layouts ${row.layouts}`);
  }
  await cdp.detach();
  return rows;
}

// Nothing keeps growing after the first minute: the heap within 8 MB of its lowest after warm-up, the wasm memory,
// DOM nodes, listeners and canvases flat. Frame times and the test build's own logs are reported, not asserted: the
// logs are test hooks (the play build has none), and frame times follow the machine's load more than the page's.
export function assertSteady(rows) {
  const failures = [];
  if (rows.length < 3) return ['soak: fewer than 3 minutes'];
  const settled = rows.slice(1);
  const first = settled[0];
  const last = settled.at(-1);
  const lowestHeap = Math.min(...settled.map((row) => row.heap));
  if (last.heap - lowestHeap > 8e6) failures.push(`heap grew ${((last.heap - lowestHeap) / 1e6).toFixed(1)} MB`);
  if (last.wasm > first.wasm) failures.push(`wasm memory grew ${first.wasm} -> ${last.wasm}`);
  if (last.nodes > first.nodes + 20) failures.push(`DOM nodes grew ${first.nodes} -> ${last.nodes}`);
  if (last.listeners > first.listeners + 20) failures.push(`listeners grew ${first.listeners} -> ${last.listeners}`);
  if (last.canvases !== first.canvases) failures.push(`canvases ${first.canvases} -> ${last.canvases}`);
  return failures;
}
