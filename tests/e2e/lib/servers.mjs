// Local servers for the harness: a static file server and a WebSocket echo server, both bound to 127.0.0.1 on a
// port the OS assigns (port 0), so no port is ever guessed. Port 8078 is refused outright.
import { createHash } from 'node:crypto';
import { appendFileSync, createReadStream, readFileSync, statSync } from 'node:fs';
import { createServer } from 'node:http';
import { createServer as createTlsServer } from 'node:https';
import { extname, join, normalize, resolve } from 'node:path';
import { promisify } from 'node:util';
import { brotliCompress, constants as zlibConstants, gzip } from 'node:zlib';

export const LOOPBACK = '127.0.0.1';
export const FORBIDDEN_PORT = 8078;

// The addresses a server of ours may bind: loopback, or (the author's play session, for a phone on the same network)
// one private or link-local IPv4 literal of this machine. Never 0.0.0.0, never a public address.
const PRIVATE_LAN = /^(10\.\d+|172\.(1[6-9]|2\d|3[01])|192\.168|169\.254)\.\d+\.\d+$/;
export function checkBindHost(host) {
  if (host === LOOPBACK || PRIVATE_LAN.test(host)) return host;
  throw new Error(`refusing to bind ${host}: only 127.0.0.1 or a private LAN address`);
}
const WS_GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11';

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.wasm': 'application/wasm',
  '.json': 'application/json',
  '.data': 'application/octet-stream',
  '.webmanifest': 'application/manifest+json',
  '.png': 'image/png',
  '.svg': 'image/svg+xml',
};

// The ports Chromium refuses to load a page from or connect to (net::ERR_UNSAFE_PORT: its kRestrictedPorts). On a
// machine whose dynamic port range starts low the OS can assign one of them.
export const BROWSER_BLOCKED_PORTS = new Set([1, 7, 9, 11, 13, 15, 17, 19, 20, 21, 22, 23, 25, 37, 42, 43, 53, 69, 77,
  79, 87, 95, 101, 102, 103, 104, 109, 110, 111, 113, 115, 117, 119, 123, 135, 137, 139, 143, 161, 179, 389, 427, 465,
  512, 513, 514, 515, 526, 530, 531, 532, 540, 548, 554, 556, 563, 587, 601, 636, 989, 990, 993, 995, 1719, 1720,
  1723, 2049, 3659, 4045, 4190, 5060, 5061, 6000, 6566, 6665, 6666, 6667, 6668, 6669, 6679, 6697, 10080]);

/** A port a browser of ours can use and we may bind: not 8078, not one Chromium refuses. */
export function usablePort(port) {
  return port !== FORBIDDEN_PORT && !BROWSER_BLOCKED_PORTS.has(port);
}

/** Listens on host (127.0.0.1 or a private LAN address) at port `wanted`, or one the OS assigns that a browser of
 * ours can use; resolves with the port. */
export function listen(server, wanted = 0, host = LOOPBACK) {
  return new Promise((resolvePromise, reject) => {
    if (wanted === FORBIDDEN_PORT) {
      reject(new Error('port 8078 is forbidden'));
      return;
    }
    server.once('error', reject);
    server.listen(wanted, checkBindHost(host), () => {
      const { port } = server.address();
      if (!usablePort(port)) {
        // An assigned port no browser of ours may use (or 8078): given back, and another asked for.
        server.removeListener('error', reject);
        server.close(() => (wanted === 0 ? listen(server, 0, host).then(resolvePromise, reject)
          : reject(new Error(`port ${port} cannot be used`))));
        return;
      }
      resolvePromise(port);
    });
  });
}

// A URL that names its content (?v=HASH) never changes.
const IMMUTABLE = 'public, max-age=31536000, immutable';

// The compressed copies the asset step writes beside a file (verity-assets), in order of preference.
const ENCODINGS = [['br', '.br'], ['gzip', '.gz']];

