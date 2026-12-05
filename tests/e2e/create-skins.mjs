// The 0.3.29K character create with every skin, on a server set up as the extended preset with [v03] skins = 12,
// with a 0.0.28 player watching each new character arrive (A-V03-CREATE, A-V03-LOOKS, A-CREATE-RETRY; the live report
// of Dec 2 2026: "DevilDan", skin 11 of 12, the second hair style, dropped at the character screen).
//
// Usage: node create-skins.mjs <0.3.29K test build> <0.0.28 test build> [--out DIR] [--skins 0,1,...]
//
// One server for the whole run (lib/gameserver.mjs: a fresh folder, a proved-free port, never 8078), with
// presets/0.3.29k-extended's keys plus clients = 0.0.28, 0.3.29, [v03] skins = 12 and [game] ignore_warp_levels = on,
// and "devil" in the word filter, as eshost's world has it. The 0.0.28 player (watcher) makes an account and a
// character, enters the game and stays. Then, one at a time, for each skin: a 0.3.29K player makes an account, creates
// a character with that skin (the second hair style shown, colour skin mod 10), enters the game, closes the safety
// comment and walks. Skin 11 is the live report: "DevilDan" first ("not approved"), then another name in the same form
// (before A-CREATE-RETRY that second try was dropped).
// Pass per skin: the CHARACTER NEW bytes carry the skin, style and colour clicked; the replies are "created" (after
// "not approved" for skin 11) with no drop; the character enters the game and sends its steps; and the watcher is sent
// its arrival with the skin a 0.0.28 client can draw (A-V03-LOOKS: 0 for 4 and up, the skin itself below), its view
// saved as watcher-skinN.png. Prints a line per skin and "CREATE-SKINS RESULT ok" when every skin passed.
import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { startGameServer } from './lib/gameserver.mjs';
import { readSteps, runSession, saveFrame, setupIniFor, clientVersion } from './lib/session.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, '..', '..');
const BREAK = 255;
// The skin's byte after the name's break in an avatar (Packets.cpp Player_SerializeAvatar; v03 kAvatarSkinAt).
const AVATAR_SKIN_AT = 18;
// A word of the original's word filter (endl_wordfilter, as eshost's world has it).
const FILTERED = 'devil';

function option(name, fallback) {
  const at = process.argv.indexOf(name);
  return at > 0 && process.argv[at + 1] ? process.argv[at + 1] : fallback;
}

// K's character form is at 100,112 (client/game-0.3.29k/Sys_mouse.cpp, CHARACTER_CREATE_DIALOG): the skins from
// x 137 every 22 pixels at y 200, the hair styles from x 145 every 31 at y 239, the colours from x 156 every 22 at
// y 278.
const skinAt = (skin) => `${147 + 22 * skin},210`;
const styleAt = (slot) => `${160 + 31 * slot},255`;
const colourAt = (colour) => `${166 + 22 * colour},288`;

// The form: the name (the box has the focus when the form opens), the skin, the second hair style shown, a colour,
// OK. With `refused`, the live report's screenshot as the first create of the session: male (one click on the gender
// box: the form opens female), "DevilDan", the last skin; the word filter refuses the name ("not approved", reply 4),
// K's message box is closed with its OK and the form stays open with the looks kept and the name box cleared and
// focused; the player types "DevilDan" again (the original dropped this second try: A-CREATE-RETRY), is refused
// again, and then the character's own name is created.
function formSteps(character, skin, refused) {
  const looks = [`click:${skinAt(skin)}`, 'wait:300', `click:${styleAt(1)}`, 'wait:300',
    `click:${colourAt(skin % 10)}`, 'wait:300'];
  const ok = ['click:225,343', 'packet:out OP_CHARACTER AC_NEW@30', 'packet:in OP_CHARACTER AC_RESULT@30', 'wait:1000'];
  if (!refused) return [`type:${character}`, 'wait:300', ...looks, `shot:form-skin${skin}`, ...ok];
  // a person's pause before the next try: the server takes a create a few seconds after the last (its cooldown,
  // account_create_cooldown, in game seconds, which run slow on a busy host) and ignores one sooner, with no reply
  const closeBox = ['click:400,293', 'wait:4000'];
  return ['click:146,156', 'wait:500', `type:${refused}`, 'wait:300', ...looks, `shot:form-skin${skin}-refused`, ...ok,
    `shot:not-approved-skin${skin}`, ...closeBox, `type:${refused}`, 'wait:300', `shot:form-skin${skin}-again`, ...ok,
    `shot:not-approved-again-skin${skin}`, ...closeBox, `type:${character}`, 'wait:300', `shot:form-skin${skin}`,
    ...ok];
}

