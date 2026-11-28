// A browser that played before the EO Verity rename: its storage still has the old names. Before the page opens, the
// page's origin is given what such a browser kept: the drawing choice as eoweb-draw-rate ("classic"), the dropped
// presentation choice (eoweb-present), and the asset cache as the IndexedDB database eoweb-assets holding one file of
// this manifest (a lazy sound the menu never asks for, so only the move can put it in the new cache). The page then
// opens with the idle prefetch off. The run passes when the choice is verity-draw-rate and drawn (classic), the old
// keys are gone, eoweb-assets is gone, and verity-assets holds the file's bytes under its hash without the page
// having downloaded it. docs/client/ARCHITECTURE.md, "Caching".
//
// Usage: node storage-rename.mjs <build dir>   (the repository's assets/, from the asset step, beside it)
import { readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { launchHeadless } from './lib/browser.mjs';
import { provedFreePort } from './lib/gameserver.mjs';
import { startStaticServer } from './lib/servers.mjs';
import { setupIniFor } from './lib/session.mjs';

const REPO = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const SETTLE_MS = 30000;

async function main() {
  const root = process.argv[2];
  if (!root || root.startsWith('--')) throw new Error('usage: node storage-rename.mjs <build dir>');
  const manifest = JSON.parse(readFileSync(join(REPO, 'assets', 'verity', 'manifest.json'), 'utf8'));
  const probe = manifest.files.filter((file) => file.lazy && file.path.startsWith('sfx/')).at(-1);
  if (!probe) throw new Error('no lazy sound in the manifest');
  const bytes = [...readFileSync(join(REPO, 'assets', probe.path))];
  // No game server: the page stays at the menu. setup.ini names a free port, never a live server.
  const overrides = { 'assets/config/setup.ini': setupIniFor(REPO, await provedFreePort()) };
  const web = await startStaticServer(root, { 'assets/': join(REPO, 'assets') }, overrides);
  const browser = await launchHeadless();
  const failures = [];
  try {
    const page = await browser.newPage();
    const errors = [];
    const requests = [];
    page.on('pageerror', (error) => errors.push(error.message));
    page.on('request', (request) => requests.push(new URL(request.url()).pathname));
    await page.goto(new URL('verity-version.json', web.url).href);
    await page.evaluate(async ({ hash, data }) => {
      localStorage.setItem('eoweb-draw-rate', 'classic');
      localStorage.setItem('eoweb-present', '{"scale":2}');
      await new Promise((done, fail) => {
        const request = indexedDB.open('eoweb-assets', 1);
        request.onupgradeneeded = () => request.result.createObjectStore('files');
        request.onerror = () => fail(request.error);
        request.onsuccess = () => {
          const transaction = request.result.transaction('files', 'readwrite');
          transaction.objectStore('files').put(new Uint8Array(data).buffer, hash);
          transaction.oncomplete = () => {
            request.result.close();
            done();
          };
          transaction.onerror = () => fail(transaction.error);
        };
      });
    }, { hash: probe.hash, data: bytes });

    await page.goto(new URL('?prefetch=0', web.url).href);
    const deadline = Date.now() + SETTLE_MS;
    let found = null;
    while (Date.now() < deadline) {
      found = await page.evaluate(async (hash) => {
        const names = (await indexedDB.databases()).map((database) => database.name);
        let kept = null;
        if (names.includes('verity-assets')) {
          kept = await new Promise((done) => {
            const request = indexedDB.open('verity-assets');
            request.onerror = () => done(null);
            request.onsuccess = () => {
              const db = request.result;
              if (!db.objectStoreNames.contains('files')) {
                db.close();
                done(null);
                return;
              }
              const get = db.transaction('files', 'readonly').objectStore('files').get(hash);
              get.onsuccess = () => {
                db.close();
                done(get.result instanceof ArrayBuffer ? [...new Uint8Array(get.result)] : null);
              };
              get.onerror = () => {
                db.close();
                done(null);
              };
            };
          });
        }
        return { names, kept, rate: window.Module && window.Module.verityDrawRate,
          newKey: localStorage.getItem('verity-draw-rate'), oldKey: localStorage.getItem('eoweb-draw-rate'),
          oldPresent: localStorage.getItem('eoweb-present') };
      }, probe.hash);
      if (found.kept && !found.names.includes('eoweb-assets') && found.rate) break;
      await page.waitForTimeout(500);
    }
    console.log(`databases ${found.names.join(', ')}; rate ${found.rate}; verity-draw-rate ${found.newKey}; `
      + `eoweb-draw-rate ${found.oldKey}; eoweb-present ${found.oldPresent}`);
    if (found.newKey !== 'classic') failures.push('the drawing choice did not move to verity-draw-rate');
    if (found.oldKey !== null) failures.push('eoweb-draw-rate is still there');
    if (found.oldPresent !== null) failures.push('eoweb-present is still there');
    if (found.rate !== 'classic') failures.push(`the page draws ${found.rate}, not the kept classic`);
    if (found.names.includes('eoweb-assets')) failures.push('eoweb-assets is still there');
    if (!found.kept) failures.push(`verity-assets has no ${probe.path}`);
    else if (found.kept.length !== bytes.length || found.kept.some((byte, i) => byte !== bytes[i])) {
      failures.push(`verity-assets holds other bytes for ${probe.path}`);
    }
    if (requests.some((path) => path.endsWith(`/${probe.path}`))) failures.push(`${probe.path} was downloaded`);
    if (errors.length) failures.push(`script errors: ${errors.join('; ')}`);
    await page.close();
  } finally {
    await browser.close();
    web.server.close();
  }
  console.log(failures.length ? `STORAGE RENAME RESULT FAIL: ${failures.join('; ')}` : 'STORAGE RENAME RESULT ok');
  process.exitCode = failures.length ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
