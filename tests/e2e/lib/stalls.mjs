// What holds the game up while it plays (stalls.mjs): every interval over STALL_MS in which the game's loop could not
// go on, and what it was waiting for. Two kinds, both seen by the player as a picture that stops:
//   - a wait: the game's own call into the page's asset store (Module.verityAssets: a bitmap, a lazy file, the map
//     prefetch) suspends its loop (JSPI) until the bytes are here. Reads that follow one another within CHAIN_MS (the
//     game went straight from one to the next, in one pass of its loop) are one stall, as long as all of them took.
//     Each read is marked by where its bytes came from: `network` when a request for a pack or lazy file was in
//     flight during it (the page's resource timing), otherwise `local` (memory or IndexedDB, and the inflate);
//   - busy: the page's thread held by one task (the game's own code, a decode, a garbage collection, a burst of
//     packets), seen as a late beat of a BEAT_MS timer.
// It reads only what every build has (the asset store's calls, the frame counter of test builds when there is one),
// so a build from before a change and one after it are measured the same way. The probe goes in once the page has
// started (install) and runs until the page closes; windows are named spans of the session (begin, end).

export const STALL_MS = 8;
export const CHAIN_MS = 3;
export const BEAT_MS = 4;

/** Puts the probe into the page (once). */
export async function installStallProbe(page) {
  await page.waitForFunction(() => window.Module && window.Module.verityAssets, null, { timeout: 120_000 });
  await page.evaluate(({ beatMs }) => {
    if (window.verityStallProbe) return;
    performance.setResourceTimingBufferSize(100_000);
    const probe = { waits: [], beats: [], frames: [], windows: [], open: null };
    window.verityStallProbe = probe;
    const assets = window.Module.verityAssets;
    const describe = {
      bitmap: (path, id) => `${String(path).replace(/^.*\/gfx\//, 'gfx/')}#${id}`,
      read: (path) => String(path).replace(/^\/game\//, ''),
      prefetched: () => 'map prefetch (A013)',
    };
    for (const name of Object.keys(describe)) {
      const call = assets[name];
      if (typeof call !== 'function') continue;
      assets[name] = async (...args) => {
        const start = performance.now();
        try {
          return await call(...args);
        } finally {
          if (probe.waits.length < 200_000) {
            probe.waits.push({ kind: name, what: describe[name](...args), start, end: performance.now() });
          }
        }
      };
    }
    // What each map prefetch asked for (a library and how many bitmaps), the A013 waits' contents.
    probe.asked = [];
    const prefetch = assets.prefetch;
    if (typeof prefetch === 'function') {
      assets.prefetch = (path, ids) => {
        if (probe.asked.length < 20_000) {
          probe.asked.push({ what: describe.bitmap(path, ''), count: ids?.length ?? 0, at: performance.now() });
        }
        return prefetch(path, ids);
      };
    }
    // A beat every BEAT_MS: a gap well past it is a task that held the thread.
    let last = performance.now();
    setInterval(() => {
      const now = performance.now();
      if (now - last > beatMs * 3 && probe.beats.length < 100_000) probe.beats.push({ start: last, end: now });
      last = now;
    }, beatMs);
    // The game's frame counter (test builds: Module.verityFrame.serial, one a Present), sampled every refresh.
    let serial = -1;
    const sample = (now) => {
      const current = window.Module.verityFrame?.serial ?? -1;
      if (current !== serial && probe.frames.length < 400_000) probe.frames.push(now);
      serial = current;
      requestAnimationFrame(sample);
    };
    requestAnimationFrame(sample);
  }, { beatMs: BEAT_MS });
}

/** Starts the named window. */
export async function beginWindow(page, name) {
  await page.evaluate((label) => {
    const probe = window.verityStallProbe;
    probe.open = { name: label, start: performance.now() };
  }, name);
}

/** Ends the open window. */
export async function endWindow(page) {
  await page.evaluate(() => {
    const probe = window.verityStallProbe;
    if (probe.open) probe.windows.push({ ...probe.open, end: performance.now() });
    probe.open = null;
  });
}

// The browser's own trace of the page's main thread (Chrome only): what each task that held it longer than STALL_MS
// was doing, by the trace events inside it (the game's wasm resumed from a wait, a timer, an IndexedDB or network
// callback, a garbage collection, a paint).
const TRACE_CATEGORIES = ['devtools.timeline', 'disabled-by-default-devtools.timeline', 'v8', 'v8.execute',
  'disabled-by-default-v8.gc', 'blink', 'loading'].join(',');

/** Starts tracing the page; the returned function stops it and resolves to its long tasks (traceLongTasks). */
export async function startTrace(page) {
  const cdp = await page.context().newCDPSession(page);
  const events = [];
  cdp.on('Tracing.dataCollected', (message) => events.push(...message.value));
  await cdp.send('Tracing.start', { categories: TRACE_CATEGORIES, transferMode: 'ReportEvents' });
  return async () => {
    const finished = new Promise((resolvePromise) => cdp.once('Tracing.tracingComplete', resolvePromise));
    await cdp.send('Tracing.end');
    await finished;
    await cdp.detach();
    return traceLongTasks(events);
  };
}

/** The main thread's tasks over STALL_MS: { ms, inside: [[what, ms], ...] }, the longest first. */
export function traceLongTasks(events) {
  const main = events.find((event) => event.name === 'thread_name' && event.args?.name === 'CrRendererMain');
  if (!main) return [];
  const own = events.filter((event) => event.pid === main.pid && event.tid === main.tid && event.ph === 'X'
    && typeof event.dur === 'number');
  const tasks = own.filter((event) => event.name === 'RunTask' && event.dur > STALL_MS * 1000);
  const label = (event) => {
    const data = event.args?.data ?? {};
    const detail = data.functionName || data.url?.replace(/^.*\//, '') || data.type || '';
    return detail ? `${event.name} ${detail}` : event.name;
  };
  return tasks.map((task) => {
    const inside = new Map();
    for (const event of own) {
      if (event === task || event.ts < task.ts || event.ts + event.dur > task.ts + task.dur) continue;
      if (event.dur < 500) continue;
      const key = label(event);
      inside.set(key, (inside.get(key) ?? 0) + event.dur / 1000);
    }
    return { ms: round(task.dur / 1000), inside: [...inside].sort((a, b) => b[1] - a[1]).slice(0, 8)
      .map(([what, ms]) => [what, round(ms)]) };
  }).sort((a, b) => b.ms - a.ms);
}

/** Everything the probe saw, with the page's resource timing of the asset requests. */
export async function collectStalls(page) {
  return page.evaluate(() => {
    const probe = window.verityStallProbe;
    const requests = performance.getEntriesByType('resource')
      .filter((entry) => /\/(verity\/egf\/|verity\/startup\/|sfx\/|mfx\/|jbox\/|gfx\/|verity\/music\/)/
        .test(entry.name))
      .map((entry) => ({ url: entry.name.replace(/^.*?\/assets[^/]*\//, '').split('?')[0], start: entry.startTime,
        end: entry.responseEnd, bytes: entry.encodedBodySize, transferred: entry.transferSize }));
    return { waits: probe.waits, beats: probe.beats, frames: probe.frames, windows: probe.windows, requests,
      asked: probe.asked ?? [] };
  });
}

const round = (ms) => Math.round(ms * 10) / 10;

/**
 * The stalls of one window: [{ start, ms, kind: 'wait'|'busy', causes: [...] }], longest first, every one over
 * STALL_MS; and the window's summary. Waits that run into a busy stretch are one stall.
 */
export function analyseWindow(data, window) {
  const inside = (item) => item.end > window.start && item.start < window.end;
  const requests = data.requests;
  // A request that began during the read, or one already on its way that the read waited for (it ended as the read
  // did): a read answered from memory while a prefetch's request happened to be in flight is local.
  const fromNetwork = (wait) => requests.some((request) => (request.start >= wait.start - 0.5
    && request.start < wait.end) || (request.end > wait.start && request.end <= wait.end + 0.5
    && wait.end - request.end < 5));
  const waits = data.waits.filter(inside).sort((a, b) => a.start - b.start);
  const spans = [];
  for (const wait of waits) {
    const cause = { kind: wait.kind, what: wait.what, ms: round(wait.end - wait.start),
      from: wait.kind === 'prefetched' ? 'map' : fromNetwork(wait) ? 'network' : 'local' };
    const last = spans[spans.length - 1];
    if (last && wait.start - last.end < CHAIN_MS) {
      last.end = Math.max(last.end, wait.end);
      last.causes.push(cause);
    } else {
      spans.push({ start: wait.start, end: wait.end, kind: 'wait', causes: [cause] });
    }
  }
  // The longest stretch the game waited on assets alone, and the longest single task that held the thread.
  const longestWait = Math.max(0, ...spans.map((span) => span.end - span.start));
  const busy = data.beats.filter(inside);
  const longestBusy = Math.max(0, ...busy.map((beat) => beat.end - beat.start));
  for (const beat of busy) {
    spans.push({ start: beat.start, end: beat.end - 0, kind: 'busy', causes: [{ kind: 'busy',
      what: 'the page thread held by one task', ms: round(beat.end - beat.start) }] });
  }
  spans.sort((a, b) => a.start - b.start);
  const merged = [];
  for (const span of spans) {
    const last = merged[merged.length - 1];
    if (last && span.start - last.end < CHAIN_MS) {
      last.end = Math.max(last.end, span.end);
      last.causes.push(...span.causes);
      if (last.kind !== span.kind) last.kind = 'wait+busy';
    } else {
      merged.push({ ...span, causes: [...span.causes] });
    }
  }
  const stalls = merged
    .map((span) => ({ start: round(span.start), ms: round(span.end - span.start), kind: span.kind,
      causes: span.causes }))
    .filter((stall) => stall.ms > STALL_MS)
    .sort((a, b) => b.ms - a.ms);
  const frames = data.frames.filter((time) => time >= window.start && time <= window.end);
  let frameGap = 0;
  for (let i = 1; i < frames.length; i += 1) frameGap = Math.max(frameGap, frames[i] - frames[i - 1]);
  const bitmapWaits = waits.filter((wait) => wait.kind === 'bitmap');
  const networkWaits = waits.filter((wait) => wait.kind !== 'prefetched' && fromNetwork(wait));
  return {
    name: window.name,
    seconds: round((window.end - window.start) / 1000),
    longestStallMs: stalls.length ? stalls[0].ms : 0,
    stallsOver8Ms: stalls.length,
    longestWaitMs: round(longestWait),
    longestBusyMs: round(longestBusy),
    reads: waits.filter((wait) => wait.kind !== 'prefetched').length,
    bitmapReads: bitmapWaits.length,
    networkReads: networkWaits.length,
    fromTheNetwork: networkWaits.slice(0, 40).map((wait) => `${wait.what} ${round(wait.end - wait.start)} ms`),
    longestReadMs: round(Math.max(0, ...waits.filter((wait) => wait.kind !== 'prefetched')
      .map((wait) => wait.end - wait.start))),
    longestFrameGapMs: round(frameGap),
    frames: frames.length,
    stalls: stalls.slice(0, 20),
  };
}

/** The bytes each asset request brought, by pack or file, over the whole session. */
export function bytesByAsset(data) {
  const sums = {};
  for (const request of data.requests) {
    const key = request.url;
    sums[key] ??= { requests: 0, bytes: 0 };
    sums[key].requests += 1;
    sums[key].bytes += request.bytes;
  }
  return sums;
}