function kSteps(account, character, skin, refused = '') {
  return [
    // Create Account; the name check, K's wait ([v03] account_reply_timeout_s), the create.
    'click:115,300', 'packet:in raw 2@30', 'wait:1000', 'click:322,320', 'wait:1000',
    `type:${account}`, 'key:Tab', 'type:Secret12', 'key:Tab', 'type:Secret12', 'key:Tab', 'type:test user', 'key:Tab',
    'type:home', 'key:Tab', 'type:me', 'click:590,373', 'type:example.com', 'wait:500', 'click:417,435',
    'packet:in OP_ACCOUNT AC_RESULT@30', 'packet:out OP_ACCOUNT AC_NEW@600', 'packet:in OP_ACCOUNT AC_RESULT@30',
    'wait:1000', 'click:400,293', 'wait:1000',
    // Play Game, log in.
    'click:115,340', 'wait:2000', `type:${account}`, 'key:Tab', 'type:Secret12', 'wait:300', 'click:405,402',
    'packet:in OP_LOGIN AC_RESULT@30', 'wait:1000',
    // The character form.
    'click:391,436', 'packet:in OP_CHARACTER AC_RESULT@30', 'wait:1500', ...formSteps(character, skin, refused),
    `shot:created-skin${skin}`, 'click:400,293', 'wait:1000',
    // The first slot into the game, then four steps where the watcher stands.
    'click:530,107', 'packet:in OP_PLAY AC_RESULT@30', 'packet:out OP_PLAY AC_PLAY@120',
    'packet:in OP_PLAY AC_RESULT@30',
    // The safety comment K shows a new character once, then its OK.
    'ingame', 'wait:3000', `shot:ingame-skin${skin}`, 'click:418,197', 'wait:1000',
    // Steps each way (one may face a wall: then K turns and sends no step); the run counts the steps sent.
    'key:ArrowDown@600', 'wait:800', 'key:ArrowUp@600', 'wait:800', 'key:ArrowRight@600', 'wait:800',
    'key:ArrowLeft@600', 'wait:800', 'key:ArrowUp@600', 'wait:800', 'key:ArrowDown@600',
    'wait:1500', `shot:walked-skin${skin}`, `call:watcher-shot-${skin}`, 'wait:1000',
  ];
}

function watcherSteps() {
  const flow = readSteps([join(HERE, 'flows', 'new-player.steps')]);
  const named = (step) => step.replace(/^type:tester$/, 'type:watcher').replace(/^type:heroine$/, 'type:watcher');
  return [...flow.map(named),
    'wait:3000', 'call:watch'];
}

// A two-byte number (base-253 digits plus one, lowest first; 254 ends it).
function decode2(data) {
  const digit = (byte) => (byte === 254 ? null : byte - 1);
  const low = digit(data[0]);
  const high = digit(data[1]);
  return (low ?? 0) + (low === null || high === null ? 0 : 253 * high);
}

// The skin a 0.0.28 client was sent for `name` in its arrivals (OP_PLAYERS AC_UPDATE), or null.
function arrivedSkins(packets, name) {
  const skins = [];
  for (const event of packets) {
    if (event.dir !== 'in' || event.name !== 'OP_PLAYERS AC_UPDATE' || !event.data) continue;
    const data = Array.from(event.data);
    // break, name, break, avatar
    const nameEnd = data.indexOf(BREAK, 1);
    const shown = String.fromCharCode(...data.slice(1, nameEnd));
    if (shown.toLowerCase() !== name.toLowerCase()) continue;
    skins.push(data[nameEnd + AVATAR_SKIN_AT] - 1);
  }
  return skins;
}

