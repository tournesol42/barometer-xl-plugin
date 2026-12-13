// ═══════════ PLUGIN BRIDGE ═══════════
// The page above is the browser version's interface. Here: (1) every action goes to the plugin as a command,
// (2) the plugin's state (30× a second) is copied into the page's own state objects (V, S, PG, S.dly), so all the
// browser's drawing code (lanes, reels, waveforms, keys, playground, delay panel) runs unchanged.
window.setInterval = window.__realSetInterval;
const BE = window.__JUCE__ && window.__JUCE__.backend;
const CMD = /*CMD_ENUM*/{};
const tx = (t, v = 0, a = 0, b = 0) => { if (BE) BE.emitEvent('cmd', { t: CMD[t], v, a, b }); };
const MODES = ['tape', 'stoch', 'clock'];

// ── actions → plugin ──
userAction = (vo, a) => { if (a.k) tx('C_ACTION', vo.v, a.k.charCodeAt(0), a.up ? 1 : 0); else tx('C_RATEKEY', vo.v, a.r); };
togglePlay = vo => tx('C_PLAY_TOGGLE', vo.v);
toggleRec = vo => { tx('C_REC_DOWN', vo.v); tx('C_REC_UP', vo.v); };
recDown = vo => tx('C_REC_DOWN', vo.v);
recUp = vo => tx('C_REC_UP', vo.v);
clearDown = vo => { document.getElementById(`b${vo.v}-clr`).classList.add('holding'); tx('C_CLR_DOWN', vo.v); };
clearUp = vo => { document.getElementById(`b${vo.v}-clr`).classList.remove('holding'); tx('C_CLR_UP', vo.v); };
clearTape = vo => tx('C_CLR_NOW', vo.v);                  // reel hub held 2 s (timer stays in the page)
toggleEnv = vo => tx('C_ENV', vo.v);
toggleGestRec = vo => tx('C_GREC', vo.v);
toggleGestPlay = vo => tx('C_GPLAY', vo.v);
cycleDiv = (vo, d = 1) => tx('C_DIV', vo.v, d);
setParam = (vo, id, val) => {
  const i = PARAMS.findIndex(p => p.id === id); if (i < 0) return;
  vo.params[id] = val; const o = document.getElementById(`o${vo.v}-${id}`); if (o) o.textContent = PARAMS[i].fmt(val);
  tx('C_PARAM', vo.v, i, val);
};
setLoop = (vo, s, e, keepHome) => {                       // loop brackets dragged on the waveform
  const minLen = 0.05; s = Math.max(0, Math.min(s, MAX_LOOP - minLen)); e = Math.max(s + minLen, Math.min(e, MAX_LOOP));
  vo.params.loopS = s; vo.params.loopE = e; vo.loop = [s, e]; if (!keepHome) vo.home = [s, e]; vo.loopBars = 0;
  tx('C_SETLOOP', vo.v, s, e);
};
setQuant = on => tx('C_QUANT', 0, on ? 1 : 0);
setMode = m => tx('C_MODE', 0, Math.max(0, MODES.indexOf(m)));
clockKey = (vo, k, down) => tx('C_CK_KEY', vo.v, k.charCodeAt(0), down ? 1 : 0);
ckNote = (vo, i) => tx('C_CK_NOTE', vo.v, i);
pgKey = (cell, down) => tx('C_PG', 0, cell, down ? 1 : 0);
setMonitor = () => tx('C_MON', 0, S.monOn ? 1 : 0, S.monLvl);
dlySetDiv = (h, i) => tx('C_DLY_DIV', h, i);
dlySetFb = (h, v) => tx('C_DLY_FB', h, v);
dlyToggleLink = () => tx('C_DLY_LINK');
dlyFbJump = (h, on) => tx('C_DLY_FBJ', h, on ? 1 : 0);
dlySetFilter = v => tx('C_DLY_FLT', 0, v);
dlySetSend = (v, x) => tx('C_SEND', v, x);
dlyClear = h => tx('C_DLY_CLR', 0, h.includes(0) ? 1 : 0, h.includes(1) ? 1 : 0);
dlySetFree = on => tx('C_DLY_FREE', 0, on ? 1 : 0);
dlySetFreeTime = (h, sec) => tx('C_DLY_FT', h, sec);
dlySnapDown = i => tx('C_SNAP_DOWN', 0, i);
dlySnapUp = i => tx('C_SNAP_UP', 0, i);
dlyGRec = () => tx('C_DLY_GREC_RAW');
dlyGPlay = () => tx('C_DLY_GPLAY');
dlyGCycle = () => tx('C_DLY_GREC');
otToggleNote = i => tx('C_OT_NOTE', 0, i);
otSetSemi = (h, n) => tx('C_OT_SEMI', 0, n);
otSetSpeed = (h, raw) => tx('C_OT_SPEED', 0, raw);
otFlip = () => tx('C_OT_FLIP');
otMul = (h, f) => tx('C_OT_MUL', 0, f);
// the browser's engine / MIDI / grid code is not used in the plugin
startAudio = async () => {}; initMIDI = async () => {}; connectGrid = async () => {}; gridLEDs = () => {}; playClick = () => {};

