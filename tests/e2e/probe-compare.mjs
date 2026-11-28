// Compares two runs of the same flows: a normal build (zero-filled heap) against the uninitialised-memory probe build
// (verity-clientdev build --probe: locals 0xAA, operator new 0xA5). Any difference is a read of memory before it was
// written.
//
// Usage: node probe-compare.mjs <out dir A> <out dir B> NAME...
// Both runs should use the same fixed random seed (client.mjs --query seed=N, a test build's Entry.cpp).
// A probe build of the heap alone can fill only the blocks made after start-up: --query "seed=1&heapfill=late" with
// --steps-file flows/arm-heap-probe.steps first (it arms the fill at the main menu).
//
// For each run NAME it compares, between A and B:
// - the client's packets (NAME-packets.json): the sent packets in order, by family/action and payload digest (the
//   received ones are only summarised: they follow the server's own timing and random numbers);
// - every screenshot NAME-*.png: the count of differing pixels, and the box around them.
// It prints one line per difference and exits 1 if there was any.
import { readFileSync, readdirSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { decodePng } from './lib/png.mjs';

function compareImages(pathA, pathB) {
  const a = decodePng(pathA);
  const b = decodePng(pathB);
  if (a.width !== b.width || a.height !== b.height) return { differing: -1 };
  let differing = 0;
  let box = null;
  for (let y = 0; y < a.height; y += 1) {
    for (let x = 0; x < a.width; x += 1) {
      const ia = (y * a.width + x) * a.channels;
      const ib = (y * b.width + x) * b.channels;
      if (a.pixels[ia] !== b.pixels[ib] || a.pixels[ia + 1] !== b.pixels[ib + 1] || a.pixels[ia + 2] !== b.pixels[ib + 2]) {
        differing += 1;
        box = box ? { left: Math.min(box.left, x), top: Math.min(box.top, y), right: Math.max(box.right, x),
          bottom: Math.max(box.bottom, y) } : { left: x, top: y, right: x, bottom: y };
      }
    }
  }
  return { differing, box };
}

const key = (event) => `${event.name}${event.digest ? ` #${event.digest}` : ''}`;

function comparePackets(pathA, pathB, report) {
  const a = JSON.parse(readFileSync(pathA, 'utf8')).events;
  const b = JSON.parse(readFileSync(pathB, 'utf8')).events;
  const sentA = a.filter((event) => event.dir === 'out').map(key);
  const sentB = b.filter((event) => event.dir === 'out').map(key);
  const first = sentA.findIndex((value, at) => value !== sentB[at]);
  if (first >= 0 || sentA.length !== sentB.length) {
    const at = first >= 0 ? first : Math.min(sentA.length, sentB.length);
    report(`sent packets differ at #${at} of ${sentA.length}/${sentB.length}: ${sentA[at] ?? '(end)'} | ` +
      `${sentB[at] ?? '(end)'}`);
  }
  const bag = new Map();
  for (const event of a.filter((e) => e.dir === 'in')) bag.set(key(event), (bag.get(key(event)) ?? 0) + 1);
  for (const event of b.filter((e) => e.dir === 'in')) bag.set(key(event), (bag.get(key(event)) ?? 0) - 1);
  const unmatched = [...bag.values()].reduce((sum, count) => sum + Math.abs(count), 0);
  if (unmatched) console.log(`  (received packets not in both runs: ${unmatched}; the server's own timing)`);
}

const [dirA, dirB, ...names] = process.argv.slice(2);
let differences = 0;
for (const name of names) {
  const report = (line) => {
    differences += 1;
    console.log(`${name}: ${line}`);
  };
  const packetsA = join(dirA, `${name}-packets.json`);
  const packetsB = join(dirB, `${name}-packets.json`);
  if (existsSync(packetsA) && existsSync(packetsB)) comparePackets(packetsA, packetsB, report);
  else report('packets missing');
  const shots = readdirSync(dirA).filter((file) => file.startsWith(`${name}-`) && file.endsWith('.png'));
  for (const shot of shots) {
    if (!existsSync(join(dirB, shot))) {
      report(`${shot}: missing in B`);
      continue;
    }
    const { differing, box } = compareImages(join(dirA, shot), join(dirB, shot));
    if (differing) {
      report(`${shot}: ${differing < 0 ? 'size differs' : `${differing} pixels differ in ` +
        `${box.left},${box.top}..${box.right},${box.bottom}`}`);
    }
  }
  console.log(`${name}: ${shots.length} screenshots compared`);
}
console.log(`PROBE COMPARE: ${differences} difference(s)`);
process.exit(differences ? 1 : 0);
