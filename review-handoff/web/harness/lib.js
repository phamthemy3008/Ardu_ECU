// Shared helpers: browser/page setup, in-page fake Web Serial port + fake ECU (protocol v2 or old firmware),
// timer throttling / hidden-tab emulation, PASS/FAIL reporting.
let pw;
try { pw = require('playwright'); } catch (e) { pw = require('/opt/node-tools/node_modules/playwright'); }
const path = require('path');
const fs = require('fs');
const { startServer, REPO, TOOLS } = require('./server');
const crypto = require('crypto');

/* ------------------------------------------------------------------ */
/* In-page init script (runs before any page script).                  */
/* ------------------------------------------------------------------ */
function harnessInit(cfg) {
  const RT = {
    setTimeout: window.setTimeout.bind(window), setInterval: window.setInterval.bind(window),
    clearTimeout: window.clearTimeout.bind(window), clearInterval: window.clearInterval.bind(window)
  };
  window.__RT = RT;
  window.__cfg = cfg;
  // CSP violations reported by the browser (the harness fails on any)
  window.__csp = [];
  document.addEventListener('securitypolicyviolation', (e) => {
    window.__csp.push(e.violatedDirective + ' ' + (e.blockedURI || '') + ' ' + (e.sourceFile || '') + ':' + (e.lineNumber || 0));
  }, true);
  // Key/pointer timestamps, captured before any page listener (registered first, capture phase).
  window.__keys = [];
  const qLen = () => { try { return (typeof txq !== 'undefined') ? txq.q.length + (txq.busy ? 1 : 0) : -1; } catch (e) { return -1; } };
  window.addEventListener('keydown', (e) => { window.__keys.push({ t: performance.now(), code: e.code, key: e.key, repeat: e.repeat, shift: e.shiftKey, q: qLen() }); }, true);
  window.__pointers = [];
  window.addEventListener('pointerdown', (e) => { window.__pointers.push({ t: performance.now(), id: (e.target && e.target.id) || '', q: qLen() }); }, true);
  // Page-side writer.write() calls (time the page handed a frame to the port, before any sink scheduling).
  window.__wcalls = [];
  try {
    const W = WritableStreamDefaultWriter.prototype, origWrite = W.write, wdec = new TextDecoder();
    W.write = function (c) {
      try { if (c && c.byteLength && c.byteLength < 300 && window.__wcalls.length < 20000) window.__wcalls.push({ t: performance.now(), raw: wdec.decode(c).trim() }); } catch (e) {}
      return origWrite.apply(this, arguments);
    };
  } catch (e) {}
  // Blocking dialogs are recorded (they must never be used).
  window.__dialogs = [];
  for (const k of ['alert', 'confirm', 'prompt']) {
    window[k] = function (m) { window.__dialogs.push(k + ': ' + m); return k === 'confirm' ? false : null; };
  }
  if (cfg.poisonLocalStorage) {
    try { localStorage.setItem('ecu_safety_thresholds_v1', JSON.stringify({ pegtMax: 2000, egtMax: 2000, maxRpm: 999999 })); } catch (e) {}
  }
  // Background-tab emulation: main-thread timers are clamped to >= throttleMs; page reports hidden.
  if (cfg.throttleMs) {
    const T = cfg.throttleMs;
    window.setTimeout = function (fn, d, ...a) { return RT.setTimeout(fn, Math.max(Number(d) || 0, T), ...a); };
    window.setInterval = function (fn, d, ...a) { return RT.setInterval(fn, Math.max(Number(d) || 0, T), ...a); };
  }
  if (cfg.hidden) {
    Object.defineProperty(Document.prototype, 'visibilityState', { get() { return 'hidden'; }, configurable: true });
    Object.defineProperty(Document.prototype, 'hidden', { get() { return true; }, configurable: true });
  }
  if (cfg.noSerial) return;

  /* ---------------- fake ECU ---------------- */
  const enc = new TextEncoder();
  const dec = new TextDecoder();
  function crc8(str) {
    let crc = 0;
    for (let i = 0; i < str.length; i++) {
      crc ^= str.charCodeAt(i);
      for (let j = 0; j < 8; j++) crc = (crc & 0x80) ? (((crc << 1) ^ 0x07) & 0xFF) : ((crc << 1) & 0xFF);
    }
    return crc;
  }
  const ecu = {
    oldFw: !!cfg.oldFw, teleMs: cfg.teleMs || 100, writeDelayMs: cfg.writeDelayMs || 0, baud: 115200,
    st: { egt: 25, pump: 1000, start: 1000, ign: 0, v1: 0, v2: 0, trip: 'NONE', link: 'IDLE', purge: 0 },
    cfg: { pegtMax: 740, egtMax: 800, maxRpm: 160000 },
    fields: {},              // overrides/extra keys for WEB_DATA
    telemetry: true,
    ignoreStop: false,       // never answer estop/coolstop/alloff
    confirmAfter: 1,         // answer only from the N-th stop write on
    echoStop: true,          // send "-> [RX OK]: estop" echo
    ignoreSet: false,        // do not apply set pegtmax/... (to test verify)
    ignoreIgn: false,        // accept 'ign on' but do not change state
    noRotationCheck: false,  // refuse ign on / valves with NO_ROTATION when rpm <= 1000
    dropConfig: false,       // never answer getcfg
    hbArmed: false, lastHb: 0, linkTo: 3000,
    stopCount: 0, holdUntil: 0,
    tx: [], rx: [], trips: [],
    failWrites: false,
    otaCheck: '',            // answer to "ota check": 'new' / 'unverified' (pending update) or a line such as 'EV:OTA_ERR|NO_WIFI'
    egtInvalid: false,       // EGT invalid: telemetry EGT=ERR(OPEN), ota check / confirm refused EGT_INVALID unless "force"
    wifiScan: 'WIFISCAN: NONE',   // answer line to "wifi scan" (firmware: SSID bytes % | , < 0x20 > 0x7e as %XX)
    otaPending: false, otaUrl: 'https://ecu.example/firmware.bin', otaCmds: [],
    bootSeq: 0, bootRx: null,  // cfg.bootMs: boot in progress / lines received during the boot (handled after EV:BOOT)
    everOn: false, egtSeenHot: false,   // thermal history since boot (purge decision when the EGT is invalid)
  };
  window.__ecu = ecu;
  window.__signals = [];
  window.__sigTimes = [];   // performance.now() of every setSignals call (parallel to __signals)
  window.__lines = [];      // every modem-line change: { t, dtr, rts, why: 'open'|'setSignals'|'close' }
  window.__resetSeen = [];  // every moment the lines were in the auto-reset state DTR=0 / RTS=1 (EN low)
  window.__openAt = [];
  window.__openOpts = [];
  window.__requestPortCalls = 0;

  function live() { const s = ecu.st; return (s.pump > 1000 || s.v1 || s.v2 || s.ign || s.start > 1000) ? 1 : 0; }
  function rpm() { return ecu.fields.RPM !== undefined ? Number(ecu.fields.RPM) : (ecu.st.start > 1000 ? (ecu.st.start - 1000) * 20 : 0); }
  // Firmware serial gate (cfg.txGate = { reserve, replyPad }), numbers of ECU_ManualV1.ino (core 3.3.11): TX ring 4096
  // bytes drained at 115200 baud, every write call costs its bytes + CR LF + a 28-byte ring item (20 B event + 8 B data
  // header), availableForWrite() reports at most 2020 bytes while the queued data wraps; a non-STOP line other than `hb`
  // and a fuel-reducing `pump <us>` is executed only while the free room is >= `reserve` (RX_EXEC_RESERVE = 1536): the
  // first line of an episode is answered ERR:REFUSED|BUSY|<first word>, and one EV:RX_BUSY|DROPPED=<n> follows when room
  // returns. `replyPad` = extra reply bytes per executed command (the firmware's confirmation lines).
  const gate = cfg.txGate ? Object.assign({ ring: 4096, reserve: 1536, essReserve: 384, replyPad: 32, itemBytes: 28, wrapCap: 2020, used: 0, t: 0, dropped: 0, episode: false, maxUsed: 0, busy: 0 }, cfg.txGate) : null;
  ecu.gate = gate;
  function gateDrain() { const now = performance.now(); gate.used = Math.max(0, gate.used - (now - gate.t) * ecu.baud / 10000); gate.t = now; }
  function gateRoom() { gateDrain(); const free = gate.ring - gate.used; return gate.used > 0 ? Math.min(free, gate.wrapCap) : free; }
  function emit(line) {
    ecu.rx.push({ t: performance.now(), line });
    if (gate) { gateDrain(); gate.used += line.length + 2 + gate.itemBytes; gate.maxUsed = Math.max(gate.maxUsed, gate.used); }
    port.feed(line + '\n');
  }
  ecu.mode = 'app';         // 'app' (firmware runs) | 'reset' (EN low) | 'rom' (download mode) | 'stub' | 'dead' (no app)
  ecu.emit = emit;
  function outputsOff(keepStarter) {
    const s = ecu.st; s.pump = 1000; s.ign = 0; s.v1 = 0; s.v2 = 0; if (!keepStarter) s.start = 1000;
  }
  function trip(code, detail) {
    ecu.st.trip = code; ecu.trips.push({ t: performance.now(), code });
    outputsOff(true);
    emit('ERR:' + code + (detail ? '|' + detail : ''));
  }
  ecu.trip = trip;
  // thermal history of the firmware: fuel or igniter on since boot, a valid EGT >= 80 C seen since boot
  function noteHistory() {
    const s = ecu.st;
    if (s.ign || s.pump > 1000 || s.v1 || s.v2) ecu.everOn = true;
    if (!ecu.egtInvalid && s.egt >= 80) ecu.egtSeenHot = true;
  }
  // operator estop / coolstop like the firmware's emergencyStop("CMD"): thermal reason = EGT valid ? EGT > 80 C : thermal
  // history; a running starter keeps its setting (raised to 1300 us if thermal) -> EV:A03|START=<us>; starter off + thermal
  // -> starter 1300 us, EV:A03|EGT=<c> / EGT=ERR; otherwise EV:A04. The purge timer (PURGE=1) only with a thermal reason
  // (an operator stop of a cold cranking engine leaves PURGE=0 and the starter running).
  function stopResponse() {
    noteHistory();
    const s = ecu.st, running = s.start > 1000;
    const thermal = ecu.egtInvalid ? (ecu.everOn || ecu.egtSeenHot) : s.egt > 80;
    outputsOff(true);
    ecu.holdUntil = performance.now() + 1500;
    if (thermal) s.purge = 1;
    if (running) { if (thermal && s.start < 1300) s.start = 1300; return 'EV:A03|START=' + s.start; }
    if (thermal) { s.start = 1300; return 'EV:A03|EGT=' + (ecu.egtInvalid ? 'ERR' : s.egt.toFixed(1)); }
    return 'EV:A04';
  }
  function isFuel(c) {
    if (/^(valve1|valve2|ign) on$/.test(c) || /^esccal start/.test(c)) return true;
    const m = /^pump (\d+)$/.exec(c); return !!(m && +m[1] > 1000);
  }
  // the firmware's echo (rxEcho): after a word "wifi " the SSID (quoted or not) is kept and the rest becomes " ****"
  function echoMask(s) {
    for (let i = 0; i + 5 <= s.length; i++) {
      if ((i > 0 && s[i - 1] !== ' ') || s.substr(i, 5).toLowerCase() !== 'wifi ') continue;
      let j = i + 5, unterminated = false;
      while (j < s.length && s[j] === ' ') j++;
      if (s[j] === '"') { const q = s.indexOf('"', j + 1); if (q >= 0) j = q + 1; else { j++; unterminated = true; } }
      else while (j < s.length && s[j] !== ' ') j++;
      let k = j;
      while (k < s.length && s[k] === ' ') k++;
      if (k < s.length || unterminated) return s.slice(0, j) + ' ****';
      break;
    }
    return s;
  }
  function parseRaw(raw) {
    let cmd = raw, crcOk = null;
    const m = /^(.*)#([0-9A-Fa-f]{2})$/.exec(raw);
    if (m) { cmd = m[1]; crcOk = parseInt(m[2], 16) === crc8(cmd); }
    return { cmd, c: cmd.trim().toLowerCase(), crcOk, hasCrc: !!m };
  }
  function handleCmd(raw) {
    const now = performance.now();
    const { cmd, c, crcOk, hasCrc } = parseRaw(raw);
    if (hasCrc && !crcOk) { emit('-> [RX NOISE DROPPED]: ' + raw); return; }
    const allOffLike = c === 'alloff' || c === 'stop' || c === 'off' || c === 'shutdown';
    const isStop = c === 'estop' || c === 'coolstop' || allOffLike;
    if (isStop) {
      ecu.stopCount++;
      if (ecu.ignoreStop || ecu.stopCount < ecu.confirmAfter) return;
      if (ecu.echoStop) emit('-> [RX OK]: ' + c);
      if (allOffLike) {
        noteHistory();
        outputsOff(false); ecu.st.purge = 0; ecu.holdUntil = now + 1500; emit('EV:A05');
        // firmware allOffReport(): while the engine may be hot one warning line follows
        if (ecu.egtInvalid ? (ecu.everOn || ecu.egtSeenHot) : ecu.st.egt > 80)
          emit('-> WARNING: engine may be hot (EGT=' + (ecu.egtInvalid ? 'ERR' : ecu.st.egt.toFixed(1)) + ') and nothing is cooling it - send estop to start the cooling purge.');
      }
      else emit(stopResponse());
      return;
    }
    const fuelCut = (() => { const m = /^pump (\d+)$/.exec(c); return !!(m && +m[1] >= 1000 && +m[1] <= ecu.st.pump); })();
    if (gate && c !== 'hb' && !fuelCut) {
      if (gateRoom() < gate.reserve) {
        gate.dropped++; gate.busy++;
        if (!gate.episode) { gate.episode = true; emit('ERR:REFUSED|BUSY|' + c.split(' ')[0]); }
        return;
      }
    }
    if (c === 'hb') {
      if (ecu.oldFw) { emit('Unknown command. Type help'); return; }
      ecu.lastHb = now;
      // firmware linkHeartbeat(): arms only with a link time-out (LINK_TO=0 -> LINK=OFF, never armed)
      if (!ecu.hbArmed && ecu.linkTo > 0) { ecu.hbArmed = true; ecu.st.link = 'ARMED'; emit('EV:LINK|ARMED'); }
      return;
    }
    emit('-> [RX OK]: ' + echoMask(cmd));
    if (gate && gate.replyPad > 0) emit('> ' + c.slice(0, 20) + ' '.repeat(Math.max(0, gate.replyPad - 3 - Math.min(20, c.length))));
    // help: one write of ~1150 bytes in 16 lines (the firmware's HELP_TEXT), printed only when it leaves TX_ESS_RESERVE
    // (384 bytes) free, otherwise the short busy line (printHelp)
    if (c === 'help') {
      const text = Array.from({ length: 16 }, (_, i) => 'HELP ' + String(i).padStart(2, '0') + ' ' + '.'.repeat(63)).join('\n');
      if (gate && gateRoom() < text.length + 16 + gate.essReserve) emit('help: serial output busy - send help again.');
      else emit(text);
      return;
    }
    const kw = c.split(' ')[0];
    if (isFuel(c)) {
      if (ecu.st.trip !== 'NONE') { emit('ERR:REFUSED|TRIP_LATCHED|' + kw); return; }
      if (now < ecu.holdUntil) { emit('ERR:REFUSED|ESTOP_HOLD|' + kw); return; }
      if (ecu.noRotationCheck && rpm() <= 1000 && (c === 'ign on' || /^valve/.test(c))) { emit('ERR:REFUSED|NO_ROTATION|' + kw); return; }
    }
    let r;
    if ((r = /^pump (\d+)$/.exec(c))) ecu.st.pump = +r[1];
    else if (c === 'pump off') { ecu.st.pump = 1000; ecu.st.v1 = 0; ecu.st.v2 = 0; emit('EV:A01'); }
    else if ((r = /^starter (\d+)$/.exec(c))) { ecu.st.start = +r[1]; ecu.st.purge = 0; }
    else if (c === 'starter off') { ecu.st.start = 1000; ecu.st.purge = 0; }
    else if (c === 'ign on') { if (!ecu.ignoreIgn) ecu.st.ign = 1; }
    else if (c === 'ign off') ecu.st.ign = 0;
    else if (c === 'valve1 on') ecu.st.v1 = 1;
    else if (c === 'valve1 off') ecu.st.v1 = 0;
    else if (c === 'valve2 on') ecu.st.v2 = 1;
    else if (c === 'valve2 off') ecu.st.v2 = 0;
    else if (c === 'ack') {
      if (ecu.oldFw) emit('Unknown command. Type help');
      else if (live()) emit('ERR:REFUSED|ENGINE_LIVE|ack');
      else { emit('EV:ACK|' + ecu.st.trip); ecu.st.trip = 'NONE'; }
    } else if (c === 'getcfg') {
      if (ecu.oldFw) emit('Unknown command. Type help'); else if (!ecu.dropConfig) emit(cfgLine());
    } else if ((r = /^set (pegtmax|egtmax|maxrpm) (\S+)$/.exec(c))) {
      if (!ecu.ignoreSet) {
        const v = Number(r[2]);
        if (r[1] === 'pegtmax') ecu.cfg.pegtMax = v; if (r[1] === 'egtmax') ecu.cfg.egtMax = v; if (r[1] === 'maxrpm') ecu.cfg.maxRpm = v;
      }
    } else if (c === 'showcfg') {
      if (ecu.oldFw) emit('CFG: (old style)');
      // the showcfg block: one write (~500 bytes), not gated (RX_EXEC_RESERVE leaves room for it)
      else emit(['===== SETUP (NVS = boot config; savecfg = NVS + SD export, loadcfg = SD import) =====',
        'pegtmax=' + ecu.cfg.pegtMax + '.0 C | egtmax=' + ecu.cfg.egtMax + '.0 C | maxrpm=' + ecu.cfg.maxRpm + ' | linktimeout=' + ecu.linkTo + ' ms',
        'startset=1200 us | pumpset=1150 us | startstep=10 us | pumpstep=5 us | pumpramp=1 | starterramp=1', 'ppr=1', 'rpmfilter=40 us (effective 40 us)', 'rpmedge=RISING',
        'wifi ssid=bench | ota url=' + (ecu.otaUrl || '-'), 'ESC period pump/start=2500.0/2500.0 us', 'SD=OK | BUILD=' + (ecu.build || 'deadbeef') + ' | VER=8.0 | NVS up to date',
        '================='].join('\n'));
    }
    else if (c === 'wifi scan' || c === 'scan wifi') {
      if (live()) emit('ERR:REFUSED|ENGINE_LIVE|wifi scan');
      else { emit('WIFI: Starting async scan...'); RT.setTimeout(() => emit(ecu.wifiScan), 50); }
    } else if (/^(set )?ota check( force)?$/.test(c) || c === 'check ota') {
      // firmware: refused while live; EGT invalid / > 100 C refused unless "force" (force skips only the EGT checks)
      ecu.otaCmds.push(c);
      if (live()) emit('ERR:REFUSED|ENGINE_LIVE|ota check');
      else if (!/ force$/.test(c) && ecu.egtInvalid) emit('ERR:REFUSED|EGT_INVALID|ota check');
      else if (!/ force$/.test(c) && ecu.st.egt > 100) emit('ERR:REFUSED|ENGINE_HOT|ota check');
      else if (!ecu.otaUrl) emit('EV:OTA_ERR|NO_URL');
      else if (ecu.otaCheck === 'new' || ecu.otaCheck === 'unverified') { ecu.otaPending = true; ecu.fields.OTA = 'PENDING_30S'; emit(ecu.otaCheck === 'new' ? 'EV:OTA_NEW_VER' : 'EV:OTA_NEW_VER|UNVERIFIED'); }
      else emit(ecu.otaCheck || 'EV:OTA_ERR|NO_WIFI');
    } else if (/^(set )?ota confirm( force)?$/.test(c)) {
      ecu.otaCmds.push(c);
      if (live()) emit('ERR:REFUSED|ENGINE_LIVE|ota confirm');
      else if (!/ force$/.test(c) && ecu.egtInvalid) emit('ERR:REFUSED|EGT_INVALID|ota confirm');
      else if (!/ force$/.test(c) && ecu.st.egt > 100) emit('ERR:REFUSED|ENGINE_HOT|ota confirm');
      else if (!ecu.otaUrl) emit('EV:OTA_ERR|NO_URL');
      else if (!ecu.otaPending) emit('HTTP OTA: No update pending to confirm.');
      else { ecu.otaPending = false; ecu.fields.OTA = 'BUSY'; emit('HTTP OTA: User CONFIRMED! Starting update...'); }
    } else if (c === 'ota cancel' || c === 'set ota cancel') {
      ecu.otaCmds.push(c);
      if (ecu.otaPending) { ecu.otaPending = false; ecu.fields.OTA = 'OFF'; emit('EV:OTA_CANCELED'); } else emit('HTTP OTA: No update pending.');
    } else if (c === 'set ota on' || c === 'set ota off') {
      ecu.otaCmds.push(c);
      emit('ERR:REFUSED|DISABLED|set ota');
    } else if ((r = /^set ota (host|url) (.*)$/.exec(cmd.trim()))) {
      ecu.otaCmds.push('set ota ' + r[1]);
      if (live()) emit('ERR:REFUSED|ENGINE_LIVE|set ota ' + r[1]);
      else if (r[2].length > 191) emit('ERR:REFUSED|RANGE|set ota ' + r[1]);
      else {
        ecu.otaUrl = r[2];
        if (ecu.otaPending) { ecu.otaPending = false; ecu.fields.OTA = 'OFF'; emit('EV:OTA_CANCELED'); }
        emit(cfgLine());
      }
    }
  }
  // the firmware's sendWebConfig(): " | " between fields, limits with %.1f / %.0f, default RPM filter 40 us
  function cfgLine() {
    const f1 = (v) => Number(v).toFixed(1), f0 = (v) => Number(v).toFixed(0);
    return 'CONFIG_DATA|START_SET=1200 | PUMP_SET=1150 | START_STEP=10 | PUMP_STEP=5 | PEGT_MAX=' + f1(ecu.cfg.pegtMax) + ' | EGT_MAX=' + f1(ecu.cfg.egtMax) +
      ' | MAX_RPM=' + f0(ecu.cfg.maxRpm) + ' | WIFI_SSID=bench | OTA_URL=' + ecu.otaUrl + ' | PPR=1 | RPM_FILTER=40 | RPM_EDGE=RISING | LINK_TO=' + ecu.linkTo +
      ' | PROTO=2 | BUILD=' + (ecu.build || 'deadbeef');
  }
  ecu.cfgLine = cfgLine;
  function teleLine() {
    const s = ecu.st, r = rpm();
    const f = Object.assign({
      EGT: ecu.egtInvalid ? 'ERR(OPEN)' : s.egt.toFixed(1) + 'C', dEGT: '0.0', PEGT: ecu.egtInvalid ? 'ERR' : s.egt.toFixed(1), RPM: r, FRPM: r, RRPM: r, SIG: r > 0 ? 'OK' : 'NONE', RNOISE: 'CLEAN',
      PUMP: s.pump + 'us', START: s.start + 'us', IGN: s.ign, V1: s.v1, V2: s.v2, SD: 'OK', ALEARN: '0/0', PRAMP: 1, SRAMP: 1, OTA: 'OFF', WIFI: 'OFF',
      VER: ecu.oldFw ? '7.9' : '8.0'
    }, ecu.oldFw ? {} : { PROTO: 2, TRIP: s.trip, LINK: ecu.linkTo > 0 ? s.link : 'OFF', PURGE: s.purge, LIVE: live(), RQ: 100, REDGE: 0, LOOP: 2 }, ecu.fields);
    return 'WEB_DATA|' + Object.keys(f).map(k => k + '=' + f[k]).join(' | ');
  }
  ecu.teleLine = teleLine;

  /* ---------------- fake ESP32 ROM bootloader + esptool flasher stub (USB flasher tests) ---------------- */
  // Auto-reset circuit of ESP32 dev boards: EN = !(RTS && !DTR), IO0 = !(DTR && !RTS); EN has an RC delay, IO0 is
  // sampled 10 ms after EN is released. behaviours (cfg.rom): 'ok' | 'silent' / 'chatty' (board without auto-reset:
  // signals ignored; chatty = firmware keeps sending telemetry) | 'badmd5' (stub reports a wrong flash MD5) |
  // 'stall' (stub stops answering after cfg.romStallAfter data blocks) | 'esp32s3' (other chip) | 'nostub'.
  const rom = {
    behavior: cfg.rom || 'ok', stallAfter: cfg.romStallAfter || 3,
    dtr: false, rts: false, enHigh: true, bootTimer: null, chipBaud: 115200,
    inFrame: false, esc: false, buf: [], chain: Promise.resolve(),
    flash: [], erased: false, pending: null,
    ops: [], resets: [], writes: [], md5Asked: [], blocks: 0
  };
  window.__rom = rom;
  function lineSet(dtr, rts, why) {
    if (dtr !== undefined) rom.dtr = dtr;
    if (rts !== undefined) rom.rts = rts;
    const t = performance.now();
    window.__lines.push({ t, dtr: rom.dtr, rts: rom.rts, why });
    if (!rom.dtr && rom.rts) window.__resetSeen.push({ t, why });
    romSignals();
  }
  const enLevel = () => !(rom.rts && !rom.dtr);
  const io0Level = () => !(rom.dtr && !rom.rts);
  function romSignals() {
    if (rom.behavior === 'silent' || rom.behavior === 'chatty') return;
    if (!enLevel()) {
      if (rom.enHigh) { rom.enHigh = false; ecu.mode = 'reset'; }
      if (rom.bootTimer) { RT.clearTimeout(rom.bootTimer); rom.bootTimer = null; }
      return;
    }
    if (!rom.enHigh) {
      rom.enHigh = true;
      rom.bootTimer = RT.setTimeout(() => { rom.bootTimer = null; if (enLevel()) chipBoot(!io0Level()); }, 10);
    }
  }
  function slip(p) {
    const o = [0xC0];
    for (const b of p) { if (b === 0xC0) o.push(0xDB, 0xDC); else if (b === 0xDB) o.push(0xDB, 0xDD); else o.push(b); }
    o.push(0xC0);
    return Uint8Array.from(o);
  }
  function romOut(bytes) { if (port.isOpen && port.baud === rom.chipBaud) port.feedBytes(bytes); }
  function chipBoot(download) {
    rom.chipBaud = 115200; rom.inFrame = false; rom.esc = false; rom.buf = []; rom.pending = null;
    rom.resets.push({ t: performance.now(), mode: download ? 'rom' : 'app' });
    if (download) {
      ecu.mode = 'rom';
      romOut(enc.encode('rst:0x1 (POWERON_RESET),boot:0x3 (DOWNLOAD_BOOT(UART0/UART1/SDIO_REI_REO_V2))\r\nwaiting for download\r\n'));
      return;
    }
    const app = rom.flash.find(f => f.addr === 0x10000);
    if (rom.erased && !app) { ecu.mode = 'dead'; port.feed('ets Jun  8 2016 00:22:57\r\nrst:0x1 (POWERON_RESET)\r\ninvalid header: 0xffffffff\r\n'); return; }
    ecu.mode = 'app';
    ecu.hbArmed = false; ecu.st.link = 'IDLE'; ecu.st.trip = 'NONE'; ecu.st.purge = 0; outputsOff(false);
    ecu.everOn = false; ecu.egtSeenHot = false;
    if (app) ecu.build = app.md5.slice(0, 8);      // = first 8 hex of ESP.getSketchMD5()
    port.feed('ets Jun  8 2016 00:22:57\r\nrst:0x1 (POWERON_RESET),boot:0x13 (SPI_FAST_FLASH_BOOT)\r\n');
    ecu.booting = true;      // setup() runs: no telemetry before EV:BOOT (it is printed at the end of setup)
    const bootLine = () => 'EV:BOOT|RST=POWERON|VER=8.0|PROTO=2|BUILD=' + (ecu.build || 'deadbeef');
    if (!cfg.bootMs) { RT.setTimeout(() => { ecu.booting = false; if (ecu.mode === 'app') emit(bootLine()); }, 300); return; }
    // cfg.bootMs: the firmware's real start-up (setupDelay(400) + setupDelay(4000) = 4400 ms): NVS / SD lines after
    // 400 ms, silence, then "ECU Manual V1 booted", "Boot EGT=", EV:BOOT and the first telemetry at once (first loop
    // pass). Lines received meanwhile are kept and handled after EV:BOOT as stale: STOP executed, hb taken, any other
    // line "-> [RX STALE DROPPED]: <line>". A newer reset cancels an unfinished boot.
    const seq = ++ecu.bootSeq;
    ecu.bootRx = [];
    RT.setTimeout(() => {
      if (seq !== ecu.bootSeq || ecu.mode !== 'app') return;
      ['NVS: No saved config found in flash NVS.', 'SD: Mounted OK.', 'SD LOG: OK (Async Core 0) file=/ECU000.CSV'].forEach(emit);
    }, Math.min(400, cfg.bootMs));
    RT.setTimeout(() => {
      if (seq !== ecu.bootSeq || ecu.mode !== 'app') return;
      ecu.booting = false;
      emit('ECU Manual V1 booted (Serial-only, fully manual) - VERSION 8.0');
      emit('Boot EGT=' + (ecu.egtInvalid ? 'ERR(OPEN)' : ecu.st.egt.toFixed(1) + 'C') + ' | dEGT=0.0');
      emit(bootLine());
      if (ecu.telemetry && port.isOpen) emit(teleLine());
      const q = ecu.bootRx || []; ecu.bootRx = null;
      for (const raw of q) {
        const c = parseRaw(raw).c;
        if (c === 'hb' || c === 'estop' || c === 'coolstop' || c === 'alloff' || c === 'stop' || c === 'off' || c === 'shutdown') handleCmd(raw);
        else emit('-> [RX STALE DROPPED]: ' + raw);
      }
    }, cfg.bootMs);
  }
  function romInput(chunk) {
    if (port.baud !== rom.chipBaud) return;          // wrong baud: the chip sees garbage
    for (const b of chunk) {
      if (!rom.inFrame) { if (b === 0xC0) { rom.inFrame = true; rom.buf = []; } continue; }
      if (b === 0xC0) {
        rom.inFrame = false;
        if (rom.buf.length) { const p = Uint8Array.from(rom.buf); rom.chain = rom.chain.then(() => romHandle(p)).catch(e => console.warn('fake rom', e)); }
        continue;
      }
      if (rom.esc) { rom.buf.push(b === 0xDC ? 0xC0 : b === 0xDD ? 0xDB : b); rom.esc = false; }
      else if (b === 0xDB) rom.esc = true;
      else rom.buf.push(b);
    }
  }
  function b64(u8) {
    let s = '';
    for (let i = 0; i < u8.length; i += 24576) s += btoa(String.fromCharCode.apply(null, u8.subarray(i, i + 24576)));
    return s;
  }
  async function finalizeWrite() {
    const w = rom.pending; rom.pending = null;
    if (!w) return;
    const out = new Uint8Array(await new Response(new Blob(w.comp).stream().pipeThrough(new DecompressionStream('deflate'))).arrayBuffer());
    rom.flash = rom.flash.filter(f => f.addr !== w.addr);
    const md5 = await window.__nodeMd5(b64(out));
    rom.flash.push({ addr: w.addr, data: out, md5 });
    rom.writes.push({ addr: w.addr, size: out.length, declared: w.size, md5, b64: w.addr === 0xE000 ? b64(out) : '' });
  }
  function respond(op, val, body) {
    const st = ecu.mode === 'stub' ? [0, 0] : [0, 0, 0, 0];
    const blen = body ? body.length : 0;
    const p = new Uint8Array(8 + blen + st.length);
    p[0] = 1; p[1] = op; p[2] = (blen + st.length) & 255; p[3] = (blen + st.length) >> 8;
    p[4] = val & 255; p[5] = (val >>> 8) & 255; p[6] = (val >>> 16) & 255; p[7] = (val >>> 24) & 255;
    if (body) p.set(body, 8);
    romOut(slip(p));
  }
  async function romHandle(p) {
    if (ecu.mode !== 'rom' && ecu.mode !== 'stub') return;
    if (p.length < 8 || p[0] !== 0) return;
    const op = p[1], len = p[2] | (p[3] << 8), d = p.subarray(8, 8 + len);
    const u32 = (o) => (d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | (d[o + 3] << 24)) >>> 0;
    const stub = ecu.mode === 'stub';
    rom.ops.push(op);
    switch (op) {
      case 0x08: return respond(op, stub ? 0 : 0x20120707);
      case 0x0a: {
        const a = u32(0);
        const v = a === 0x40001000 ? (rom.behavior === 'esp32s3' ? 0x9 : 0x00f01d83) : a === 0x3ff40014 ? 347 : 0;
        return respond(op, v);
      }
      case 0x09: case 0x05: case 0x07: case 0x0d: return respond(op, 0);
      case 0x06:
        respond(op, 0);
        if (rom.behavior === 'nostub') return;
        ecu.mode = 'stub';
        RT.setTimeout(() => romOut(slip(enc.encode('OHAI'))), 5);
        return;
      case 0x0f: respond(op, 0); rom.chipBaud = u32(0); return;
      case 0x10: await finalizeWrite(); rom.pending = { addr: u32(12), size: u32(0), comp: [] }; return respond(op, 0);
      case 0x11:
        rom.blocks++;
        if (rom.behavior === 'stall' && rom.blocks > rom.stallAfter) return;   // never answers again
        if (rom.pending) rom.pending.comp.push(d.slice(16, 16 + u32(0)));
        return respond(op, 0);
      case 0x13: {
        await finalizeWrite();
        const a = u32(0), n = u32(4);
        const f = rom.flash.find(x => x.addr === a);
        let md5 = f && f.data.length === n ? f.md5 : '00000000000000000000000000000000';
        if (rom.behavior === 'badmd5') md5 = (md5[0] === 'f' ? '0' : 'f') + md5.slice(1);
        rom.md5Asked.push({ addr: a, size: n, md5 });
        const raw = new Uint8Array(16);
        for (let i = 0; i < 16; i++) raw[i] = parseInt(md5.substr(2 * i, 2), 16);
        return respond(op, 0, raw);
      }
      case 0x02: case 0x12: await finalizeWrite(); return respond(op, 0);
      case 0xd0: rom.flash = []; rom.erased = true; return respond(op, 0);
      default: {   // unsupported -> status error 0x05
        const p2 = new Uint8Array([1, op, 2, 0, 0, 0, 0, 0, 1, 5]);
        return romOut(slip(p2));
      }
    }
  }

  // Fake Web Serial port (Chromium semantics: readable is re-created after a cancelled stream while open;
  // setSignals on a closed port throws InvalidStateError; close() with a locked stream throws TypeError;
  // bytes arriving while no stream exists are kept until the next stream, and dropped when the port is closed)
  class FakePort {
    constructor() { this.isOpen = false; this._r = null; this._w = null; this._rx = null; this._q = []; this._fatal = false; this.baud = 0; }
    get readable() {
      if (!this.isOpen || this._fatal) return null;
      if (!this._r) this._mkR();
      return this._r;
    }
    get writable() { return this.isOpen ? this._w : null; }
    getInfo() { return { usbVendorId: 0x10c4, usbProductId: 0xea60 }; }
    async open(o) {
      if (this.isOpen) throw new DOMException('The port is already open.', 'InvalidStateError');
      window.__openOpts.push(o); window.__openAt.push(performance.now());
      this.isOpen = true; this.baud = o && o.baudRate; this._q = []; this._fatal = false;
      this._r = null; this._mkR(); this._mkW();
      // The OS asserts DTR and RTS when the port opens (Windows DTR/RTS_CONTROL_ENABLE, POSIX tty open), in one
      // driver request. cfg.openReset models a driver that raises RTS before DTR (the board resets on open).
      if (cfg.openReset) { lineSet(undefined, true, 'open'); lineSet(true, undefined, 'open'); }
      else lineSet(true, true, 'open');
      if (!cfg.ecuPersist) { ecu.hbArmed = false; ecu.st.link = 'IDLE'; }   // ecuPersist: the ECU keeps its state
    }
    async close() {
      if (!this.isOpen) throw new DOMException('The port is already closed.', 'InvalidStateError');
      if ((this._r && this._r.locked) || (this._w && this._w.locked)) throw new TypeError('Cannot cancel a locked stream');
      this.isOpen = false; this._rx = null; this._r = null; this._q = [];
      if (rom.dtr || rom.rts) lineSet(false, false, 'close');   // HUPCL: both lines dropped in one request
    }
    async setSignals(s) {
      if (!this.isOpen) throw new DOMException('The port is closed.', 'InvalidStateError');
      window.__signals.push(s); window.__sigTimes.push(performance.now());
      // Current Chromium applies a dictionary with both members as two driver calls, DTR first, on every
      // platform (Windows EscapeCommFunction; POSIX kSerialSplitDtrAndRts). cfg.atomicSignals = old POSIX behaviour.
      if (cfg.atomicSignals) {
        lineSet('dataTerminalReady' in s ? !!s.dataTerminalReady : undefined, 'requestToSend' in s ? !!s.requestToSend : undefined, 'setSignals');
        return;
      }
      if ('dataTerminalReady' in s) lineSet(!!s.dataTerminalReady, undefined, 'setSignals');
      if ('requestToSend' in s) lineSet(undefined, !!s.requestToSend, 'setSignals');
    }
    _mkR() {
      const self = this;
      const rs = new ReadableStream({
        start(c) { self._rx = c; const q = self._q; self._q = []; for (const b of q) c.enqueue(b); },
        cancel() { if (self._r === rs) { self._rx = null; self._r = null; } }
      });
      this._r = rs;
    }
    _mkW() {
      this._w = new WritableStream({
        write(chunk) {
          if (ecu.mode === 'rom' || ecu.mode === 'stub') { romInput(chunk); return new Promise(res => RT.setTimeout(res, 0)); }
          if (ecu.mode !== 'app' || chunk.indexOf(0xC0) >= 0) return Promise.resolve();   // in reset / no firmware / SLIP noise
          const t0 = performance.now();
          const s = dec.decode(chunk);
          const lines = s.split('\n').filter(Boolean);
          const ents = lines.map(raw => { const p = parseRaw(raw); const e = { t: t0, raw, cmd: p.c, crcOk: p.crcOk }; ecu.tx.push(e); return e; });
          if (ecu.failWrites) return Promise.reject(new DOMException('simulated write failure', 'NetworkError'));
          const delay = ecu.writeDelayMs + chunk.length * 10 / ecu.baud * 1000;
          ents.forEach(e => { e.tDue = t0 + delay; });   // when the frame should be done (timer lateness = tDone - tDue)
          return new Promise(res => RT.setTimeout(() => {
            const t1 = performance.now();
            ents.forEach(e => { e.tDone = t1; try { if (ecu.bootRx) ecu.bootRx.push(e.raw); else handleCmd(e.raw); } catch (err) { console.warn('fake ecu', err); } });
            res();
          }, delay));
        }
      });
    }
    feed(s) { if (this.baud === 115200) this.feedBytes(enc.encode(s)); }
    feedBytes(b) {
      if (!this.isOpen || this._fatal) return;
      if (this._rx) { try { this._rx.enqueue(b); } catch (e) {} } else this._q.push(b);
    }
    failNonFatal(name) { const old = this._rx; this._mkR(); if (old) old.error(new DOMException('simulated ' + name, name)); }
    failFatal(name) { const old = this._rx; this._fatal = true; this._r = null; this._rx = null; if (old) old.error(new DOMException('simulated ' + name, name || 'NetworkError')); }
  }
  const port = new FakePort();
  window.__port = port;
  const listeners = {};
  const serial = {
    requestPort: async () => { window.__requestPortCalls++; return port; },
    getPorts: async () => [port],
    addEventListener(type, fn) { (listeners[type] = listeners[type] || []).push(fn); },
    removeEventListener() {}
  };
  window.__serialDisconnect = () => { port.isOpen = false; (listeners.disconnect || []).forEach(fn => fn({ target: port, port })); };
  Object.defineProperty(navigator, 'serial', { value: serial, configurable: true });

  if (gate) RT.setInterval(() => {
    if (!gate.episode) return;
    gateDrain();
    if (gateRoom() >= gate.reserve) { gate.episode = false; const n = gate.dropped; gate.dropped = 0; emit('EV:RX_BUSY|DROPPED=' + n); }
  }, 5);
  // ECU periodic work (real timers: the ECU is another device, never throttled)
  RT.setInterval(() => {
    noteHistory();
    if (!port.isOpen || ecu.mode !== 'app' || ecu.booting) return;
    const now = performance.now();
    // LINK_TO=0: link watchdog off
    if (ecu.hbArmed && ecu.linkTo > 0 && live() && ecu.st.trip === 'NONE' && now - ecu.lastHb > ecu.linkTo) { trip('E04', 'LINK_LOST'); ecu.st.link = 'ARMED'; }
    if (ecu.telemetry) emit(teleLine());
  }, ecu.teleMs);
}

