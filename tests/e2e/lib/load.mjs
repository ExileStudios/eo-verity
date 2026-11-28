// A deliberate CPU load for runs that must show the client keeps up on a busy machine: N threads of this process
// spin until stopped. They inherit the harness's Idle priority, so they compete with the browser (also Idle) and
// never with the user's own programs.
import { Worker } from 'node:worker_threads';

const SPIN = `
const { parentPort } = require('node:worker_threads');
let stop = false;
parentPort.on('message', () => { stop = true; });
const spin = () => {
  const end = Date.now() + 50;
  while (Date.now() < end) {
    // busy
  }
  if (!stop) setImmediate(spin);
  else process.exit(0);
};
spin();
`;

/** Starts `threads` spinning threads; returns stop(), which resolves once they have all ended. */
export function startLoad(threads) {
  const workers = [...Array(threads)].map(() => new Worker(SPIN, { eval: true }));
  return {
    threads,
    async stop() {
      await Promise.all(
        workers.map((worker) => new Promise((resolvePromise) => {
          worker.once('exit', resolvePromise);
          worker.postMessage('stop');
        })),
      );
    },
  };
}
