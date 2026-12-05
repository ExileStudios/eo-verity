// The jitter check's analysis (lib/jitter.mjs, call:jitter) on made-up frame traces: an even walk passes, and each
// kind of jitter it must catch is caught. Run: node --test tests/e2e/unit/
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { analyze, coarseTimeline, jitterFailures, jitterTotals, shownFrames, slantOff } from '../lib/jitter.mjs';

const REFRESH_MS = 1000 / 60;

// A walk right (the view's x and y offsets fall 8 and 4 px a 120 ms pass) shown at `hz` for `count` frames, drawn as
// Modern draws it: a least move of 2 px across and 1 down every 30 ms, so x is always twice y; the radar at an eighth
// and the overlay at 7/16 of the view's movement, down rounded and across twice that; `change(i, frame)` edits frame i.
function walk(count, change = () => {}, hz = 60) {
  const frames = [];
  for (let i = 0; i < count; i++) {
    const t = (i * 1000) / hz;
    const down = i === 0 ? 0 : Math.round((t * 4) / 120);
    const share = (part) => {
      const d = Math.round(down * part);
      return [-2 * d, -d];
    };
    const frame = { shownAt: 1000 + t, view: [-2 * down, -down], player: [300, 200], radar: share(1 / 8),
      overlay: share(7 / 16), alpha: 0, extra: false };
    change(i, frame);
    frames.push(frame);
  }
  return frames;
}

// The same walk drawn as 1.3.1-dev drew it: x and y each rounded by itself from the time (1 px either side of the
// slant), and the minimaps' down half of their across, rounded up in size.
function wobblyWalk(count, signs = [-1, -1]) {
  const frames = [];
  for (let i = 0; i < count; i++) {
    const t = i * REFRESH_MS;
    const moved = i === 0 ? 0 : (t * 8) / 120;
    const view = [signs[0] * Math.round(moved), signs[1] * Math.round(moved / 2)];
    const share = (part) => {
      const across = Math.round(moved * part);
      return [signs[0] * across, signs[1] * Math.floor((across + 1) / 2)];
    };
    frames.push({ shownAt: 1000 + t, view, player: [300, 200], radar: share(1 / 8), overlay: share(7 / 16), alpha: 0,
      extra: false });
  }
  return frames;
}

// The first frame k from `from` on that `fits(k, down)` (down(i): how far frame i's view has gone down, in px).
function frameWhere(frames, from, fits) {
  const down = (i) => -frames[i].view[1];
  for (let k = from; k + 3 < frames.length; k++) if (fits(k, down)) return k;
  throw new Error('no such frame');
}
// A frame that moved, and whose next three frames move two least moves on: held at it for two refreshes, the view
// stands 33 ms and then catches up two least moves in one refresh.
const beforeTwo = (k, down) => down(k) > down(k - 1) && down(k + 3) - down(k) === 2;
// A frame whose next two frames each move: held at it for one refresh, the frame after moves two least moves.
const beforeMoves = (k, down) => down(k + 1) > down(k) && down(k + 2) > down(k + 1);

test('a place off its step\'s slant is measured across, for the view and each minimap\'s tile', () => {
  // The view: 32 px a tile across, 16 down. At rest, and anywhere x is twice y from it, on the slant.
  assert.equal(slantOff([0, 0], 32), 0);
  assert.equal(slantOff([-2, -1], 32), 0);
  assert.equal(slantOff([-24, 12], 32), 0);
  assert.equal(slantOff([32 * 7 - 32 * 5, -16 * 5 - 16 * 7], 32), 0); // rest on the tile (5, 7)
  assert.equal(slantOff([32 * 7 - 32 * 5 + 6, -16 * 5 - 16 * 7 + 3], 32), 0);
  // A pixel across off twice y, either way and on either slant.
  assert.equal(slantOff([-1, 0], 32), 1);
  assert.equal(slantOff([-3, -1], 32), 1);
  assert.equal(slantOff([3, -1], 32), 1);
  assert.equal(slantOff([-2, 0], 32), 2);
  // The overlay (14 px a tile) and the radar (4).
  assert.equal(slantOff([-14, -7], 14), 0);
  assert.equal(slantOff([-28 + 4, 2], 14), 0);
  assert.equal(slantOff([-7, -3], 14), 1);
  assert.equal(slantOff([-4, 2], 4), 0);
  assert.equal(slantOff([-1, -1], 4), 1);
});