// The build's own files (page, scripts, wasm) have no copies beside them: compressed once here (brotli at its best
// quality, as for the start-up packs) and kept, as a production host would do at deploy time.
const BUILD_TYPES = new Set(['.html', '.js', '.mjs', '.wasm', '.json']);
const packedBuildFiles = new Map();

// Compressed on the thread pool (a large wasm at the best quality takes seconds; the server keeps answering), once
// per file version; concurrent requests share the work.
const brotliAsync = promisify(brotliCompress);
const gzipAsync = promisify(gzip);
function packBuildFile(file, stat, encoding) {
  const key = `${file}|${stat.mtimeMs}|${stat.size}|${encoding}`;
  if (!packedBuildFiles.has(key)) {
    const raw = readFileSync(file);
    packedBuildFiles.set(key, encoding === 'br'
      ? brotliAsync(raw, { params: {
        [zlibConstants.BROTLI_PARAM_QUALITY]: 11, [zlibConstants.BROTLI_PARAM_LGWIN]: 24,
        [zlibConstants.BROTLI_PARAM_SIZE_HINT]: raw.length } })
      : gzipAsync(raw, { level: 9 }));
  }
  return packedBuildFiles.get(key);
}

/**
 * The copy of `file` to send for the request's Accept-Encoding: { path | body, size, encoding } (identity when
 * none).
 */
async function negotiate(file, stat, acceptEncoding = '') {
  const accepted = acceptEncoding.split(',').map((part) => part.trim().split(';')[0]);
  for (const [encoding, suffix] of ENCODINGS) {
    if (!accepted.includes(encoding)) continue;
    try {
      const packed = statSync(file + suffix);
      if (packed.isFile()) return { path: file + suffix, size: packed.size, encoding };
    } catch {
      // no copy in this encoding
    }
    if (BUILD_TYPES.has(extname(file)) && stat.size >= 1024) {
      const body = await packBuildFile(file, stat, encoding);
      return { body, size: body.length, encoding };
    }
  }
  return { path: file, size: stat.size, encoding: null };
}

/**
 * Serves files under root, and under each mount's folder for URLs that start with its prefix
 * (for example { 'assets/': 'C:/.../assets' }). Paths outside those folders are refused. `overrides` serves given
 * bytes for exact paths instead of a file (a run's own setup.ini, without touching assets/), or a 404 for null; the
 * caller may change the object between sessions. `cache`: let the browser keep files (warm-cache runs); overrides are
 * never cached.
 * `port`: listen there (a port the caller proved free, so a browser cache keyed by origin stays warm across runs);
 * by default the OS assigns one. `host`: the address to bind (checkBindHost), 127.0.0.1 by default.
 * A file with a compressed copy beside it (FILE.br, FILE.gz) is sent in the best encoding the browser accepts.
 * With `cache`, a URL that names its content (?v=HASH, as the page asks for assets) may be kept for a year; other
 * files are revalidated with an ETag. `stats`: an object whose `bytes` and `requests` count what was sent.
 * `served`: an array that receives { path, status } (a 206 also its byte range, `range`) for each file or override
 * answered (200, 206 or 304; the URL's path without its query), so a caller can tell what the browser downloaded.
 * `crashLog`: a file that each crash report the page POSTs to crash-log is appended to (one JSON line, at most
 * CRASH_REPORT_LIMIT bytes each, the file at most CRASH_LOG_LIMIT); `crashes` (an array) also receives them.
 * `tls`: { key, cert } (PEM) to serve https, as an operator's site does. `urlHost`: the host name the returned URL
 * names instead of the bound address (a name the browser maps to it: lib/session.mjs `hostMap`).
 */
const CRASH_REPORT_LIMIT = 32 * 1024;
const CRASH_LOG_LIMIT = 4 * 1024 * 1024;

