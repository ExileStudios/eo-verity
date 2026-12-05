// Seamless reconnect e2e (docs/client/ADAPTATIONS.md, "Seamless reconnect"): steps that take the game server away
// mid-session and bring a new process back on the same port and database, as its service manager would.
//
//   call:server-restart   the console's `restart` (close 4001, exit 75), then a new process: the client resumes
//   call:server-crash     the process is killed (no close frame), a new one starts 2 s later: the client resumes
//   call:server-expire    killed, and the new one starts after the token's window (resume_window_s) has passed:
//                         the client falls back to the original lost-connection box
//   call:server-ban       killed, the account banned in the database, a new one starts: the resume is accepted and
//                         the login that follows gets the original's ban refusal
//   call:server-pub       killed, the item file changed on the server, a new one starts: refused, content_changed
//   call:server-shutdown  the console's `shutdown` (close 1001): no resume, the original box
//   call:reconnect-wait   waits until the client has stopped reconnecting (or 60 s); after a restart or a crash it
//                         prints how long the resume took after the new server listened, and fails unless the chat
//                         panel shows exactly the lines it showed while the client was trying (the player's chat
//                         lives through the login again)
//   call:resume-tokens-0  waits up to 5 s until the server's database holds no resume token, and fails if one is
//                         left: after a logout (the player left the game) the server deleted it, holding nothing
//   call:resume-tokens-1  the same until it holds exactly one (in game, or held for a resume after a drop)
//   call:resume-live      the same until it holds exactly one and that one is live (no expiry: a connection in the
//                         game holds it), and fails otherwise: the resume completed, and the client is back in game
//   call:site-swap        with client.mjs --swap-site DIR: DIR's page files take the place of the served page's, as
//                         a deploy that switches the site's folder (a `current` link) under an open page does
// While the old server is gone, each hook saves the game's frame to OUT/reconnecting-HOOK.png: the game's own box
// (the lost-connection box's title, the reconnecting text, no button) over the game.
import { copyFileSync, cpSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { DatabaseSync } from 'node:sqlite';
import { join } from 'node:path';
import { startGameServer } from './gameserver.mjs';
import { saveFrame } from './session.mjs';

const CRASH_RESTART_MS = 2000;
// The chat panel's lines on the game's frame, with their icons (not the scrollbar, whose buttons are drawn anew).
const CHAT_LINES = { left: 100, top: 330, right: 566, bottom: 448 };

/** The chat panel's pixels on the game's latest frame (0xRRGGBB, row by row). */
async function chatPixels(page) {
  return page.evaluate((box) => {
    const rgba = window.verityPresent?.frame?.();
    if (!rgba) return null;
    const pixels = [];
    for (let y = box.top; y < box.bottom; y += 1) {
      for (let x = box.left; x < box.right; x += 1) {
        const at = (y * 640 + x) * 4;
        pixels.push((rgba[at] << 16) | (rgba[at + 1] << 8) | rgba[at + 2]);
      }
    }
    return pixels;
  }, CHAT_LINES);
}

/** Where two chat panel pictures differ, in game pixels ([left, top, right, bottom]), or null. */
function chatDifference(before, after) {
  if (!before || !after) return [CHAT_LINES.left, CHAT_LINES.top, CHAT_LINES.right, CHAT_LINES.bottom];
  const width = CHAT_LINES.right - CHAT_LINES.left;
  let box = null;
  for (let i = 0; i < before.length; i += 1) {
    if (before[i] === after[i]) continue;
    const x = CHAT_LINES.left + (i % width);
    const y = CHAT_LINES.top + Math.floor(i / width);
    box = box ? [Math.min(box[0], x), Math.min(box[1], y), Math.max(box[2], x), Math.max(box[3], y)] : [x, y, x, y];
  }
  return box;
}

/** Sets endl_accounts.banned with the server's update trigger set aside (it calls functions only the server has). */
export function setBanned(root, account, banned) {
  const db = new DatabaseSync(join(root, 'data', 'endless_db.sqlite'));
  try {
    const row = db.prepare("SELECT sql FROM sqlite_master WHERE type = 'trigger' AND name = ?")
      .get('endl_accounts_mysql_update');
    db.exec('BEGIN IMMEDIATE');
    if (row) db.exec('DROP TRIGGER endl_accounts_mysql_update');
    db.prepare('UPDATE endl_accounts SET banned = ? WHERE account = ? COLLATE BINARY').run(banned, account);
    if (row) db.exec(row.sql);
    db.exec('COMMIT');
  } finally {
    db.close();
  }
}

/** How many resume tokens the server's database holds (docs/server/SCHEMA.md, endl_resume_tokens). */
export function resumeTokens(root) {
  const db = new DatabaseSync(join(root, 'data', 'endless_db.sqlite'), { readOnly: true });
  try {
    return db.prepare('SELECT COUNT(*) AS n FROM endl_resume_tokens').get().n;
  } finally {
    db.close();
  }
}

/** Waits up to 5 s for the database to hold `wanted` resume tokens; throws with the count it saw last. */
async function expectTokens(root, wanted) {
  const until = Date.now() + 5000;
  let seen = resumeTokens(root);
  while (seen !== wanted && Date.now() < until) {
    await new Promise((resolveWait) => setTimeout(resolveWait, 250));
    seen = resumeTokens(root);
  }
  console.log(`resume tokens in the server's database: ${seen}`);
  if (seen !== wanted) throw new Error(`the server holds ${seen} resume token(s), not ${wanted}`);
}

/** How many resume tokens are live (expires unset: held by a connection in the game). */
function liveTokens(root) {
  const db = new DatabaseSync(join(root, 'data', 'endless_db.sqlite'), { readOnly: true });
  try {
    return db.prepare('SELECT COUNT(*) AS n FROM endl_resume_tokens WHERE expires IS NULL').get().n;
  } finally {
    db.close();
  }
}

/** Waits up to 5 s for exactly one token, a live one; throws with what it saw last. */
async function expectLiveToken(root) {
  const until = Date.now() + 5000;
  let seen = [resumeTokens(root), liveTokens(root)];
  while ((seen[0] !== 1 || seen[1] !== 1) && Date.now() < until) {
    await new Promise((resolveWait) => setTimeout(resolveWait, 250));
    seen = [resumeTokens(root), liveTokens(root)];
  }
  console.log(`resume tokens in the server's database: ${seen[0]}, live: ${seen[1]}`);
  if (seen[0] !== 1 || seen[1] !== 1) {
    throw new Error(`the server holds ${seen[0]} resume token(s), ${seen[1]} live, not one live: no resumed player`);
  }
}

// A build folder's page: index.html, the verity scripts, the program and its data files, the web manifest and the
// icons; not the build's own files (CMake's, the tests').
const PAGE_FILE = /^(index\.html|verity[-_.][\w.-]+)$/;

/** Puts the page of the build folder `from` in `to`, in place of the page there (as a deploy switches a site). */
export function copySite(from, to) {
  mkdirSync(to, { recursive: true });
  for (const entry of readdirSync(to, { withFileTypes: true })) {
    if (entry.isFile() && PAGE_FILE.test(entry.name)) rmSync(join(to, entry.name), { force: true });
  }
  rmSync(join(to, 'icons'), { recursive: true, force: true });
  for (const entry of readdirSync(from, { withFileTypes: true })) {
    if (entry.isFile() && PAGE_FILE.test(entry.name)) copyFileSync(join(from, entry.name), join(to, entry.name));
  }
  cpSync(join(from, 'icons'), join(to, 'icons'), { recursive: true });
}

/** The build id a page folder's verity-version.json names. */
export function siteBuild(dir) {
  return JSON.parse(readFileSync(join(dir, 'verity-version.json'), 'utf8')).build;
}

/** Changes the item file's id bytes (its rid, which the welcome reply and the resume compare). */
export function changeItemFile(root) {
  const path = join(root, 'pub', 'dat001.eif');
  const bytes = readFileSync(path);
  bytes[3] = bytes[3] >= 250 ? 2 : bytes[3] + 1;
  writeFileSync(path, bytes);
}

/**
 * The hooks, for a session whose game server is `holder.game` (replaced by each restart). `outDir` is the server
 * folder's parent; `logs` collects every process's log. What a hook changes in the kept server folder (a ban, the item
 * file) is undone by `holder.cleanup`, run after the last server has stopped, so later runs reuse it unchanged.
 */
export function reconnectHooks(holder, outDir, logs, { account = 'tester', site = null } = {}) {
  const again = async (before) => {
    const old = holder.game;
    logs.push(...old.log, `--- server pid ${old.pid} ended`);
    if (before) await before(old);
    holder.game = await startGameServer(outDir, old.settings, true, { port: old.wsPort });
    holder.listeningAt = Date.now();
    if (holder.game.wsPort !== old.wsPort) throw new Error(`the new server got port ${holder.game.wsPort}`);
    console.log(`server pid ${holder.game.pid} (again), ws ${holder.game.wsPort}`);
  };
  const crash = async () => {
    await holder.game.stop();
  };
  const wait = (ms) => new Promise((resolveWait) => setTimeout(resolveWait, ms));
  // The game's frame while the client tries to reconnect (the old server gone, the new one not up yet).
  const shotWhileTrying = async (page, hook) => {
    if (!page) return;
    const trying = await page.waitForFunction(() => window.Module?.verityReconnecting === true, null,
      { timeout: 10_000 }).then(() => true, () => false);
    await wait(500);
    await saveFrame(page, join(outDir, `reconnecting-${hook}.png`));
    holder.chatWhileTrying = await chatPixels(page);
    holder.hook = hook;
    console.log(`reconnecting (${hook}): ${trying ? 'the client is trying' : 'not reconnecting'}; frame saved`);
  };
  const window = () => Number(holder.game.settings.network?.resume_window_s ?? 30);
  return {
    'server-restart': async (page) => {
      holder.game.command('restart');
      const code = await holder.game.exited;
      console.log(`server exited ${code} after restart`);
      if (code !== 75) throw new Error(`restart exited ${code}, not 75`);
      await again(() => shotWhileTrying(page, 'restart'));
    },
    'server-crash': async (page) => {
      await crash();
      await again(() => Promise.all([wait(CRASH_RESTART_MS), shotWhileTrying(page, 'crash')]));
    },
    'server-expire': async () => {
      await crash();
      await again(() => wait((window() + 4) * 1000));
    },
    'server-ban': async () => {
      await crash();
      await again(async (old) => {
        setBanned(old.root, account, 1);
        holder.cleanup.push(() => setBanned(old.root, account, 0));
        await wait(CRASH_RESTART_MS);
      });
    },
    'server-pub': async () => {
      await crash();
      await again(async (old) => {
        const path = join(old.root, 'pub', 'dat001.eif');
        const original = readFileSync(path);
        changeItemFile(old.root);
        holder.cleanup.push(() => writeFileSync(path, original));
        await wait(CRASH_RESTART_MS);
      });
    },
    'server-shutdown': async () => {
      holder.game.command('shutdown');
      console.log(`server exited ${await holder.game.exited} after shutdown`);
    },
    'resume-tokens-0': () => expectTokens(holder.game.root, 0),
    'resume-tokens-1': () => expectTokens(holder.game.root, 1),
    'resume-live': () => expectLiveToken(holder.game.root),
    // `site`: { served, next } (client.mjs --swap-site): the served folder and the build that replaces its page.
    'site-swap': () => {
      if (!site) throw new Error('call:site-swap needs client.mjs --swap-site DIR');
      const before = siteBuild(site.served);
      copySite(site.next, site.served);
      console.log(`site swapped under the open page: build ${before} -> ${siteBuild(site.served)}`);
    },
    'reconnect-wait': async (page) => {
      await waitForReconnect(page);
      if (!holder.listeningAt) return;
      console.log(`resumed ${Date.now() - holder.listeningAt} ms after the new server listened`);
      holder.listeningAt = 0;
      if (holder.chatWhileTrying === undefined) return;
      await wait(1000);
      await saveFrame(page, join(outDir, `reconnected-${holder.hook}.png`));
      const changed = chatDifference(holder.chatWhileTrying, await chatPixels(page));
      console.log(`chat after the resume: ${changed ? `CHANGED in ${JSON.stringify(changed)}` : 'as before'}`);
      if (changed) throw new Error('the chat panel changed across the resume');
    },
  };
}

/** Waits until the client has stopped reconnecting (Module.verityReconnecting, Resume.cpp), or 60 s. */
export async function waitForReconnect(page) {
  await page.waitForFunction(() => !window.Module?.verityReconnecting, null, { timeout: 60_000 });
  console.log('reconnecting over');
}

/**
 * For a server this harness did not start (--ws-port: the play session's, under its watchdog): its console line
 * goes through the watchdog's command file, which feeds the server's standard input.
 */
export function consoleHooks(commandFile) {
  return {
    'console-restart': async () => {
      writeFileSync(commandFile, 'restart\n');
      console.log(`console restart written to ${commandFile}`);
    },
    'reconnect-wait': waitForReconnect,
  };
}
