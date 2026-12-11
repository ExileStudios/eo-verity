// The receive-stall probe (tests/e2e/freeze.mjs): when each WebSocket message reached the page, against when the
// program's loop next came round to read it, over a long session in game.
//
// The client's bytes reach the game only in the application loop (platform/src/legacy/Forms.cpp, TApplication::Run):
// the WebSocket's onmessage queues them (WebSocketTransport.cpp) and wakes the loop's wait, and each pass of the loop
// hands what is queued to the game (TClientSocket::DispatchPending) before it waits again. A pass ends in the wait
// (SdlHost::Wait, WaitForWake), which sets Module.verityWake. So the first wait that starts after a message arrived
// marks a pass that has read it: the time between is how long the message waited for the game.
//
// installFreezeProbe(page) must run before the game connects (the first step of a flow); it replaces the page's
// WebSocket with one that notes every message each way, and watches Module.verityWake. readFreezeProbe(page) returns
// { messages, sends, waits, longest: [{ at, waited }], passes: [{ at, ms }], hidden: [...], verdict fields }.

export async function installFreezeProbe(page) {
  await page.evaluate(() => {
    if (window.verityFreeze) return;
    const state = {
      started: performance.now(),
      messages: 0, // messages received
      bytesIn: 0,
      sends: 0,
      waits: 0, // waits the loop started
      queued: [], // arrival times of the messages no wait has followed yet
      waited: [], // every message's wait for the loop, ms (rounded), in arrival order
      arrivals: [], // every message's arrival, ms since the probe started (rounded)
      passes: [], // loop passes over 250 ms: { at, ms }
      lastWait: 0,
      hidden: [], // visibility changes: { at, state }
      rafGaps: [], // display refreshes over 250 ms apart: { at, ms }
      outs: [], // every send's time, ms since the probe started
    };
    window.verityFreeze = state;
    const now = () => performance.now();
    const Native = window.WebSocket;
    class ProbedWebSocket extends Native {
      constructor(...args) {
        super(...args);
        // Added before the program's own onmessage handler is set, so it runs first, as the message arrives.
        this.addEventListener('message', (event) => {
          const t = now();
          state.messages += 1;
          state.bytesIn += event.data?.byteLength ?? event.data?.length ?? 0;
          state.queued.push(t);
          state.arrivals.push(Math.round(t - state.started));
        });
      }

      send(data) {
        state.sends += 1;
        state.outs.push(Math.round(now() - state.started));
        return super.send(data);
      }
    }
    window.WebSocket = ProbedWebSocket;
    // The loop's waits: SdlHost's WaitForWake sets Module.verityWake when it starts waiting for a message.
    const module = window.Module;
    let wake = module.verityWake ?? null;
    Object.defineProperty(module, 'verityWake', {
      configurable: true,
      get: () => wake,
      set: (value) => {
        wake = value;
        // SdlHost's YieldToPage, a turn of the page between a late wait and the pass that reads the messages.
        if (!value || value.verityYield) return;
        const t = now();
        state.waits += 1;
        if (state.lastWait && t - state.lastWait > 250) {
          state.passes.push({ at: Math.round(state.lastWait - state.started), ms: Math.round(t - state.lastWait) });
        }
        state.lastWait = t;
        for (const arrived of state.queued) state.waited.push(Math.round(t - arrived));
        state.queued.length = 0;
      },
    });
    document.addEventListener('visibilitychange', () => {
      state.hidden.push({ at: Math.round(now() - state.started), state: document.visibilityState });
    });
    let lastFrame = 0;
    const frame = (t) => {
      if (lastFrame && t - lastFrame > 250) {
        state.rafGaps.push({ at: Math.round(lastFrame - state.started), ms: Math.round(t - lastFrame) });
      }
      lastFrame = t;
      requestAnimationFrame(frame);
    };
    requestAnimationFrame(frame);
  });
}

