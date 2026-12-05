// Modern drawing's smoothness while walking (call:jitter, a 0.3.29K test-hook build in game; ADAPTATIONS.md A014,
// BACKLOG 1.3.1 item 16). The build records what each draw put on the screen (client/test_hooks/DrawTrace.cpp,
// Module.verityDrawTrace: the view's drawn scroll offset, the own character's place, where the corner radar and the
// full-map overlay draw a fixed tile); this records the time each frame reached the screen (the page's animation
// frame that first shows its serial, verity-present.js). It walks the four ways, L-turns and long runs, with the
// browser's key repeat (a held key's keydown again every 33 ms after 500 ms, as Windows sends) and without it, with the
// page idle and again with the page's main thread held in bursts (LOAD_PATTERN), and measures for each run (analyze):
//   - sideways: frames, the own character walking, where the view is off its step's slant. A step moves the view 32
//     px across and 16 down, so every place on its way has x twice y from the tile it left: x + 2y (a step up or down)
//     or x - 2y (left or right) stays a whole number of steps (64 px) from rest. Off it, the map shakes side to side
//     while the walk goes straight (1.3.1-dev rounded x and y each by itself: 1 px either side of the line, most
//     frames). Also
//     overlaySideways and radarSideways: the full-map overlay (14 px a tile across) and the radar (4) off theirs;
//     worstSidewaysPx (and worstSidewaysScreenPx: times the page's device pixels a game pixel) is the furthest, across;
//   - stalls: a frame shown mid-walk with the view where it has stood for a refresh longer than the walk's least move
//     asks (QUANTUM_MS: a quarter pass, 2 px across and 1 down, the least move on the slant), so a refresh shorter than
//     that may show the frame before again (paused, not a stall, when it or the frame before shows the own character
//     standing: the game itself stood still);
//   - reversals: a frame whose view moved against the walk;
//   - uneven: a frame whose view step is more than a least move (2 px across, 1 down) from the step the time since the
//     frame before asks (the walk's 8 px across and 4 down per 120 ms pass);
//   - player: frames where the own character moved on the screen (it must stay put while the view glides);
//   - radar and overlay: frames where either is more than 1 px from its share of the view's movement (an eighth;
//     7/16), or moved against the walk;
//   - overlayOwn and radarFrame: frames where the own character's mark on the full-map overlay, or the radar's frame,
//     moved on the screen (both stay put while the view glides, as the own character does).
// Stalls and evenness are judged while the own character walks in both frames and the browser's refreshes around the
// frame were regular (`irregular` counts the others: headless Firefox's refresh clock runs late and catches up on a
// busy machine); L-turns are not reversals. `steps` counts the frames by their view step (across,down, in px). Then
// Classic walks the long runs once, judged only for where it draws (sideways, player). Runs in Chrome or, with
// VERITY_BROWSER_ENGINE=firefox, in Firefox, at the session's device pixel ratio (client.mjs --device-scale-factor).
// The numbers go to NAME-jitter.json; --jitter-assert fails the run when any count above is not 0.
import { writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { playKeys } from './keys.mjs';

// The walk's speed: 8 px across and 4 down per 120 ms animation pass (MapController::Animate).
const SPEED = [8 / 120, 4 / 120];
// The walk's least move on its slant (whole pixels, x twice y): a quarter of a pass, 2 px across and 1 down, 30 ms of
// the walk (client/adapt/DrawRate.cpp, VerityStepBetween).
const QUANTUM = [2, 1];
const QUANTUM_MS = 30;
// A tile's width on the screen: the view's, the full-map overlay's and the radar's.
const TILE_ACROSS = { view: 32, overlay: 14, radar: 4 };
const REPEAT_DELAY_MS = 500;
const REPEAT_MS = 33;
// The page's main thread held for these many ms, one burst every BURST_EVERY_MS: a busy machine's long tasks.
const LOAD_PATTERN = [12, 30, 8, 45, 20, 16];
const BURST_EVERY_MS = 70;
// A refresh interval further than this from the run's median is the browser's clock, not the drawing (analyzeSegment).
const IRREGULAR_MS = 2;
// A browser clock whose every step is a multiple of this or more is coarse (coarseTimeline).
const COARSE_STEP_MS = 8;

const KEYS = {
  ArrowLeft: ['ArrowLeft', 37], ArrowUp: ['ArrowUp', 38], ArrowRight: ['ArrowRight', 39],
  ArrowDown: ['ArrowDown', 40],
};

// One run: keys held one after another (each [name, ms]), the next pressed as the one before is let go.
function holdSchedule(holds, repeat) {
  const events = [];
  let at = 0;
  for (const [name, ms] of holds) {
    const [code, keyCode] = KEYS[name];
    events.push({ at, type: 'keydown', code, key: code, keyCode });
    if (repeat) {
      for (let t = at + REPEAT_DELAY_MS; t < at + ms; t += REPEAT_MS) {
        events.push({ at: t, type: 'keydown', code, key: code, keyCode, repeat: true });
      }
    }
    events.push({ at: at + ms, type: 'keyup', code, key: code, keyCode });
    at += ms;
  }
  return events;
}

// Out and back, so the character ends where it started: each way, two L-turns, then a long run each way.
const STEP_MS = 480;
const RUNS = [
  ['right', [['ArrowRight', 4 * STEP_MS]]],
  ['left', [['ArrowLeft', 4 * STEP_MS]]],
  ['down', [['ArrowDown', 4 * STEP_MS]]],
  ['up', [['ArrowUp', 4 * STEP_MS]]],
  ['turn-right-down', [['ArrowRight', 2 * STEP_MS], ['ArrowDown', 2 * STEP_MS]]],
  ['turn-left-up', [['ArrowLeft', 2 * STEP_MS], ['ArrowUp', 2 * STEP_MS]]],
  ['long-right', [['ArrowRight', 7 * STEP_MS]]],
  ['long-left', [['ArrowLeft', 7 * STEP_MS]]],
  ['long-up', [['ArrowUp', 7 * STEP_MS]]],
  ['long-down', [['ArrowDown', 7 * STEP_MS]]],
];
// Classic: the long runs once, for where it draws.
const CLASSIC_RUNS = RUNS.filter(([run]) => run.startsWith('long-'));

function startRecording() {
  Module.verityDrawTrace = [];
  const shown = [];
  window.verityShownTrace = shown;
  let last = -1;
  let refresh = 0; // the page's refreshes counted: a timeline when its clock is coarse (shownFrames)
  const tick = (now) => {
    if (window.verityShownTrace !== shown) return;
    refresh += 1;
    const serial = Module.verityShownSerial ?? -1;
    if (serial !== last) {
      shown.push({ t: now, serial, n: refresh });
      last = serial;
    }
    requestAnimationFrame(tick);
  };
  requestAnimationFrame(tick);
}

function stopRecording() {
  const result = { draws: Module.verityDrawTrace || [], shown: window.verityShownTrace || [] };
  window.verityShownTrace = null;
  Module.verityDrawTrace = null;
  return result;
}

function startLoad({ pattern, every }) {
  let k = 0;
  window.verityLoad = setInterval(() => {
    const end = performance.now() + pattern[k++ % pattern.length];
    while (performance.now() < end) {
      // the page's main thread held
    }
  }, every);
}

function stopLoad() {
  clearInterval(window.verityLoad);
}

// The frames as shown: each serial's last draw, at the time its frame first reached the screen. A browser whose clock
// is coarse (Firefox's privacy.resistFingerprinting: its animation frames' times in steps of 16.67 ms or more) gives no
// refresh's time: the frames are then timed by the refreshes counted (coarseTimeline).
export function shownFrames({ draws, shown }) {
  const lastDraw = new Map();
  for (const draw of draws) lastDraw.set(draw.serial, draw);
  const frames = [];
  const times = coarseTimeline(shown);
  shown.forEach(({ t, serial, n }, k) => {
    const draw = lastDraw.get(serial);
    if (draw) frames.push({ ...draw, shownAt: times ? times[k] : t, clockAt: t, refresh: n });
  });
  return frames;
}

// The shown refreshes' times when the clock is coarse: `n` refreshes counted at the run's mean refresh; null when the
// clock is fine. Coarse: every step between two refreshes' times is a whole number of one step of COARSE_STEP_MS or
// more (a fine clock has steps of a fraction of a refresh, and late refreshes off any grid).
export function coarseTimeline(shown) {
  if (shown.length < 3 || shown.some((s) => typeof s.n !== 'number')) return null;
  const steps = shown.slice(1).map((s, k) => s.t - shown[k].t).filter((d) => d > 0.5);
  if (!steps.length) return null;
  const step = Math.min(...steps);
  if (step < COARSE_STEP_MS || steps.some((d) => Math.abs(d / step - Math.round(d / step)) * step > 0.25)) return null;
  const first = shown[0];
  const last = shown.at(-1);
  const refreshMs = (last.t - first.t) / (last.n - first.n);
  return shown.map((s) => first.t + (s.n - first.n) * refreshMs);
}

const sub = (a, b) => [a[0] - b[0], a[1] - b[1]];

// How far, across (px), a place [x, y] of a map drawn `across` px a tile across and half that down lies off a step's
// slant: a step from rest moves it (±across, ±across / 2), so on a step's way x + 2y (a step up or down) or x - 2y
// (left or right) stays a whole number of steps (2 * across) from rest; the nearer of the two is the step's own.
// 0 on the slant (and at rest); 1 when x is a pixel off twice y.
export function slantOff([x, y], across) {
  const period = 2 * across;
  const off = (v) => {
    const r = ((v % period) + period) % period;
    return Math.min(r, period - r);
  };
  return Math.min(off(x + 2 * y), off(x - 2 * y));
}

// The counts for one run's frames (shownFrames), over the frames from the view's first move to its last.
export function analyze(frames, { tolerance = 1 } = {}) {
  const result = { frames: frames.length, moving: 0, sideways: 0, overlaySideways: 0, radarSideways: 0,
    worstSidewaysPx: 0, stalls: 0, reversals: 0, uneven: 0, worstStepPx: 0, player: 0, radar: 0, overlay: 0,
    overlayOwn: 0, radarFrame: 0, jumps: 0, paused: 0, irregular: 0, stallMs: [], steps: {} };
  // A jump of the view or the own character of more than a tile in one frame, or of the radar's contents by more than
  // its tile, is a warp (a door): the walk on each side of it is measured on its own.
  const far = (a, b, key, limit) => sub(a[key], b[key]).some((d) => Math.abs(d) > limit);
  let from = 0;
  for (let i = 1; i <= frames.length; i++) {
    const jump = i < frames.length && (far(frames[i], frames[i - 1], 'view', 32)
      || far(frames[i], frames[i - 1], 'player', 32) || far(frames[i], frames[i - 1], 'radar', 4));
    if (i < frames.length && !jump) continue;
    if (jump) result.jumps += 1;
    analyzeSegment(frames.slice(from, i), tolerance, result);
    from = i;
  }
  return result;
}

function analyzeSegment(frames, tolerance, result) {
  const moves = [];
  for (let i = 1; i < frames.length; i++) {
    const d = sub(frames[i].view, frames[i - 1].view);
    if (d[0] || d[1]) moves.push(i);
  }
  if (moves.length < 3) return;
  // The first move comes after a still picture the page did not present again: measured from the frame after it.
  const first = moves[0] + 1;
  const last = moves.at(-1);
  result.moving += last - first + 1;
  // The browser's refresh: the median time between two frames shown. A frame stands for the time of the refresh
  // before the one that shows it (VerityFrameMs), so its step is the walk over the interval before, shown over this
  // one: even only when both are a refresh long. Headless Firefox's refresh clock is a software timer that runs late
  // and catches up on a busy machine (intervals of 30 ms then 4 ms); a frame after such an interval is counted as
  // `irregular`, not judged for stalls and evenness (where it is drawn does not depend on the time: still judged).
  const intervals = frames.slice(1).map((f, k) => f.shownAt - frames[k].shownAt).sort((x, y) => x - y);
  const refresh = intervals[Math.floor(intervals.length / 2)];
  const regular = (k) => k >= 1 && Math.abs(frames[k].shownAt - frames[k - 1].shownAt - refresh) <= IRREGULAR_MS;
  let movedAt = frames[first - 1].shownAt; // when the view last moved (or the game last stood)
  for (let i = first; i <= last; i++) {
    const a = frames[i - 1];
    const b = frames[i];
    const dt = b.shownAt - a.shownAt;
    const dv = sub(b.view, a.view);
    const timed = regular(i) && regular(i - 1);
    if (!timed) result.irregular += 1;
    // Where it is drawn while the own character walks, whatever the time: the view, the overlay and the radar each on
    // their step's slant. Standing, the view may glide off it: the game's own scroll to a place the server put the
    // character (MapController::Animate moves each axis by itself), in Classic as in Modern.
    for (const [key, count] of [['view', 'sideways'], ['overlay', 'overlaySideways'], ['radar', 'radarSideways']]) {
      if (!b[key] || b.walking === false) continue;
      const off = slantOff(b[key], TILE_ACROSS[key]);
      if (off > 0) result[count] += 1;
      if (key === 'view') result.worstSidewaysPx = Math.max(result.worstSidewaysPx, off);
    }
    const step = `${Math.abs(dv[0])},${Math.abs(dv[1])}`;
    result.steps[step] = (result.steps[step] ?? 0) + 1;
    // The direction of this frame's motion: the signs of the view's step over the frames around it.
    const around = sub(frames[Math.min(last, i + 3)].view, frames[Math.max(first - 1, i - 4)].view);
    const sign = around.map(Math.sign);
    // An L-turn (the frames before going one way on an axis, the frames after the other, as a turn from right to down
    // does across): that axis's step at the turn is the walk's own, judged neither as a reversal nor for evenness.
    const before = sub(a.view, frames[Math.max(first - 1, i - 4)].view).map(Math.sign);
    const after = sub(frames[Math.min(last, i + 3)].view, b.view).map(Math.sign);
    const turn = [0, 1].map((axis) => before[axis] && after[axis] && before[axis] !== after[axis]);
    // The frame or the one before shows the own character standing (blocked at a door, or turning between two key
    // holds; a continuous walk keeps it walking from step to step): the game stood still, not the drawing. A step from
    // standing is drawn at its start until the time of the pass that began it.
    if (!dv[0] && !dv[1] && (a.walking === false || b.walking === false)) {
      result.paused += 1;
      movedAt = b.shownAt;
      continue;
    }
    // A walk's first or last frame (the own character standing in one of the two) is the game starting or stopping:
    // judged for where things are drawn, not for evenness.
    const walking = a.walking !== false && b.walking !== false;
    const judged = timed && walking;
    // The view moves a least move (QUANTUM) at a time, every QUANTUM_MS of the walk: a refresh shorter than that may
    // show the same place again, and a place it shows a whole refresh past that is a stall (a frame stands for its
    // refresh to within the draw's own timing, so a least move due just after a refresh shows one refresh later).
    if (!dv[0] && !dv[1] && judged && b.shownAt - movedAt > QUANTUM_MS + refresh + IRREGULAR_MS) {
      result.stalls += 1;
      result.stallMs.push(Math.round(b.shownAt - movedAt));
    }
    if (dv[0] || dv[1]) movedAt = b.shownAt;
    if (dv.some((d, axis) => d && sign[axis] && Math.sign(d) !== sign[axis] && !turn[axis])) result.reversals += 1;
    // The step the time asks: the time shown since the frame before, or, the frame standing for the refresh before the
    // one that shows it, the clock's time between those two refreshes. On a coarse clock the times shown are counted
    // refreshes (coarseTimeline) even where the browser skipped one, which the clock still tells.
    const spans = [dt];
    if (i >= 2 && a.clockAt !== undefined && frames[i - 2].clockAt !== undefined) {
      spans.push(a.clockAt - frames[i - 2].clockAt);
    }
    for (let axis = 0; axis < 2 && judged; axis++) {
      if (turn[axis]) continue;
      const off = Math.min(...spans.map((span) => Math.abs(dv[axis] - sign[axis] * SPEED[axis] * span)));
      result.worstStepPx = Math.max(result.worstStepPx, Math.round(off * 10) / 10);
      if (sign[axis] && off > tolerance * QUANTUM[axis]) {
        result.uneven += 1;
        break;
      }
    }
    // The own character stays put on the screen while it walks and the view glides (a frame whose view stood still is a
    // stall). Standing, it is drawn on its tile, which the view's scroll moves on the screen as in Classic: the server
    // putting it back mid-walk (a step it refused) leaves the view finishing its scroll under it.
    if ((dv[0] || dv[1]) && walking && sub(b.player, a.player).some((d) => d)) result.player += 1;
    // So does its mark on the full-map overlay; the radar's frame stays put always (older traces have neither).
    const still = (key) => !b[key] || !a[key] || !sub(b[key], a[key]).some((d) => d);
    if ((dv[0] || dv[1]) && walking && !still('overlayOwn')) result.overlayOwn += 1;
    if ((dv[0] || dv[1]) && !still('radarFrame')) result.radarFrame += 1;
    // The radar's and the overlay's shares of the view's place: the trace draws a fixed map tile on each, which at rest
    // lies at an eighth (7/16) of the view's scroll offset (DrawTrace.cpp), and the slide (shift) that keeps them
    // gliding with the view is the same share of the view's way from rest. Their down share is rounded by itself and
    // their across share is twice that (DrawRate.cpp SlantShare): down within half a pixel of the exact share of the
    // view's y, across within 1 px of its x.
    const dr = sub(b.radar, a.radar);
    const dov = sub(b.overlay, a.overlay);
    // Standing (put back by the server, or at a walk's end), the own character's tile is the minimaps' rest, which
    // they keep while the view finishes its scroll: their shares are judged while it walks.
    const against = (d, axis) => d && sign[axis] && Math.sign(d) !== sign[axis] && !turn[axis];
    if (walking && [0, 1].some((axis) => Math.abs(b.radar[axis] - b.view[axis] / 8) > tolerance
      || against(dr[axis], axis))) result.radar += 1;
    if (walking && [0, 1].some((axis) => Math.abs(b.overlay[axis] - b.view[axis] * 7 / 16) > tolerance
      || against(dov[axis], axis))) result.overlay += 1;
  }
}

const tenth = (ms) => Math.round(ms * 10) / 10;

async function walk(page, label, holds, repeat, results, raw, draws) {
  await page.evaluate(startRecording);
  await page.waitForTimeout(200);
  await playKeys(page, holdSchedule(holds, repeat));
  await page.waitForTimeout(700); // the last step ends
  const trace = await page.evaluate(stopRecording);
  const frames = shownFrames(trace);
  const counts = analyze(frames);
  results.push({ run: label, ...counts });
  // Each frame shown: [shown at, view x, y, player x, y, radar x, y, overlay x, y, alpha, extra, walking, overlayOwn
  // x, y, radarFrame x, y, the refresh's count, its clock time].
  raw[label] = frames.map((f) => [tenth(f.shownAt), f.view[0], f.view[1], f.player[0], f.player[1], f.radar[0],
    f.radar[1], f.overlay[0], f.overlay[1], Math.round(f.alpha * 1000) / 1000, f.extra ? 1 : 0, f.walking ? 1 : 0,
    ...(f.overlayOwn ?? [0, 0]), ...(f.radarFrame ?? [0, 0]), f.refresh ?? 0, tenth(f.clockAt ?? f.shownAt)]);
  // Each draw, shown or not: [page clock at its end, program clock, the time it stood for, the refresh's age then,
  // serial, alpha, extra, view x, y].
  draws[label] = trace.draws.map((d) => [tenth(d.t), d.now, d.frame, tenth(d.age ?? -1), d.serial,
    Math.round(d.alpha * 1000) / 1000, d.extra ? 1 : 0, d.view[0], d.view[1]]);
  console.log(`jitter ${label}: ${JSON.stringify(counts)}`);
}

// The counts every frame of a Modern run is judged by; Classic's frames are judged only for where they are drawn.
const MODERN_KEYS = ['sideways', 'overlaySideways', 'radarSideways', 'stalls', 'reversals', 'uneven', 'player', 'radar',
  'overlay', 'overlayOwn', 'radarFrame'];
const CLASSIC_KEYS = ['sideways', 'overlaySideways', 'radarSideways', 'player'];

/** The totals of the runs (analyze) whose label starts with each prefix; `scale`: device pixels a game pixel. */
export function jitterTotals(results, scale = 1) {
  const sum = (rows, key) => rows.reduce((n, row) => n + row[key], 0);
  const totals = {};
  for (const prefix of ['idle', 'load', 'classic']) {
    const rows = results.filter((row) => row.run.startsWith(prefix));
    if (!rows.length) continue;
    const total = Object.fromEntries(['moving', 'paused', ...MODERN_KEYS, 'irregular']
      .map((key) => [key, sum(rows, key)]));
    total.worstStepPx = Math.max(...rows.map((row) => row.worstStepPx));
    total.worstSidewaysPx = Math.max(...rows.map((row) => row.worstSidewaysPx));
    total.worstSidewaysScreenPx = Math.round(total.worstSidewaysPx * scale * 100) / 100;
    total.steps = {};
    for (const row of rows) {
      for (const [step, count] of Object.entries(row.steps)) total.steps[step] = (total.steps[step] ?? 0) + count;
    }
    totals[prefix] = total;
  }
  return totals;
}

/** What --jitter-assert fails on: each count of `totals` (jitterTotals) that is not 0. */
export function jitterFailures(totals) {
  return Object.entries(totals).flatMap(([prefix, t]) => (prefix === 'classic' ? CLASSIC_KEYS : MODERN_KEYS)
    .filter((key) => t[key] > 0).map((key) => `${prefix} ${key} ${t[key]}`));
}

export function jitterHooks(outDir, name, { assert = false } = {}) {
  return {
    async jitter(page) {
      const rate = await page.evaluate(() => Module.verityDrawRate);
      // How the page shows the game: device pixels a game pixel (verity-present.js) at this device pixel ratio.
      const present = await page.evaluate(() => {
        const layout = window.verityPresent?.layout();
        return { ratio: devicePixelRatio, mode: layout?.mode ?? '', scale: layout?.scale ?? 1,
          shown: layout?.shown ?? '' };
      });
      console.log(`jitter: device pixel ratio ${present.ratio}, ${present.mode} (${present.shown})`
        + ` at ${present.scale}`);
      const results = [];
      const raw = {};
      const draws = {};
      await page.evaluate(() => { Module.verityDrawRate = 'modern'; });
      for (const load of [false, true]) {
        for (const repeat of [false, true]) {
          if (load) await page.evaluate(startLoad, { pattern: LOAD_PATTERN, every: BURST_EVERY_MS });
          for (const [run, holds] of RUNS) {
            await walk(page, `${load ? 'load' : 'idle'}-${repeat ? 'repeat' : 'norepeat'}-${run}`, holds, repeat,
              results, raw, draws);
          }
          if (load) await page.evaluate(stopLoad);
        }
      }
      await page.evaluate(() => { Module.verityDrawRate = 'classic'; });
      for (const [run, holds] of CLASSIC_RUNS) await walk(page, `classic-${run}`, holds, false, results, raw, draws);
      await page.evaluate((r) => { Module.verityDrawRate = r; }, rate);
      const totals = jitterTotals(results, present.scale);
      const json = JSON.stringify({ present, totals, results, raw, draws }, null, 1);
      writeFileSync(join(outDir, `${name}-jitter.json`), `${json}\n`);
      console.log(`jitter totals: ${JSON.stringify(totals)}`);
      if (assert) {
        const bad = jitterFailures(totals);
        if (bad.length) throw new Error(`jitter: ${bad.join(', ')}`);
      }
    },
  };
}
