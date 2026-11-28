// Launches the configured browser headless, reports its version, and closes it. Usage: node browser-check.mjs
import { findBrowser, launchHeadless } from './lib/browser.mjs';

const started = Date.now();
try {
  const browser = await launchHeadless();
  console.log(`browser ${findBrowser()} version ${browser.version()} launched in ${Date.now() - started} ms`);
  await browser.close();
} catch (error) {
  console.log(`browser ${findBrowser()} failed after ${Date.now() - started} ms: ${error.message.split('\n')[0]}`);
  process.exitCode = 1;
}