export async function readFreezeProbe(page) {
  return page.evaluate(() => {
    const state = window.verityFreeze;
    if (!state) return null;
    const t = performance.now();
    // Messages still queued count as waiting until now.
    const waited = state.waited.concat(state.queued.map((arrived) => Math.round(t - arrived)));
    const arrivals = state.arrivals;
    const sorted = [...waited].sort((a, b) => a - b);
    const at = (q) => (sorted.length ? sorted[Math.min(sorted.length - 1, Math.floor(q * sorted.length))] : 0);
    const longest = waited
      .map((ms, index) => ({ at: arrivals[index] ?? -1, waited: ms }))
      .sort((a, b) => b.waited - a.waited)
      .slice(0, 20);
    // The longest silences between two messages arriving (onmessage itself stopping: the server or the network).
    const silences = [];
    for (let i = 1; i < arrivals.length; i += 1) {
      const gap = arrivals[i] - arrivals[i - 1];
      if (gap > 2000) silences.push({ at: arrivals[i - 1], ms: gap });
    }
    silences.sort((a, b) => b.ms - a.ms);
    return {
      seconds: Math.round((t - state.started) / 1000),
      messages: state.messages,
      bytesIn: state.bytesIn,
      sends: state.sends,
      waits: state.waits,
      waitedP50: at(0.5),
      waitedP99: at(0.99),
      waitedMax: sorted.length ? sorted[sorted.length - 1] : 0,
      over1s: waited.filter((ms) => ms > 1000).length,
      longest,
      passes: [...state.passes].sort((a, b) => b.ms - a.ms).slice(0, 20),
      passCount: state.passes.length,
      silences: silences.slice(0, 20),
      rafGaps: [...state.rafGaps].sort((a, b) => b.ms - a.ms).slice(0, 20),
      hidden: state.hidden,
      arrivals: state.arrivals,
      waited,
      outs: state.outs,
    };
  });
}

// A hidden page, as Chrome runs one (headless Chrome never hides a page, whatever tab is in front of it): its
// document says hidden, its animation frames stop, and its timers run only at the browser's wake-ups, aligned to
// `alignMs` (1000: Chrome's throttling of a hidden page; 60000: its intensive wake-up throttling, after five minutes
// hidden for a page that plays no sound). A WebSocket message or a posted message still runs at once, as there.
// showPage(page) undoes it: the document is visible again, the held animation frames run, and every held timer runs
// when it was due (at once if it already was).
export async function hidePage(page, alignMs) {
  await page.evaluate((align) => {
    const hide = (window.verityHide ??= (() => {
      const nativeSet = window.setTimeout.bind(window);
      const nativeClear = window.clearTimeout.bind(window);
      const nativeFrame = window.requestAnimationFrame.bind(window);
      const nativeCancelFrame = window.cancelAnimationFrame.bind(window);
      const state = { hidden: false, align: 1000, timers: new Map(), frames: new Map(), nextFrame: -1 };
      // id given out -> { run, due, native }
      window.setTimeout = (run, ms = 0, ...args) => {
        const now = performance.now();
        const due = now + Math.max(0, Number(ms) || 0);
        const fire = state.hidden ? Math.ceil(due / state.align) * state.align : due;
        const entry = { run: () => run(...args), due };
        const id = nativeSet(() => {
          state.timers.delete(id);
          entry.run();
        }, fire - now);
        entry.native = id;
        state.timers.set(id, entry);
        return id;
      };
      window.clearTimeout = (id) => {
        const entry = state.timers.get(id);
        nativeClear(entry ? entry.native : id);
        state.timers.delete(id);
      };
      window.requestAnimationFrame = (run) => {
        if (!state.hidden) return nativeFrame(run);
        const id = state.nextFrame--;
        state.frames.set(id, run);
        return id;
      };
      window.cancelAnimationFrame = (id) => {
        if (state.frames.delete(id)) return;
        nativeCancelFrame(id);
      };
      state.show = () => {
        state.hidden = false;
        const now = performance.now();
        for (const [id, entry] of state.timers) {
          nativeClear(entry.native);
          entry.native = nativeSet(() => {
            state.timers.delete(id);
            entry.run();
          }, Math.max(0, entry.due - now));
        }
        const frames = [...state.frames.values()];
        state.frames.clear();
        for (const run of frames) nativeFrame(run);
      };
      state.hide = (alignTo) => {
        state.hidden = true;
        state.align = alignTo;
        const now = performance.now();
        for (const [id, entry] of state.timers) {
          nativeClear(entry.native);
          const fire = Math.ceil(entry.due / alignTo) * alignTo;
          entry.native = nativeSet(() => {
            state.timers.delete(id);
            entry.run();
          }, Math.max(0, fire - now));
        }
      };
      return state;
    })());
    const wasHidden = hide.hidden;
    hide.hide(align);
    if (!wasHidden) {
      Object.defineProperty(document, 'hidden', { configurable: true, get: () => hide.hidden });
      Object.defineProperty(document, 'visibilityState', { configurable: true,
        get: () => (hide.hidden ? 'hidden' : 'visible') });
      document.dispatchEvent(new Event('visibilitychange'));
    }
  }, alignMs);
}

export async function showPage(page) {
  await page.evaluate(() => {
    if (!window.verityHide || !window.verityHide.hidden) return;
    window.verityHide.show();
    document.dispatchEvent(new Event('visibilitychange'));
  });
}