test('an even walk has no jitter, at 30, 60, 120 and 144 Hz', () => {
  for (const hz of [30, 60, 120, 144]) {
    const result = analyze(walk(hz, () => {}, hz));
    assert.equal(result.moving > hz * 0.8, true, `${hz} Hz`);
    for (const key of ['sideways', 'overlaySideways', 'radarSideways', 'stalls', 'reversals', 'uneven', 'player',
      'radar', 'overlay']) {
      assert.equal(result[key], 0, `${hz} Hz ${key}`);
    }
    assert.equal(result.worstSidewaysPx, 0);
    // Every step a whole number of least moves, x twice y.
    for (const step of Object.keys(result.steps)) {
      const [across, down] = step.split(',').map(Number);
      assert.equal(across, 2 * down, `${hz} Hz step ${step}`);
    }
  }
});

test('x and y rounded each by itself put the map a pixel either side of the walk\'s line: sideways', () => {
  // 1.3.1-dev in all four ways: the view off its slant by 1 px across in about two frames of five, and the minimaps'
  // down rounded from their across off theirs.
  for (const signs of [[-1, -1], [1, 1], [1, -1], [-1, 1]]) {
    const result = analyze(wobblyWalk(60, signs));
    assert.equal(result.sideways > 15, true, `${signs} ${result.sideways}`);
    assert.equal(result.worstSidewaysPx, 1);
    assert.equal(result.overlaySideways > 0, true);
    assert.equal(result.radarSideways > 0, true);
    // Its steps on each axis were even all the same: judged by them alone, it passed.
    assert.equal(result.stalls, 0);
    assert.equal(result.uneven, 0);
  }
});

test('a place held a refresh longer than a least move asks is a stall; held for less, it is not', () => {
  // At 60 Hz the walk's least move (30 ms) comes every one or two refreshes: the same place shown twice is even.
  const even = analyze(walk(60));
  assert.equal(even.stalls, 0);
  assert.equal(Object.keys(even.steps).includes('0,0'), true);
  // Held for a third refresh (33 ms since it moved): the least move due just after a refresh, shown one refresh later.
  const late = walk(60);
  const i = frameWhere(late, 20, beforeTwo);
  late[i + 1].view = [...late[i].view];
  late[i + 2].view = [...late[i].view];
  assert.equal(analyze(late).stalls, 0);
  // Held for a fourth (50 ms): a stall, and the frame after catches up unevenly.
  const frames = walk(60);
  const k = frameWhere(frames, 20, beforeTwo);
  for (let n = k + 1; n <= k + 3; n++) frames[n].view = [...frames[k].view];
  const result = analyze(frames);
  assert.equal(result.stalls, 1);
  assert.equal(result.uneven >= 1, true);
  // Held one refresh where it should have moved: the next frame moves two least moves in one refresh, uneven.
  const once = walk(60);
  const j = frameWhere(once, 20, beforeMoves);
  once[j + 1].view = [...once[j].view];
  assert.equal(analyze(once).uneven >= 1, true);
});

test('a still frame of a standing character is a pause of the game, not a stall', () => {
  // A place held 50 ms: walking throughout (frame.walking true), a stall; standing then, a pause.
  const held = (standing) => {
    const frames = walk(60);
    const k = frameWhere(frames, 20, beforeTwo);
    frames.forEach((frame, i) => {
      frame.walking = !standing(i, k);
    });
    for (let i = k + 1; i <= k + 3; i++) frames[i].view = [...frames[k].view];
    return frames;
  };
  assert.equal(analyze(held(() => false)).stalls >= 1, true);
  const result = analyze(held((i, k) => i >= k + 1 && i <= k + 3));
  assert.equal(result.stalls, 0);
  assert.equal(result.paused, 3);
});

