// Undrawn map tiles, measured (docs/client/ADAPTATIONS.md A013, the map's graphics before its first frame).
//
//   call:map-watch   starts recording every new game frame (Module.verityFrame.changed) in the page: per frame, which
//                    pixels of the map view are black
//   call:map-next    starts the next map's segment (call it right before the step that enters or warps)
//   call:map-report  stops, and writes NAME-mapdraw.json: per segment, how many map-view pixels each frame after the
//                    map first shows leaves black that the segment's last (settled) frame draws
//
// A frame "shows the map" once it is the game screen (its HUD patch, the sword at the left of the chat panel, is the
// segment's last frame's) and at least SHOWN of the view is drawn (not black): the loading screens before it (the
// character select, a warp's filled view) do not count. "Undrawn" pixels are black in a frame and not black in the
// segment's last frame: graphics the game has not loaded yet. A warm run (its graphics in the cache) is the baseline
// the cold run is compared with (tools: tests/e2e/mapdraw-compare.mjs).
import { writeFileSync } from 'node:fs';
import { join } from 'node:path';

// The map view on the game's 640 x 480 frame, inside the HUD's frame (Gfx_game.cpp view_clip_rect, less the edges).
export const VIEW = { left: 16, top: 24, right: 624, bottom: 300 };
const SHOWN = 0.25;
// A patch of the game screen's HUD that no other screen has: the sword beside the chat panel.
const HUD = { left: 20, top: 340, right: 60, bottom: 450 };

export function mapDrawHooks(outDir, name) {
  return {
    'map-watch': async (page) => {
      await page.evaluate(({ view, hud }) => {
        const width = view.right - view.left;
        const height = view.bottom - view.top;
        const watch = { segments: [{ frames: [] }], stop: false };
        window.verityMapWatch = watch;
        let seen = -1;
        const sample = () => {
          if (watch.stop) return;
          const changed = window.Module?.verityFrame?.changed ?? -1;
          if (changed !== seen) {
            seen = changed;
            const rgba = window.verityPresent?.frame?.();
            if (rgba) {
              const mask = new Uint8Array(width * height);
              let black = 0;
              for (let y = 0; y < height; y += 1) {
                let at = ((view.top + y) * 640 + view.left) * 4;
                for (let x = 0; x < width; x += 1, at += 4) {
                  if (rgba[at] < 8 && rgba[at + 1] < 8 && rgba[at + 2] < 8) {
                    mask[y * width + x] = 1;
                    black += 1;
                  }
                }
              }
              const patch = [];
              for (let y = hud.top; y < hud.bottom; y += 1) {
                for (let x = hud.left; x < hud.right; x += 1) {
                  const at = (y * 640 + x) * 4;
                  patch.push((rgba[at] << 16) | (rgba[at + 1] << 8) | rgba[at + 2]);
                }
              }
              watch.segments[watch.segments.length - 1].frames.push({ at: performance.now(), black, mask, patch });
            }
          }
          requestAnimationFrame(sample);
        };
        requestAnimationFrame(sample);
      }, { view: VIEW, hud: HUD });
    },
    'map-next': async (page) => {
      await page.evaluate(() => window.verityMapWatch.segments.push({ frames: [], started: performance.now() }));
    },
    'map-report': async (page) => {
      const report = await page.evaluate(({ shown, view }) => {
        const watch = window.verityMapWatch;
        watch.stop = true;
        return watch.segments.map((segment, index) => {
          const { frames } = segment;
          if (!frames.length) return { index, frames: 0 };
          const area = frames[0].mask.length;
          const last = frames[frames.length - 1].mask;
          const hud = frames[frames.length - 1].patch;
          const isGame = (frame) => frame.patch.filter((value, at) => value === hud[at]).length >= hud.length * 0.95;
          const first = frames.findIndex((frame) => isGame(frame) && frame.black <= area * (1 - shown));
          const after = first < 0 ? [] : frames.slice(first);
          const width = view.right - view.left;
          const undrawn = after.map((frame) => {
            let count = 0;
            // Where the undrawn pixels are, in game pixels: [left, top, right, bottom].
            const box = [640, 480, -1, -1];
            for (let i = 0; i < area; i += 1) {
              if (frame.mask[i] && !last[i]) {
                count += 1;
                const x = view.left + (i % width);
                const y = view.top + Math.floor(i / width);
                box[0] = Math.min(box[0], x);
                box[1] = Math.min(box[1], y);
                box[2] = Math.max(box[2], x);
                box[3] = Math.max(box[3], y);
              }
            }
            return { ms: Math.round(frame.at - after[0].at), count, box: count ? box : null };
          });
          const worst = undrawn.reduce((most, row) => (row.count > most.count ? row : most), { ms: 0, count: 0 });
          const lastUndrawn = undrawn.filter((row) => row.count > 0).pop();
          return { index, frames: frames.length, shownAfterMs: first < 0 ? null : Math.round(frames[first].at
            - (segment.started ?? frames[0].at)), area, worst, undrawnUntilMs: lastUndrawn ? lastUndrawn.ms : 0,
            undrawn };
        });
      }, { shown: SHOWN, view: VIEW });
      writeFileSync(join(outDir, `${name}-mapdraw.json`), JSON.stringify(report, null, 1) + '\n');
      for (const segment of report) {
        console.log(`mapdraw segment ${segment.index}: ${segment.frames} frames, map shown after `
          + `${segment.shownAfterMs} ms, worst ${segment.worst?.count ?? 0} undrawn px at ${segment.worst?.ms ?? 0} ms `
          + `in ${JSON.stringify(segment.worst?.box ?? null)}, `
          + `undrawn until ${segment.undrawnUntilMs ?? 0} ms`);
      }
    },
  };
}