/* ------------------------------------------------------------------ */
/* Node-side helpers                                                    */
/* ------------------------------------------------------------------ */
let browserP = null;
function browser() { if (!browserP) browserP = pw.chromium.launch(); return browserP; }

// opts: { viewport, server: {csp, api, md5}, ecu: {...cfg for harnessInit}, url }
const openServers = new Set();
async function openPage(opts = {}) {
  const srv = opts.srv || await startServer(opts.server || {});
  if (!opts.srv) openServers.add(srv);
  const b = await browser();
  const ctx = await b.newContext({ viewport: opts.viewport || { width: 1366, height: 768 } });
  const log = { console: [], errors: [], pageErrors: [], blocked: [], dialogs: [], navigations: [], csp: [] };
  await ctx.route('**/*', (route) => {
    const u = route.request().url();
    if (u.startsWith(srv.origin + '/') || u.startsWith('blob:') || u.startsWith('data:') || (opts.url && opts.url.startsWith('file:') && u.startsWith('file:'))) return route.continue();
    log.blocked.push(u);
    return route.abort('blockedbyclient');
  });
  const page = await ctx.newPage();
  page.on('console', (m) => {
    log.console.push(m.type() + ': ' + m.text());
    if (m.type() === 'error') log.errors.push(m.text());
    if (/Content Security Policy/i.test(m.text())) log.csp.push(m.text());
  });
  await page.exposeFunction('__nodeMd5', (b64) => crypto.createHash('md5').update(Buffer.from(b64, 'base64')).digest('hex'));
  page.on('pageerror', (e) => log.pageErrors.push(String((e && e.stack) || e)));
  page.on('dialog', async (d) => { log.dialogs.push(d.type() + ': ' + d.message()); try { await d.dismiss(); } catch (e) {} });
  page.on('framenavigated', (f) => { if (f === page.mainFrame()) log.navigations.push(f.url()); });
  await page.addInitScript(harnessInit, opts.ecu || {});
  const url = opts.url || (srv.origin + '/');
  await page.goto(url);
  await page.waitForFunction(() => document.readyState === 'complete');
  await page.waitForTimeout(opts.settleMs || 400);
  return {
    page, ctx, log, srv,
    async close() { await ctx.close(); if (!opts.srv) { openServers.delete(srv); await srv.close(); } }
  };
}