test('standing, the view gliding off the slant (the game scrolling to where the server put it) is not sideways', () => {
  const frames = walk(60);
  const k = frameWhere(frames, 20, beforeTwo);
  for (let i = k + 1; i < frames.length; i++) {
    frames[i].walking = false;
    frames[i].view = [frames[k].view[0] + 3 * (i - k), frames[k].view[1]];
  }
  assert.equal(analyze(frames).sideways, 0);
  frames.forEach((frame) => {
    frame.walking = true;
  });
  assert.equal(analyze(frames).sideways > 0, true);
});

test('a frame ahead then behind is uneven, and one that steps back is a reversal', () => {
  // Two least moves ahead for a frame (still on the slant).
  const ahead = walk(60, (i, frame) => {
    if (i === 20) frame.view = [frame.view[0] - 4, frame.view[1] - 2];
  });
  assert.equal(analyze(ahead).uneven >= 1, true);
  assert.equal(analyze(ahead).sideways, 0);
  const back = walk(60, (i, frame) => {
    if (i === 20) frame.view = [frame.view[0] + 3, frame.view[1]];
  });
  assert.equal(analyze(back).reversals >= 1, true);
});

test('refreshes the browser skipped, which the clock tells and the counted timeline does not, are not uneven', () => {
  // Headless Firefox on a busy machine: a coarse clock, the times shown counted refreshes (coarseTimeline). After
  // refresh 20 the browser skips four; each frame stands for the refresh before the one that shows it, so frame 22
  // moves the walk of five refreshes at once, as it should.
  const clock = (i) => 1000 + ((i <= 20 ? i : i + 4) * 1000) / 60;
  const skipped = walk(80, (i, frame) => {
    const down = i === 0 ? 0 : Math.round(((clock(i - 1) - 1000) * 4) / 120);
    const share = (part) => [-2 * Math.round(down * part), -Math.round(down * part)];
    Object.assign(frame, { view: [-2 * down, -down], radar: share(1 / 8), overlay: share(7 / 16), clockAt: clock(i) });
  });
  assert.equal(analyze(skipped).uneven, 0);
  // The same steps with the clock regular too: frame 22 moved five refreshes' walk in one, uneven.
  const doubled = skipped.map((frame, i) => ({ ...frame, clockAt: 1000 + (i * 1000) / 60 }));
  assert.equal(analyze(doubled).uneven >= 1, true);
});

test('the own character moving on the screen, or the minimaps out of step with the view, are counted', () => {
  const player = walk(60, (i, frame) => {
    if (i === 25) frame.player = [301, 200];
  });
  assert.equal(analyze(player).player >= 1, true);
  // The overlay moving half speed for a pass (the original's first pass of each step).
  const overlay = walk(60, (i, frame) => {
    if (i >= 10 && i < 17) frame.overlay = [frame.overlay[0] + 2, frame.overlay[1] + 1];
  });
  assert.equal(analyze(overlay).overlay >= 1, true);
  const radar = walk(60, (i, frame) => {
    if (i === 30) frame.radar = [frame.radar[0] + 2, frame.radar[1] + 1];
  });
  assert.equal(analyze(radar).radar >= 1, true);
});

