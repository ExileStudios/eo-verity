// Reads the game's packets off the browser's WebSocket, the way the client itself reads them
// (client/game/Packetcontrols.cpp, Client::ReceiveData and Client::HandleRawPacket), so a run can show which
// family/action pairs went each way. The tap only reads; the client sees the same bytes.
//
// A frame is a two-byte length (base-253 digits plus one, lowest first) and that many bytes. A frame that starts
// with 255 255 is raw (the init exchange and the file transfers). Any other frame has its high bits flipped and is
// scrambled with a key from the init reply; once undone, the first byte is the action and the second the family.

import { createHash } from 'node:crypto';

const BASE = 253;
const CHAT_FAMILY = 18;
// OP_ACCOUNT and OP_LOGIN: their packets carry a password, so not even a digest of them is kept.
const SECRET_FAMILIES = new Set([2, 4]);

const ACTIONS = { 1: 'AC_REQUEST', 2: 'AC_CONFIRM', 3: 'AC_RESULT', 4: 'AC_DELETE', 5: 'AC_UPDATE', 6: 'AC_NEW',
  7: 'AC_ADD', 8: 'AC_SET', 9: 'AC_GET', 10: 'AC_DO', 11: 'AC_BUY', 12: 'AC_SELL', 13: 'AC_OPEN', 14: 'AC_CLOSE',
  15: 'AC_PLAY', 16: 'AC_HIT', 17: 'AC_CAST', 18: 'AC_LIST', 20: 'AC_PRIVATE', 21: 'AC_PUBLIC', 22: 'AC_GLOBAL',
  23: 'AC_SYSTEM', 24: 'AC_DROP', 25: 'AC_JUNK', 26: 'AC_GIVE', 27: 'AC_PICKUP', 28: 'AC_REMOVE', 29: 'AC_RANK',
  30: 'AC_SELF', 31: 'AC_TARGET', 33: 'AC_GROUP', 34: 'AC_TALK', 35: 'AC_SWAP', 200: 'AC_LOGINGET',
  220: 'AC_CONFIG', 240: 'AC_SYN1', 241: 'AC_SYN2', 242: 'AC_SYN3', 243: 'AC_SYN4', 244: 'AC_SYN5',
  250: 'AC_ERROR' };

const FAMILIES = { 1: 'OP_SECURITY', 2: 'OP_ACCOUNT', 3: 'OP_CHARACTER', 4: 'OP_LOGIN', 5: 'OP_PLAY', 6: 'OP_MOVE',
  7: 'OP_DIR', 8: 'OP_SIT', 9: 'OP_EMOTE', 11: 'OP_ATTACK', 12: 'OP_MAGIC', 13: 'OP_SHOP', 14: 'OP_ITEM',
  16: 'OP_SKILL', 17: 'OP_PCHAT', 18: 'OP_CHAT', 19: 'OP_MAP', 21: 'OP_MUSIC', 22: 'OP_PLAYERS', 23: 'OP_PLAYER',
  24: 'OP_GROUP', 25: 'OP_REFRESH', 26: 'OP_NPC', 27: 'OP_PLAYERRANGE', 28: 'OP_NPCRANGE', 29: 'OP_RANGE',
  30: 'OP_PAPERDOLL', 31: 'OP_EFFECT', 32: 'OP_TRADE', 33: 'OP_CHEST', 34: 'OP_DOOR', 35: 'OP_SYSTEM',
  36: 'OP_BANK', 37: 'OP_LOCKER', 38: 'OP_BARBER', 39: 'OP_GUILD', 40: 'OP_SOUND', 41: 'OP_REST', 42: 'OP_GAMEBAR',
  43: 'OP_MSGBOARD', 44: 'OP_M_NPC', 45: 'OP_ARENA', 46: 'OP_PRIEST', 47: 'OP_LAW', 48: 'OP_ADMIN', 49: 'OP_INN',
  50: 'OP_QUEST', 51: 'OP_BOOK', 52: 'OP_BOSS', 249: 'OP_CAPTCHA' };

// The raw kinds HandleRawPacket hands to the packet processor, as the family/action it dispatches them under.
const RAW_DISPATCH = { 4: [8, 19], 5: [240, 5], 6: [241, 5], 7: [242, 5], 8: [243, 5], 12: [244, 5], 9: [18, 22],
  10: [6, 19], 11: [3, 22] };

export function pairName(family, action) {
  return `${FAMILIES[family] ?? `OP_${family}`} ${ACTIONS[action] ?? `AC_${action}`}`;
}

/** A number in the game's encoding: base-253 digits, lowest first, each one more than its value (254 is 0 too). */
export function decodeNumber(bytes) {
  let value = 0;
  for (let i = bytes.length - 1; i >= 0; i -= 1) value = value * BASE + ((bytes[i] === 254 ? 1 : bytes[i]) - 1);
  return value;
}

function decodeLength(bytes) {
  let length = 0;
  for (let i = 0; i < 2; i += 1) {
    if (bytes[i] === 254 || bytes[i] === 0) break;
    length += (bytes[i] - 1) * (i === 0 ? 1 : BASE);
  }
  return length;
}

