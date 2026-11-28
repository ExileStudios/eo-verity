// Test data for a stopped e2e server: columns of named characters (an admin level, an inventory, gold) set before a
// flow. The database's triggers use the server's own SQL functions, so the change goes through the server's tools:
// verity-dbtool export, the values edited in the dump, verity-dbtool import into a new file, a check that only the
// asked columns changed, then the new file replaces the old one.
import { execFileSync } from 'node:child_process';
import { readFileSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const HEAD = 'INSERT INTO `endl_characters` (';
const VALUES = ' VALUES (';

/** One value list of an INSERT, split at the commas outside quoted strings. */
function splitValues(text) {
  const values = [];
  let current = '';
  let quoted = false;
  let escaped = false;
  for (const ch of text) {
    if (quoted) {
      current += ch;
      if (escaped) escaped = false;
      else if (ch === '\\') escaped = true;
      else if (ch === "'") quoted = false;
    } else if (ch === "'") {
      quoted = true;
      current += ch;
    } else if (ch === ',') {
      values.push(current);
      current = '';
    } else {
      current += ch;
    }
  }
  values.push(current);
  return values;
}

/**
 * The character rows of a dump: { name: { columns, values, line } }, by the name in lower case: the server matches
 * names without case (MYSQL_CI) and a 0.3.29K character keeps the capitals it was typed with (A-V03-NAMES).
 */
function characterRows(lines) {
  const rows = {};
  lines.forEach((line, index) => {
    if (!line.startsWith(HEAD)) return;
    const columns = line
      .slice(HEAD.length, line.indexOf(')'))
      .split(',')
      .map((column) => column.replaceAll('`', ''));
    const start = line.indexOf(VALUES) + VALUES.length;
    const end = line.lastIndexOf(');');
    const values = splitValues(line.slice(start, end));
    if (values.length !== columns.length) throw new Error(`column count mismatch in line ${index + 1}`);
    const name = values[columns.indexOf('name')].replaceAll("'", '');
    rows[name.toLowerCase()] = { columns, values, index, start, end };
  });
  return rows;
}

/** The SQL literal of a string value. */
export function sqlString(text) {
  return `'${text.replaceAll('\\', '\\\\').replaceAll("'", "\\'")}'`;
}

// A guild row as the export writes it: every column in the table's order (server/sql/schema.sqlite.sql).
const GUILD_COLUMNS = ['ident', 'tag', 'name', 'description', 'money', 'signup', 'strength', 'wisdom', 'intelligence',
  'agility', 'constitution', 'charisma', 'rank1', 'rank2', 'rank3', 'rank4', 'rank5', 'rank6', 'rank7', 'rank8',
  'rank9'];
const GUILD_TEXT = new Set(['tag', 'name', 'description', 'signup', 'rank1', 'rank2', 'rank3', 'rank4', 'rank5',
  'rank6', 'rank7', 'rank8', 'rank9']);
const GUILD_HEAD = 'INSERT INTO `endl_guilds` (';
// The export writes the tables in name order, so a new guild row goes before the first row of a later table.
const tableOf = (line) => (line.startsWith('INSERT INTO `') ? line.slice(13, line.indexOf('`', 13)) : null);

/** The export's line for a guild: { tag, name, ... } over the column defaults, ident given. */
function guildLine(ident, guild) {
  const row = { ident, money: 0, signup: '2026-01-01', strength: 0, wisdom: 0, intelligence: 0, agility: 0,
    constitution: 0, charisma: 0, description: '', ...guild };
  for (let rank = 1; rank <= 9; rank += 1) row[`rank${rank}`] ??= '';
  const values = GUILD_COLUMNS.map((column) => (GUILD_TEXT.has(column) ? sqlString(String(row[column]))
    : String(row[column])));
  return `${GUILD_HEAD}${GUILD_COLUMNS.map((column) => `\`${column}\``).join(',')}) VALUES (${values.join(',')});`;
}

/**
 * Puts guilds into the dump's lines: a guild of the same tag is replaced, a new one follows the last guild row
 * (ident one more than the largest).
 */
function placeGuilds(lines, guilds) {
  for (const guild of guilds) {
    const tagOf = (line) => splitValues(line.slice(line.indexOf(VALUES) + VALUES.length, line.lastIndexOf(');')))[1];
    const same = lines.findIndex((line) => line.startsWith(GUILD_HEAD)
      && tagOf(line).toUpperCase() === sqlString(guild.tag).toUpperCase());
    const idents = lines.filter((line) => line.startsWith(GUILD_HEAD))
      .map((line) => Number(splitValues(line.slice(line.indexOf(VALUES) + VALUES.length))[0]));
    if (same >= 0) {
      const ident = Number(splitValues(lines[same].slice(lines[same].indexOf(VALUES) + VALUES.length))[0]);
      lines[same] = guildLine(ident, guild);
      continue;
    }
    let at = lines.findIndex((line) => tableOf(line) !== null && tableOf(line) > 'endl_guilds');
    if (at < 0) at = lines.length;
    lines.splice(at, 0, guildLine(Math.max(0, ...idents) + 1, guild));
  }
}

/** An inventory blob from [[itemId, amount], ...]: `id:amount:` per item, then EOF. */
export function inventoryBlob(items) {
  return sqlString(`${items.map(([id, amount]) => `${id}:${amount}:`).join('')}EOF`);
}

// The server reads each of these lists as its column and the next one joined (the second holds what did not fit in
// 255 characters), so a list a seed gives is the whole list: its continuation is emptied unless the seed sets it too.
const CONTINUED = { invblob: 'invblob2', invblob3: 'invblob4', questblob: 'questblob2', skillblob: 'skillblob2' };

/** The edits of one character, with the continuation of every list it sets emptied (CONTINUED). */
function withWholeLists(columns) {
  const whole = { ...columns };
  for (const [first, next] of Object.entries(CONTINUED)) {
    if (first in whole && !(next in whole)) whole[next] = sqlString('');
  }
  return whole;
}

/**
 * Sets columns of characters in the stopped server's database under outDir (startGameServer's folder).
 * edits: { characterName: { column: SQL literal } }, e.g. { hero: { privilege: '4', inventory: inventoryBlob(...) } }.
 * guilds: [{ tag, name, column: value, ... }], each put in as a new guild or over the guild of its tag.
 */
export function editCharacters(outDir, edits, guilds = []) {
  const dbtool = join(outDir, 'server-bin', 'verity-dbtool.exe');
  const data = join(outDir, 'server-root', 'data');
  const db = join(data, 'endless_db.sqlite');
  const dump = join(data, 'seed-before.sql');
  const check = join(data, 'seed-after.sql');
  const fresh = join(data, 'seed.sqlite');
  const run = (...args) => execFileSync(dbtool, args, { windowsHide: true, stdio: 'pipe' });

  run('export', db, dump);
  // The resume tokens (the server makes their table when it starts; the import's base schema has none) are an
  // earlier session's, expired or of no use to the next: left out.
  const lines = readFileSync(dump, 'latin1').split('\n')
    .filter((line) => !line.startsWith('INSERT INTO `endl_resume_tokens`'));
  const rows = characterRows(lines);
  for (const [name, columns] of Object.entries(edits)) {
    const row = rows[name.toLowerCase()];
    if (!row) throw new Error(`no character ${name}`);
    for (const [column, literal] of Object.entries(withWholeLists(columns))) {
      const at = row.columns.indexOf(column);
      if (at < 0) throw new Error(`endl_characters has no column ${column}`);
      row.values[at] = literal;
    }
    const line = lines[row.index];
    lines[row.index] = line.slice(0, row.start) + row.values.join(',') + line.slice(row.end);
  }
  placeGuilds(lines, guilds);
  const edited = lines.join('\n');
  writeFileSync(dump, edited, 'latin1');
  rmSync(fresh, { force: true });
  run('import', dump, fresh);

  // The import must give back exactly the edited dump: nothing else changed, every edit kept.
  run('export', fresh, check);
  // The comment lines name the exported file, so they are left out of the comparison.
  const content = (text) => text.split('\n').filter((line) => !line.startsWith('--'));
  const after = content(readFileSync(check, 'latin1'));
  const before = content(edited);
  if (after.length !== before.length || after.some((line, index) => line !== before[index])) {
    rmSync(fresh, { force: true });
    throw new Error(`the imported database differs from the edited dump (${check})`);
  }
  rmSync(dump);
  rmSync(check);
  renameSync(fresh, db);
}

/**
 * Sets the characters a seed file names (JSON, { "character": { "column": value } }; a string value is stored as
 * text, a number as is) in the stopped server's database under outDir. A "$guilds" list in the file puts guilds in
 * ([{ "tag": "TST", "name": "Testers", "rank1": "Leader", ... }]; the characters' ident_guild, ident_rank, guild and
 * rank columns make them members). Returns the names seeded.
 */
export function seedCharacters(outDir, file) {
  const { $guilds: guilds = [], ...edits } = JSON.parse(readFileSync(file, 'utf8'));
  for (const columns of Object.values(edits)) {
    for (const [column, value] of Object.entries(columns)) {
      columns[column] = typeof value === 'number' ? String(value) : sqlString(value);
    }
  }
  editCharacters(outDir, edits, guilds);
  return Object.keys(edits);
}
