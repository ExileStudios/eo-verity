// How the original's 640 x 480 frame is shown on a screen of any size. Presentation only: the game hands each frame
// over as RGBA bytes in its memory (SdlHost::Present), this puts the latest one on screen once per animation frame,
// and nothing here reaches the game but the size of SDL's canvas on the page.
//
// - SDL's canvas stays the input target. It is laid exactly over the picture (same rectangle), but transparent; SDL
//   maps every pointer position through that canvas's rectangle, so a click or a touch lands on the game pixel under
//   it in every mode with no mapping of our own.
// - At a whole number of device pixels per game pixel, SDL's canvas itself is shown (the frame put into it), scaled
//   by CSS with image-rendering: pixelated (exact nearest neighbour). At any other scale the picture is a second
//   canvas (WebGL) drawn from the frame's bytes (one texture upload). Either way one upload per animation frame, and
//   none while the frame is unchanged. The scale is chosen for the visible area:
//     Pixel perfect  the largest whole number of device pixels per game pixel that fits, nearest neighbour, unless
//                    that leaves more than 15% of the fit unused;
//     Fill           otherwise the largest fit, sharp-bilinear: nearest neighbour inside each game pixel and a linear
//                    blend only across its edge (what rendering at the next whole scale and scaling down linearly
//                    gives, in one pass): no shimmer, no blur.
//   Sizes are in device pixels (devicePixelRatio), so a game pixel covers whole device pixels at a whole scale.
// - Around it: a dim, heavily blurred copy of the frame (a 64 x 48 copy made from the frame's bytes, blurred and
//   dimmed in place, and scaled up by the compositor with no filter), made again with each new picture shown, so it
//   moves as smoothly as the picture in either drawing mode.
// - A corner counter: the game's frames shown per second (distinct frames, not display refreshes; the original redraws
//   the game screen about 8 times a second).
// - On a touch screen, room beside or below the picture for the touch controls (verity-controls.js), which never go
//   over it: regions.controls.
// - The page is locked: no scrolling, zooming or bouncing, and the game is fitted into the visible area (the visual
//   viewport: above an on-screen keyboard, after rotation or an address bar moving), at most once per frame.
// Without WebGL the SDL canvas itself is shown, scaled by CSS (nearest neighbour).
'use strict';

