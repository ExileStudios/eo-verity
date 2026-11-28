// Compares a cold run's undrawn map pixels with a warm run's (lib/mapdraw.mjs, flows/map-draw.steps).
//
// Usage: node mapdraw-compare.mjs COLD-mapdraw.json WARM-mapdraw.json
//
// Passes when, for every map entered (segments 1 and on), no frame of the cold run after the map shows leaves more
// pixels undrawn than the warm run's worst frame of the same map, plus TOLERANCE of the view (moving characters and
// effects differ between two runs: a warp's arrival leaves a 40 x 40 patch at the player for a moment in either). How
// long it took to show each map is printed, cold and warm.
import { readFileSync } from 'node:fs';

const TOLERANCE = 0.01;

const [coldPath, warmPath] = process.argv.slice(2);
if (!coldPath || !warmPath) throw new Error('usage: node mapdraw-compare.mjs COLD WARM');
const cold = JSON.parse(readFileSync(coldPath, 'utf8'));
const warm = JSON.parse(readFileSync(warmPath, 'utf8'));
const failures = [];
for (const segment of cold.slice(1)) {
  const baseline = warm[segment.index];
  if (!baseline?.frames || !segment.frames || segment.shownAfterMs === null || baseline.shownAfterMs === null) {
    failures.push(`map ${segment.index}: no frames`);
    continue;
  }
  const allowed = baseline.worst.count + Math.round(segment.area * TOLERANCE);
  const line = `map ${segment.index}: shown after ${segment.shownAfterMs} ms cold, ${baseline.shownAfterMs} ms warm; `
    + `worst undrawn ${segment.worst.count} px cold, ${baseline.worst.count} px warm (allowed ${allowed}); `
    + `undrawn until ${segment.undrawnUntilMs} ms cold, ${baseline.undrawnUntilMs} ms warm`;
  console.log(line);
  if (segment.worst.count > allowed) failures.push(`map ${segment.index}: ${segment.worst.count} px undrawn`);
}
console.log(failures.length ? `MAPDRAW FAIL: ${failures.join('; ')}` : 'MAPDRAW PASS');
process.exitCode = failures.length ? 1 : 0;