async function main() {
  const kBuild = resolve(process.argv[2] ?? '');
  const oldBuild = resolve(process.argv[3] ?? '');
  if (!process.argv[3] || process.argv[3].startsWith('--')) {
    throw new Error('usage: node create-skins.mjs <0.3.29K build> <0.0.28 build>');
  }
  const outDir = resolve(option('--out', join(REPO, 'out', 'e2e-skins')));
  mkdirSync(outDir, { recursive: true });
  const skins = option('--skins', '0,1,2,3,4,5,6,7,8,9,10,11').split(',').map(Number);
  const settings = {
    game: { clients: '0.0.28, 0.3.29', ignore_warp_levels: 'on' },
    security: { password_hash: 'argon2id' },
    server: { activity_log: 'on', view_edge_updates: 'on' },
    v03: { account_reply_timeout_s: 10, boss_bars: 'on', item_lookup: 'on', hotswap: 'on', show_others_tp: 'on',
      skins: 12 },
  };
  // The word filter is read at start-up: a first start makes the database, the word goes in, and the server starts
  // again on it. Python's sqlite3 stands in for the server's connection: the table's column and trigger use the
  // collation and the function the server registers (MYSQL_CI, MYSQL_CHAR; server/sql/schema.sqlite.sql).
  const first = await startGameServer(outDir, settings);
  await first.stop();
  execFileSync('python', ['-I', '-c', [
    'import sqlite3, sys',
    'c = sqlite3.connect(sys.argv[1])',
    'c.create_collation("MYSQL_CI", lambda a, b: (a.lower() > b.lower()) - (a.lower() < b.lower()))',
    'c.create_function("MYSQL_CHAR", 2, lambda s, n: s if s is None else s[:n])',
    'c.execute("INSERT INTO endl_wordfilter (word) VALUES (?)", (sys.argv[2],))',
    'c.commit()',
  ].join('\n'), join(first.root, 'data', 'endless_db.sqlite'), FILTERED], { windowsHide: true, stdio: 'inherit' });
  const game = await startGameServer(outDir, settings, true);
  console.log(`server pid ${game.pid}, ws 127.0.0.1:${game.wsPort}`);
  const serverLog = { some: (test) => game.log.some(test) };
  const results = [];
  let watcherPage = null;
  let releaseWatcher = null;
  const watching = new Promise((done) => { releaseWatcher = done; });
  let watcherIn = null;
  const watcherReady = new Promise((done) => { watcherIn = done; });
  const setup = (build) => ({ 'assets/config/setup.ini': setupIniFor(REPO, game.wsPort, '127.0.0.1',
    clientVersion(build)) });
  try {
    const watcher = runSession({ repo: REPO, root: oldBuild, outDir, name: 'watcher', steps: watcherSteps(),
      overrides: setup(oldBuild), serverLog,
      hooks: { watch: async (page) => { watcherPage = page; watcherIn(); await watching; } } });
    await Promise.race([watcherReady, watcher.then((r) => { throw new Error(`watcher ended: ${r.errors}`); })]);
    for (const skin of skins) {
      const account = `skinplayer${skin}`;
      // skin 11: the live report, "DevilDan" refused, then another name in the same form
      const refused = skin === 11 ? 'DevilDan' : '';
      const character = skin === 11 ? 'DanielDan' : `Skin${'abcdefghijkl'[skin]}player`;
      const shot = { [`watcher-shot-${skin}`]: async () => saveFrame(watcherPage,
        join(outDir, `watcher-skin${skin}.png`)) };
      // A step that fails ends the session with a throw (lib/session.mjs); the server's log still says what happened.
      const result = await runSession({ repo: REPO, root: kBuild, outDir, name: `k-skin${skin}`,
        steps: kSteps(account, character, skin, refused), overrides: setup(kBuild), serverLog, hooks: shot })
        .catch((error) => ({ errors: [String(error.message ?? error)], packets: null }));
      // CHARACTER RESULT's codes after the form opened: 4 not approved, 5 created (Packets.h CharacterReply)
      const replies = (result.packets?.events ?? []).filter((e) => e.dir === 'in' && e.name === 'OP_CHARACTER AC_RESULT'
        && e.data).map((e) => decode2(e.data)).filter((code) => code < 10);
      const created = game.log.some((line) => line.includes('character created')
        && line.includes(`account=${account}`));
      const entered = game.log.some((line) => line.includes('enter game') && line.includes(`account=${account}`));
      const dropped = game.log.some((line) => line.includes('disconnect') && line.includes(`account=${account}`)
        && line.includes('closed by the server'));
      // The CHARACTER NEW the client sent, as bytes after the sequence byte and as the server reads them (Packets.cpp
      // OP_CHARACTER AC_NEW: session, gender, hair style, hair colour, skin, 2 bytes each, then the name in breaks).
      const sent = (result.packets?.events ?? [])
        .filter((e) => e.dir === 'out' && e.name === 'OP_CHARACTER AC_NEW' && e.data)
        .map((e) => {
          const d = Array.from(e.data);
          const name = String.fromCharCode(...d.slice(11, d.indexOf(BREAK, 11)));
          return { bytes: d.map((b) => b.toString(16).padStart(2, '0')).join(' '), gender: decode2(d.slice(2, 4)),
            style: decode2(d.slice(4, 6)), colour: decode2(d.slice(6, 8)), skin: decode2(d.slice(8, 10)), name };
        });
      const fieldsOk = sent.length > 0 && sent.every((s) => s.skin === skin && s.style === 2
        && s.colour === skin % 10 && s.gender === (refused ? 1 : 0));
      const steps = (result.packets?.events ?? []).filter((e) => e.dir === 'out' && e.family === 6).length; // OP_MOVE
      const expectedReplies = refused ? [4, 4, 5] : [5];
      const repliesOk = JSON.stringify(replies) === JSON.stringify(expectedReplies);
      results.push({ skin, account, character, created, entered, dropped, replies, repliesOk, sent, fieldsOk, steps,
        errors: result.errors });
    }
    // The watcher's session ends once released; its packets are the arrivals it was sent.
    releaseWatcher();
    const seen = await watcher;
    for (const r of results) {
      r.shownSkins = arrivedSkins(seen.packets?.events ?? [], r.character);
      r.watcherErrors = seen.errors;
    }
  } finally {
    releaseWatcher();
    await game.stop();
    writeFileSync(join(outDir, 'server.log'), game.log.join('\n') + '\n');
  }
  return results;
}