(function () {
  const WIDTH = 640;
  const HEIGHT = 480;
  const AUTO_FILL_BELOW = 0.85; // Pixel perfect while it fills at least this much of the fit
  const FPS_MS = 1000; // the frame counter's period

  const body = document.body;
  const stage = document.getElementById('stage');
  const canvas = document.getElementById('canvas');
  const view = document.getElementById('view');
  const backdrop = document.getElementById('backdrop');
  const overlay = document.getElementById('overlay');
  const start = document.getElementById('start');

  // Earlier pages kept a scale and backdrop choice here; the presentation is fixed now, so it is dropped.
  try {
    localStorage.removeItem('eoweb-present');
  } catch {
    // no storage
  }

  // The page lock: undo any scroll the browser forces (focusing a field, the keyboard opening), and no pinch or
  // double-tap zoom (the game's own double tap is a mouse double click, verity-touch.js).
  addEventListener('scroll', () => {
    if (scrollX || scrollY) scrollTo(0, 0);
  }, { passive: true });
  for (const type of ['gesturestart', 'gesturechange', 'gestureend']) {
    document.addEventListener(type, (event) => event.preventDefault(), { passive: false });
  }

  // The picture: WebGL with one shader for every mode.
  const VERTEX = `attribute vec2 corner; varying vec2 uv;
    void main() { uv = vec2(corner.x, 1.0 - corner.y); gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0); }`;
  // scale: device pixels per game pixel. At a whole scale the texel centre region covers every device pixel and the
  // sample is the texel itself; otherwise only the device pixel straddling an edge blends its two texels.
  const FRAGMENT = `precision highp float; varying vec2 uv; uniform sampler2D frame; uniform vec2 size;
    uniform float scale;
    void main() {
      vec2 texel = uv * size;
      vec2 base = floor(texel);
      vec2 offset = fract(texel) - 0.5;
      float region = max(0.0, 0.5 - 0.5 / scale);
      vec2 f = (offset - clamp(offset, -region, region)) * scale + 0.5;
      gl_FragColor = texture2D(frame, (base + f) / size);
    }`;
  let gl = null;
  let scaleUniform = null;
  try {
    gl = view.getContext('webgl', { alpha: false, antialias: false, depth: false, stencil: false,
      preserveDrawingBuffer: false, powerPreference: 'low-power' });
  } catch {
    gl = null;
  }
  if (gl) {
    const shader = (type, source) => {
      const made = gl.createShader(type);
      gl.shaderSource(made, source);
      gl.compileShader(made);
      return made;
    };
    const program = gl.createProgram();
    gl.attachShader(program, shader(gl.VERTEX_SHADER, VERTEX));
    gl.attachShader(program, shader(gl.FRAGMENT_SHADER, FRAGMENT));
    gl.linkProgram(program);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
      gl = null;
    } else {
      gl.useProgram(program);
      gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), gl.STATIC_DRAW);
      const corner = gl.getAttribLocation(program, 'corner');
      gl.enableVertexAttribArray(corner);
      gl.vertexAttribPointer(corner, 2, gl.FLOAT, false, 0, 0);
      gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      gl.uniform2f(gl.getUniformLocation(program, 'size'), WIDTH, HEIGHT);
      scaleUniform = gl.getUniformLocation(program, 'scale');
    }
  }

  // What it costs, for the tests. presented: the game's frames shown; dropped: frames the game made that a later one
  // replaced before an animation frame came; uploads: the frames put on screen (one per animation frame at most);
  // convertMs: the game's time turning its frames into RGBA (SdlHost::Present); frames/drawMs: the WebGL draws.
  const stats = { presented: 0, dropped: 0, uploads: 0, uploadMs: 0, maxUploadMs: 0, convertMs: 0, frames: 0,
    drawMs: 0, maxDrawMs: 0, backdrops: 0, backdropMs: 0, mode: '', scale: 0 };
  if (self.verityTestHooks) window.verityPresentStats = stats;
  // Pacing: the last 1024 intervals between animation frames, in a ring (no allocation per frame).
  const intervals = new Float32Array(1024);
  let intervalCount = 0;
  let lastFrameAt = 0;

  // The game's frame: RGBA bytes in the program's memory, written in place by each Present (SdlHost.cpp, ShowFrame).
  // Nothing is copied before an animation frame; then the latest frame goes up once: into SDL's canvas (shown itself
  // at a whole scale) or into the WebGL texture. The views are made again only when the memory grows (the old buffer
  // is detached then: its length reads 0).
  let serial = 0;
  let bytes = null; // Uint8Array over the frame's bytes
  let image = null; // ImageData over the same bytes
  let context = null; // SDL's canvas, 2D: SDL draws nothing into it (Present skips SDL's surface on the web)
  let dirty = false;
  let uploadedChanged = -1; // Module.verityFrame.changed when the frame was uploaded last
  function frameBytes() {
    const frame = self.Module && Module.verityFrame;
    if (!frame || !frame.serial) return null;
    const length = frame.width * frame.height * 4;
    if (!bytes || bytes.buffer.byteLength === 0 || bytes.byteOffset !== frame.pointer || bytes.length !== length) {
      bytes = Module.verityFrameBytes(frame.pointer, length);
      image = new ImageData(new Uint8ClampedArray(bytes.buffer, bytes.byteOffset, length), frame.width, frame.height);
    }
    return bytes;
  }

  let layout = null;
  let presenting = false;
  let shading = false; // the WebGL picture is shown (a scale that is not whole)
  let textureMade = false;

  function draw() {
    gl.viewport(0, 0, view.width, view.height);
    if (textureMade) {
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, WIDTH, HEIGHT, gl.RGBA, gl.UNSIGNED_BYTE, bytes);
    } else {
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, WIDTH, HEIGHT, 0, gl.RGBA, gl.UNSIGNED_BYTE, bytes);
      textureMade = true;
    }
    gl.uniform1f(scaleUniform, layout.scale);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  }

  function upload() {
    if (!frameBytes()) return;
    const started = performance.now();
    if (shading) {
      draw();
      stats.frames += 1;
    } else {
      if (!context) context = canvas.getContext('2d', { alpha: false });
      context.putImageData(image, 0, 0);
    }
    const ms = performance.now() - started;
    stats.uploads += 1;
    stats.uploadMs += ms;
    stats.maxUploadMs = Math.max(stats.maxUploadMs, ms);
    if (shading) {
      stats.drawMs += ms;
      stats.maxDrawMs = Math.max(stats.maxDrawMs, ms);
    }
  }

  // The backdrop: a 64 x 48 copy of the frame (each cell the mean of four samples), read from the frame's bytes (no
  // read back from the GPU), blurred, dimmed and saturated in place, and put up with each picture uploaded, in the
  // same animation frame. The compositor only scales it up (bilinear): a CSS blur filter would be run again over the
  // whole screen at every refresh. The blur is the CSS one it replaces, blur(28px): three box passes each way, whose
  // radius in cells gives a Gaussian of about 28 CSS pixels at the size the backdrop is shown (its cells are wider
  // than tall on a phone held upright). Under a millisecond per picture.
  const BACKDROP_BLUR_PX = 28;
  const BACKDROP_PASSES = 3;
  const BACKDROP_BRIGHTNESS = 0.32;
  const BACKDROP_SATURATION = 1.15;
  const backdropContext = backdrop.getContext('2d', { alpha: false });
  const backdropImage = new ImageData(backdrop.width, backdrop.height);
  const cells = backdrop.width * backdrop.height;
  const planes = [new Float32Array(cells * 3), new Float32Array(cells * 3)];
  // The saturation matrix of CSS saturate() (Filter Effects 1), with the brightness folded in.
  const tint = (() => {
    const s = BACKDROP_SATURATION;
    const rows = [[0.213 + 0.787 * s, 0.715 - 0.715 * s, 0.072 - 0.072 * s],
      [0.213 - 0.213 * s, 0.715 + 0.285 * s, 0.072 - 0.072 * s],
      [0.213 - 0.213 * s, 0.715 - 0.715 * s, 0.072 + 0.928 * s]];
    return rows.map((row) => row.map((value) => value * BACKDROP_BRIGHTNESS));
  })();
  // One box pass of `radius` cells along rows (step 1) or columns (step width), edges clamped, from plane `from` to
  // `to`: a running sum, so its cost does not grow with the radius.
  function boxPass(from, to, step, length, lines, lineStep, radius) {
    const stride = step * 3;
    const share = 1 / (2 * radius + 1);
    const last = (length - 1) * stride;
    for (let line = 0; line < lines; line += 1) {
      for (let channel = 0; channel < 3; channel += 1) {
        const base = line * lineStep * 3 + channel;
        const first = from[base];
        const end = from[base + last];
        let sum = (radius + 1) * first;
        for (let i = 1; i <= radius; i += 1) sum += i < length ? from[base + i * stride] : end;
        let at = base;
        for (let i = 0; i < length; i += 1) {
          to[at] = sum * share;
          const entering = i + radius + 1;
          const leaving = i - radius;
          sum += entering < length ? from[base + entering * stride] : end;
          sum -= leaving > 0 ? from[base + leaving * stride] : first;
          at += stride;
        }
      }
    }
  }
  // The box radius, in cells, for which BACKDROP_PASSES passes make a Gaussian of BACKDROP_BLUR_PX on cells of
  // `cellPx` CSS pixels (each pass of radius r adds r(r + 1) / 3 cells squared of variance).
  const blurRadius = (cellPx) => {
    const sigma = BACKDROP_BLUR_PX / Math.max(1, cellPx);
    return Math.max(1, Math.round((-1 + Math.sqrt(1 + (4 * 3 * sigma * sigma) / BACKDROP_PASSES)) / 2));
  };
  // The radii for the size the backdrop is shown at, measured again when the page's size changes (not per picture).
  let radii = null;
  const measureBackdrop = () => {
    radii = null;
  };
  addEventListener('resize', measureBackdrop);
  addEventListener('verity-layout', measureBackdrop);
  function refreshBackdrop() {
    if (!frameBytes()) return;
    const started = performance.now();
    const width = backdrop.width;
    const height = backdrop.height;
    const cellWidth = WIDTH / width;
    const cellHeight = HEIGHT / height;
    // The four samples of a cell: a quarter and three quarters of the way across and down it.
    const near = (Math.floor(cellHeight / 4) * WIDTH + Math.floor(cellWidth / 4)) * 4;
    const across = (Math.floor((cellWidth * 3) / 4) - Math.floor(cellWidth / 4)) * 4;
    const down = (Math.floor((cellHeight * 3) / 4) - Math.floor(cellHeight / 4)) * WIDTH * 4;
    const [plane, spare] = planes;
    let at = 0;
    for (let row = 0; row < height; row += 1) {
      const top = Math.floor(row * cellHeight) * WIDTH * 4 + near;
      for (let column = 0; column < width; column += 1) {
        const a = top + Math.floor(column * cellWidth) * 4;
        const b = a + across;
        const c = a + down;
        const d = c + across;
        plane[at] = (bytes[a] + bytes[b] + bytes[c] + bytes[d]) / 4;
        plane[at + 1] = (bytes[a + 1] + bytes[b + 1] + bytes[c + 1] + bytes[d + 1]) / 4;
        plane[at + 2] = (bytes[a + 2] + bytes[b + 2] + bytes[c + 2] + bytes[d + 2]) / 4;
        at += 3;
      }
    }
    if (!radii) {
      const shown = backdrop.getBoundingClientRect();
      radii = { across: blurRadius(shown.width / width), down: blurRadius(shown.height / height) };
    }
    for (let pass = 0; pass < BACKDROP_PASSES; pass += 1) {
      boxPass(plane, spare, 1, width, height, width, radii.across);
      boxPass(spare, plane, width, height, width, 1, radii.down);
    }
    const out = backdropImage.data;
    for (let cell = 0; cell < cells; cell += 1) {
      const red = plane[cell * 3];
      const green = plane[cell * 3 + 1];
      const blue = plane[cell * 3 + 2];
      out[cell * 4] = tint[0][0] * red + tint[0][1] * green + tint[0][2] * blue;
      out[cell * 4 + 1] = tint[1][0] * red + tint[1][1] * green + tint[1][2] * blue;
      out[cell * 4 + 2] = tint[2][0] * red + tint[2][1] * green + tint[2][2] * blue;
      out[cell * 4 + 3] = 255;
    }
    backdropContext.putImageData(backdropImage, 0, 0);
    stats.backdrops += 1;
    stats.backdropMs += performance.now() - started;
  }

  // A reading of the page's clock (an animation frame's time, performance.now()): Module.verityClockStep is the least
  // change seen between two readings in a row, after Module.verityClockReads readings. A fine clock soon shows a step
  // of under a millisecond; one clamped to steps of 16.67 ms or 100 ms never does. The game's draws read it too.
  function verityClockRead(t) {
    const last = Module.verityClockLast;
    if (typeof last === 'number' && t !== last) {
      const step = Math.abs(t - last);
      if (!(Module.verityClockStep <= step)) Module.verityClockStep = step;
    }
    Module.verityClockLast = t;
    Module.verityClockReads = (Module.verityClockReads || 0) + 1;
  }
  self.verityClockRead = verityClockRead;

  function frame(now) {
    requestAnimationFrame(frame);
    if (lastFrameAt) {
      intervals[intervalCount % intervals.length] = now - lastFrameAt;
      intervalCount += 1;
    }
    lastFrameAt = now;
    if (!presenting) return;
    // The refresh a frame the game draws from now on reaches the screen one refresh after: Modern draws each frame at
    // this time, whenever in the refresh it is drawn (client/adapt/DrawRate.cpp, VerityFrameMs). The refreshes are
    // counted, and the clock's step read (Module.verityClockStep, the least change seen between two readings): a
    // coarse clock (Firefox's privacy.resistFingerprinting) times them by their count instead (VerityRefreshCadence).
    if (self.Module) {
      Module.verityRefreshAt = now;
      Module.verityRefreshCount = (Module.verityRefreshCount || 0) + 1;
      verityClockRead(now);
      verityClockRead(performance.now());
    }
    const made = self.Module && Module.verityFrame;
    if (made && made.serial !== serial) {
      if (serial) stats.dropped += made.serial - serial - 1;
      serial = made.serial;
      stats.presented += 1;
      stats.convertMs += made.convertMs || 0;
      // A picture the same as the one uploaded last needs no upload (SdlHost::Present counts the changed ones).
      if (made.changed !== uploadedChanged) dirty = true;
    }
    // While the client logs in again after a lost connection, the last game frame (the game's own reconnecting box
    // over the game) stays on screen; the frames it draws meanwhile (the menu it logs in through) are not shown.
    if (dirty && !Module.verityHoldFrame) {
      dirty = false;
      if (made) uploadedChanged = made.changed;
      upload();
      refreshBackdrop(); // the backdrop follows each picture shown, in the same refresh
    }
    if (made) Module.verityShownSerial = serial; // on screen at this refresh (the program's wait, SdlHost.cpp)
    countFrames(now);
  }

  // The corner counter: new pictures the game drew per second, over the last FPS_MS. The game presents on every idle
  // pass (once per display refresh), but a Present whose pixels are the same as the one before is not a new frame
  // (SdlHost::Present counts the ones that differ: Module.verityFrame.changed).
  const fps = document.createElement('span');
  fps.className = 'fps';
  fps.title = 'New game frames drawn per second (the original redraws the game screen about 8 times a second)';
  fps.setAttribute('aria-hidden', 'true');
  overlay.appendChild(fps);
  let fpsAt = 0;
  let fpsFrom = 0;
  function countFrames(now) {
    const changed = (self.Module && Module.verityFrame && Module.verityFrame.changed) || 0;
    if (!fpsAt) {
      fpsAt = now;
      fpsFrom = changed;
      return;
    }
    if (now - fpsAt < FPS_MS) return;
    fps.textContent = `${Math.round(((changed - fpsFrom) * 1000) / (now - fpsAt))} fps`;
    fpsAt = now;
    fpsFrom = changed;
  }

  // The visible area in CSS pixels (the visual viewport: what is left on screen beside a keyboard or a zoomed view).
  function visibleArea() {
    const visible = window.visualViewport;
    return visible
      ? { left: visible.offsetLeft, top: visible.offsetTop, width: visible.width, height: visible.height }
      : { left: 0, top: 0, width: innerWidth, height: innerHeight };
  }

  // The fit: the visible area's scale in device pixels, the picture centred on whole device pixels.
  function measure(area) {
    const { width, height, left, top } = area;
    const ratio = devicePixelRatio || 1;
    const fit = Math.min((width * ratio) / WIDTH, (height * ratio) / HEIGHT);
    const whole = Math.floor(fit);
    const mode = whole >= 1 && whole / fit >= AUTO_FILL_BELOW ? 'pixel' : 'fill';
    const scale = mode === 'pixel' ? whole : fit;
    // Whole device pixels, never more than the visible area holds.
    const deviceWidth = Math.floor(WIDTH * scale + 1e-6);
    const deviceHeight = Math.floor(HEIGHT * scale + 1e-6);
    return {
      area: { left, top, width, height }, mode, scale, ratio, deviceWidth, deviceHeight,
      cssWidth: deviceWidth / ratio, cssHeight: deviceHeight / ratio,
      left: snap(left + (width - deviceWidth / ratio) / 2, ratio),
      top: snap(top + (height - deviceHeight / ratio) / 2, ratio), lift: 0,
    };
  }
  function snap(value, ratio) {
    return Math.round(value * ratio) / ratio;
  }

  // The visible area the scale was chosen for. Only a real change of it (a turn, a window resize, fullscreen) picks a
  // new scale; an on-screen keyboard (the same width, less height, while a text field has the focus) only lifts the
  // game, at the scale it had, until its bottom line (where the chat is typed) sits just above the keyboard. The top
  // may leave the screen; the page itself never scrolls. SDL maps the pointer through the canvas's rectangle, so
  // input stays exact while the game is lifted.
  let fitted = null;
  let keyboardUp = false;

  function apply(area = visibleArea()) {
    fitted = area;
    keyboardUp = false;
    show(fit(area));
    // No letterbox space holds the corner bar (the picture fills the area: exactly 800 x 600, a phone): the game is
    // fitted again beside a strip kept for the bar, on top or on the right, whichever leaves the larger picture.
    if (!placeBar(true)) {
      show(barStrips(area).map((strip) => fit(strip, false)).reduce(larger));
      placeBar(true);
    }
    publish();
  }
  const larger = (best, next) => (next.scale > best.scale + 1e-9 ? next : best);

  // On a touch screen the touch layer's controls (verity-touch.js) need room beside the picture and never go over it:
  // the picture is fitted into the area less a band of at least CONTROLS_PX for them, either on both sides (left and
  // right of the picture) or below it, whichever leaves the larger picture (on a tie: the sides when the area is
  // wider than the game, otherwise below). Most phones have that room already and the picture keeps its size; where
  // it does not (a tablet, an 800 x 600 window), the picture is made smaller until a band fits. With the band below
  // (a phone upright), the picture sits at the top, under a strip for the corner bar (roomForBar: unless the area
  // already leaves the bar out), and the controls right under it, one unit; the spare height is left at the bottom.
  const CONTROLS_PX = 190;
  function fit(area, roomForBar = true) {
    if (!TOUCH) return measure(area);
    const barRoom = roomForBar ? BAR_MARGIN + barRowHeight(area) + BAR_GAP : 0;
    const sides = { ...area, left: area.left + CONTROLS_PX, width: Math.max(1, area.width - 2 * CONTROLS_PX) };
    const below = { ...area, top: area.top + barRoom, height: Math.max(1, area.height - barRoom - CONTROLS_PX) };
    const order = area.width * HEIGHT >= area.height * WIDTH ? [sides, below] : [below, sides];
    return order.map((candidate) => {
      const measured = measure(candidate);
      if (candidate === sides) return { ...measured, controls: 'sides' };
      return { ...measured, controls: 'below', top: snap(candidate.top, measured.ratio) };
    }).reduce(larger);
  }

  // The page's regions for the page's own controls (the touch layer's pad and buttons go in the side space): the
  // visible area, the game picture, the corner bar, and the four free bands around the picture (left and right of it
  // the full height, above and below it the full width), each { left, top, width, height, right, bottom } in CSS
  // pixels. window.verityRegions() returns the latest; the verity-layout event (detail: the layout, with these as
  // detail.regions) follows every change; and :root carries --verity-game-* and --verity-bar-* (left, top, width,
  // height, in px) for CSS. On a touch screen the bar keeps out of the side bands whenever a band above or below the
  // picture holds it; otherwise it takes the top corner of a side band, the right one unless the controls fit better
  // with the left (placeBar; regions.bar says where); and
  // regions.controls holds the touch controls' two bands (controlBands, below).
  let regions = null;
  function box(left, top, width, height) {
    return { left, top, width: Math.max(0, width), height: Math.max(0, height), right: left + Math.max(0, width),
      bottom: top + Math.max(0, height) };
  }
  // The regions with the bar where `shown` (its rectangle) says.
  function regionsFor(shown) {
    const area = visibleArea();
    const game = box(layout.left, layout.top + layout.lift, layout.cssWidth, layout.cssHeight);
    const right = area.left + area.width;
    const bottom = area.top + area.height;
    const found = {
      area: box(area.left, area.top, area.width, area.height), game,
      bar: box(shown.left, shown.top, shown.width, shown.height),
      left: box(area.left, area.top, game.left - area.left, area.height),
      right: box(game.right, area.top, right - game.right, area.height),
      top: box(area.left, area.top, area.width, game.top - area.top),
      bottom: box(area.left, game.bottom, area.width, bottom - game.bottom),
    };
    found.controls = controlBands(found);
    return found;
  }
  function publish() {
    regions = regionsFor(overlay.getBoundingClientRect());
    layout.regions = regions;
    const style = document.documentElement.style;
    for (const [name, rect] of [['game', regions.game], ['bar', regions.bar]]) {
      for (const key of ['left', 'top', 'width', 'height']) {
        style.setProperty(`--verity-${name}-${key}`, `${rect[key]}px`);
      }
    }
    window.dispatchEvent(new CustomEvent('verity-layout', { detail: layout }));
  }
  window.verityRegions = () => regions;

  // The touch layer's two control bands, { left, right } (null without a touch screen): the bands beside the picture,
  // or the left and right halves of the band below it (CONTROLS_PX, fit above); less the corner bar where it sits
  // in one (the part of the band above or below the bar, whichever is taller). align: where the controls go in their
  // bands, 'center' beside the picture, 'top' below it (right under the picture). Beside the picture each band is
  // also cut to the same height above and below the picture's middle (middle), so the pad and the buttons centre on
  // the picture even where the corner bar takes the top of the right band; room holds the bands uncut, for a part the
  // cut band is too short for (verity-controls.js puts it as near the middle as the whole band lets it). Below the
  // picture room is the same two bands.
  function controlBands(found) {
    if (!TOUCH || !layout.controls) return null;
    let { left, right } = found;
    if (layout.controls === 'below') {
      const { bottom } = found;
      left = clearOfBar(box(bottom.left, bottom.top, bottom.width / 2, bottom.height), found.bar);
      right = clearOfBar(box(bottom.left + bottom.width / 2, bottom.top, bottom.width / 2, bottom.height), found.bar);
      return { left, right, room: { left, right }, align: 'top' };
    }
    const middle = found.game.top + found.game.height / 2;
    const centred = (band) => {
      const half = Math.max(0, Math.min(middle - band.top, band.bottom - middle));
      return box(band.left, middle - half, band.width, 2 * half);
    };
    const room = { left: clearOfBar(left, found.bar), right: clearOfBar(right, found.bar) };
    return { left: centred(room.left), right: centred(room.right), room, middle, align: 'center' };
  }
  function clearOfBar(band, bar) {
    const overlaps = bar.width > 0 && bar.left < band.right && bar.right > band.left && bar.top < band.bottom
      && bar.bottom > band.top;
    if (!overlaps) return band;
    const above = bar.top - BAR_GAP - band.top;
    const below = band.bottom - bar.bottom - BAR_GAP;
    return below >= above ? box(band.left, bar.bottom + BAR_GAP, band.width, below)
      : box(band.left, band.top, band.width, above);
  }

  // The visible area less a strip for the corner bar: across the top (the bar in a row) or, not on a touch screen,
  // down the right (in a column), each the bar's own size plus its 8 px margin and 4 px of space before the picture.
  const BAR_MARGIN = 8;
  const BAR_GAP = 4;
  const TOUCH = matchMedia('(pointer: coarse)').matches;
  function barRowHeight(area) {
    overlay.classList.remove('compact');
    Object.assign(overlay.style, ROW_TOP, { maxHeight: 'none', marginTop: `${area.top}px` });
    return overlay.getBoundingClientRect().height;
  }
  function barStrips(area) {
    const rowHeight = barRowHeight(area);
    Object.assign(overlay.style, RIGHT, { maxHeight: `${Math.max(0, area.height - 2 * BAR_MARGIN)}px` });
    const columnWidth = overlay.getBoundingClientRect().width;
    const top = BAR_MARGIN + rowHeight + BAR_GAP;
    const right = BAR_MARGIN + columnWidth + BAR_GAP;
    const strips = [
      { left: area.left, top: area.top + top, width: area.width, height: Math.max(1, area.height - top) },
    ];
    // The side bands belong to the touch controls on a touch screen: only the top strip there.
    if (!TOUCH) {
      strips.push({ left: area.left, top: area.top, width: Math.max(1, area.width - right), height: area.height });
    }
    return strips;
  }

  function show(measured) {
    layout = measured;
    stats.mode = layout.mode;
    stats.scale = layout.scale;
    Object.assign(stage.style, { left: `${layout.left}px`, top: `${layout.top}px`, width: `${layout.cssWidth}px`,
      height: `${layout.cssHeight}px`, transform: 'none' });
    for (const element of [canvas, view]) {
      element.style.width = `${layout.cssWidth}px`;
      element.style.height = `${layout.cssHeight}px`;
    }
    shading = Boolean(gl) && Math.abs(layout.scale - Math.round(layout.scale)) > 1e-9;
    body.classList.toggle('presented', shading);
    if (shading && (view.width !== layout.deviceWidth || view.height !== layout.deviceHeight)) {
      view.width = layout.deviceWidth;
      view.height = layout.deviceHeight;
    }
    layout.shown = shading ? 'webgl' : 'canvas';
    dirty = true; // the frame again, into what is shown now
  }

  function lift(area) {
    keyboardUp = true;
    const bottom = layout.top + layout.cssHeight;
    layout.lift = Math.min(0, snap(area.top + area.height - bottom, layout.ratio));
    stage.style.transform = layout.lift ? `translateY(${layout.lift}px)` : 'none';
    placed();
  }

  function placed() {
    placeBar();
    publish();
  }

  function typing() {
    const focused = document.activeElement;
    return Boolean(focused) && (focused.tagName === 'INPUT' || focused.tagName === 'TEXTAREA'
      || focused.isContentEditable);
  }

  function refitNow() {
    const area = visibleArea();
    const shorterOnly = fitted !== null && Math.abs(area.width - fitted.width) < 1
      && area.height < fitted.height - 1;
    // Once lifted, the game stays at its scale until the area is whole again (the field may lose the focus a moment
    // before the keyboard has gone).
    if (shorterOnly && (keyboardUp || typing())) lift(area);
    else apply();
  }

  // The corner bar never covers the game and stays on screen: the first place that leaves the game's rectangle clear
  // inside the visible area. A short screen (a phone on its side) tries the side margins first, then everything again
  // with compact buttons; columns wrap to fit the height. Returns false when no place is clear (apply then keeps a
  // strip for it; while an on-screen keyboard lifts the game, the bar stays in its first place until the refit).
  // On a touch screen with the controls beside the picture, the bar takes a band of theirs: of the clear places, the
  // one where the controls fit best (window.verityControls.score, verity-controls.js), the first on a tie. On a phone
  // on its side with the address bar shown (about 277 CSS px tall) the right band less the bar cannot hold 0.3.29K's
  // four rows of buttons, while the left band less the bar still holds the pad: the bar goes to the top left there.
  // The place is chosen again only for a new fit (choose: apply) or new controls (the verity-controls-changed event);
  // otherwise (the bar's size changing, the keyboard) the bar keeps its place while it is clear there.
  const ROW_TOP = { flexDirection: 'row', top: '8px', right: '8px', left: 'auto', bottom: 'auto' };
  const ROW_TOP_LEFT = { flexDirection: 'row', top: '8px', left: '8px', right: 'auto', bottom: 'auto' };
  const RIGHT = { flexDirection: 'column', top: '8px', right: '8px', left: 'auto', bottom: 'auto' };
  const LEFT = { flexDirection: 'column', top: '8px', left: '8px', right: 'auto', bottom: 'auto' };
  const ROW_BOTTOM = { flexDirection: 'row', bottom: '8px', right: '8px', left: 'auto', top: 'auto' };
  const SHORT_BELOW = 480; // CSS pixels of visible height
  let barPlace = null; // the place chosen beside the touch controls: { place, compact }
  function placeBar(choose = false) {
    if (!layout) return true;
    const area = visibleArea();
    const top = layout.top + layout.lift;
    const game = { left: layout.left, top, right: layout.left + layout.cssWidth, bottom: top + layout.cssHeight };
    const clear = (box) => (box.right <= game.left || box.left >= game.right || box.bottom <= game.top
      || box.top >= game.bottom) && box.left >= area.left - 0.5 && box.top >= area.top - 0.5
      && box.right <= area.left + area.width + 0.5 && box.bottom <= area.top + area.height + 0.5;
    // On a touch screen the bands above and below the picture first: the side bands are the touch controls'.
    const places = TOUCH ? [ROW_TOP, ROW_BOTTOM, RIGHT, LEFT]
      : fitted && fitted.height < SHORT_BELOW ? [RIGHT, LEFT, ROW_TOP, ROW_BOTTOM]
        : [ROW_TOP, RIGHT, LEFT, ROW_BOTTOM];
    const maxHeight = `${Math.max(0, area.height - 16)}px`;
    const put = ({ place, compact }) => {
      overlay.classList.toggle('compact', compact);
      Object.assign(overlay.style, place, { maxHeight: place.flexDirection === 'column' ? maxHeight : 'none',
        marginTop: place.top === 'auto' ? '0' : `${area.top}px` });
      return clear(overlay.getBoundingClientRect());
    };
    const controls = TOUCH && layout.controls === 'sides' ? window.verityControls : null;
    if (controls) {
      if (!choose && barPlace && put(barPlace)) return true;
      let best = null;
      for (const compact of [false, true]) {
        for (const place of [ROW_TOP, ROW_BOTTOM, ROW_TOP_LEFT, RIGHT, LEFT]) {
          if (!put({ place, compact })) continue;
          const score = controls.score(regionsFor(overlay.getBoundingClientRect()).controls);
          if (!best || score > best.score) best = { place, compact, score };
        }
      }
      if (best) {
        // Kept when chosen for the fit; a place found only while the bar is larger (the window menu open) is not, so
        // the bar goes back to the chosen place when it is small again.
        if (choose || !barPlace) barPlace = best;
        put(best);
        return true;
      }
    }
    for (const compact of [false, true]) {
      for (const place of places) {
        if (put({ place, compact })) return true;
      }
    }
    overlay.classList.remove('compact');
    Object.assign(overlay.style, places[0], { maxHeight, marginTop: `${area.top}px` }); // no margin holds it
    return false;
  }

  // At most one refit per frame, however many resize, scroll and orientation events arrive.
  let pending = false;
  function refit() {
    if (!presenting || pending) return;
    pending = true;
    requestAnimationFrame(() => {
      pending = false;
      refitNow();
    });
  }
  addEventListener('resize', refit);
  addEventListener('orientationchange', refit);
  // The touch controls changed what they need (0.3.29K's More page added): the bar's place chosen again.
  addEventListener('verity-controls-changed', () => {
    if (!layout) return;
    if (!placeBar(true) && !keyboardUp) apply(fitted ?? visibleArea());
    else publish();
  });
  if (window.visualViewport) {
    visualViewport.addEventListener('resize', refit);
    visualViewport.addEventListener('scroll', refit);
  }

  // Only once SDL has made its window: SDL's emscripten port takes the canvas's CSS size at that moment as the
  // window's size (SDL_emscriptenvideo.c, external_size), so until then the canvas keeps the original's 640 x 480.
  function presentOnceTheWindowExists() {
    if (canvas.width !== WIDTH || canvas.height !== HEIGHT) {
      requestAnimationFrame(presentOnceTheWindowExists);
      return;
    }
    presenting = true;
    Module.verityPresenting = true; // the program may now wait for the refresh that shows its frame (SdlHost.cpp)
    body.classList.add('running');
    apply();
    requestAnimationFrame(frame);
  }
  new MutationObserver(() => {
    if (start.hidden && !presenting) requestAnimationFrame(presentOnceTheWindowExists);
  }).observe(start, { attributes: true, attributeFilter: ['hidden'] });

  // The corner bar.
  function barButton(label, onClick) {
    const element = document.createElement('button');
    element.type = 'button';
    element.textContent = label;
    // A tap on a button must not take the focus from the game (or from the touch layer's keyboard field).
    element.addEventListener('pointerdown', (event) => event.preventDefault());
    element.addEventListener('click', onClick);
    overlay.appendChild(element);
    return element;
  }
  window.verityOverlay = { add: barButton };
  // The bar's size changes later (the frame counter's first text, the touch layer's buttons shown or hidden): place
  // it again, in the next frame (not inside the observer's own delivery).
  new ResizeObserver(() => requestAnimationFrame(() => {
    if (!layout) return;
    if (!placeBar() && !keyboardUp) apply(fitted ?? visibleArea());
    else publish();
  })).observe(overlay);

  // For the tests (test builds only):
  // - readView: the WebGL picture's pixel as drawn now (WebGL keeps no copy after compositing, so draw and read in one
  //   task); null when SDL's canvas is shown itself;
  // - frame / frameDataURL: the game's latest frame, 640 x 480 RGBA (a copy), whatever the mode shows;
  // - pacing: the animation frame intervals since the last reset, in ms: p50, p95, p99, max, and the late ones (over
  //   1.5 times the median: a display refresh missed, the frame before shown twice).
  if (self.verityTestHooks) window.verityPresent = {
    layout: () => layout,
    readView(x, y) {
      if (!shading || !frameBytes()) return null;
      draw();
      const pixel = new Uint8Array(4);
      gl.readPixels(x, view.height - 1 - y, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
      return [pixel[0], pixel[1], pixel[2]];
    },
    frame: () => (frameBytes() ? bytes.slice() : null),
    frameDataURL() {
      if (!frameBytes()) return canvas.toDataURL('image/png');
      const copy = document.createElement('canvas');
      copy.width = WIDTH;
      copy.height = HEIGHT;
      copy.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(bytes), WIDTH, HEIGHT), 0, 0);
      return copy.toDataURL('image/png');
    },
    pacing(reset = false) {
      const count = Math.min(intervalCount, intervals.length);
      const sorted = Array.from(intervals.subarray(0, count)).sort((a, b) => a - b);
      const at = (q) => (count ? sorted[Math.min(count - 1, Math.floor(q * count))] : 0);
      const p50 = at(0.5);
      const result = { count, p50, p95: at(0.95), p99: at(0.99), max: count ? sorted[count - 1] : 0,
        late: sorted.filter((ms) => ms > p50 * 1.5).length };
      if (reset) intervalCount = 0;
      return result;
    },
  };
})();