// controls whose browser handlers change local state directly: re-wire them to the plugin
const rewire = (id, ev, fn) => { const el = document.getElementById(id); if (!el) return; const c = el.cloneNode(true); el.replaceWith(c); c.addEventListener(ev, fn); return c; };
rewire('dglide', 'pointerdown', () => tx('C_DLY_GLIDE', 0, S.dly.glide ? 0 : 1));
rewire('oslew', 'input', e => tx('C_OT_SLEW', 0, +e.target.value));
rewire('olock', 'pointerdown', () => tx('C_OT_LOCK', 0, S.dly.o.lock ? 0 : 1));
rewire('olr-0', 'pointerdown', () => tx('C_OT_LEARN'));
V.forEach(vo => {
  rewire('arm' + vo.v, 'pointerdown', () => tx('C_ARM', vo.v));
  PRESSURE.forEach((_, i) => rewire(`pr${vo.v}-${i}`, 'pointerdown', () => tx('C_PRESSURE', vo.v, i)));
});

// ── plugin state → page ──
const STEP_KEY = {}; for (const k in STEP_NAMES) STEP_KEY[STEP_NAMES[k]] = k;
const lastFl = V.map(() => []), lastCkFl = V.map(() => []);
let pgState = null, lastMode = -1, lastQuant = null;
function applyMode(m) {                                    // the DOM part of the browser's setMode
  S.mode = MODES[m];
  document.getElementById('mode-btn').textContent = { stoch: 'STOCHASTIC', clock: 'CLOCK' }[S.mode] || 'TAPE';
  document.getElementById('mode-btn').classList.toggle('on', S.mode !== 'tape');
  document.getElementById('bottom').classList.toggle('stoch', S.mode === 'stoch');
  document.getElementById('bottom').classList.toggle('clock', S.mode === 'clock');
  dlyOpen(S.dly.open);
  V.forEach(refreshUI);
}
function decodeOv(b64) {
  const bin = atob(b64), u = new Uint16Array(bin.length / 2);
  for (let i = 0; i < u.length; i++) u[i] = bin.charCodeAt(2 * i) | (bin.charCodeAt(2 * i + 1) << 8);
  const n = u.length / 2, L = new Float32Array(n), R = new Float32Array(n);
  for (let i = 0; i < n; i++) { L[i] = u[i] / 65535; R[i] = u[n + i] / 65535; }
  return [L, R];
}
function onStatus(s) {
  if (s.mode !== lastMode) { lastMode = s.mode; applyMode(s.mode); }
  if (s.quant !== lastQuant) { lastQuant = s.quant; S.quant = s.quant;
    document.getElementById('quant-btn').textContent = s.quant ? 'QUANT' : 'FREE'; document.getElementById('quant-btn').classList.toggle('on', s.quant); }
  S.bpm = s.bpm; S.tick = s.tick; S.clockRunning = s.playing; S.lastClock = performance.now(); S.midiIn = true; S.ppq = s.ppq;
  S.inPk = Math.max(S.inPk * 0.85, s.in); S.monOn = s.mon;
  document.getElementById('mon-btn').classList.toggle('on', s.mon);
  document.getElementById('led-audio').className = 'led on';
  document.getElementById('led-grid').className = s.grid ? 'led on' : 'led';
  if (s.cells) s.cells.forEach((vars, c) => { const el = document.getElementById('pgc' + c); if (el) el.title = vars.join('\n'); });
  if (s.ov) s.ov.forEach((b, v) => { if (b) { V[v].ov = decodeOv(b); V[v].ovVer = (V[v].ovVer || 0) + 1; } });
  pgState = { lv: s.pg, fl: s.pgf };
  s.voices.forEach((x, v) => {
    const vo = V[v];
    vo.playing = x.p; vo.rec = x.r; vo.recArm = x.arm === 1 ? 'start' : x.arm === 2 ? 'stop' : null; vo.thrArmed = x.thr;
    vo.envOn = x.env; vo.env = Math.max(0, x.envLvl); vo.micro = x.micro; vo.stut = x.stut; vo.stutE = x.stut; vo.div = x.div;   // stutE: lets E key-up reach the plugin
    vo.hr = [x.hl, x.hrr]; vo.phase = x.phase; vo.rate = x.rate; vo.outPk = x.vo;
    if (!vo.dragging) { vo.params.loopS = x.ls; vo.params.loopE = x.le; vo.loop = x.eloop; vo.home = x.home; vo.loopBars = x.loopBars; vo.homeBars = x.homeBars; }
    PARAMS.forEach((p, i) => { vo.params[p.id] = x.params[i];
      const sl = document.getElementById(`s${v}-${p.id}`);
      if (sl && document.activeElement !== sl && +sl.value !== x.params[i]) { sl.value = x.params[i]; document.getElementById(`o${v}-${p.id}`).textContent = p.fmt(x.params[i]); } });
    vo.gs.rec = x.grec; vo.gs.play = x.gplay; vo.gs.quant = x.gq; vo.gs.lenT = x.glenT; vo.gs.len = x.glen;
    if (vo.gs.ev.length !== x.gn) vo.gs.ev = new Array(x.gn).fill({});
    vo.queue = [...x.queued].map(k => ({ k }));
    x.flash.forEach((f, i) => { if (lastFl[v][i] !== undefined && f !== lastFl[v][i]) vo.flash[i] = 1; lastFl[v][i] = f; });
    vo.armed = x.armed; vo.pressure = x.pressure;
    vo.seq = x.seq ? { pending: x.seqPending, i: x.seqI, steps: Array.from({ length: Math.max(1, x.seqN) }, () => ({ type: STEP_KEY[x.seqStep] || 'rate' })) } : null;
    const c = ckState(vo), k = x.ck;
    c.nv = k.nv; c.dot = k.dot; c.tri = k.tri; c.half = k.half; c.pitchOn = k.pitch; c.pair = k.pair; c.pv = [k.pvL, k.pvR]; c.glide = k.glide;
    c.shuffle = k.shuffle; c.roll = k.roll ? {} : null; c.freezeOn = k.freeze; c.combo = k.combo; c.qi = k.qi;
    CLOCK_COMMANDS.forEach((cc, i) => { c.held[cc.k] = k.held[i]; if (lastCkFl[v][i] !== undefined && k.flash[i] !== lastCkFl[v][i]) c.flash[i] = 1; lastCkFl[v][i] = k.flash[i]; });
    c.q = [...x.ckQueued].map(kk => ({ k: kk }));
    refreshUI(vo);
  });
  const d = s.dly, D = S.dly;
  D.div = d.div; D.fb = d.fb; D.link = d.link; D.flt = d.flt; D.sends = d.sends; D.glide = d.glide; D.cur = d.cur; D.free = d.free; D.ft = d.ft; D.fbHeld = d.fbHeld;
  D.pend = (d.pend[0] >= 0 || d.pend[1] >= 0 || d.pendSnap >= 0) ? { div: d.pend.map(x => x >= 0 ? x : undefined), snap: d.pendSnap >= 0 ? d.pendSnap : undefined } : null;
  D.snaps = d.snaps.map(u => u ? {} : null);
  D.gs.rec = d.grec; D.gs.play = d.gplay; if (D.gs.ev.length !== d.gn) D.gs.ev = new Array(d.gn).fill({});
  const o = d.o; D.o.sp = [o.sp, o.sp]; D.o.raw = [o.raw, o.raw]; D.o.flip = [o.flip, o.flip]; D.o.mul = [o.mul, o.mul]; D.o.lock = o.lock; D.o.slew = o.slew;
  D.o.notes = o.notes; D.o.learn = o.learn ? 0 : -1; D.o.map = o.map >= 0 ? [{ cc: o.map }] : [];
}
if (BE) BE.addEventListener('status', s => { onStatus(s); trigStatus(s); laneStatus(s); panStatus(s); wireLoopMove(); });   // trigStatus: the sequencer controls (below)