function receiveCrash(request, response, crashLog, crashes) {
  let body = '';
  let tooLong = false;
  request.setEncoding('utf8');
  request.on('data', (chunk) => {
    if (body.length + chunk.length > CRASH_REPORT_LIMIT) tooLong = true;
    else body += chunk;
  });
  request.on('end', () => {
    if (tooLong) {
      response.writeHead(413).end();
      return;
    }
    const line = `${JSON.stringify({ from: request.socket.remoteAddress, report: body })}\n`;
    if (crashes) crashes.push(body);
    if (crashLog) {
      let size = 0;
      try {
        size = statSync(crashLog).size;
      } catch {
        // no log yet
      }
      if (size + line.length <= CRASH_LOG_LIMIT) appendFileSync(crashLog, line);
    }
    response.writeHead(204).end();
  });
}

export async function startStaticServer(root, mounts = {}, overrides = {},
  { cache = false, port: wanted = 0, host = LOOPBACK, stats = null, crashLog = null, crashes = null, tls = null,
    urlHost = null, served = null } = {}) {
  const roots = Object.entries(mounts).map(([prefix, folder]) => [prefix, resolve(folder)]);
  const handle = async (request, response) => {
    const url = new URL(request.url, 'http://localhost');
    if (request.method === 'POST' && url.pathname === '/crash-log') {
      receiveCrash(request, response, crashLog, crashes);
      return;
    }
    let relative = normalize(decodeURIComponent(url.pathname)).replace(/^([/\\])+/, '').replaceAll('\\', '/');
    if (Object.hasOwn(overrides, relative)) {
      const body = overrides[relative];
      if (body === null) {
        response.writeHead(404, { 'Cache-Control': 'no-store' }).end();
        return;
      }
      // Typed by its name as the files are (the folder's root is its index.html), else plain bytes.
      response.writeHead(200, {
        'Content-Type': MIME[extname(relative || 'index.html')] ?? 'application/octet-stream',
        'Content-Length': body.length,
        'Cache-Control': 'no-store',
      });
      served?.push({ path: url.pathname, status: 200 });
      response.end(body);
      return;
    }
    let base = resolve(root);
    for (const [prefix, folder] of roots) {
      if (relative.startsWith(prefix)) {
        base = folder;
        relative = relative.slice(prefix.length);
        break;
      }
    }
    const file = join(base, relative || 'index.html');
    if (!file.startsWith(base)) {
      response.writeHead(403).end();
      return;
    }
    let stat;
    try {
      stat = statSync(file);
    } catch {
      response.writeHead(404).end();
      return;
    }
    if (!stat.isFile()) {
      response.writeHead(404).end();
      return;
    }
    // A byte range (one bitmap of a graphics library): the file's own bytes, never a compressed copy.
    const range = /^bytes=(\d+)-(\d+)$/.exec(request.headers.range ?? '');
    if (range) {
      const first = Number(range[1]);
      const last = Math.min(Number(range[2]), stat.size - 1);
      if (first > last) {
        response.writeHead(416, { 'Content-Range': `bytes */${stat.size}` }).end();
        return;
      }
      response.writeHead(206, {
        'Content-Type': MIME[extname(file)] ?? 'application/octet-stream',
        'Content-Range': `bytes ${first}-${last}/${stat.size}`,
        'Content-Length': last - first + 1,
        'Cache-Control': cache && url.searchParams.has('v') ? IMMUTABLE : 'no-store',
        'Accept-Ranges': 'bytes',
      });
      if (stats) {
        stats.requests = (stats.requests ?? 0) + 1;
        stats.bytes = (stats.bytes ?? 0) + last - first + 1;
      }
      served?.push({ path: url.pathname, status: 206, range: `${first}-${last}` });
      createReadStream(file, { start: first, end: last }).pipe(response);
      return;
    }
    const sent = await negotiate(file, stat, request.headers['accept-encoding']);
    const etag = `"${stat.size.toString(36)}-${Math.floor(stat.mtimeMs).toString(36)}-${sent.encoding ?? 'id'}"`;
    const headers = {
      'Content-Type': MIME[extname(file)] ?? 'application/octet-stream',
      'Cache-Control': !cache ? 'no-store' : url.searchParams.has('v') ? IMMUTABLE : 'no-cache',
      ETag: etag,
      Vary: 'Accept-Encoding',
    };
    if (sent.encoding) headers['Content-Encoding'] = sent.encoding;
    if (stats) stats.requests = (stats.requests ?? 0) + 1;
    if (cache && request.headers['if-none-match'] === etag) {
      served?.push({ path: url.pathname, status: 304 });
      response.writeHead(304, headers).end();
      return;
    }
    headers['Content-Length'] = sent.size;
    served?.push({ path: url.pathname, status: 200 });
    response.writeHead(200, headers);
    if (stats) stats.bytes = (stats.bytes ?? 0) + sent.size;
    if (request.method === 'HEAD') {
      response.end();
      return;
    }
    if (sent.body) response.end(sent.body);
    else createReadStream(sent.path).pipe(response);
  };
  const server = tls ? createTlsServer(tls, handle) : createServer(handle);
  const port = await listen(server, wanted, host);
  return { server, port, url: `${tls ? 'https' : 'http'}://${urlHost ?? host}:${port}/` };
}

