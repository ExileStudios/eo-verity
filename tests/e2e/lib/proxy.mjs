// A path-routing WebSocket proxy for the harness, standing in for an operator's nginx or Caddy
// (docs/OPERATING.md, "Site configuration"): it listens on 127.0.0.1 (over TLS with a certificate, as a proxy that
// ends TLS), answers only an upgrade on its one path, and passes that connection to the game server's plain WebSocket
// listener, request and bytes unchanged but for an X-Forwarded-For header. Any other path gets 404, as a proxy with one `location` would.
import { createServer as createHttpServer } from 'node:http';
import { createServer as createHttpsServer } from 'node:https';
import { connect } from 'node:net';
import { listen, LOOPBACK } from './servers.mjs';

/**
 * Starts the proxy. `path`: the one path it forwards (the site's "server.path" and the server's ws_path).
 * `target`: the game server's WebSocket port on 127.0.0.1. `tls`: { key, cert } (PEM) to listen with wss://.
 * Returns { server, port }; close it with server.close().
 */
export async function startPathProxy({ path, target, tls = null }) {
  const refuse = (_request, response) => response.writeHead(404).end();
  const server = tls ? createHttpsServer(tls, refuse) : createHttpServer(refuse);
  server.on('upgrade', (request, socket, head) => {
    if (new URL(request.url, 'http://proxy').pathname !== path) {
      socket.end('HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n');
      return;
    }
    const upstream = connect(target, LOOPBACK, () => {
      const lines = [`${request.method} ${request.url} HTTP/1.1`];
      for (let i = 0; i < request.rawHeaders.length; i += 2) {
        if (request.rawHeaders[i].toLowerCase() !== 'x-forwarded-for') {
          lines.push(`${request.rawHeaders[i]}: ${request.rawHeaders[i + 1]}`);
        }
      }
      const forwarded = request.headers['x-forwarded-for'];
      const peer = request.socket.remoteAddress;
      lines.push(`X-Forwarded-For: ${forwarded ? `${forwarded}, ${peer}` : peer}`);
      upstream.write(`${lines.join('\r\n')}\r\n\r\n`);
      if (head.length) upstream.write(head);
      upstream.pipe(socket);
      socket.pipe(upstream);
    });
    const close = () => {
      upstream.destroy();
      socket.destroy();
    };
    upstream.on('error', close);
    socket.on('error', close);
    upstream.on('close', close);
    socket.on('close', close);
  });
  const port = await listen(server);
  return { server, port };
}