async function connect(page, { waitProto = true } = {}) {
  await page.click('#connectBtn');
  await page.waitForFunction(() => window.__port && window.__port.isOpen && typeof writer !== 'undefined' && writer, null, { timeout: 5000 });
  if (waitProto) await page.waitForFunction(() => link.protoV2 && tele.fresh, null, { timeout: 5000 });
}

const txCmds = (page) => page.evaluate(() => window.__ecu.tx.map(e => e.cmd !== undefined ? e.cmd : e.raw.replace(/#[0-9A-F]{2}$/i, '').toLowerCase()));
const tx = (page) => page.evaluate(() => window.__ecu.tx.map(e => ({ t: e.t, tDone: e.tDone, tDue: e.tDue, raw: e.raw, cmd: e.cmd !== undefined ? e.cmd : e.raw.replace(/#[0-9A-F]{2}$/i, '').toLowerCase(), crcOk: e.crcOk })));
const ecuSet = (page, fnSrc, arg) => page.evaluate(new Function('arg', 'const ecu = window.__ecu; ' + fnSrc), arg);
const toasts = (page) => page.evaluate(() => Array.from(document.querySelectorAll('#toastContainer .toast-banner')).map(t => t.textContent));
const visible = (page, sel) => page.evaluate((s) => { const e = document.querySelector(s); if (!e) return false; const r = e.getBoundingClientRect(); const cs = getComputedStyle(e); return cs.display !== 'none' && cs.visibility !== 'hidden' && r.width > 0 && r.height > 0; }, sel);
const sleep = (ms) => new Promise(r => setTimeout(r, ms));
const isFuelCmd = (c) => /^(valve1|valve2|ign) on$/.test(c) || /^esccal start/.test(c) || (/^pump (\d+)$/.test(c) && +c.split(' ')[1] > 1000);

class Tester {
  constructor(name) { this.name = name; this.fails = 0; this.passes = 0; }
  check(label, ok, detail) {
    if (ok) { this.passes++; console.log(`PASS ${this.name}: ${label}` + (detail !== undefined ? `  (${typeof detail === 'string' ? detail : JSON.stringify(detail)})` : '')); }
    else { this.fails++; console.log(`FAIL ${this.name}: ${label}` + (detail !== undefined ? `  -> ${typeof detail === 'string' ? detail : JSON.stringify(detail)}` : '')); }
    return ok;
  }
  async run(fn) {
    try { await fn(this); }
    catch (e) { this.check('scenario ran without exception', false, String((e && e.stack) || e).slice(0, 1500)); }
    finally {
      try { if (browserP) await (await browserP).close(); } catch (e) {}
      for (const s of openServers) { try { await s.close(); } catch (e) {} }
    }
    console.log(`SUMMARY ${this.name}: ${this.passes} pass, ${this.fails} fail`);
    process.exit(this.fails ? 1 : 0);
  }
}

module.exports = { pw, fs, path, REPO, TOOLS, startServer, openPage, connect, txCmds, tx, ecuSet, toasts, visible, sleep, isFuelCmd, Tester, harnessInit };
