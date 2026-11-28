// Two clients' pages on one origin keep their own persistent folders. IDBFS names its IndexedDB database after the
// mount point, so verity-loader.js mounts the 0.0.28 client's at /persist (1.0.0's database) and the 0.3.29K
// client's at /persist-0.3.29k, linked from /persist (CLIENTS, mountPersist). One browser opens the 0.0.28 page at
// site/ and the 0.3.29K page at site-0.3.29k/ of one static server; each, once its loader has linked config/, writes
// its own friends.ini and registry.txt through /persist and saves them (syncfs). Both pages are then opened again,
// and the run passes when each reads back only its own two files and the origin holds both databases, the 0.0.28
// one under 1.0.0's name. Without a game server: setup.ini names a free port, so the pages stay at the menu.
//
// Usage: node storage-versions.mjs <0.0.28 page dir> <0.3.29K page dir>
//   The asset folders are the repository's assets/ and assets-0.3.29k/, or VERITY_ASSETS_0028 and VERITY_ASSETS_0329K.
//   Each page dir's verity-loader.js is replaced by the repository's client/web/verity-loader.js, so a page built
//   before a loader change tests the current loader (VERITY_LOADER names another, e.g. an older one that must fail).
import { mkdirSync, readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { launchHeadless } from './lib/browser.mjs';
import { provedFreePort } from './lib/gameserver.mjs';
import { LOOPBACK, startStaticServer } from './lib/servers.mjs';

const REPO = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..');
const READY_MS = 90000;
const PAGES = [
  { name: '0.0.28', folder: 'site/', assets: 'assets/',
    data: process.env.VERITY_ASSETS_0028 || join(REPO, 'assets') },
  { name: '0.3.29k', folder: 'site-0.3.29k/', assets: 'assets-0.3.29k/',
    data: process.env.VERITY_ASSETS_0329K || join(REPO, 'assets-0.3.29k') },
];

function setupIni(data, port) {
  const shipped = readFileSync(join(data, 'config', 'setup.ini'), 'latin1');
  return Buffer.from(shipped.replace(/^Host=[^\r\n]*/m, `Host=${LOOPBACK}`).replace(/^Port=[^\r\n]*/m, `Port=${port}`),
    'latin1');
}

// The page, once its loader has mounted /persist and linked /game/config to /persist/config.
async function open(context, url) {
  const page = await context.newPage();
  const errors = [];
  page.on('pageerror', (error) => errors.push(error.message));
  await page.goto(url);
  await page.waitForFunction(() => {
    try {
      return window.Module.FS.lookupPath('/game/config', { follow: false }).node.link !== undefined;
    } catch {
      return false;
    }
  }, null, { timeout: READY_MS });
  return { page, errors };
}

async function main() {
  const [plain, k] = process.argv.slice(2);
  if (!plain || !k) throw new Error('usage: node storage-versions.mjs <0.0.28 page dir> <0.3.29K page dir>');
  const loader = readFileSync(process.env.VERITY_LOADER || join(REPO, 'client', 'web', 'verity-loader.js'));
  const port = await provedFreePort();
  const overrides = {};
  for (const page of PAGES) {
    overrides[`${page.folder}verity-loader.js`] = loader;
    overrides[`${page.folder}${page.assets}config/setup.ini`] = setupIni(page.data, port);
  }
  // the longer prefixes first: the server takes the first that matches
  const mounts = {
    [`site/${PAGES[0].assets}`]: PAGES[0].data,
    [`site-0.3.29k/${PAGES[1].assets}`]: PAGES[1].data,
    'site-0.3.29k/': k,
    'site/': plain,
  };
  const empty = join(REPO, 'out', 'storage-versions-root'); // nothing outside the two pages is served
  mkdirSync(empty, { recursive: true });
  const web = await startStaticServer(empty, mounts, overrides);
  const browser = await launchHeadless();
  // One context: both pages and both visits share the origin's storage (each browser.newPage() gets its own).
  const context = await browser.newContext();
  const failures = [];
  try {
    for (const page of PAGES) {
      const { page: tab } = await open(context,new URL(page.folder, web.url).href);
      await tab.evaluate(async (name) => {
        const FS = window.Module.FS;
        FS.writeFile('/persist/config/friends.ini', `friend-of-${name}\n`);
        FS.writeFile('/persist/registry.txt', `registry-of-${name}\n`);
        await new Promise((done, fail) => FS.syncfs(false, (error) => (error ? fail(error) : done())));
      }, page.name);
      await tab.close();
    }
    for (const page of PAGES) {
      const { page: tab, errors } = await open(context,new URL(page.folder, web.url).href);
      const kept = await tab.evaluate(() => {
        const FS = window.Module.FS;
        const read = (path) => {
          try {
            return new TextDecoder('latin1').decode(FS.readFile(path));
          } catch {
            return null;
          }
        };
        return { friends: read('/persist/config/friends.ini'), registry: read('/persist/registry.txt') };
      });
      console.log(`${page.name}: friends.ini ${JSON.stringify(kept.friends)}, registry.txt ${JSON.stringify(kept.registry)}`);
      if (kept.friends !== `friend-of-${page.name}\n`) failures.push(`${page.name}: friends.ini is ${kept.friends}`);
      if (kept.registry !== `registry-of-${page.name}\n`) failures.push(`${page.name}: registry.txt is ${kept.registry}`);
      if (errors.length) failures.push(`${page.name}: page errors ${errors.join(' | ')}`);
      if (page === PAGES[1]) {
        const names = (await tab.evaluate(async () => (await indexedDB.databases()).map((db) => db.name))).sort();
        console.log(`databases: ${names.join(', ')}`);
        for (const wanted of ['/persist', '/persist-0.3.29k']) {
          if (!names.includes(wanted)) failures.push(`no IndexedDB database ${wanted}`);
        }
      }
      await tab.close();
    }
  } finally {
    await browser.close();
    web.server.close();
  }
  if (failures.length) {
    console.log(`storage-versions: FAIL\n  ${failures.join('\n  ')}`);
    process.exit(1);
  }
  console.log('storage-versions: OK');
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