/** Client::UnscrambleBytes: odd places in order, the rest from the end, then runs divisible by the key reversed. */
function unscramble(divisor, data) {
  const queue = [];
  const stack = [];
  data.forEach((byte, at) => (at % 2 === 0 ? queue : stack).push(byte));
  while (stack.length) queue.push(stack.pop());
  const result = [];
  for (const byte of queue) {
    if (byte % divisor === 0) {
      stack.push(byte);
    } else {
      while (stack.length) result.push(stack.pop());
      result.push(byte);
    }
  }
  while (stack.length) result.push(stack.pop());
  return result;
}

const unflip = (data) => data.map((byte) => (byte === 128 ? 128 : (byte + 128) & 0xff));

/**
 * Taps one page's game WebSocket. Returns { events, counts() }: events are { t, dir: 'in'|'out', family, action,
 * name, raw, length, text (OP_CHAT only) } in arrival order; counts() gives { 'in OP_X AC_Y': n, ... }.
 */
export function tapPackets(page, startedAt = Date.now()) {
  const events = [];
  // Each WebSocket the page opened: its URL (the scheme, host, port and path the client built) and when.
  const sockets = [];
  let receiveKey = 0;
  let sendKey = 0;
  const handle = (dir, payload, pending) => {
    const bytes = [...pending, ...(typeof payload === 'string' ? Buffer.from(payload, 'latin1') : payload)];
    let rest = bytes;
    while (rest.length >= 3) {
      const length = 2 + decodeLength(rest);
      if (rest.length < length) break;
      const frame = rest.slice(2, length);
      rest = rest.slice(length);
      const t = Date.now() - startedAt;
      if (frame[0] === 255 && frame[1] === 255) {
        const kind = frame[2];
        if (dir === 'in' && kind === 2 && frame.length >= 12) {
          receiveKey = frame[5];
          sendKey = frame[6];
        }
        const [action, family] = RAW_DISPATCH[kind] ?? [0, 0];
        events.push({ t, dir, raw: kind, family, action, name: family ? pairName(family, action) : `raw ${kind}`,
          length: frame.length });
        continue;
      }
      const key = dir === 'in' ? receiveKey : sendKey;
      if (!key) {
        events.push({ t, dir, raw: -1, family: 0, action: 0, name: 'before keys', length: frame.length });
        continue;
      }
      const plain = unscramble(key, unflip(frame));
      const event = { t, dir, family: plain[1], action: plain[0], name: pairName(plain[1], plain[0]),
        length: frame.length };
      // A digest of the payload (after the sequence byte the client adds), so two runs can be compared packet by
      // packet (probe-compare.mjs). Never for the account and login families, whose packets carry a password.
      if (!SECRET_FAMILIES.has(plain[1])) {
        event.digest = createHash('sha256').update(Buffer.from(plain.slice(dir === 'out' ? 3 : 2))).digest('hex')
          .slice(0, 16);
        // The payload, for a step that reads it (lib/hunt.mjs: a kill's drop; create-skins.mjs: the create's fields):
        // what the server sent after the action and family, what the client sent after its sequence byte too; kept
        // out of NAME-packets.json.
        Object.defineProperty(event, 'data', { value: plain.slice(dir === 'out' ? 3 : 2) });
      }
      // A chat line's text (the printable run that ends the packet, after the action, family and sequence bytes), so
      // a run can check what was typed arrived whole. Only OP_CHAT: the login packet carries a password, never kept.
      if (plain[1] === CHAT_FAMILY) {
        let start = plain.length;
        while (start > 3 && plain[start - 1] >= 32 && plain[start - 1] < 127) start -= 1; // after the sequence byte
        event.text = String.fromCharCode(...plain.slice(start));
      }
      events.push(event);
    }
    return rest;
  };
  // Text frames are the extension lines (docs/server/PROTOCOL-EXT.md), not EO bytes: only their verb and outcome are
  // kept (`text resume-result ok`), never a field's value (a token is a credential).
  const text = (dir, payload) => {
    const words = payload.split(' ');
    const outcome = words.slice(1).find((word) => !word.includes('=')) ?? '';
    const reason = /reason=([a-z_]+)/.exec(payload);
    events.push({ t: Date.now() - startedAt, dir, family: 0, action: 0, length: payload.length,
      name: ['text', words[0], outcome, reason ? reason[1] : ''].filter(Boolean).join(' ') });
  };
  page.on('websocket', (socket) => {
    sockets.push({ t: Date.now() - startedAt, url: socket.url() });
    let pendingIn = [];
    let pendingOut = [];
    socket.on('framereceived', ({ payload }) => {
      if (typeof payload === 'string') text('in', payload);
      else pendingIn = handle('in', payload, pendingIn);
    });
    socket.on('framesent', ({ payload }) => {
      if (typeof payload === 'string') text('out', payload);
      else pendingOut = handle('out', payload, pendingOut);
    });
  });
  return {
    events,
    sockets,
    counts() {
      const counts = {};
      for (const event of events) {
        const key = `${event.dir} ${event.name}`;
        counts[key] = (counts[key] ?? 0) + 1;
      }
      return counts;
    },
  };
}