// playground: levels and flashes come from the plugin
drawPlayground = () => {
  if (!pgState) return;
  for (let c = 0; c < 64; c++) {
    const el = document.getElementById('pgc' + c), lv = pgState.lv[c], f = pgState.fl[c];
    el.style.background = lv !== 0 ? `rgba(27,27,27,${(0.25 + 0.65 * (lv < 0 ? 1 : lv)).toFixed(2)})` : f > 0 ? `rgba(224,62,45,${(0.2 + 0.6 * f).toFixed(2)})` : '';
    el.classList.toggle('latched', lv < 0);
  }
  for (const vo of V) {
    document.getElementById('arm' + vo.v).classList.toggle('on', vo.armed);
    PRESSURE.forEach((_, i) => document.getElementById(`pr${vo.v}-${i}`).classList.toggle('on', i <= vo.pressure));
  }
};
// clock readout: Ableton's transport (the plugin reads it directly)
const __draw = draw;
draw = now => {
  __draw(now);
  const cs = document.getElementById('clock-status'), bar = Math.floor((S.ppq || 0) / 4) + 1, beat = Math.floor((((S.ppq || 0) % 4) + 4) % 4) + 1;
  cs.textContent = (S.clockRunning ? '▶ ' : '■ ') + (S.bpm ? S.bpm.toFixed(1) + ' BPM' : '…') + (S.clockRunning ? `  ${bar}.${beat}` : '');
  cs.classList.toggle('live', S.clockRunning); cs.title = "Ableton's transport, read by the plugin";
};

