// A self-signed certificate for the harness's https page and wss:// listeners (tests/e2e/operator.mjs), made once per
// folder with OpenSSL (VERITY_OPENSSL names the executable; `openssl` on PATH otherwise, as Git for Windows has it).
// It names the harness's mapped host and loopback; the browser of a session that uses it takes any certificate
// (lib/session.mjs `tls`), so it never has to be trusted anywhere else. It lives under out/ and is never committed.
import { execFileSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';

const DAYS = 7;

/** The certificate and key in `dir` (cert.pem, key.pem), made for `names` if missing. Returns their paths and PEMs. */
export function selfSignedCertificate(dir, names) {
  const certFile = join(dir, 'cert.pem');
  const keyFile = join(dir, 'key.pem');
  if (!existsSync(certFile) || !existsSync(keyFile)) {
    mkdirSync(dir, { recursive: true });
    const altNames = [...names.map((name) => `DNS:${name}`), 'DNS:localhost', 'IP:127.0.0.1'].join(',');
    execFileSync(process.env.VERITY_OPENSSL || 'openssl', ['req', '-x509', '-newkey', 'rsa:2048', '-nodes',
      '-keyout', keyFile, '-out', certFile, '-days', String(DAYS), '-subj', `/CN=${names[0] ?? 'localhost'}`,
      '-addext', `subjectAltName=${altNames}`], { windowsHide: true, stdio: 'pipe' });
  }
  return { certFile, keyFile, cert: readFileSync(certFile), key: readFileSync(keyFile) };
}