test('the own mark on the overlay and the radar\'s frame must stay put while the view glides', () => {
  const still = walk(60, (i, frame) => {
    frame.overlayOwn = [320, 148];
    frame.radarFrame = [0, 0];
  });
  assert.equal(analyze(still).overlayOwn, 0);
  assert.equal(analyze(still).radarFrame, 0);
  // 0.3.29K before 1.3.1's fix: the mark jumped a tile (14 px across, 7 down) at a step's start and slid back with the
  // overlay; the radar's frame jumped 4 and 2 and slid back with its contents.
  const sawtooth = walk(60, (i, frame) => {
    const into = (i % 29) / 29;
    frame.overlayOwn = [320 + Math.round(14 * (1 - into)), 148 + Math.round(7 * (1 - into))];
    frame.radarFrame = [Math.round(4 * (1 - into)), Math.round(2 * (1 - into))];
  });
  assert.equal(analyze(sawtooth).overlayOwn > 10, true);
  assert.equal(analyze(sawtooth).radarFrame >= 3, true);
});

test('a frame after an irregular refresh is not judged for evenness, but still for where it is drawn', () => {
  // Headless Firefox's refresh clock: a refresh 13 ms late, then one 13 ms early. Each frame stands for the refresh
  // before the one that shows it, so its step is the interval before's walk: uneven against the time shown.
  const frames = walk(60, (i, frame) => {
    if (i === 30) frame.shownAt += 13;
  });
  const result = analyze(frames);
  assert.equal(result.irregular >= 2, true);
  assert.equal(result.uneven, 0);
  assert.equal(result.stalls, 0);
  const moved = walk(60, (i, frame) => {
    if (i === 30) frame.shownAt += 13;
    frame.player = i === 31 ? [301, 200] : [300, 200];
    if (i === 31) frame.view = [frame.view[0] - 1, frame.view[1]];
  });
  assert.equal(analyze(moved).player >= 1, true);
  assert.equal(analyze(moved).sideways >= 1, true);
  // Regular refreshes that hold the view longer than a least move asks are still a stall.
  const stalled = walk(60);
  const k = frameWhere(stalled, 20, beforeTwo);
  for (let n = k + 1; n <= k + 3; n++) stalled[n].view = [...stalled[k].view];
  assert.equal(analyze(stalled).stalls, 1);
  assert.equal(analyze(stalled).irregular, 0);
});

test('an L-turn turns an axis: its step there is the walk\'s own, not a reversal, and stays on the slant', () => {
  // Right (x falls), then down (x rises, mirrored about frame 29, a tile from the start), y falling throughout; under
  // load (a frame missed at the turn) the frames around the turn mix both ways.
  const plain = walk(60);
  assert.deepEqual(plain[29].view, [-32, -16]);
  const frames = walk(60, (i, frame) => {
    if (i >= 30) {
      frame.view = [2 * plain[29].view[0] - frame.view[0], frame.view[1]];
      frame.radar = [2 * plain[29].radar[0] - frame.radar[0], frame.radar[1]];
      frame.overlay = [2 * plain[29].overlay[0] - frame.overlay[0], frame.overlay[1]];
    }
  });
  frames.splice(30, 1);
  const result = analyze(frames);
  assert.equal(result.reversals, 0);
  assert.equal(result.sideways, 0);
  // A step against the way the frames on both sides of it go is still a reversal.
  const back = walk(60, (i, frame) => {
    if (i === 20) frame.view = [frame.view[0] + 3, frame.view[1]];
  });
  assert.equal(analyze(back).reversals >= 1, true);
});

test('put back standing by the server, the own character moves with the view as in Classic: not counted', () => {
  // The view finishes its scroll after the server refused a step: the character stands on its tile, which moves.
  const frames = walk(60, (i, frame) => {
    frame.walking = i < 40;
    if (i >= 40) frame.player = [300 + frame.view[0], 200 + frame.view[1]];
    if (i >= 40) frame.overlayOwn = [320 + frame.view[0], 148];
  });
  const result = analyze(frames);
  assert.equal(result.player, 0);
  assert.equal(result.overlayOwn, 0);
  // Walking, the same is counted.
  const walkingFrames = walk(60, (i, frame) => {
    frame.walking = true;
    if (i >= 40) frame.player = [300 + frame.view[0], 200 + frame.view[1]];
  });
  assert.equal(analyze(walkingFrames).player > 0, true);
});

