// Launches the installed Chrome (or Edge) headless through playwright-core. Nothing appears on the desktop:
// headless mode has no window. Every run is one browser at a time, its whole process tree at Idle priority under a
// memory cap and a wall-clock cap, ended with its run (the caller's wrapper: a job object); BROWSER_ARGS keeps the
// browser itself small: one renderer process and no GPU process (the canvas is drawn by the CPU either way).
//
// VERITY_BROWSER_ENGINE=firefox runs Playwright's own Firefox build instead (`node node_modules/playwright-core/cli.js
// install firefox` once), headless too, for the checks that the game runs in Firefox (docs/OPERATING.md, "Run"). The
// Chrome-only parts of a session (its network and CPU throttles, the DevTools counters) are not available there.
// VERITY_FIREFOX_PREFS adds preferences of a player's profile (firefoxPrefs).
import { existsSync } from 'node:fs';
import { chromium, firefox } from 'playwright-core';

const CANDIDATES = [
  'C:/Program Files/Google/Chrome/Application/chrome.exe',
  'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe',
  'C:/Program Files/Microsoft/Edge/Application/msedge.exe',
];

/** 'chromium' (the default: the installed Chrome or Edge) or 'firefox' (Playwright's Firefox). */
export function browserEngine() {
  const engine = process.env.VERITY_BROWSER_ENGINE || 'chromium';
  if (engine !== 'chromium' && engine !== 'firefox') {
    throw new Error(`VERITY_BROWSER_ENGINE is ${engine}: chromium or firefox`);
  }
  return engine;
}

export function findBrowser() {
  const fromEnv = process.env.VERITY_BROWSER;
  if (fromEnv) return fromEnv;
  const found = CANDIDATES.find((path) => existsSync(path));
  if (!found) throw new Error('No Chrome or Edge found; set VERITY_BROWSER to its executable');
  return found;
}

export const BROWSER_ARGS = ['--autoplay-policy=no-user-gesture-required', '--mute-audio',
  '--renderer-process-limit=1', '--disable-gpu', '--disable-extensions', '--no-first-run'];

// Firefox's equivalents of BROWSER_ARGS: sound may start without a click, at volume 0.
const FIREFOX_PREFS = { 'media.autoplay.default': 0, 'media.autoplay.blocking_policy': 0, 'media.volume_scale': '0.0' };

/**
 * Firefox's preferences: FIREFOX_PREFS and those of VERITY_FIREFOX_PREFS, a JSON object (a player's profile, such as
 * {"privacy.resistFingerprinting": true} or {"layout.frame_rate": 144}).
 */
export function firefoxPrefs(env = process.env.VERITY_FIREFOX_PREFS) {
  if (!env) return FIREFOX_PREFS;
  const extra = JSON.parse(env);
  if (!extra || typeof extra !== 'object' || Array.isArray(extra)) {
    throw new Error('VERITY_FIREFOX_PREFS is a JSON object of Firefox preferences');
  }
  return { ...FIREFOX_PREFS, ...extra };
}

/** The launch options for this engine: Chrome's command line `args`, or Firefox's preferences. */
// Playwright's own switches that keep a page in the background running at full speed. A player's browser has none of
// them: VERITY_BROWSER_THROTTLE=1 leaves them out, so a hidden page is throttled as there (timers at most once a
// second, after five minutes once a minute: Chrome's intensive wake-up throttling; tests/e2e/freeze.mjs).
export const BACKGROUND_SWITCHES = ['--disable-background-timer-throttling', '--disable-backgrounding-occluded-windows',
  '--disable-renderer-backgrounding'];

export function launchOptions(args = BROWSER_ARGS) {
  if (browserEngine() === 'firefox') return { headless: true, timeout: 30_000, firefoxUserPrefs: firefoxPrefs() };
  const throttled = process.env.VERITY_BROWSER_THROTTLE === '1' ? { ignoreDefaultArgs: BACKGROUND_SWITCHES } : {};
  return { executablePath: findBrowser(), headless: true, timeout: 30_000, args, ...throttled };
}

/** The playwright-core browser type for this engine. */
export function browserType() {
  return browserEngine() === 'firefox' ? firefox : chromium;
}

/** `args`: the browser's command line, BROWSER_ARGS and any a session adds (lib/session.mjs). */
export async function launchHeadless(args = BROWSER_ARGS) {
  return browserType().launch(launchOptions(args));
}
