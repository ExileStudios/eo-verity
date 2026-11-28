// Which of the client's packet handlers and send operations the e2e runs reached: reads the NAME-packets.json files
// that lib/session.mjs writes and checks them against docs/client/FEATURES.generated.md (the lists generated from the
// archive source by verity-clientdev features).
//
// Usage: node coverage.mjs <packets.json>... [--missing]
// Prints the counts reached, and with --missing every handler and send operation no run reached.
import { readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = dirname(fileURLToPath(import.meta.url));
const LEDGER = join(HERE, '..', '..', 'docs', 'client', 'FEATURES.generated.md');

function section(text, title) {
  const start = text.indexOf(`## ${title}`);
  if (start < 0) throw new Error(`no section ${title} in ${LEDGER}`);
  const end = text.indexOf('\n## ', start + 3);
  return text.slice(start, end < 0 ? undefined : end).split('\n').filter((line) => line.startsWith('| '));
}

function main() {
  const files = process.argv.slice(2).filter((arg) => !arg.startsWith('--'));
  if (!files.length) throw new Error('usage: node coverage.mjs <packets.json>... [--missing]');
  const seen = new Set();
  for (const file of files) {
    const { counts } = JSON.parse(readFileSync(resolve(file), 'utf8'));
    for (const key of Object.keys(counts)) seen.add(key);
  }
  const text = readFileSync(LEDGER, 'utf8');
  const handled = section(text, 'Server packets handled')
    .map((line) => line.split('|').map((cell) => cell.trim()))
    .filter((cells) => /^\d+$/.test(cells[1]))
    .map((cells) => ({ pair: `${cells[2]} ${cells[3]}`, where: cells[4] }));
  const sent = section(text, 'Client packets sent')
    .map((line) => line.split('|').map((cell) => cell.trim()))
    .filter((cells) => /^\d+$/.test(cells[1]))
    .map((cells) => ({ pair: cells[3].replace('/', ' '), where: cells[2] }));
  const handledPairs = [...new Set(handled.map((row) => row.pair))];
  const sentPairs = [...new Set(sent.map((row) => row.pair))];
  const reachedIn = handledPairs.filter((pair) => seen.has(`in ${pair}`));
  const reachedOut = sentPairs.filter((pair) => seen.has(`out ${pair}`));
  console.log(`handled pairs reached: ${reachedIn.length}/${handledPairs.length}`);
  console.log(`sent pairs reached: ${reachedOut.length}/${sentPairs.length}`);
  const unknown = [...seen].filter((key) => {
    const [dir, ...rest] = key.split(' ');
    const pair = rest.join(' ');
    if (dir === 'in') return !handledPairs.includes(pair) && !pair.startsWith('raw') && pair !== 'before keys';
    return !sentPairs.includes(pair) && pair !== 'before keys';
  });
  if (unknown.length) console.log(`seen but not in the ledger: ${unknown.sort().join(', ')}`);
  if (process.argv.includes('--missing')) {
    console.log('\nreached in:');
    for (const pair of reachedIn) console.log(`  ${pair}`);
    console.log('reached out:');
    for (const pair of reachedOut) console.log(`  ${pair}`);
    console.log('\nnot reached in:');
    for (const pair of handledPairs.filter((p) => !reachedIn.includes(p))) console.log(`  ${pair}`);
    console.log('not reached out:');
    for (const row of sent.filter((r) => !reachedOut.includes(r.pair))) console.log(`  ${row.pair}  ${row.where}`);
  }
}

main();