test('a warp is not jitter: each side of it is measured on its own', () => {
  // Another place of the same tile grid: 16 tiles over (x - 2y 16 steps on, x + 2y the same).
  const frames = walk(80, (i, frame) => {
    if (i < 40) return;
    frame.view = [frame.view[0] - 512, frame.view[1] + 256];
    frame.radar = [frame.radar[0] - 64, frame.radar[1] + 32];
    frame.overlay = [frame.overlay[0] - 224, frame.overlay[1] + 112];
  });
  const result = analyze(frames);
  assert.equal(result.jumps, 1);
  for (const key of ['sideways', 'overlaySideways', 'radarSideways', 'stalls', 'reversals', 'uneven', 'player',
    'radar', 'overlay']) {
    assert.equal(result[key], 0, key);
  }
});

test('the totals: Modern judged on every count, Classic only on where it draws', () => {
  const modern = { run: 'idle-norepeat-up', ...analyze(walk(60)) };
  const classic = { run: 'classic-long-up', ...analyze(walk(60)), stalls: 9, uneven: 4 };
  assert.deepEqual(jitterFailures(jitterTotals([modern, classic], 2)), []);
  const wobbly = { run: 'load-repeat-long-up', ...analyze(wobblyWalk(60)) };
  const totals = jitterTotals([modern, wobbly, classic], 2);
  assert.equal(totals.load.worstSidewaysPx, 1);
  assert.equal(totals.load.worstSidewaysScreenPx, 2);
  assert.deepEqual(jitterFailures(totals).map((line) => line.split(' ').slice(0, 2).join(' ')),
    ['load sideways', 'load overlaySideways', 'load radarSideways']);
  const offClassic = { run: 'classic-long-down', ...analyze(wobblyWalk(60)) };
  assert.equal(jitterFailures(jitterTotals([offClassic])).some((line) => line.startsWith('classic sideways')), true);
});

test('a frame is shown with its serial\'s last draw, at the refresh that first showed it', () => {
  const frames = shownFrames({
    draws: [{ serial: 1, view: [0, 0] }, { serial: 2, view: [1, 0] }, { serial: 2, view: [2, 0] }],
    shown: [{ t: 10, serial: 1 }, { t: 27, serial: 2 }],
  });
  assert.deepEqual(frames.map((f) => [f.shownAt, f.view[0]]), [[10, 0], [27, 2]]);
});

test('a coarse clock times the frames by the refreshes counted; a fine one by its own times', () => {
  // privacy.resistFingerprinting: 60 Hz refreshes, their times clamped to 16.67 ms steps from an odd phase.
  const step = 1000 / 60;
  const coarse = [];
  for (let n = 1; n <= 40; n++) coarse.push({ t: Math.floor((7.3 + n * 16.4) / step) * step, serial: n, n });
  const times = coarseTimeline(coarse);
  assert.notEqual(times, null);
  const refresh = times[1] - times[0];
  for (let k = 1; k < times.length; k++) assert.equal(Math.abs(times[k] - times[k - 1] - refresh) < 1e-9, true);
  // A fine clock (late refreshes off any grid): its own times.
  const fine = [];
  for (let n = 1; n <= 40; n++) fine.push({ t: 1000 + n * 16.7 + (n % 3) * 0.4, serial: n, n });
  assert.equal(coarseTimeline(fine), null);
  // Older traces without the count: their own times.
  assert.equal(coarseTimeline(coarse.map(({ t, serial }) => ({ t, serial }))), null);
  const frames = shownFrames({ draws: coarse.map((s) => ({ serial: s.serial, view: [s.n, 0] })), shown: coarse });
  assert.equal(frames[5].clockAt, coarse[5].t);
  assert.equal(frames[5].shownAt, times[5]);
});