// ── MIDI command sequencers: SEQ / direction / channel on each lane and on the delay snapshots; MIDI IN in the header ──
const DIRS = ['→', '←', '?'], DIR_TIPS = ['forward', 'backward', 'random'];
const TRIG = { v: V.map(() => [false, 0, 0, -1]), d: [false, 0, 0, -1] };
(function () {
  const st = document.createElement('style');
  st.textContent = '.divbtn.on { background: #2a2a28; border-color: #2a2a28; color: #f2f2f0; } .divbtn.seqb { margin-left: -5px; padding: 3px 7px; user-select: none; }' +
    ' .st .info { gap: 10px; min-width: 0; } .st .info > span { white-space: nowrap; } .st .info > span:first-child { overflow: hidden; text-overflow: ellipsis; min-width: 0; }' +
    ' .st .info .gest-info { overflow: hidden; text-overflow: ellipsis; min-width: 0; }' +
    ' .divbtn.seqd { min-width: 10px; text-align: center; } #trig-in { max-width: 140px; }';
  document.head.appendChild(st);
})();
function seqButtons(v, mk) {                                // v 0–3 lanes, 4 = delay
  const id = s => (v === 4 ? 'd' : '') + s + (v === 4 ? '' : v);
  const on = mk('SEQ', id('seq'), 'Command sequencer: each MIDI note on the chosen channel fires the next ' + (v === 4 ? 'stored snapshot' : 'command'));
  const dir = mk('→', id('sdir'), 'Direction: forward → backward ← random ?');
  const ch = mk('CH 1', id('sch'), 'MIDI channel (click +1, Shift+click −1)');
  dir.classList.add('seqd');
  on.addEventListener('pointerdown', e => { e.stopPropagation(); const t = v === 4 ? TRIG.d : TRIG.v[v]; tx('C_TRIG', v, 0, t[0] ? 0 : 1); });
  dir.addEventListener('pointerdown', e => { e.stopPropagation(); const t = v === 4 ? TRIG.d : TRIG.v[v]; tx('C_TRIG', v, 1, (t[1] + 1) % 3); });
  ch.addEventListener('pointerdown', e => { e.stopPropagation(); const t = v === 4 ? TRIG.d : TRIG.v[v]; tx('C_TRIG', v, 2, (t[2] + (e.shiftKey ? 15 : 1)) % 16); });
  return [on, dir, ch];
}
function ensureSeqUI() {
  V.forEach(vo => {
    const div = document.getElementById('div' + vo.v); if (!div || document.getElementById('seq' + vo.v)) return;
    let after = div;
    seqButtons(vo.v, (txt, id, tip) => { const b = document.createElement('span'); b.className = 'divbtn seqb'; b.id = id; b.title = tip; b.textContent = txt; after.after(b); after = b; return b; });
    const oc = document.createElement('span'); oc.className = 'divbtn seqb'; oc.id = 'oct' + vo.v; oc.textContent = 'OCT 0';
    oc.title = 'Octave for everything on this lane, -2 … +2 (click +1, Shift+click -1)'; after.after(oc);
    oc.addEventListener('pointerdown', e => { e.stopPropagation(); const o = OCT[vo.v] + (e.shiftKey ? -1 : 1); if (o >= -2 && o <= 2) tx('C_OCT', vo.v, o); });
  });
  const grec = document.getElementById('dgrec');
  if (grec && !document.getElementById('dseq'))
    seqButtons(4, (txt, id, tip) => { const b = document.createElement('div'); b.className = 'dbtn'; b.id = id; b.title = tip; b.textContent = txt; grec.before(b); return b; });
  const tiles = document.querySelector('#topline .tiles');
  if (tiles && !document.getElementById('trig-in')) {
    const t = document.createElement('div'); t.className = 'tile';
    t.innerHTML = '<div class="cap">MIDI IN</div><div class="row"><select class="inp" id="trig-in" title="MIDI input for the command sequencers (notes)"><option value="">All inputs</option></select></div>';
    tiles.appendChild(t);
    t.querySelector('select').addEventListener('change', e => { if (BE) BE.emitEvent('trigIn', { name: e.target.value }); });
  }
}
function showTrig(v, t) {
  const id = s => (v === 4 ? 'd' : '') + s + (v === 4 ? '' : v);
  const on = document.getElementById(id('seq')); if (!on) return;
  on.classList.toggle('on', !!t[0]);
  const d = document.getElementById(id('sdir')); d.textContent = DIRS[t[1]] || '→'; d.title = 'Direction: ' + DIR_TIPS[t[1]] + ' (click to change)';
  document.getElementById(id('sch')).textContent = 'CH ' + (t[2] + 1);
}
function trigStatus(s) {
  ensureSeqUI();
  if (s.voices) s.voices.forEach((x, v) => { if (x.trig) { TRIG.v[v] = x.trig; showTrig(v, x.trig); } });
  if (s.dtrig) { TRIG.d = s.dtrig; showTrig(4, s.dtrig); }
  if (s.midiIns) {
    const sel = document.getElementById('trig-in');
    if (sel && document.activeElement !== sel) {
      const want = ['', ...s.midiIns];
      if (s.trigIn && !want.includes(s.trigIn)) want.push(s.trigIn);          // saved input that is not connected right now
      const have = [...sel.options].map(o => o.value);
      if (want.join('\n') !== have.join('\n')) sel.innerHTML = want.map(n => `<option value="${n.replace(/"/g, '&quot;')}">${n ? n.replace(/</g, '&lt;') : 'All inputs'}${n && !s.midiIns.includes(n) ? ' (not connected)' : ''}</option>`).join('');
      sel.value = s.trigIn || '';
    }
  }
}
ensureSeqUI();