function encodeFrame(opcode, payload) {
  const length = payload.length;
  let header;
  if (length < 126) {
    header = Buffer.from([0x80 | opcode, length]);
  } else if (length < 65536) {
    header = Buffer.alloc(4);
    header[0] = 0x80 | opcode;
    header[1] = 126;
    header.writeUInt16BE(length, 2);
  } else {
    header = Buffer.alloc(10);
    header[0] = 0x80 | opcode;
    header[1] = 127;
    header.writeBigUInt64BE(BigInt(length), 2);
  }
  return Buffer.concat([header, payload]);
}

/** Parses complete client frames from buffer; returns { frames, rest }. Client frames are always masked. */
function decodeFrames(buffer) {
  const frames = [];
  let offset = 0;
  while (buffer.length - offset >= 2) {
    const opcode = buffer[offset] & 0x0f;
    let length = buffer[offset + 1] & 0x7f;
    const masked = (buffer[offset + 1] & 0x80) !== 0;
    let cursor = offset + 2;
    if (length === 126) {
      if (buffer.length < cursor + 2) break;
      length = buffer.readUInt16BE(cursor);
      cursor += 2;
    } else if (length === 127) {
      if (buffer.length < cursor + 8) break;
      length = Number(buffer.readBigUInt64BE(cursor));
      cursor += 8;
    }
    const maskLength = masked ? 4 : 0;
    if (buffer.length < cursor + maskLength + length) break;
    const mask = masked ? buffer.subarray(cursor, cursor + 4) : null;
    cursor += maskLength;
    const payload = Buffer.from(buffer.subarray(cursor, cursor + length));
    if (mask) for (let i = 0; i < payload.length; i += 1) payload[i] ^= mask[i % 4];
    frames.push({ opcode, payload });
    offset = cursor + length;
  }
  return { frames, rest: buffer.subarray(offset) };
}

/** A WebSocket server that echoes each binary or text message back unchanged. */
export async function startEchoServer() {
  const server = createServer((_request, response) => response.writeHead(426).end());
  server.on('upgrade', (request, socket) => {
    const key = request.headers['sec-websocket-key'];
    if (!key) {
      socket.destroy();
      return;
    }
    const accept = createHash('sha1').update(key + WS_GUID).digest('base64');
    socket.write(
      'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n' +
        `Sec-WebSocket-Accept: ${accept}\r\n\r\n`,
    );
    let pending = Buffer.alloc(0);
    socket.on('data', (chunk) => {
      const { frames, rest } = decodeFrames(Buffer.concat([pending, chunk]));
      pending = Buffer.from(rest);
      for (const frame of frames) {
        if (frame.opcode === 0x8) {
          socket.end(encodeFrame(0x8, Buffer.alloc(0)));
          return;
        }
        if (frame.opcode === 0x9) socket.write(encodeFrame(0xa, frame.payload));
        if (frame.opcode === 0x1 || frame.opcode === 0x2) socket.write(encodeFrame(frame.opcode, frame.payload));
      }
    });
    socket.on('error', () => socket.destroy());
  });
  const port = await listen(server);
  return { server, port, url: `ws://${LOOPBACK}:${port}/` };
}