main().then((results) => {
  let ok = true;
  for (const r of results) {
    const expected = r.skin < 4 ? r.skin : 0;
    const shown = r.shownSkins.length > 0 && r.shownSkins.every((s) => s === expected);
    const kPass = r.created && r.entered && !r.dropped && r.repliesOk && r.fieldsOk && r.steps >= 4
      && r.errors.length === 0;
    for (const s of r.sent) {
      console.log(`  CHARACTER NEW sent: ${s.bytes} = gender ${s.gender}, style ${s.style}, colour ${s.colour},`
        + ` skin ${s.skin}, name ${s.name}`);
    }
    ok = ok && kPass && shown;
    console.log(`skin ${r.skin} (${r.character}): K ${kPass ? 'PASS' : 'FAIL'} replies=${JSON.stringify(r.replies)}`
      + ` created=${r.created} entered=${r.entered} steps=${r.steps} dropped=${r.dropped}; 0.0.28 watcher ${shown
      ? 'PASS' : 'FAIL'} shown skin ${JSON.stringify(r.shownSkins)} (expected ${expected})`
      + `${r.errors.length ? ` errors=${r.errors.join(' | ')}` : ''}`);
  }
  if (results[0]?.watcherErrors?.length) {
    ok = false;
    console.log(`watcher errors: ${results[0].watcherErrors.join(' | ')}`);
  }
  console.log(ok ? 'CREATE-SKINS RESULT ok' : 'CREATE-SKINS RESULT FAIL');
  process.exitCode = ok ? 0 : 1;
}).catch((error) => {
  console.error(error);
  console.log('CREATE-SKINS RESULT FAIL');
  process.exitCode = 1;
});