// ── LANES: switch lanes on/off (off = hidden, not processed, tape kept); the window follows the content ──
const LANE_ON = [true, false, false, false], BEAT = [0, 0, 0, 0], OCT = [0, 0, 0, 0], EXT = [0, 0, 0, 0], EXC = [0, 0, 0, 0];
(function () {
  const st = document.createElement('style');
  st.textContent = '#lanes-row .pill { min-width: 26px; padding-left: 8px; padding-right: 8px; } .lane.off { display: none; } body { align-items: flex-start; }';
  document.head.appendChild(st);
})();
function ensureLanesTile() {
  const tiles = document.querySelector('#topline .tiles');
  if (!tiles || document.getElementById('lanes-row')) return;
  const t = document.createElement('div'); t.className = 'tile';
  t.innerHTML = '<div class="cap">LANES</div><div class="row" id="lanes-row">' +
    [0, 1, 2, 3].map(v => `<button class="pill" id="lane-on${v}" title="Lane ${v + 1} on/off. Off: hidden and not processed; its tape is kept">${v + 1}</button>`).join('') + '</div>';
  tiles.insertBefore(t, tiles.children[1] || null);                 // right after MODE
  [0, 1, 2, 3].forEach(v => document.getElementById('lane-on' + v).addEventListener('click', () => {
    if (LANE_ON[v] && LANE_ON.filter(Boolean).length === 1) return;  // keep at least one lane
    tx('C_LANE_ON', v, LANE_ON[v] ? 0 : 1);
  }));
}
function showLanes() {
  ensureLanesTile();
  V.forEach(vo => {
    const on = LANE_ON[vo.v];
    const el = document.getElementById('lane' + vo.v); if (el) el.classList.toggle('off', !on);
    const b = document.getElementById('lane-on' + vo.v); if (b) b.classList.toggle('on', on);
  });
  if (!LANE_ON[SEL]) { const f = LANE_ON.indexOf(true); if (f >= 0) selectVoice(f); }
}
let lastH = 0;
function reportSize() {                                             // the plugin window fits the visible content
  const d = document.getElementById('device'); if (!d || !BE) return;
  const h = Math.ceil(d.getBoundingClientRect().bottom + 18);
  if (Math.abs(h - lastH) > 1) { lastH = h; BE.emitEvent('size', { h }); }
}
function laneStatus(s) {
  if (s.voices) {
    let changed = false;
    s.voices.forEach((x, v) => {
      if (x.oct !== undefined) { OCT[v] = x.oct; const o = document.getElementById('oct' + v); if (o) { o.textContent = 'OCT ' + (x.oct > 0 ? '+' : '') + x.oct; o.classList.toggle('on', x.oct !== 0); } }
      if (x.beat !== undefined) BEAT[v] = x.beat;
      if (x.exT !== undefined) { EXT[v] = x.exT; EXC[v] = x.exC; } if (x.on !== undefined && LANE_ON[v] !== !!x.on) { LANE_ON[v] = !!x.on; changed = true; } });
    if (changed || !document.getElementById('lanes-row')) showLanes();
  }
  reportSize(); showBeatLines(); showEx();
}

