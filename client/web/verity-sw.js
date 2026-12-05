// The page's service worker (registered by verity-loader.js on a secure context: https or localhost). It keeps the
// shell (the page, its scripts, the wasm and the asset manifest) so the page starts without a network. While the
// network answers, every shell file comes from it (revalidated: an unchanged file is a 304), so the scripts and the
// wasm are always one build; a kept copy is used only when the network fails. (Answering kept copies first and
// refreshing them in the background could pair a new verity_client.js with an old wasm after a visit that refreshed
// only some of them.) The game data is not handled here; the loader keeps it in IndexedDB by content hash.
//
// Each archived client's build and manifest has its own name (verity-loader.js CLIENTS: verity_client.js and
// assets/ for 0.0.28, verity_client-0.3.29k.js and assets-0.3.29k/ for 0.3.29K), and the cache is keyed by URL,
// so one shell cache holds either without a clash; its name is 1.0.0's, so 1.0.0's kept shell stays valid.
'use strict';

const SHELL_CACHE = 'verity-shell-v2';
// verity-site.json is not kept: the site's settings are fetched fresh (verity-site.js), the shipped ones offline.
// The icons and the web app manifest are kept, so an installed page shows its icon offline too.
const SHELL = new RegExp('/(?:index\\.html|verity-loader\\.js|verity-present\\.js|verity-touch\\.js'
  + '|verity-controls\\.js|verity-site\\.js|verity-settings\\.js|verity-game-settings\\.js|verity-update\\.js'
  + '|verity-build\\.js'
  + '|verity_client(?:-0\\.3\\.29k)?\\.(?:js|wasm)|assets(?:-0\\.3\\.29k)?/verity/manifest\\.json'
  + '|verity\\.webmanifest|icons/[a-z0-9-]+\\.(?:png|svg))?$');

self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', (event) => event.waitUntil((async () => {
  for (const name of await caches.keys()) {
    // Earlier shells, also those of the builds named eoweb before the EO Verity rename.
    if (/^(verity|eoweb)-shell-/.test(name) && name !== SHELL_CACHE) await caches.delete(name);
  }
  await self.clients.claim();
})()));

self.addEventListener('fetch', (event) => {
  const request = event.request;
  const url = new URL(request.url);
  if (request.method !== 'GET' || url.origin !== self.location.origin || url.search || !SHELL.test(url.pathname)) {
    return;
  }
  event.respondWith((async () => {
    const shell = await caches.open(SHELL_CACHE);
    try {
      const response = await fetch(request, { cache: 'no-cache' });
      if (response.ok) event.waitUntil(shell.put(request, response.clone()));
      return response;
    } catch (error) {
      const kept = await shell.match(request);
      if (kept) return kept;
      throw error;
    }
  })());
});