// ── Shift+drag on the loop brackets: in CLOCK both points snap to 1/4 steps (done in the engine) ──
let SHIFT = false;
['pointerdown', 'pointermove', 'pointerup'].forEach(t => window.addEventListener(t, e => { SHIFT = e.shiftKey; }, true));
window.addEventListener('keydown', e => { if (e.key === 'Shift') SHIFT = true; }, true);
window.addEventListener('keyup', e => { if (e.key === 'Shift') SHIFT = false; }, true);
// magnetic: the bracket moves freely and sticks near a 1/4 line (beat = the lane's tape seconds per 1/4). Once stuck it
// holds until the mouse is 16 px away, so it is easy to feel. While Shift is down in CLOCK the 1/4 lines are drawn.
const STUCK = [{}, {}, {}, {}];
function beatPx(vo) { const cv = document.getElementById('w' + vo.v), w = cv ? cv.getBoundingClientRect().width : 0; return w > 0 && BEAT[vo.v] > 0 ? BEAT[vo.v] / vo.view * w : 0; }
{ const plainSetLoop = setLoop;
  setLoop = (vo, s, e, keepHome) => {
    if (SHIFT && S.mode === 'clock' && !keepHome && BEAT[vo.v] > 0) {
      const cv = document.getElementById('w' + vo.v), w = cv ? cv.getBoundingClientRect().width : 0;
      const pxS = w > 0 ? vo.view / w : 0, b = BEAT[vo.v], st = STUCK[vo.v];
      const mag = (x, k) => {
        const g = Math.round(x / b) * b;
        if (st[k] !== undefined && Math.abs(x - st[k]) <= 16 * pxS) return st[k];   // stay stuck
        if (Math.abs(x - g) <= 10 * pxS) { st[k] = g; return g; }                   // catch
        delete st[k]; return x;
      };
      s = mag(s, 's'); e = mag(e, 'e');
    } else STUCK[vo.v] = {};
    plainSetLoop(vo, s, e, keepHome);
  }; }
(function () {
  const st = document.createElement('style');
  st.textContent = '.beatlines { position: absolute; pointer-events: none; display: none; z-index: 2; }';
  document.head.appendChild(st);
})();
function showBeatLines() {
  const on = SHIFT && S.mode === 'clock';
  V.forEach(vo => {
    const cv = document.getElementById('w' + vo.v); if (!cv) return;
    let ov = document.getElementById('bl' + vo.v);
    if (!ov) { ov = document.createElement('div'); ov.className = 'beatlines'; ov.id = 'bl' + vo.v; cv.parentElement.appendChild(ov); if (getComputedStyle(cv.parentElement).position === 'static') cv.parentElement.style.position = 'relative'; }
    const px = beatPx(vo);
    if (!on || px < 3 || !LANE_ON[vo.v]) { ov.style.display = 'none'; return; }
    ov.style.left = cv.offsetLeft + 'px'; ov.style.top = cv.offsetTop + 'px'; ov.style.width = cv.offsetWidth + 'px'; ov.style.height = cv.offsetHeight + 'px';
    ov.style.background = `repeating-linear-gradient(to right, rgba(217,58,46,0.35) 0, rgba(217,58,46,0.35) 1px, transparent 1px, transparent ${px}px)`;
    ov.style.display = 'block';
  });
}
['pointermove', 'pointerdown', 'pointerup', 'keydown', 'keyup'].forEach(t => window.addEventListener(t, showBeatLines));
showLanes();

// ── Shift+click a command key: switch it off on this lane (dark grey; the key, keyboard, grid and sequencer skip it) ──
(function () {
  const st = document.createElement('style');
  st.textContent = '.key.ex { background: #5b5b58 !important; box-shadow: inset 0 1px 3px rgba(0,0,0,0.35) !important; } .key.ex .k, .key.ex .d { color: #8a8a86 !important; }';
  document.head.appendChild(st);
  [['keys', 0], ['ckeys', 1]].forEach(([id, clock]) => {
    const box = document.getElementById(id); if (!box) return;
    box.addEventListener('pointerdown', e => {                 // capture: runs before the key's own handler
      if (!e.shiftKey) return;
      const k = e.target.closest('.key'); if (!k) return;
      e.stopPropagation(); e.preventDefault();
      tx('C_EX', SEL, clock, parseInt(k.id.split('-')[1], 10));
    }, true);
  });
})();
function showEx() {
  document.querySelectorAll('#keys .key').forEach(k => k.classList.toggle('ex', !!((EXT[SEL] >> parseInt(k.id.split('-')[1], 10)) & 1)));
  document.querySelectorAll('#ckeys .key').forEach(k => k.classList.toggle('ex', !!((EXC[SEL] >> parseInt(k.id.split('-')[1], 10)) & 1)));
}

// ── PAN: one fader per lane (L … C … R) in place of PAN L / PAN R; the heads keep their spread around it ──
const PAN = [0, 0, 0, 0];
const fmtPan = x => { const p = Math.round(Math.abs(x) * 100); return p === 0 ? 'C' : (x < 0 ? 'L' : 'R') + p; };
function setupPan() {
  V.forEach(vo => {
    const r = document.getElementById(`s${vo.v}-panR`); if (r) r.closest('.srow').style.display = 'none';
    const l = document.getElementById(`s${vo.v}-panL`); if (!l || l.dataset.pan) return;
    l.dataset.pan = '1'; l.title = 'Pan: L … C … R (both heads move together, keeping their spread)';
    const lab = l.closest('.srow').querySelector('label'); if (lab) lab.textContent = 'PAN';
    l.value = PAN[vo.v]; const o = document.getElementById(`o${vo.v}-panL`); if (o) o.textContent = fmtPan(PAN[vo.v]);
  });
}
{ const plainSetParam = setParam;
  setParam = (vo, id, val) => {
    if (id === 'panL') { PAN[vo.v] = val; const o = document.getElementById(`o${vo.v}-panL`); if (o) o.textContent = fmtPan(val); tx('C_PAN', vo.v, val); return; }
    plainSetParam(vo, id, val);
  }; }
function panStatus(s) {
  setupPan();
  if (s.voices) s.voices.forEach((x, v) => {
    if (x.pan === undefined) return; PAN[v] = x.pan;
    const l = document.getElementById(`s${v}-panL`); if (l && document.activeElement !== l) { l.value = x.pan; }
    const o = document.getElementById(`o${v}-panL`); if (o && document.activeElement !== l) o.textContent = fmtPan(x.pan);
  });
}

// ── TAPE: Shift+drag between the brackets moves the whole loop (same length); G·REC records it like a bracket drag ──
function wireLoopMove() {
  V.forEach(vo => {
    const cv = document.getElementById('w' + vo.v); if (!cv || cv.dataset.move) return; cv.dataset.move = '1';
    let mv = null;
    const sec = e => { const r = cv.getBoundingClientRect(); return Math.max(0, Math.min(1, (e.clientX - r.left) / r.width)) * vo.view; };
    const pxOf = (e, t) => { const r = cv.getBoundingClientRect(); return t / vo.view * r.width - (e.clientX - r.left); };
    cv.addEventListener('pointerdown', e => {
      if (!e.shiftKey || S.mode !== 'tape') return;
      const t = sec(e), s = vo.params.loopS, en = vo.params.loopE;
      if (t <= s || t >= en || Math.abs(pxOf(e, s)) < 8 || Math.abs(pxOf(e, en)) < 8) return;   // on a bracket: the bracket drag
      mv = { off: t - s, len: en - s }; vo.dragging = true; cv.setPointerCapture(e.pointerId); e.stopImmediatePropagation();
    }, true);
    cv.addEventListener('pointermove', e => {
      if (!mv) return; e.stopImmediatePropagation();
      const s = Math.max(0, Math.min(MAX_LOOP - mv.len, sec(e) - mv.off)); setLoop(vo, s, s + mv.len);
    }, true);
    cv.addEventListener('pointerup', e => { if (mv) { mv = null; vo.dragging = false; e.stopImmediatePropagation(); } }, true);
  });
}
