// Freedom DJ Pro — WebView2 GPU UI + Native C++20 Audio Engine Bridge
(() => {
  const post = (obj) => {
    if (window.chrome && window.chrome.webview) window.chrome.webview.postMessage(obj);
  };
  const postFiles = (obj, files) => {
    if (window.chrome && window.chrome.webview && window.chrome.webview.postMessageWithAdditionalObjects) {
      window.chrome.webview.postMessageWithAdditionalObjects(obj, Array.from(files));
    }
  };

  const state = {
    mediaBase: "",
    stemsMode: false,
    xf: 0.5,
    transition: "fade",
    waveZoom: 10.0,
    currentDir: "",
    parentDir: "",
    fileSort: "recent",
    pinnedFiles: [],
    items: [],
    selectedItem: null,
    sidelist: [],
    automixQueue: [],
    samplerPads: [],
    svTab: "automix",
    automix: false,
    automixFadeOn: true,
    automixFadeSec: 3,
    automixSync: false,
    automixLoop: false,
    automixPhase: "idle", // idle | fadeout | waiting_load | fadein
    automixFading: false,
    automixFrom: 0,
    automixStartMs: 0,
    automixPendingPlay: [false, false],
    automixLoading: [false, false],
    automixFadeWhenReady: -1,
    uiZoom: "auto",
    decks: [
      { title: "", path: "", isVideo: false, bpm: 0, firstBeat: 0, dur: 0, pos: 0, playing: false, rate: 1, vu: 0, waveform: [], wfRms: [], wfHigh: [], padMode: 0, loopIdx: 3, pfl: false },
      { title: "", path: "", isVideo: false, bpm: 0, firstBeat: 0, dur: 0, pos: 0, playing: false, rate: 1, vu: 0, waveform: [], wfRms: [], wfHigh: [], padMode: 0, loopIdx: 3, pfl: false }
    ]
  };
  const LOOP_BEATS = [0.5, 1, 2, 4, 8, 16];
  const LOOP_LBLS = ["1/2", "1", "2", "4", "8", "16"];

  const fmtSize = (b) => {
    if (!b || b <= 0) return "";
    if (b >= 1073741824) return (b / 1073741824).toFixed(1) + " GB";
    if (b >= 1048576) return (b / 1048576).toFixed(1) + " MB";
    return Math.max(1, Math.round(b / 1024)) + " KB";
  };

  let sessionSaveTimer = null;
  let sessionRestored = false;
  const saveSession = () => {
    if (!sessionRestored) return;
    clearTimeout(sessionSaveTimer);
    sessionSaveTimer = setTimeout(() => {
      post({
        cmd: "saveSession",
        session: {
          currentDir: state.currentDir,
          fileSort: state.fileSort,
          pinnedFiles: state.pinnedFiles.slice(0, 200),
          automixQueue: state.automixQueue,
          automixFadeOn: state.automixFadeOn,
          automixFadeSec: state.automixFadeSec,
          automixLoop: state.automixLoop,
          svTab: state.svTab,
          deck0: state.decks[0].path || "",
          deck1: state.decks[1].path || "",
          skin: document.body.dataset.skin || "dark",
          layout: document.body.dataset.layout || "pro",
          uiZoom: state.uiZoom || "auto"
        }
      });
    }, 250);
  };

  const fmtTime = (sec) => {
    if (!sec || sec < 0) sec = 0;
    const m = Math.floor(sec / 60), s = Math.floor(sec % 60), t = Math.floor((sec - Math.floor(sec)) * 10);
    return `${m}:${String(s).padStart(2, "0")}.${t}`;
  };

  // Build segmented VU bars (12 segments each)
  const vuIds = ["vuA0", "vuA1", "vuB0", "vuB1", "vuM0", "vuM1"];
  const vuEls = {};
  for (const id of vuIds) {
    const el = document.getElementById(id);
    vuEls[id] = [];
    for (let i = 0; i < 12; i++) {
      const seg = document.createElement("div");
      seg.className = "vu-seg";
      el.appendChild(seg);
      vuEls[id].push(seg);
    }
  }
  function paintVu(id, level) {
    const segs = vuEls[id];
    const db = level > 1e-5 ? 20 * Math.log10(level) : -60;
    const lit = Math.round(Math.max(0, Math.min(1, (db + 42) / 42)) * segs.length);
    for (let i = 0; i < segs.length; i++) {
      if (i < lit) {
        const f = i / segs.length;
        segs[i].className = "vu-seg " + (f >= 0.84 ? "c-red" : f >= 0.66 ? "c-amber" : f >= 0.35 ? "c-green" : "c-cyan");
      } else segs[i].className = "vu-seg";
    }
  }

  // ---- GPU Hardware Video Synchronization (60 FPS D3D11VA!) ----
  const jogVids = [document.getElementById("jogVid0"), document.getElementById("jogVid1")];
  const mixVids = [document.getElementById("mixVid0"), document.getElementById("mixVid1")];

  function loadVideoMedia(d, path, isVideo) {
    const jv = jogVids[d], mv = mixVids[d];
    if (!isVideo) {
      jv.pause(); jv.removeAttribute("src"); jv.classList.remove("on");
      mv.pause(); mv.removeAttribute("src"); mv.style.display = "none";
      return;
    }
    const base = state.mediaBase || window.location.origin;
    const url = `${base}/media?p=${encodeURIComponent(path)}`;
    for (const v of [jv, mv]) {
      v._playPending = false;
      v._lastSeek = 0;
      v.src = url;
      v.load();
    }
    jv.classList.add("on");
    mv.style.display = "block";
  }

  function syncVideos() {
    const now = performance.now();
    let anyVid = false;
    for (let d = 0; d < 2; d++) {
      const dk = state.decks[d];
      if (!dk.isVideo) continue;
      anyVid = true;
      for (const v of [jogVids[d], mixVids[d]]) {
        if (v.readyState < 2) continue; // Wait for HAVE_CURRENT_DATA (prevents black-screen seek storm!)
        if (dk.playing) {
          if (v.paused && !v._playPending) {
            v._playPending = true;
            v.play().catch(() => {}).finally(() => { v._playPending = false; });
          }
          const drift = dk.pos - v.currentTime;
          if (Math.abs(drift) > 0.40 && !v.seeking && (now - (v._lastSeek || 0)) > 750) {
            v._lastSeek = now;
            v.currentTime = dk.pos;
          } else {
            const nudge = Math.abs(drift) > 0.06 ? Math.max(-0.04, Math.min(0.04, drift * 0.25)) : 0;
            const targetRate = Math.max(0.25, Math.min(4, dk.rate + nudge));
            if (Math.abs(v.playbackRate - targetRate) > 0.01) v.playbackRate = targetRate;
          }
        } else {
          if (!v.paused) v.pause();
          if (Math.abs(v.currentTime - dk.pos) > 0.12 && !v.seeking && (now - (v._lastSeek || 0)) > 200) {
            v._lastSeek = now;
            v.currentTime = dk.pos;
          }
        }
      }
    }
    document.getElementById("vidHint").style.display = anyVid ? "none" : "flex";
    document.getElementById("visCanvas").style.display = anyVid ? "none" : "block";

    // Smart Video Crossfader (never overlap a paused deck!)
    const pA = state.decks[0].playing && state.decks[0].isVideo;
    const pB = state.decks[1].playing && state.decks[1].isVideo;
    let xf = state.xf;
    if (pA && !pB && xf < 0.95) xf = 0;
    else if (pB && !pA && xf > 0.05) xf = 1;
    else if (!state.decks[1].isVideo) xf = 0;
    else if (!state.decks[0].isVideo) xf = 1;

    const v0 = mixVids[0], v1 = mixVids[1];
    v0.style.clipPath = v1.style.clipPath = "";
    v0.style.transform = v1.style.transform = "";
    v0.style.opacity = 1; v1.style.opacity = 0;

    if (state.decks[0].isVideo && state.decks[1].isVideo) {
      switch (state.transition) {
        case "cut": v0.style.opacity = xf < 0.5 ? 1 : 0; v1.style.opacity = xf >= 0.5 ? 1 : 0; break;
        case "wipe": v1.style.opacity = 1; v1.style.clipPath = `inset(0 0 0 ${(1 - xf) * 100}%)`; break;
        case "slide": v1.style.opacity = 1; v0.style.transform = `translateX(${-xf * 100}%)`; v1.style.transform = `translateX(${(1 - xf) * 100}%)`; break;
        case "doors": v0.style.zIndex = 2; v1.style.zIndex = 1; v1.style.opacity = 1; v0.style.clipPath = `inset(0 ${xf * 50}% 0 ${xf * 50}%)`; break;
        case "zoom": v0.style.opacity = 1 - xf; v1.style.opacity = xf; v1.style.transform = `scale(${0.25 + 0.75 * xf})`; break;
        case "satellite": {
          const ang = (1 - xf) * Math.PI * 1.5, ox = Math.cos(ang) * (1 - xf) * 28, oy = Math.sin(ang) * (1 - xf) * 18;
          v0.style.opacity = 1 - xf * 0.85; v1.style.opacity = Math.min(1, xf * 1.4);
          v1.style.transform = `translate(${ox}%, ${oy}%) scale(${0.22 + 0.78 * xf})`;
          break;
        }
        default: v0.style.opacity = 1; v1.style.opacity = xf; break;
      }
    } else if (state.decks[1].isVideo) {
      v1.style.opacity = 1; v0.style.opacity = 0;
    }
  }

  // ---- Studio DAW High-DPI Anti-Aliased Waveforms (Peak Envelope + Luminous RMS Core) ----
  const rhythmCanvas = document.getElementById("rhythmCanvas");
  const ovCanvases = [document.getElementById("ov0"), document.getElementById("ov1")];

  function sampleArr(arr, frac) {
    const n = arr.length;
    if (!n) return 0;
    const f = Math.max(0, Math.min(n - 1, frac * (n - 1)));
    const i0 = Math.floor(f), i1 = Math.min(n - 1, i0 + 1);
    const t = f - i0;
    return ((arr[i0] + (arr[i1] - arr[i0]) * t) / 255.0);
  }

  function drawRhythmWave() {
    const dpr = window.devicePixelRatio || 1;
    const w = rhythmCanvas.clientWidth, h = rhythmCanvas.clientHeight;
    if (rhythmCanvas.width !== Math.floor(w * dpr) || rhythmCanvas.height !== Math.floor(h * dpr)) {
      rhythmCanvas.width = Math.floor(w * dpr); rhythmCanvas.height = Math.floor(h * dpr);
    }
    const ctx = rhythmCanvas.getContext("2d");
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);

    // Deep DAW dark background with subtle horizontal lane separation
    ctx.fillStyle = "#080a0e";
    ctx.fillRect(0, 0, w, h);
    const half = h / 2;
    ctx.strokeStyle = "#1a1f28";
    ctx.lineWidth = 1;
    ctx.beginPath(); ctx.moveTo(0, half); ctx.lineTo(w, half); ctx.stroke();

    const win = state.waveZoom;
    const palettes = [
      { outerTop: "#0e6fa8", outerMid: "#1cb4f0", edge: "rgba(95,218,255,0.85)", rmsTop: "#5ce0ff", rmsMid: "#d8f8ff", center: "rgba(35,175,235,0.22)" },
      { outerTop: "#9c192a", outerMid: "#e8344a", edge: "rgba(255,115,132,0.85)", rmsTop: "#ff7486", rmsMid: "#ffe0e4", center: "rgba(230,52,74,0.22)" }
    ];

    for (let d = 0; d < 2; d++) {
      const dk = state.decks[d];
      const top = d === 0 ? 3 : half + 2, sh = half - 5, mid = top + sh / 2, amp = sh * 0.46;
      const pal = palettes[d];

      // Subtle DAW zero-crossing centerline
      ctx.strokeStyle = pal.center;
      ctx.beginPath(); ctx.moveTo(0, mid); ctx.lineTo(w, mid); ctx.stroke();

      if (!dk.dur || !dk.waveform.length) continue;
      const t0 = dk.pos - win / 2, t1 = dk.pos + win / 2;

      // Subtle background beatgrid lines first (behind the waveform, like a real DAW!)
      if (dk.bpm > 0) {
        const per = 60 / dk.bpm;
        const n0 = Math.floor((Math.max(0, t0) - dk.firstBeat) / per);
        const n1 = Math.ceil((Math.min(dk.dur, t1) - dk.firstBeat) / per);
        for (let b = n0; b <= n1; b++) {
          const bt = dk.firstBeat + b * per;
          if (bt < t0 || bt > t1) continue;
          const bx = Math.round(((bt - t0) / win) * w) + 0.5;
          const down = (b % 4 === 0);
          ctx.strokeStyle = down ? "rgba(255,255,255,0.28)" : "rgba(180,195,215,0.10)";
          ctx.beginPath(); ctx.moveTo(bx, top); ctx.lineTo(bx, top + sh); ctx.stroke();
          if (down) {
            ctx.fillStyle = d === 0 ? "#48d4ff" : "#ff6678";
            ctx.beginPath(); ctx.arc(bx, top + 3.5, 2.0, 0, Math.PI * 2); ctx.fill();
          }
        }
      }

      // Compute smooth interpolated peak & RMS curves across pixel columns
      const step = 1.5;
      const xs = [], pkH = [], rmsH = [];
      for (let x = 0; x <= w; x += step) {
        const t = t0 + (x / w) * win;
        if (t < 0 || t >= dk.dur) {
          xs.push(x); pkH.push(0); rmsH.push(0);
        } else {
          const frac = t / dk.dur;
          const p = Math.pow(sampleArr(dk.waveform, frac), 0.88);
          const r = dk.wfRms.length ? Math.pow(sampleArr(dk.wfRms, frac), 0.92) : p * 0.55;
          xs.push(x);
          pkH.push(Math.max(0.8, p * amp));
          rmsH.push(Math.max(0.4, Math.min(p * 0.82, r * 1.15) * amp));
        }
      }

      // 1) Outer Peak DAW Envelope Polygon with vertical studio gradient
      const gOuter = ctx.createLinearGradient(0, top, 0, top + sh);
      gOuter.addColorStop(0.0, pal.outerTop);
      gOuter.addColorStop(0.5, pal.outerMid);
      gOuter.addColorStop(1.0, pal.outerTop);

      ctx.beginPath();
      for (let i = 0; i < xs.length; i++) {
        if (i === 0) ctx.moveTo(xs[i], mid - pkH[i]);
        else ctx.lineTo(xs[i], mid - pkH[i]);
      }
      for (let i = xs.length - 1; i >= 0; i--) ctx.lineTo(xs[i], mid + pkH[i]);
      ctx.closePath();
      ctx.fillStyle = gOuter;
      ctx.fill();
      ctx.strokeStyle = pal.edge;
      ctx.lineWidth = 0.9;
      ctx.stroke();

      // 2) Inner Luminous RMS Core Polygon (signature Pro DAW depth!)
      const gRms = ctx.createLinearGradient(0, mid - amp * 0.7, 0, mid + amp * 0.7);
      gRms.addColorStop(0.0, pal.rmsTop);
      gRms.addColorStop(0.5, pal.rmsMid);
      gRms.addColorStop(1.0, pal.rmsTop);

      ctx.beginPath();
      for (let i = 0; i < xs.length; i++) {
        if (i === 0) ctx.moveTo(xs[i], mid - rmsH[i]);
        else ctx.lineTo(xs[i], mid - rmsH[i]);
      }
      for (let i = xs.length - 1; i >= 0; i--) ctx.lineTo(xs[i], mid + rmsH[i]);
      ctx.closePath();
      ctx.fillStyle = gRms;
      ctx.globalAlpha = 0.72;
      ctx.fill();
      ctx.globalAlpha = 1.0;
    }

    // Crisp center playhead with subtle glow + top triangle
    const cx = Math.round(w / 2) + 0.5;
    ctx.save();
    ctx.shadowColor = "rgba(255,255,255,0.65)";
    ctx.shadowBlur = 6;
    ctx.strokeStyle = "#ffffff";
    ctx.lineWidth = 1.5;
    ctx.beginPath(); ctx.moveTo(cx, 0); ctx.lineTo(cx, h); ctx.stroke();
    ctx.fillStyle = "#ffffff";
    ctx.beginPath(); ctx.moveTo(cx - 5, 0); ctx.lineTo(cx + 5, 0); ctx.lineTo(cx, 7); ctx.fill();
    ctx.restore();
  }

  function drawOverview(d) {
    const cv = ovCanvases[d], dk = state.decks[d];
    const dpr = window.devicePixelRatio || 1;
    const w = cv.clientWidth, h = cv.clientHeight;
    if (cv.width !== Math.floor(w * dpr) || cv.height !== Math.floor(h * dpr)) {
      cv.width = Math.floor(w * dpr); cv.height = Math.floor(h * dpr);
    }
    const ctx = cv.getContext("2d");
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.fillStyle = "#090b0f"; ctx.fillRect(0, 0, w, h);
    if (!dk.dur || !dk.waveform.length) return;

    const mid = h / 2, amp = h * 0.45, px = (dk.pos / dk.dur) * w;
    // Draw smooth DAW polygon for overview
    const drawHalfPoly = (clipX0, clipX1, colOuter, colRms) => {
      ctx.save();
      ctx.beginPath(); ctx.rect(clipX0, 0, clipX1 - clipX0, h); ctx.clip();
      ctx.beginPath();
      for (let x = 0; x <= w; x += 2) {
        const p = Math.pow(sampleArr(dk.waveform, x / w), 0.85) * amp;
        if (x === 0) ctx.moveTo(x, mid - Math.max(0.8, p));
        else ctx.lineTo(x, mid - Math.max(0.8, p));
      }
      for (let x = w; x >= 0; x -= 2) {
        const p = Math.pow(sampleArr(dk.waveform, x / w), 0.85) * amp;
        ctx.lineTo(x, mid + Math.max(0.8, p));
      }
      ctx.closePath();
      ctx.fillStyle = colOuter; ctx.fill();

      if (dk.wfRms.length) {
        ctx.beginPath();
        for (let x = 0; x <= w; x += 2) {
          const r = Math.pow(sampleArr(dk.wfRms, x / w), 0.9) * amp * 0.9;
          if (x === 0) ctx.moveTo(x, mid - Math.max(0.4, r));
          else ctx.lineTo(x, mid - Math.max(0.4, r));
        }
        for (let x = w; x >= 0; x -= 2) {
          const r = Math.pow(sampleArr(dk.wfRms, x / w), 0.9) * amp * 0.9;
          ctx.lineTo(x, mid + Math.max(0.4, r));
        }
        ctx.closePath();
        ctx.fillStyle = colRms; ctx.globalAlpha = 0.65; ctx.fill(); ctx.globalAlpha = 1.0;
      }
      ctx.restore();
    };

    if (d === 0) {
      drawHalfPoly(0, px, "#0e4d70", "#2a84b5");
      drawHalfPoly(px, w, "#189cd8", "#8ee6ff");
    } else {
      drawHalfPoly(0, px, "#6c1622", "#a82d3e");
      drawHalfPoly(px, w, "#dc2e42", "#ff9ea8");
    }
    ctx.fillStyle = "#fff"; ctx.fillRect(px - 1, 0, 2, h);
  }

  // ---- Interactive Controls: Rotary Knobs, Faders, Crossfader, Jog Wheel ----
  document.querySelectorAll(".knob").forEach((el) => {
    const min = parseFloat(el.dataset.min), max = parseFloat(el.dataset.max), def = parseFloat(el.dataset.def);
    const updateRot = (v) => {
      el.dataset.val = v;
      const t = (v - min) / (max - min);
      el.style.setProperty("--rot", `${-135 + t * 270}deg`);
    };
    updateRot(parseFloat(el.dataset.val));
    el.addEventListener("mousedown", (e) => {
      if (e.button === 2) { updateRot(def); emitKnob(el, def); return; }
      let startY = e.clientY, startV = parseFloat(el.dataset.val);
      const onMove = (ev) => {
        const v = Math.max(min, Math.min(max, startV + (startY - ev.clientY) * ((max - min) / 140)));
        updateRot(v); emitKnob(el, v);
      };
      const onUp = () => { window.removeEventListener("mousemove", onMove); window.removeEventListener("mouseup", onUp); };
      window.addEventListener("mousemove", onMove); window.addEventListener("mouseup", onUp);
    });
    el.addEventListener("dblclick", () => { updateRot(def); emitKnob(el, def); });
    el.addEventListener("contextmenu", (e) => e.preventDefault());
  });

  function emitKnob(el, val) {
    const cmd = el.dataset.cmd, deck = parseInt(el.dataset.deck, 10);
    if (cmd === "eq") {
      if (state.stemsMode) {
        const norm = (val + 24) / 30;
        post({ cmd: "stem", deck, band: 2 - parseInt(el.dataset.band, 10), val: Math.max(0, Math.min(1, norm)) });
      } else post({ cmd: "eq", deck, band: parseInt(el.dataset.band, 10), val });
    } else post({ cmd, deck, val });
  }

  // Vertical Faders (Channel Volume + Pitch)
  document.querySelectorAll(".vfader-track").forEach((tr) => {
    const cap = tr.querySelector(".vfader-cap"), cmd = tr.dataset.cmd, deck = parseInt(tr.dataset.deck, 10);
    const setPos = (t) => {
      t = Math.max(0, Math.min(1, t));
      tr.dataset.val = t;
      cap.style.top = `${10 + (1 - t) * (tr.clientHeight - 20)}px`;
      if (cmd === "fader") post({ cmd: "fader", deck, val: t });
      else {
        const pct = (t - 0.5) * 32; // ±16%
        document.getElementById(`pitchLbl${deck}`).textContent = `${pct >= 0 ? "+" : ""}${pct.toFixed(1)}%`;
        post({ cmd: "rate", deck, val: 1 + pct / 100 });
      }
    };
    const handle = (e) => {
      const r = tr.getBoundingClientRect();
      setPos(1 - (e.clientY - r.top - 10) / Math.max(1, r.height - 20));
    };
    tr.addEventListener("mousedown", (e) => {
      if (e.button === 2) { setPos(cmd === "fader" ? 1 : 0.5); return; }
      handle(e);
      const onUp = () => { window.removeEventListener("mousemove", handle); window.removeEventListener("mouseup", onUp); };
      window.addEventListener("mousemove", handle); window.addEventListener("mouseup", onUp);
    });
    tr.addEventListener("dblclick", () => setPos(cmd === "fader" ? 1 : 0.5));
    tr.addEventListener("contextmenu", (e) => e.preventDefault());
    setTimeout(() => setPos(parseFloat(tr.dataset.val)), 50);
  });

  // Crossfader
  const xfTrack = document.getElementById("xfTrack"), xfCap = document.getElementById("xfCap");
  const setXf = (x) => {
    state.xf = Math.max(0, Math.min(1, x));
    xfCap.style.left = `${10 + state.xf * (xfTrack.clientWidth - 20)}px`;
    document.getElementById("xfFillA").style.width = `${(1 - state.xf) * 100}%`;
    document.getElementById("xfFillB").style.width = `${state.xf * 100}%`;
    post({ cmd: "crossfader", val: state.xf });
  };
  xfTrack.addEventListener("mousedown", (e) => {
    if (e.button === 2) { setXf(0.5); return; }
    const move = (ev) => { const r = xfTrack.getBoundingClientRect(); setXf((ev.clientX - r.left - 10) / Math.max(1, r.width - 20)); };
    move(e);
    const up = () => { window.removeEventListener("mousemove", move); window.removeEventListener("mouseup", up); };
    window.addEventListener("mousemove", move); window.addEventListener("mouseup", up);
  });
  xfTrack.addEventListener("dblclick", () => setXf(0.5));
  xfTrack.addEventListener("contextmenu", (e) => e.preventDefault());

  // Jog Wheel Scratching + Overview Seeking + Rhythm Wave Scrub/Zoom
  [0, 1].forEach((d) => {
    const jog = document.getElementById(`jog${d}`);
    jog.addEventListener("mousedown", (e) => {
      let lx = e.clientX;
      const move = (ev) => {
        const dx = ev.clientX - lx; lx = ev.clientX;
        if (state.decks[d].dur > 0) post({ cmd: "seek", deck: d, sec: Math.max(0, state.decks[d].pos + dx * 0.02) });
      };
      const up = () => { window.removeEventListener("mousemove", move); window.removeEventListener("mouseup", up); };
      window.addEventListener("mousemove", move); window.addEventListener("mouseup", up);
    });
    ovCanvases[d].addEventListener("mousedown", (e) => {
      const seek = (ev) => {
        const r = ovCanvases[d].getBoundingClientRect();
        const frac = Math.max(0, Math.min(1, (ev.clientX - r.left) / r.width));
        if (state.decks[d].dur > 0) post({ cmd: "seek", deck: d, sec: frac * state.decks[d].dur });
      };
      seek(e);
      const up = () => { window.removeEventListener("mousemove", seek); window.removeEventListener("mouseup", up); };
      window.addEventListener("mousemove", seek); window.addEventListener("mouseup", up);
    });
  });

  rhythmCanvas.addEventListener("wheel", (e) => {
    state.waveZoom = Math.max(4, Math.min(24, state.waveZoom + (e.deltaY > 0 ? 1.5 : -1.5)));
  });

  // Instant low-latency transport triggers on pointerdown (zero mouse-release lag!)
  document.addEventListener("pointerdown", (e) => {
    if (e.button !== 0) return;
    const btn = e.target.closest("[data-act]");
    if (btn) {
      const act = btn.dataset.act, d = parseInt(btn.dataset.deck, 10);
      if (act === "togglePlay") { e.preventDefault(); post({ cmd: "togglePlay", deck: d }); return; }
      if (act === "cue") { e.preventDefault(); post({ cmd: "cue", deck: d }); return; }
      if (act === "sync") { e.preventDefault(); post({ cmd: "sync", deck: d }); return; }
    }
    const pad = e.target.closest(".hw-pad");
    if (pad) {
      const d = parseInt(pad.dataset.deck, 10), i = parseInt(pad.dataset.pad, 10), mode = state.decks[d].padMode;
      e.preventDefault();
      if (mode === 0) post({ cmd: "hotCue", deck: d, idx: i });
      else if (mode === 1) post({ cmd: "loop", deck: d, beats: [0.25, 0.5, 1, 2][i] });
      else if (mode === 2) post({ cmd: "loop", deck: d, beats: [1, 2, 4, 8][i] });
      else post({ cmd: "sampler", pad: d * 4 + i });
    }
  });

  // Buttons & Actions
  document.addEventListener("click", (e) => {
    const btn = e.target.closest("[data-act]");
    if (btn) {
      const act = btn.dataset.act, d = parseInt(btn.dataset.deck, 10), dk = state.decks[d];
      if (act === "togglePlay" || act === "cue" || act === "sync") return; // already fired on pointerdown!
      else if (act === "keyLock") post({ cmd: "keyLock", deck: d, on: !dk.keyLock });
      else if (act === "slip") post({ cmd: "slip", deck: d, on: !dk.slip });
      else if (act === "brake") post({ cmd: "brake", deck: d });
      else if (act === "pfl") { dk.pfl = !dk.pfl; btn.classList.toggle(d === 0 ? "active-cyan" : "active-red", dk.pfl); post({ cmd: "pfl", deck: d, on: dk.pfl }); }
      else if (act === "loopHalf") { dk.loopIdx = Math.max(0, dk.loopIdx - 1); document.getElementById(`loopVal${d}`).textContent = LOOP_LBLS[dk.loopIdx]; if (dk.loop) post({ cmd: "loop", deck: d, beats: LOOP_BEATS[dk.loopIdx] }); }
      else if (act === "loopDbl") { dk.loopIdx = Math.min(5, dk.loopIdx + 1); document.getElementById(`loopVal${d}`).textContent = LOOP_LBLS[dk.loopIdx]; if (dk.loop) post({ cmd: "loop", deck: d, beats: LOOP_BEATS[dk.loopIdx] }); }
      else if (act === "loopToggle") { if (dk.loop) post({ cmd: "loopOff", deck: d }); else post({ cmd: "loop", deck: d, beats: LOOP_BEATS[dk.loopIdx] }); }
    }
    const ptab = e.target.closest(".ptab");
    if (ptab) {
      const wrap = ptab.parentElement, d = parseInt(wrap.dataset.deck, 10);
      wrap.querySelectorAll(".ptab").forEach((b) => b.classList.remove("active"));
      ptab.classList.add("active");
      state.decks[d].padMode = parseInt(ptab.dataset.mode, 10);
    }
  });

  // Top bar & Mixer toggles
  let hdmiOpen = false, blackoutOn = false;
  document.getElementById("masterVol").addEventListener("input", (e) => post({ cmd: "master", val: parseFloat(e.target.value) }));
  document.getElementById("transSel").addEventListener("change", (e) => {
    state.transition = e.target.value;
    post({ cmd: "transition", val: state.transition });
  });
  document.getElementById("btnStems").addEventListener("click", (e) => {
    state.stemsMode = !state.stemsMode;
    e.target.textContent = state.stemsMode ? "STEMS" : "EQ";
    e.target.classList.toggle("active-cyan", state.stemsMode);
    const lbls = state.stemsMode ? ["VOC", "INS", "BEAT"] : ["HI", "MID", "LOW"];
    [0, 1].forEach((d) => document.querySelectorAll(`#eqCol${d} .eq-lbl`).forEach((el, i) => el.textContent = lbls[i]));
    post({ cmd: "stemsMode", on: state.stemsMode });
  });
  document.getElementById("btnSandbox").addEventListener("click", () => post({ cmd: "sandbox", on: !document.getElementById("btnSandbox").classList.contains("active") }));
  document.getElementById("btnRec").addEventListener("click", () => post({ cmd: "record", on: !document.getElementById("btnRec").classList.contains("rec-on") }));
  const toggleHdmi = () => {
    const monVal = parseInt(document.getElementById("monitorSel").value || "0", 10) - 1; // 0 in select -> -1 Auto
    post({ cmd: "toggleVideoOut", open: !hdmiOpen, monitor: monVal });
  };
  document.getElementById("btnHdmiOut").addEventListener("click", toggleHdmi);
  document.getElementById("lsHdmiBtn").addEventListener("click", toggleHdmi);
  document.getElementById("imgHdmiBtn").addEventListener("click", toggleHdmi);
  document.getElementById("bibHdmiBtn").addEventListener("click", toggleHdmi);
  document.getElementById("vidStage").addEventListener("click", toggleHdmi);
  const toggleBlackout = () => {
    blackoutOn = !blackoutOn;
    document.getElementById("btnBlackout").classList.toggle("active-red", blackoutOn);
    document.getElementById("lsBlackout").classList.toggle("active-red", blackoutOn);
    document.getElementById("imgBlackoutBtn").classList.toggle("active-red", blackoutOn);
    document.getElementById("bibBlackoutBtn").classList.toggle("active-red", blackoutOn);
    post({ cmd: "blackout", on: blackoutOn });
  };
  document.getElementById("btnBlackout").addEventListener("click", toggleBlackout);
  document.getElementById("lsBlackout").addEventListener("click", toggleBlackout);
  document.getElementById("imgBlackoutBtn").addEventListener("click", toggleBlackout);
  document.getElementById("bibBlackoutBtn").addEventListener("click", toggleBlackout);
  document.getElementById("monitorSel").addEventListener("change", (e) => {
    if (hdmiOpen) post({ cmd: "toggleVideoOut", open: true, monitor: parseInt(e.target.value, 10) - 1 });
  });

  // ---- Worship Lyrics & Presentation Studio ----
  const lyricsState = {
    mode: "dj", // dj | lyrics | overlay
    text: "",
    bgType: "gradient",
    bgVal: "linear-gradient(135deg,#0b1c36,#1a0b2e,#090d16)",
    bgMedia: "",
    scrim: 0.35,
    font: "Segoe UI",
    size: 5.2,
    color: "#ffffff",
    upper: false,
    pos: "center",
    anim: "fade",
    imgPath: "",
    imgFit: "contain",
    ref1: "",
    text2: "",
    ref2: ""
  };
  let songsDb = [], activeSongId = null, activeArtist = "__ALL__", activeLang = "es", activeSlideIdx = -1, editingSongId = null;
  let imagesDb = [], activeImgId = null, imgAutoTimer = null;
  let bgCollections = [], activeBgColId = null;

  function parseSlides(raw) {
    return (raw || "").split(/\n\s*\n/).map((blk, i) => {
      const lines = blk.trim().split("\n");
      let label = `Slide ${i + 1}`, body = blk.trim();
      if (lines[0] && /^\[.+\]$/.test(lines[0].trim())) {
        label = lines[0].trim().slice(1, -1);
        body = lines.slice(1).join("\n").trim();
      }
      return { label, body };
    }).filter((s) => s.body.length > 0);
  }

  const NONE_ICON_SVG = `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round"><circle cx="12" cy="12" r="9"/><line x1="12" y1="3" x2="12" y2="21"/></svg>`;

  function mediaUrl(p) {
    if (!p) return "";
    if (/^https?:\/\//i.test(p)) return p;
    return `${state.mediaBase}/media?p=${encodeURIComponent(p)}`;
  }

  function updateCenterPreview() {
    const imgEl = document.getElementById("mixImgPrev");
    const lyrEl = document.getElementById("mixLyrPrev");
    if (!imgEl || !lyrEl) return;
    if (lyricsState.mode === "image") {
      if (lyricsState.imgPath) {
        const url = mediaUrl(lyricsState.imgPath);
        if (imgEl.src !== url) imgEl.src = url;
        imgEl.style.objectFit = lyricsState.imgFit === "cover" ? "cover" : "contain";
        imgEl.classList.add("on");
        lyrEl.classList.remove("on");
      } else {
        imgEl.classList.remove("on");
        lyrEl.textContent = "SIN IMAGEN (NEGRO)";
        lyrEl.style.background = "#000000";
        lyrEl.classList.add("on");
      }
    } else if (lyricsState.mode === "lyrics" || lyricsState.mode === "overlay") {
      imgEl.classList.remove("on");
      lyrEl.textContent = lyricsState.text || (lyricsState.mode === "lyrics" ? "" : "");
      lyrEl.style.background = lyricsState.mode === "lyrics" ? (lyricsState.bgType === "gradient" ? lyricsState.bgVal : "rgba(10,14,24,0.88)") : "transparent";
      lyrEl.classList.toggle("on", lyricsState.mode === "lyrics" || !!lyricsState.text);
    } else {
      imgEl.classList.remove("on");
      lyrEl.classList.remove("on");
    }
  }

  function pushLyricsState() {
    post({ cmd: "lyricsState", state: lyricsState });
    document.querySelectorAll("[data-lmode]").forEach((b) => {
      const isAct = b.dataset.lmode === lyricsState.mode;
      b.classList.toggle("active-cyan", isAct && lyricsState.mode === "dj");
      b.classList.toggle("active-amber", isAct && lyricsState.mode !== "dj");
    });
    updateCenterPreview();
  }

  function showImageOnTv(item) {
    if (!item) return;
    activeImgId = item.id;
    lyricsState.imgPath = item.path;
    lyricsState.mode = "image";
    pushLyricsState();
    renderImagesGallery();
    if (state.svTab === "images") renderSideview();
  }

  function stepImage(delta) {
    if (!imagesDb.length) return;
    let idx = imagesDb.findIndex((x) => x.id === activeImgId);
    idx = idx < 0 ? 0 : (idx + delta + imagesDb.length) % imagesDb.length;
    showImageOnTv(imagesDb[idx]);
  }

  document.querySelectorAll("[data-lmode]").forEach((b) => {
    b.onclick = () => {
      const m = b.dataset.lmode;
      if (m === "image" && !lyricsState.imgPath) {
        if (imagesDb.length) { showImageOnTv(imagesDb[0]); return; }
        openImagesStudio();
      }
      lyricsState.mode = m;
      pushLyricsState();
    };
  });
  document.getElementById("lsClearTxt").onclick = () => {
    lyricsState.text = ""; activeSlideIdx = -1; pushLyricsState(); renderSlides();
  };

  const lsStudio = document.getElementById("lyricsStudio");
  const imgStudio = document.getElementById("imagesStudio");
  const bibStudio = document.getElementById("bibleStudio");
  function closeAllStudios() {
    lsStudio.classList.add("hidden"); document.getElementById("btnLyricsStudio").classList.remove("active");
    imgStudio.classList.add("hidden"); document.getElementById("btnImagesStudio").classList.remove("active");
    bibStudio.classList.add("hidden"); document.getElementById("btnBibleStudio").classList.remove("active");
  }
  function openImagesStudio() {
    closeAllStudios();
    imgStudio.classList.remove("hidden");
    document.getElementById("btnImagesStudio").classList.add("active");
    renderImagesGallery();
  }
  document.getElementById("btnLyricsStudio").onclick = () => {
    const wasHidden = lsStudio.classList.contains("hidden");
    closeAllStudios();
    if (wasHidden) { lsStudio.classList.remove("hidden"); document.getElementById("btnLyricsStudio").classList.add("active"); }
  };
  document.getElementById("closeLyricsStudio").onclick = closeAllStudios;
  document.getElementById("btnImagesStudio").onclick = () => {
    if (imgStudio.classList.contains("hidden")) openImagesStudio();
    else closeAllStudios();
  };
  document.getElementById("closeImagesStudio").onclick = closeAllStudios;
  document.getElementById("btnBibleStudio").onclick = () => {
    const wasHidden = bibStudio.classList.contains("hidden");
    closeAllStudios();
    if (wasHidden) { bibStudio.classList.remove("hidden"); document.getElementById("btnBibleStudio").classList.add("active"); ensureBiblesLoaded(); }
  };
  document.getElementById("closeBibleStudio").onclick = closeAllStudios;

  function renderImagesGallery() {
    const grid = document.getElementById("imgGalleryGrid");
    const cnt = document.getElementById("imgCountLbl");
    if (cnt) cnt.textContent = `${imagesDb.length} imagen${imagesDb.length === 1 ? "" : "es"} pre-cargada${imagesDb.length === 1 ? "" : "s"}`;
    if (!grid) return;
    grid.innerHTML = "";

    // Default "Sin Imagen" (black screen) card
    const noneCard = document.createElement("div");
    noneCard.className = "img-card" + (!activeImgId && lyricsState.mode === "image" ? " live" : "");
    noneCard.innerHTML = `
      <div class="img-thumb-wrap">
        <div class="none-icon-box" style="height:100%">${NONE_ICON_SVG}<span>Sin Imagen</span></div>
        <span class="img-live-badge">EN VIVO</span>
      </div>
      <div class="img-card-foot">
        <span class="img-card-name">Sin Imagen (Negro)</span>
      </div>`;
    noneCard.onclick = () => {
      activeImgId = null;
      lyricsState.imgPath = "";
      lyricsState.mode = "image";
      pushLyricsState();
      renderImagesGallery();
      if (state.svTab === "images") renderSideview();
    };
    grid.appendChild(noneCard);

    imagesDb.forEach((it) => {
      const url = mediaUrl(it.path);
      const card = document.createElement("div");
      card.className = "img-card" + (it.id === activeImgId && lyricsState.mode === "image" ? " live" : "");
      card.innerHTML = `
        <div class="img-thumb-wrap">
          <img src="${url}" alt="">
          <span class="img-live-badge">EN VIVO</span>
        </div>
        <div class="img-card-foot">
          <span class="img-card-name" title="${it.name}">${it.name}</span>
          <button class="img-del-btn" title="Quitar de pre-cargados">&times;</button>
        </div>`;
      card.onclick = () => showImageOnTv(it);
      card.querySelector(".img-del-btn").onclick = (ev) => {
        ev.stopPropagation();
        imagesDb = imagesDb.filter((x) => x.id !== it.id);
        if (activeImgId === it.id) { activeImgId = null; lyricsState.imgPath = ""; }
        post({ cmd: "saveImages", images: imagesDb });
        renderImagesGallery();
        if (state.svTab === "images") renderSideview();
      };
      grid.appendChild(card);
    });
  }

  document.getElementById("btnAddImages").onclick = () => post({ cmd: "pickImages" });
  document.getElementById("btnImgPrev").onclick = () => stepImage(-1);
  document.getElementById("btnImgNext").onclick = () => stepImage(1);
  document.getElementById("imgFitSel").onchange = (e) => { lyricsState.imgFit = e.target.value; pushLyricsState(); };
  document.getElementById("imgAutoSel").onchange = (e) => {
    if (imgAutoTimer) { clearInterval(imgAutoTimer); imgAutoTimer = null; }
    const sec = parseInt(e.target.value, 10);
    if (sec > 0) imgAutoTimer = setInterval(() => { if (lyricsState.mode === "image" && imagesDb.length > 1) stepImage(1); }, sec * 1000);
  };

  function renderArtistFolders() {
    const wrap = document.getElementById("artistFolders");
    if (!wrap) return;
    const q = (document.getElementById("songSearch").value || "").toLowerCase().trim();
    const counts = new Map();
    let langTotal = 0;
    for (const s of songsDb) {
      if (activeLang !== "all" && (s.lang || "es") !== activeLang) continue;
      langTotal++;
      const art = (s.artist || "Sin Artista").trim() || "Sin Artista";
      if (q && !art.toLowerCase().includes(q)) continue;
      counts.set(art, (counts.get(art) || 0) + 1);
    }
    // Sort by song count descending, then alphabetically
    const artists = Array.from(counts.keys()).sort((a, b) => (counts.get(b) - counts.get(a)) || a.localeCompare(b));
    if (activeArtist !== "__ALL__" && !counts.has(activeArtist)) activeArtist = "__ALL__";

    wrap.innerHTML = "";
    const addFolder = (key, icon, label, cnt) => {
      const el = document.createElement("div");
      el.className = "art-folder" + (activeArtist === key ? " active" : "");
      el.innerHTML = `<span>${icon}</span><span class="af-name">${label}</span><span class="af-cnt">${cnt}</span>`;
      el.onclick = () => { activeArtist = key; renderArtistFolders(); renderSongList(); };
      wrap.appendChild(el);
    };
    addFolder("__ALL__", "&#128218;", "Todos los Artistas", langTotal);
    const maxArt = 120;
    for (let i = 0; i < Math.min(artists.length, maxArt); i++) {
      const art = artists[i];
      addFolder(art, "&#128193;", art, counts.get(art));
    }
    if (artists.length > maxArt) {
      const more = document.createElement("div");
      more.className = "ls-more-hint";
      more.textContent = `+${artists.length - maxArt} artistas más (usa el buscador)`;
      wrap.appendChild(more);
    }
  }

  function renderSongList() {
    const q = (document.getElementById("songSearch").value || "").toLowerCase().trim();
    const wrap = document.getElementById("songList");
    const hdr = document.getElementById("artistSongsHdr");
    wrap.innerHTML = "";
    const matches = [];
    for (const s of songsDb) {
      if (activeLang !== "all" && (s.lang || "es") !== activeLang) continue;
      const art = (s.artist || "Sin Artista").trim() || "Sin Artista";
      if (!q && activeArtist !== "__ALL__" && art !== activeArtist) continue;
      if (q && !(s.title.toLowerCase().includes(q) || art.toLowerCase().includes(q) || (s.raw || "").toLowerCase().includes(q))) continue;
      matches.push(s);
    }
    if (hdr) hdr.textContent = q ? `RESULTADOS (${matches.length})` : (activeArtist === "__ALL__" ? `CANCIONES (${matches.length})` : `${activeArtist.toUpperCase()} (${matches.length})`);

    const limit = 150;
    const frag = document.createDocumentFragment();
    for (let i = 0; i < Math.min(matches.length, limit); i++) {
      const s = matches[i];
      const art = (s.artist || "Sin Artista").trim() || "Sin Artista";
      const div = document.createElement("div");
      div.className = "ls-song-item" + (s.id === activeSongId ? " active" : "");
      div.innerHTML = `<div class="st">${s.title}</div><div class="sa">${art}</div>`;
      div.onclick = () => { activeSongId = s.id; activeSlideIdx = -1; renderSongList(); renderSlides(); };
      frag.appendChild(div);
    }
    if (matches.length > limit) {
      const more = document.createElement("div");
      more.className = "ls-more-hint";
      more.textContent = `Mostrando ${limit} de ${matches.length} — escribe en el buscador para filtrar`;
      frag.appendChild(more);
    }
    wrap.appendChild(frag);
  }

  document.querySelectorAll("[data-lang]").forEach((b) => {
    b.classList.toggle("active-cyan", b.dataset.lang === activeLang);
    b.onclick = () => {
      activeLang = b.dataset.lang;
      activeArtist = "__ALL__";
      document.querySelectorAll("[data-lang]").forEach((x) => x.classList.toggle("active-cyan", x.dataset.lang === activeLang));
      renderArtistFolders(); renderSongList();
    };
  });

  function renderSlides() {
    const grid = document.getElementById("slideGrid");
    const song = songsDb.find((x) => x.id === activeSongId);
    document.getElementById("activeSongTitle").textContent = song ? `${song.title} — ${song.artist || ""}` : "Selecciona una canción";
    grid.innerHTML = "";

    // Default "Sin Letra" card: clears ONLY the lyrics text (keeps DJ Video in LETRAS+DJ mode, or keeps current background in LETRAS mode!)
    const noneSlide = document.createElement("div");
    noneSlide.className = "slide-card" + (activeSlideIdx === -1 && !lyricsState.text && (lyricsState.mode === "lyrics" || lyricsState.mode === "overlay") ? " live" : "");
    noneSlide.innerHTML = `<div class="slide-hdr tag-none">SIN LETRA</div><div class="none-icon-box">${NONE_ICON_SVG}<span>Sin Letra</span></div>`;
    noneSlide.onclick = () => {
      activeSlideIdx = -1;
      lyricsState.text = "";
      lyricsState.ref1 = ""; lyricsState.text2 = ""; lyricsState.ref2 = "";
      if (lyricsState.mode !== "overlay") lyricsState.mode = "lyrics";
      pushLyricsState();
      renderSlides();
    };
    grid.appendChild(noneSlide);

    if (!song) return;
    const slides = parseSlides(song.raw);
    slides.forEach((sl, i) => {
      const card = document.createElement("div");
      card.className = "slide-card" + (i === activeSlideIdx ? " live" : "");
      const low = sl.label.toLowerCase();
      const tagCls = (low.includes("pre-coro") || low.includes("precoro") || low.includes("pre coro")) ? "tag-precoro"
        : (low.includes("coro") || low.includes("estribillo") || low.includes("chorus")) ? "tag-coro"
        : (low.includes("puente") || low.includes("bridge")) ? "tag-puente"
        : (low.includes("final") || low.includes("outro")) ? "tag-final" : "";
      card.innerHTML = `<div class="slide-hdr ${tagCls}">${sl.label}</div><div class="slide-txt"></div>`;
      card.querySelector(".slide-txt").textContent = sl.body;
      card.onclick = () => {
        activeSlideIdx = i;
        lyricsState.text = sl.body;
        lyricsState.ref1 = ""; lyricsState.text2 = ""; lyricsState.ref2 = "";
        if (lyricsState.mode === "dj" || lyricsState.mode === "image") lyricsState.mode = "lyrics";
        pushLyricsState();
        renderSlides();
      };
      grid.appendChild(card);
    });
  }

  let songSearchTimer = null;
  document.getElementById("songSearch").oninput = () => {
    clearTimeout(songSearchTimer);
    songSearchTimer = setTimeout(() => { renderArtistFolders(); renderSongList(); }, 90);
  };

  // ---- Parallel Bibles Studio (Multi-Version & Multi-Language) ----
  let biblesDir = "", bibleManifest = [], bibleCache = {};
  let bibV1 = "", bibV2 = "", bibBookIdx = 42, bibChapIdx = 2, bibLiveVerse = -1, bibTestament = "all"; // default Juan 3

  function stripAccents(s) {
    return (s || "").normalize("NFD").replace(/[\u0300-\u036f]/g, "").toLowerCase();
  }

  async function loadBibleVersion(id) {
    if (!id) return null;
    if (bibleCache[id]) return bibleCache[id];
    const meta = bibleManifest.find((x) => x.id === id);
    if (!meta || !biblesDir) return null;
    try {
      const r = await fetch(`${state.mediaBase}/media?p=${encodeURIComponent(biblesDir + "/" + meta.file)}`);
      if (!r.ok) return null;
      const data = await r.json();
      if (Array.isArray(data)) { bibleCache[id] = data; return data; }
    } catch {}
    return null;
  }

  async function ensureBiblesLoaded() {
    if (!biblesDir) return;
    if (!bibleManifest.length) {
      try {
        const r = await fetch(`${state.mediaBase}/media?p=${encodeURIComponent(biblesDir + "/manifest.json")}`);
        if (r.ok) bibleManifest = await r.json();
      } catch {}
      const sel1 = document.getElementById("bibVer1");
      const sel2 = document.getElementById("bibVer2");
      sel1.innerHTML = bibleManifest.map((b) => `<option value="${b.id}">${b.name}</option>`).join("");
      sel2.innerHTML = `<option value="">Desactivada (1 columna)</option>` +
        bibleManifest.map((b) => `<option value="${b.id}">${b.name}</option>`).join("");
      bibV1 = (bibleManifest.find((b) => b.id === "es_rv1909") || bibleManifest[0] || {}).id || "";
      bibV2 = (bibleManifest.find((b) => b.id === "en_kjv") || bibleManifest[1] || {}).id || "";
      sel1.value = bibV1;
      sel2.value = bibV2;
    }
    document.getElementById("bibActiveHdr").textContent = "Cargando versión...";
    await Promise.all([loadBibleVersion(bibV1), bibV2 ? loadBibleVersion(bibV2) : Promise.resolve()]);
    renderBibleBooks();
    renderBibleChapters();
    renderBibleVerses();
  }

  function renderBibleBooks() {
    const list = document.getElementById("bibBookList");
    const b1 = bibleCache[bibV1];
    if (!list || !b1) return;
    list.innerHTML = "";
    b1.forEach((bk, i) => {
      if (bibTestament === "ot" && i >= 39) return;
      if (bibTestament === "nt" && i < 39) return;
      const el = document.createElement("div");
      el.className = "bib-book-item" + (i === bibBookIdx ? " active" : "");
      el.innerHTML = `<span>${bk.name}</span><span style="font-size:10px;color:#7e889a">${bk.chapters.length}</span>`;
      el.onclick = () => {
        bibBookIdx = i; bibChapIdx = 0; bibLiveVerse = -1;
        document.getElementById("bibSearch").value = "";
        renderBibleBooks(); renderBibleChapters(); renderBibleVerses();
      };
      list.appendChild(el);
    });
  }

  function renderBibleChapters() {
    const grid = document.getElementById("bibChapGrid");
    const b1 = bibleCache[bibV1];
    if (!grid || !b1 || !b1[bibBookIdx]) return;
    const bk = b1[bibBookIdx];
    document.getElementById("bibChapHdr").textContent = `CAPÍTULOS — ${bk.name.toUpperCase()} (${bk.chapters.length})`;
    grid.innerHTML = "";
    for (let c = 0; c < bk.chapters.length; c++) {
      const btn = document.createElement("button");
      btn.className = "bib-chap-btn" + (c === bibChapIdx ? " active" : "");
      btn.textContent = String(c + 1);
      btn.onclick = () => { bibChapIdx = c; bibLiveVerse = -1; renderBibleChapters(); renderBibleVerses(); };
      grid.appendChild(btn);
    }
  }

  function projectBibleVerse(bookIdx, chapIdx, verseIdx) {
    const b1 = bibleCache[bibV1];
    if (!b1 || !b1[bookIdx] || !b1[bookIdx].chapters[chapIdx]) return;
    const v1Txt = b1[bookIdx].chapters[chapIdx][verseIdx];
    if (!v1Txt) return;
    const m1 = bibleManifest.find((x) => x.id === bibV1) || { short: bibV1 };
    const ref1 = `${b1[bookIdx].name} ${chapIdx + 1}:${verseIdx + 1} (${m1.short || m1.lang})`;

    const projPar = document.getElementById("bibProjPar").checked && !!bibV2 && bibleCache[bibV2];
    let v2Txt = "", ref2 = "";
    if (projPar) {
      const b2 = bibleCache[bibV2];
      const bk2 = b2[bookIdx];
      if (bk2 && bk2.chapters[chapIdx] && bk2.chapters[chapIdx][verseIdx]) {
        const m2 = bibleManifest.find((x) => x.id === bibV2) || { short: bibV2 };
        v2Txt = bk2.chapters[chapIdx][verseIdx];
        ref2 = `${bk2.name} ${chapIdx + 1}:${verseIdx + 1} (${m2.short || m2.lang})`;
      }
    }

    bibBookIdx = bookIdx; bibChapIdx = chapIdx; bibLiveVerse = verseIdx;
    lyricsState.text = v1Txt;
    lyricsState.ref1 = ref1;
    lyricsState.text2 = v2Txt;
    lyricsState.ref2 = ref2;
    if (lyricsState.mode !== "overlay") lyricsState.mode = "lyrics";
    document.getElementById("bibLiveRef").textContent = `EN VIVO: ${ref1}` + (ref2 ? `  |  ${ref2}` : "");
    pushLyricsState();
    renderBibleVerses(true);
  }

  function renderBibleVerses(keepScroll) {
    const wrap = document.getElementById("bibVerseList");
    const hdr = document.getElementById("bibActiveHdr");
    const b1 = bibleCache[bibV1];
    const b2 = bibV2 ? bibleCache[bibV2] : null;
    if (!wrap || !b1) return;
    const q = (document.getElementById("bibSearch").value || "").trim();
    const prevScroll = wrap.scrollTop;

    // 1. Check if search query is a Bible reference (e.g. "Juan 3:16", "Salmo 23", "1 Cor 13:4")
    if (q) {
      const mRef = q.match(/^([1-3]?\s*[a-zA-ZáéíóúüñÁÉÍÓÚÜÑ]+(?:\s+[a-zA-Záéíóúüñ]+)?)\s+(\d+)(?::(\d+))?$/);
      if (mRef) {
        const bq = stripAccents(mRef[1].trim());
        const foundBook = b1.findIndex((bk) => stripAccents(bk.name).startsWith(bq) || stripAccents(bk.name).includes(bq));
        if (foundBook >= 0) {
          const ch = Math.max(0, Math.min(b1[foundBook].chapters.length - 1, parseInt(mRef[2], 10) - 1));
          bibBookIdx = foundBook; bibChapIdx = ch;
          renderBibleBooks(); renderBibleChapters();
          if (mRef[3]) {
            const vIdx = Math.max(0, Math.min(b1[foundBook].chapters[ch].length - 1, parseInt(mRef[3], 10) - 1));
            bibLiveVerse = vIdx;
          }
          // Render chapter below
        }
      } else if (q.length >= 3) {
        // Full-Bible keyword search across all 31,102 verses!
        const nq = stripAccents(q);
        const m1 = bibleManifest.find((x) => x.id === bibV1) || { short: bibV1 };
        const m2 = bibV2 ? (bibleManifest.find((x) => x.id === bibV2) || { short: bibV2 }) : null;
        const hits = [];
        for (let bi = 0; bi < b1.length && hits.length < 80; bi++) {
          const bk = b1[bi];
          for (let ci = 0; ci < bk.chapters.length && hits.length < 80; ci++) {
            const ch = bk.chapters[ci];
            for (let vi = 0; vi < ch.length && hits.length < 80; vi++) {
              if (stripAccents(ch[vi]).includes(nq)) hits.push({ bi, ci, vi, txt: ch[vi] });
            }
          }
        }
        hdr.textContent = `Búsqueda "${q}" — ${hits.length}${hits.length === 80 ? "+" : ""} versículos (${m1.short})`;
        wrap.innerHTML = "";
        const frag = document.createDocumentFragment();
        hits.forEach((h) => {
          const row = document.createElement("div");
          row.className = "bib-verse-row" + (b2 ? " parallel" : "");
          const refA = `${b1[h.bi].name} ${h.ci + 1}:${h.vi + 1} (${m1.short})`;
          let html = `<div class="bib-vcol"><div class="bib-vnum">${refA}</div><div class="bib-vtxt">${h.txt}</div></div>`;
          if (b2 && b2[h.bi] && b2[h.bi].chapters[h.ci] && b2[h.bi].chapters[h.ci][h.vi]) {
            const refB = `${b2[h.bi].name} ${h.ci + 1}:${h.vi + 1} (${m2.short})`;
            html += `<div class="bib-vcol v2"><div class="bib-vnum">${refB}</div><div class="bib-vtxt">${b2[h.bi].chapters[h.ci][h.vi]}</div></div>`;
          }
          row.innerHTML = html;
          row.onclick = () => projectBibleVerse(h.bi, h.ci, h.vi);
          frag.appendChild(row);
        });
        wrap.appendChild(frag);
        return;
      }
    }

    // 2. Render current Chapter verses (1-col or Parallel 2-col)
    const bk1 = b1[bibBookIdx];
    if (!bk1 || !bk1.chapters[bibChapIdx]) return;
    const m1 = bibleManifest.find((x) => x.id === bibV1) || { short: bibV1 };
    const m2 = bibV2 ? (bibleManifest.find((x) => x.id === bibV2) || { short: bibV2 }) : null;
    const ch1 = bk1.chapters[bibChapIdx];
    const ch2 = (b2 && b2[bibBookIdx] && b2[bibBookIdx].chapters[bibChapIdx]) ? b2[bibBookIdx].chapters[bibChapIdx] : null;
    hdr.textContent = `${bk1.name} ${bibChapIdx + 1} — ${m1.short}` + (m2 ? `  |  ${m2.short} (Paralelo)` : "");

    wrap.innerHTML = "";
    const frag = document.createDocumentFragment();
    ch1.forEach((vTxt, vi) => {
      const row = document.createElement("div");
      row.className = "bib-verse-row" + (ch2 ? " parallel" : "") + (vi === bibLiveVerse ? " live" : "");
      let html = `<div class="bib-vcol"><div class="bib-vnum">${bk1.name} ${bibChapIdx + 1}:${vi + 1} &bull; ${m1.short}</div><div class="bib-vtxt">${vTxt}</div></div>`;
      if (ch2) {
        const bk2Name = b2[bibBookIdx].name;
        html += `<div class="bib-vcol v2"><div class="bib-vnum">${bk2Name} ${bibChapIdx + 1}:${vi + 1} &bull; ${m2.short}</div><div class="bib-vtxt">${ch2[vi] || ""}</div></div>`;
      }
      row.innerHTML = html;
      row.onclick = () => projectBibleVerse(bibBookIdx, bibChapIdx, vi);
      frag.appendChild(row);
    });
    wrap.appendChild(frag);
    if (keepScroll) wrap.scrollTop = prevScroll;
    else {
      const liveEl = wrap.querySelector(".bib-verse-row.live");
      if (liveEl) liveEl.scrollIntoView({ block: "center" });
    }
  }

  document.getElementById("bibVer1").onchange = async (e) => {
    bibV1 = e.target.value;
    await loadBibleVersion(bibV1);
    renderBibleBooks(); renderBibleChapters(); renderBibleVerses();
  };
  document.getElementById("bibVer2").onchange = async (e) => {
    bibV2 = e.target.value;
    if (bibV2) await loadBibleVersion(bibV2);
    renderBibleVerses(true);
  };
  document.getElementById("bibProjPar").onchange = () => {
    if (bibLiveVerse >= 0) projectBibleVerse(bibBookIdx, bibChapIdx, bibLiveVerse);
  };
  document.getElementById("bibClearBtn").onclick = () => {
    bibLiveVerse = -1;
    lyricsState.text = ""; lyricsState.ref1 = ""; lyricsState.text2 = ""; lyricsState.ref2 = "";
    document.getElementById("bibLiveRef").textContent = "";
    pushLyricsState();
    renderBibleVerses(true);
  };
  document.getElementById("bibPrevVerse").onclick = () => {
    const b1 = bibleCache[bibV1];
    if (!b1 || !b1[bibBookIdx]) return;
    const nextV = bibLiveVerse <= 0 ? 0 : bibLiveVerse - 1;
    projectBibleVerse(bibBookIdx, bibChapIdx, nextV);
  };
  document.getElementById("bibNextVerse").onclick = () => {
    const b1 = bibleCache[bibV1];
    if (!b1 || !b1[bibBookIdx]) return;
    const ch = b1[bibBookIdx].chapters[bibChapIdx] || [];
    const nextV = bibLiveVerse < 0 ? 0 : Math.min(ch.length - 1, bibLiveVerse + 1);
    projectBibleVerse(bibBookIdx, bibChapIdx, nextV);
  };
  document.querySelectorAll("[data-testament]").forEach((btn) => {
    btn.onclick = () => {
      bibTestament = btn.dataset.testament;
      document.querySelectorAll("[data-testament]").forEach((x) => x.classList.toggle("active-cyan", x.dataset.testament === bibTestament));
      renderBibleBooks();
    };
  });
  let bibSearchTimer = null;
  document.getElementById("bibSearch").oninput = () => {
    clearTimeout(bibSearchTimer);
    bibSearchTimer = setTimeout(() => renderBibleVerses(), 140);
  };

  // Song Editor Modal
  const edModal = document.getElementById("songEditorModal");
  document.getElementById("btnImportSongs").onclick = () => post({ cmd: "pickSongFiles" });
  document.getElementById("btnNewSong").onclick = () => {
    editingSongId = null;
    document.getElementById("songEdHdr").textContent = "NUEVA CANCIÓN";
    document.getElementById("edTitle").value = "";
    document.getElementById("edArtist").value = activeArtist !== "__ALL__" ? activeArtist : "";
    document.getElementById("edRaw").value = "[Verso 1]\n\n\n[Coro]\n";
    edModal.classList.remove("hidden");
  };
  document.getElementById("btnEditSong").onclick = () => {
    const s = songsDb.find((x) => x.id === activeSongId);
    if (!s) return;
    editingSongId = s.id;
    document.getElementById("songEdHdr").textContent = "EDITAR CANCIÓN";
    document.getElementById("edTitle").value = s.title;
    document.getElementById("edArtist").value = s.artist || "";
    document.getElementById("edRaw").value = s.raw || "";
    edModal.classList.remove("hidden");
  };
  document.getElementById("btnDelSong").onclick = () => {
    if (!activeSongId) return;
    const delId = activeSongId;
    songsDb = songsDb.filter((x) => x.id !== delId);
    activeSongId = songsDb[0] ? songsDb[0].id : null;
    post({ cmd: "deleteSong", id: delId });
    if (window.FreedomCloud) window.FreedomCloud.deleteSong(delId);
    renderArtistFolders(); renderSongList(); renderSlides();
  };
  document.getElementById("closeSongEd").onclick = () => edModal.classList.add("hidden");
  document.getElementById("btnCancelSong").onclick = () => edModal.classList.add("hidden");

  // Quick section tag buttons (+ Verso, + Pre-Coro, + Coro, + Puente, + Final)
  document.querySelectorAll(".ed-tag").forEach((btn) => {
    btn.onclick = () => {
      const ta = document.getElementById("edRaw");
      let tag = btn.dataset.tag;
      if (tag === "Verso") {
        const matches = ta.value.match(/\[Verso\s*\d*\]/gi);
        tag = `Verso ${(matches ? matches.length : 0) + 1}`;
      }
      const pos = ta.selectionStart ?? ta.value.length;
      const prefix = pos > 0 && !ta.value.slice(0, pos).endsWith("\n\n") ? (ta.value.slice(0, pos).endsWith("\n") ? "\n" : "\n\n") : "";
      const ins = `${prefix}[${tag}]\n`;
      ta.value = ta.value.slice(0, pos) + ins + ta.value.slice(ta.selectionEnd ?? pos);
      ta.focus();
      ta.selectionStart = ta.selectionEnd = pos + ins.length;
    };
  });

  // Smart Auto-Organizer: detects Verso, Pre-Coro, Coro (repeated), Puente, Final & splits long stanzas
  function autoFormatLyrics(text) {
    const clean = (text || "").replace(/\r\n/g, "\n").trim();
    if (!clean) return "";
    const rawBlocks = clean.split(/\n\s*\n+/).map((b) => b.trim()).filter(Boolean);
    const normKey = (s) => s.toLowerCase().replace(/[^a-záéíóúüñ0-9]+/g, " ").trim();

    // Parse existing headers or plain stanzas
    const parsed = rawBlocks.map((blk) => {
      const lines = blk.split("\n").map((l) => l.trim()).filter(Boolean);
      let label = null;
      const h0 = lines[0] || "";
      const mBracket = h0.match(/^\[(.+)\]$/);
      const mNamed = h0.match(/^(verso|estrofa|verse|pre[\s-]?coro|pre[\s-]?chorus|coro|estribillo|chorus|puente|bridge|final|outro|intro)\s*(\d*)\s*:?$/i);
      if (mBracket) {
        label = mBracket[1].trim();
        lines.shift();
      } else if (mNamed && lines.length > 1) {
        let base = mNamed[1].toLowerCase();
        if (base.startsWith("pre")) base = "Pre-Coro";
        else if (base === "coro" || base === "estribillo" || base === "chorus") base = "Coro";
        else if (base === "puente" || base === "bridge") base = "Puente";
        else if (base === "final" || base === "outro") base = "Final";
        else if (base === "intro") base = "Intro";
        else base = "Verso";
        label = mNamed[2] ? `${base} ${mNamed[2]}` : base;
        lines.shift();
      }
      return { label, lines, key: normKey(lines.join(" ")) };
    }).filter((b) => b.lines.length > 0);

    // Count stanza repetitions to auto-detect Chorus ([Coro])
    const freq = new Map();
    parsed.forEach((b) => { if (!b.label && b.key) freq.set(b.key, (freq.get(b.key) || 0) + 1); });
    let chorusKey = null, maxRep = 1;
    for (const [k, c] of freq.entries()) { if (c > maxRep) { maxRep = c; chorusKey = k; } }

    let versoNum = 0, coroCount = 0;
    const labeled = parsed.map((b, i) => {
      let lbl = b.label;
      if (!lbl) {
        if (chorusKey && b.key === chorusKey) {
          coroCount++;
          lbl = "Coro";
        } else {
          const nextIsCoro = chorusKey && parsed[i + 1] && parsed[i + 1].key === chorusKey;
          if (nextIsCoro && versoNum >= 1 && b.lines.length <= 3) lbl = "Pre-Coro";
          else if (coroCount >= 2 && i === parsed.length - 1 && b.lines.length <= 3) lbl = "Final";
          else if (coroCount >= 2) lbl = "Puente";
          else { versoNum++; lbl = `Verso ${versoNum}`; }
        }
      }
      // Split stanzas longer than 5 lines into readable 4-line slides
      const chunks = [];
      if (b.lines.length > 5) {
        for (let k = 0; k < b.lines.length; k += 4) {
          const part = b.lines.slice(k, k + 4);
          const subLbl = k === 0 ? lbl : `${lbl} (cont.)`;
          chunks.push(`[${subLbl}]\n${part.join("\n")}`);
        }
      } else {
        chunks.push(`[${lbl}]\n${b.lines.join("\n")}`);
      }
      return chunks.join("\n\n");
    });
    return labeled.join("\n\n");
  }

  document.getElementById("btnAutoFormat").onclick = () => {
    const ta = document.getElementById("edRaw");
    ta.value = autoFormatLyrics(ta.value);
  };
  document.getElementById("btnSaveSong").onclick = () => {
    const title = document.getElementById("edTitle").value.trim() || "Sin Título";
    const artist = document.getElementById("edArtist").value.trim();
    const raw = document.getElementById("edRaw").value;
    let savedSong = null;
    if (editingSongId) {
      const s = songsDb.find((x) => x.id === editingSongId);
      if (s) { s.title = title; s.artist = artist; s.raw = raw; savedSong = s; }
    } else {
      const id = "s_" + Date.now();
      savedSong = { id, title, artist, lang: activeLang === "en" ? "en" : "es", raw };
      songsDb.unshift(savedSong);
      activeSongId = id;
    }
    if (savedSong) {
      post({ cmd: "upsertSong", song: savedSong });
      if (window.FreedomCloud) window.FreedomCloud.upsertSong(savedSong);
    }
    edModal.classList.add("hidden");
    renderArtistFolders(); renderSongList(); renderSlides();
  };

  // Style & Background controls
  document.querySelectorAll(".bg-swatch").forEach((b) => {
    b.onclick = () => {
      lyricsState.bgType = "gradient"; lyricsState.bgVal = b.dataset.bg; lyricsState.bgMedia = "";
      document.getElementById("bgMediaLabel").textContent = `Fondo: ${b.title}`;
      pushLyricsState();
    };
  });
  document.getElementById("btnPickImg").onclick = () => post({ cmd: "pickBgImage" });
  document.getElementById("btnPickVid").onclick = () => post({ cmd: "pickBgVideo" });
  document.getElementById("scrimRng").oninput = (e) => {
    lyricsState.scrim = parseFloat(e.target.value);
    document.getElementById("scrimVal").textContent = Math.round(lyricsState.scrim * 100);
    pushLyricsState();
  };
  document.getElementById("lsFont").onchange = (e) => { lyricsState.font = e.target.value; pushLyricsState(); };
  document.getElementById("lsSize").oninput = (e) => { lyricsState.size = parseFloat(e.target.value); pushLyricsState(); };
  document.getElementById("lsColor").oninput = (e) => { lyricsState.color = e.target.value; pushLyricsState(); };
  document.getElementById("lsPos").onchange = (e) => { lyricsState.pos = e.target.value; pushLyricsState(); };
  document.getElementById("lsAnim").onchange = (e) => { lyricsState.anim = e.target.value; pushLyricsState(); };
  document.getElementById("lsUpper").onchange = (e) => { lyricsState.upper = e.target.checked; pushLyricsState(); };

  // ---- Bottom 30% Background Media Bin & Collections (ProPresenter-style) ----
  function getActiveBgCol() {
    return bgCollections.find((c) => c.id === activeBgColId) || bgCollections[0] || null;
  }

  function renderBgCollections() {
    if (!activeBgColId && bgCollections.length) activeBgColId = bgCollections[0].id;
    for (const listId of ["bgColList", "bibBgColList"]) {
      const list = document.getElementById(listId);
      if (!list) continue;
      list.innerHTML = "";
      bgCollections.forEach((col) => {
        const el = document.createElement("div");
        el.className = "bg-col-item" + (col.id === activeBgColId ? " active" : "");
        el.innerHTML = `<span>&#128193;</span><span class="col-name">${col.name}</span><span class="col-cnt">${(col.items || []).length}</span><button class="col-del" title="Eliminar colecci&oacute;n">&times;</button>`;
        el.onclick = () => { activeBgColId = col.id; renderBgCollections(); renderBgBinGrid(); };
        el.querySelector(".col-del").onclick = (ev) => {
          ev.stopPropagation();
          if (bgCollections.length <= 1) return;
          bgCollections = bgCollections.filter((x) => x.id !== col.id);
          if (activeBgColId === col.id) activeBgColId = bgCollections[0].id;
          post({ cmd: "saveBgCollections", collections: bgCollections });
          renderBgCollections(); renderBgBinGrid();
        };
        list.appendChild(el);
      });
    }
  }

  function renderBgBinGrid() {
    const col = getActiveBgCol();
    const items = col ? (col.items || []) : [];
    const pairs = [
      { gridId: "bgBinGrid", lblId: "bgColActiveLbl", prefix: "FONDOS" },
      { gridId: "bibBgBinGrid", lblId: "bibBgColActiveLbl", prefix: "FONDOS DE BIBLIA" }
    ];
    for (const p of pairs) {
      const grid = document.getElementById(p.gridId);
      const lbl = document.getElementById(p.lblId);
      if (lbl) lbl.textContent = col ? `${p.prefix} — ${col.name}` : p.prefix;
      if (!grid) continue;
      grid.innerHTML = "";

      // Default "Sin Imagen" (black background) card
      const isNoneBg = !lyricsState.bgMedia && lyricsState.bgVal === "#000000";
      const noneBg = document.createElement("div");
      noneBg.className = "bg-thumb" + (isNoneBg ? " active" : "");
      noneBg.innerHTML = `
        <div class="bg-thumb-box"><div class="none-icon-box">${NONE_ICON_SVG}</div></div>
        <div class="bg-thumb-foot"><span class="bg-thumb-name">Sin Imagen (Negro)</span></div>`;
      noneBg.onclick = () => {
        lyricsState.bgType = "gradient";
        lyricsState.bgVal = "#000000";
        lyricsState.bgMedia = "";
        document.getElementById("bgMediaLabel").textContent = "Fondo: Sin Imagen (Negro)";
        pushLyricsState();
        renderBgBinGrid();
      };
      grid.appendChild(noneBg);

      items.forEach((it) => {
        const url = mediaUrl(it.path);
        const isAct = lyricsState.bgMedia === it.path && (lyricsState.bgType === "image" || lyricsState.bgType === "video");
        const card = document.createElement("div");
        card.className = "bg-thumb" + (isAct ? " active" : "");
        card.innerHTML = `
          <div class="bg-thumb-box">
            ${it.kind === "video"
              ? `<video src="${url}" muted preload="metadata"></video><span class="bg-kind-tag">VIDEO</span>`
              : `<img src="${url}" alt="">`}
          </div>
          <div class="bg-thumb-foot">
            <span class="bg-thumb-name" title="${it.name}">${it.name}</span>
            <button class="bg-thumb-del" title="Quitar de esta colecci&oacute;n">&times;</button>
          </div>`;
        card.onclick = () => {
          lyricsState.bgType = it.kind === "video" ? "video" : "image";
          lyricsState.bgMedia = it.path;
          if (lyricsState.mode === "dj" || lyricsState.mode === "image") lyricsState.mode = "lyrics";
          document.getElementById("bgMediaLabel").textContent = `${it.kind === "video" ? "Video" : "Imagen"}: ${it.name}`;
          pushLyricsState();
          renderBgBinGrid();
        };
        card.querySelector(".bg-thumb-del").onclick = (ev) => {
          ev.stopPropagation();
          col.items = (col.items || []).filter((x) => x.id !== it.id);
          post({ cmd: "saveBgCollections", collections: bgCollections });
          renderBgCollections(); renderBgBinGrid();
        };
        grid.appendChild(card);
      });
    }
  }

  document.getElementById("btnAddBgMedia").onclick = () => post({ cmd: "pickBgMedia" });
  document.getElementById("btnAddBibBgMedia").onclick = () => post({ cmd: "pickBgMedia" });
  function bindNewColUi(btnId, boxId, inpId, saveId) {
    const box = document.getElementById(boxId), inp = document.getElementById(inpId);
    document.getElementById(btnId).onclick = () => {
      box.classList.toggle("hidden");
      if (!box.classList.contains("hidden")) { inp.value = ""; inp.focus(); }
    };
    const create = () => {
      const name = (inp.value || "").trim();
      if (!name) return;
      const id = "col_" + Date.now();
      bgCollections.push({ id, name, items: [] });
      activeBgColId = id;
      box.classList.add("hidden");
      post({ cmd: "saveBgCollections", collections: bgCollections });
      renderBgCollections(); renderBgBinGrid();
    };
    document.getElementById(saveId).onclick = create;
    inp.addEventListener("keydown", (e) => { if (e.key === "Enter") create(); });
  }
  bindNewColUi("btnNewBgCol", "bgColAddBox", "bgColNameInp", "btnSaveBgCol");
  bindNewColUi("btnNewBibBgCol", "bibBgColAddBox", "bibBgColNameInp", "btnSaveBibBgCol");

  // Settings Modal
  const modal = document.getElementById("settingsModal");
  document.getElementById("btnSettings").onclick = () => modal.classList.remove("hidden");
  document.getElementById("closeSettings").onclick = () => modal.classList.add("hidden");
  document.getElementById("btnCloseSettings2").onclick = () => modal.classList.add("hidden");
  document.getElementById("btnApplyAudio").onclick = () => {
    post({ cmd: "applyAudio", dev: parseInt(document.getElementById("audioDevSel").value, 10), buf: parseInt(document.getElementById("bufSel").value, 10), split: document.getElementById("splitChk").checked });
  };
  document.getElementById("curveSel").onchange = (e) => post({ cmd: "xfCurve", val: parseInt(e.target.value, 10) });

  // GitHub Auto-Updater UI
  let latestUpdateUrl = "";
  const updLbl = document.getElementById("updateStatusLbl");
  const btnInstallUpd = document.getElementById("btnInstallUpdate");
  const btnUpdPill = document.getElementById("btnUpdatePill");
  document.getElementById("btnCheckUpdate").onclick = () => {
    if (updLbl) updLbl.textContent = "Consultando GitHub Releases...";
    post({ cmd: "checkUpdate" });
  };
  const doInstallUpd = () => {
    if (!latestUpdateUrl) return;
    if (updLbl) updLbl.textContent = "Iniciando descarga...";
    post({ cmd: "installUpdate", url: latestUpdateUrl });
  };
  btnInstallUpd.onclick = doInstallUpd;
  btnUpdPill.onclick = () => { modal.classList.remove("hidden"); doInstallUpd(); };

  // Firebase Firestore Cloud Sync hookup
  const cloudLbl = document.getElementById("cloudStatusLbl");
  if (window.FreedomCloud) {
    window.FreedomCloud.onStatus = (msg) => { if (cloudLbl) cloudLbl.textContent = `Nube: ${msg}`; };
    window.FreedomCloud.onCloudSongs = (remoteSongs) => {
      let changed = false;
      for (const rs of remoteSongs) {
        const idx = songsDb.findIndex((x) => x.id === rs.id);
        if (idx >= 0) { songsDb[idx] = { ...songsDb[idx], ...rs }; changed = true; }
        else { songsDb.unshift(rs); changed = true; }
        post({ cmd: "upsertSong", song: rs });
      }
      if (changed) { renderArtistFolders(); renderSongList(); renderSlides(); }
    };
    window.FreedomCloud.onCloudAnnouncements = (remoteImgs) => {
      let changed = false;
      for (const ri of remoteImgs) {
        if (!imagesDb.some((x) => x.id === ri.id)) { imagesDb.push(ri); changed = true; }
      }
      if (changed) { renderImagesGallery(); if (state.svTab === "images") renderSideview(); }
    };
    window.FreedomCloud.onCloudBgCollections = (b2Cols) => {
      let changed = false;
      for (const bc of b2Cols) {
        const local = bgCollections.find((c) => c.id === bc.id || c.name.toLowerCase() === (bc.name || "").toLowerCase());
        if (!local) {
          bgCollections.push(bc);
          changed = true;
        } else if (!local.items || local.items.length === 0) {
          local.items = bc.items || [];
          changed = true;
        }
      }
      if (changed) {
        post({ cmd: "saveBgCollections", collections: bgCollections });
        renderBgCollections();
        renderBgBinGrid();
      }
    };
    document.getElementById("btnCloudSync").onclick = () => {
      window.FreedomCloud.pullAll();
      post({ cmd: "fetchB2Manifest" });
    };
    setTimeout(() => { window.FreedomCloud.init(); post({ cmd: "fetchB2Manifest" }); }, 600);
  }

  // Browser + External/Internal Drag & Drop onto Deck A / Deck B / File Organizer
  document.getElementById("btnUp").onclick = () => { if (state.parentDir) post({ cmd: "listDir", dir: state.parentDir }); };
  document.getElementById("btnOpenA").onclick = () => post({ cmd: "openDialog", deck: 0 });
  document.getElementById("btnOpenB").onclick = () => post({ cmd: "openDialog", deck: 1 });
  document.getElementById("searchBox").oninput = () => renderFileTable();
  const fileSortSel = document.getElementById("fileSortSel");
  if (fileSortSel) {
    fileSortSel.onchange = (e) => { state.fileSort = e.target.value; renderFileTable(); saveSession(); };
  }

  // Prevent browser from navigating away when dragging external files anywhere
  window.addEventListener("dragover", (e) => e.preventDefault());
  window.addEventListener("drop", (e) => e.preventDefault());

  [0, 1].forEach((d) => {
    const panel = document.getElementById(`deckPanel${d}`);
    panel.addEventListener("dragover", (e) => {
      e.preventDefault(); e.stopPropagation();
      e.dataTransfer.dropEffect = (e.dataTransfer.types && e.dataTransfer.types.includes("Files")) ? "copy" : "move";
      panel.classList.add("drag-over");
    });
    panel.addEventListener("dragleave", () => panel.classList.remove("drag-over"));
    panel.addEventListener("drop", (e) => {
      e.preventDefault(); e.stopPropagation(); panel.classList.remove("drag-over");
      document.body.classList.remove("is-dragging");
      const p = e.dataTransfer.getData("text/plain");
      if (p) { post({ cmd: "load", deck: d, path: p }); return; }
      if (e.dataTransfer.files && e.dataTransfer.files.length > 0) {
        postFiles({ cmd: "externalDrop", target: "deck", deck: d }, e.dataTransfer.files);
      }
    });
  });

  // Allow dropping external files/folders from Desktop/Explorer into the File Organizer (left of Automix)
  const filePane = document.getElementById("file-pane");
  filePane.addEventListener("dragover", (e) => {
    if (e.dataTransfer.types && e.dataTransfer.types.includes("Files")) {
      e.preventDefault(); e.stopPropagation(); e.dataTransfer.dropEffect = "copy"; filePane.classList.add("drag-over");
    }
  });
  filePane.addEventListener("dragleave", () => filePane.classList.remove("drag-over"));
  filePane.addEventListener("drop", (e) => {
    filePane.classList.remove("drag-over");
    document.body.classList.remove("is-dragging");
    if (e.dataTransfer.files && e.dataTransfer.files.length > 0) {
      e.preventDefault(); e.stopPropagation();
      postFiles({ cmd: "externalDrop", target: "browser" }, e.dataTransfer.files);
    }
  });

  function renderFileTable() {
    const q = document.getElementById("searchBox").value.toLowerCase();
    const tb = document.getElementById("fileBody");
    tb.innerHTML = "";
    const dirs = state.items.filter((x) => x.isDir);
    const files = state.items.filter((x) => !x.isDir);
    // Merge any pinned external files dropped into the organizer
    const seenPaths = new Set(files.map((x) => x.path));
    const pinned = (state.pinnedFiles || []).filter((x) => !seenPaths.has(x.path));
    const allFiles = [...pinned, ...files];

    const sortMode = state.fileSort || "recent";
    allFiles.sort((a, b) => {
      if (sortMode === "name") return (a.title || a.name || "").localeCompare(b.title || b.name || "");
      if (sortMode === "size_desc") return (b.size || 0) - (a.size || 0);
      if (sortMode === "size_asc") return (a.size || 0) - (b.size || 0);
      return (b.mtime || 0) - (a.mtime || 0); // default: newest downloaded/added first!
    });

    const ordered = [...dirs, ...allFiles];
    let cnt = 0;
    for (const it of ordered) {
      if (!it.isDir && q && !((it.name || it.title || "").toLowerCase().includes(q))) continue;
      cnt++;
      const tr = document.createElement("tr");
      if (!it.isDir) {
        tr.draggable = true;
        tr.addEventListener("dragstart", (e) => {
          document.body.classList.add("is-dragging");
          e.dataTransfer.effectAllowed = "copyMove";
          e.dataTransfer.setData("text/plain", it.path);
          const ghost = document.createElement("div");
          ghost.className = "drag-ghost";
          ghost.textContent = `\u270A ${it.title}`;
          document.body.appendChild(ghost);
          e.dataTransfer.setDragImage(ghost, 14, 14);
          setTimeout(() => ghost.remove(), 0);
        });
        tr.addEventListener("dragend", () => document.body.classList.remove("is-dragging"));
      }
      tr.innerHTML = it.isDir
        ? `<td colspan="6" style="color:#f5c542;font-weight:600">&#128193; ${it.name}</td>`
        : `<td>${it.isVideo ? "&#127916; " : "&#9835; "}${it.title}</td>
           <td style="color:#7e889a;font-size:10.5px">${fmtSize(it.size)}</td>
           <td style="color:#8b94a3">${it.duration ? fmtTime(it.duration) : ""}</td>
           <td>${it.bpm ? it.bpm.toFixed(1) : ""}</td>
           <td style="color:#48d0ff">${it.key || ""}</td>
           <td><button class="ld-a">A</button><button class="ld-b">B</button><button class="ld-q" title="Add to Automix Queue">+</button></td>`;
      if (it.isDir) {
        tr.ondblclick = () => post({ cmd: "listDir", dir: it.path });
      } else {
        tr.onclick = () => {
          tb.querySelectorAll("tr").forEach((r) => r.classList.remove("selected"));
          tr.classList.add("selected");
          showInfo(it);
        };
        tr.ondblclick = () => post({ cmd: "load", deck: state.decks[0].playing && !state.decks[1].playing ? 1 : 0, path: it.path });
        tr.querySelector(".ld-a").onclick = (ev) => { ev.stopPropagation(); post({ cmd: "load", deck: 0, path: it.path }); };
        tr.querySelector(".ld-b").onclick = (ev) => { ev.stopPropagation(); post({ cmd: "load", deck: 1, path: it.path }); };
        tr.querySelector(".ld-q").onclick = (ev) => { ev.stopPropagation(); addToAutomix(it.path, it.title); };
      }
      tb.appendChild(tr);
    }
    document.getElementById("fileCnt").textContent = `${cnt} items`;
  }

  function showInfo(it) {
    state.selectedItem = it;
    document.getElementById("infoTitle").textContent = it.title;
    document.getElementById("infoMeta").innerHTML = `Format: ${it.ext}<br>BPM: ${it.bpm ? it.bpm.toFixed(1) : "---"} &nbsp;|&nbsp; Key: ${it.key || "---"}<br>Plays: ${it.plays || 0}`;
    const st = document.getElementById("infoStars");
    st.innerHTML = "";
    for (let i = 1; i <= 5; i++) {
      const sp = document.createElement("span");
      sp.textContent = "★";
      if (i <= (it.rating || 0)) sp.className = "on";
      sp.onclick = () => { it.rating = i; post({ cmd: "setRating", path: it.path, rating: i }); showInfo(it); };
      st.appendChild(sp);
    }
    document.getElementById("infoActions").style.display = "flex";
    document.getElementById("infoLoadA").onclick = () => post({ cmd: "load", deck: 0, path: it.path });
    document.getElementById("infoLoadB").onclick = () => post({ cmd: "load", deck: 1, path: it.path });
  }

  function setDeckFader(d, val) {
    const v = Math.max(0, Math.min(1, val));
    const cap = document.getElementById(`fadCap${d}`);
    if (cap) cap.style.top = `${(1 - v) * 84 + 8}%`;
    post({ cmd: "fader", deck: d, val: v });
  }

  // ---- Single-Deck Left (Deck A) Automix with Smooth Fade Out/In ----
  function addToAutomix(path, title) {
    const cleanTitle = title || path.split(/[\\/]/).pop().replace(/\.[^.]+$/, "");
    state.automixQueue.push({ path, title: cleanTitle });
    if (state.svTab !== "automix") {
      state.svTab = "automix";
      document.querySelectorAll(".svt").forEach((x) => x.classList.toggle("active", x.dataset.sv === "automix"));
    }
    renderSideview();
    saveSession();
  }

  function popNextAutomix() {
    if (!state.automixQueue.length) return null;
    const next = state.automixQueue.shift();
    if (state.automixLoop) state.automixQueue.push(next);
    renderSideview();
    saveSession();
    return next;
  }

  function loadNextIntoDeck(d, playWhenReady) {
    if (state.automixLoading[d]) return false;
    const q = popNextAutomix();
    if (!q) return false;
    state.automixLoading[d] = true;
    state.automixPendingPlay[d] = !!playWhenReady;
    post({ cmd: "load", deck: d, path: q.path });
    return true;
  }

  function startAutomix() {
    state.automix = true;
    state.automixPhase = "idle";
    state.automixFading = false;
    // Always run Automix on the LEFT deck (Deck A), leaving Deck B free!
    setXf(0);
    setDeckFader(0, 1.0);
    const dk0 = state.decks[0];
    if (dk0.playing) {
      renderSideview();
      return;
    }
    if (dk0.path && dk0.dur > 0 && dk0.pos < dk0.dur - 1) {
      post({ cmd: "play", deck: 0 });
    } else {
      loadNextIntoDeck(0, true);
    }
    renderSideview();
  }

  function canSmartSync() { return false; }

  function triggerMixNow() {
    if (!state.decks[0].playing) {
      startAutomix();
      return;
    }
    if (!state.automixQueue.length) return;
    setXf(0);
    if (state.automixFadeOn && state.automixFadeSec > 0) {
      state.automixPhase = "fadeout";
      state.automixFading = true;
      state.automixStartMs = performance.now();
    } else {
      state.automixPhase = "idle";
      state.automixFading = false;
      post({ cmd: "pause", deck: 0 });
      setDeckFader(0, 1.0);
      loadNextIntoDeck(0, true);
    }
  }

  function stepAutomix() {
    const stEl = document.getElementById("amxStatus");
    if (state.automixPhase === "fadeout") {
      const dur = Math.max(0.5, state.automixFadeSec);
      const elapsed = (performance.now() - state.automixStartMs) / 1000;
      const t = Math.max(0, Math.min(1, elapsed / dur));
      setDeckFader(0, 1 - t);
      if (stEl) stEl.textContent = `Fundiendo salida Deck A (${elapsed.toFixed(1)}s / ${dur}s)`;
      if (t >= 1) {
        post({ cmd: "pause", deck: 0 });
        setDeckFader(0, 0);
        if (state.automixQueue.length) {
          state.automixPhase = "waiting_load";
          loadNextIntoDeck(0, true);
        } else {
          state.automixPhase = "idle";
          state.automixFading = false;
          setDeckFader(0, 1.0);
        }
      }
      return;
    }

    if (state.automixPhase === "waiting_load") {
      if (stEl) stEl.textContent = "Cargando siguiente en Deck A...";
      return;
    }

    if (state.automixPhase === "fadein") {
      const dur = Math.max(0.5, Math.min(state.automixFadeSec, 3));
      const elapsed = (performance.now() - state.automixStartMs) / 1000;
      const t = Math.max(0, Math.min(1, elapsed / dur));
      setDeckFader(0, t);
      if (stEl) stEl.textContent = `Fundiendo entrada Deck A (${elapsed.toFixed(1)}s / ${dur}s)`;
      if (t >= 1) {
        setDeckFader(0, 1.0);
        state.automixPhase = "idle";
        state.automixFading = false;
      }
      return;
    }

    if (!state.automix) return;
    const dkA = state.decks[0];
    const rem = Math.max(0, dkA.dur - dkA.pos);
    const leadSec = state.automixFadeOn ? state.automixFadeSec : 0;

    if (stEl && dkA.playing) {
      const nextName = state.automixQueue[0] ? state.automixQueue[0].title : "Fin de lista";
      stEl.textContent = `Deck A -> ${nextName} (${fmtTime(Math.max(0, rem - leadSec))})`;
    }
    if (dkA.playing && dkA.dur > 2 && rem <= leadSec + 0.35 && state.automixQueue.length) {
      triggerMixNow();
    } else if (!dkA.playing && !state.automixLoading[0] && dkA.dur > 2 && rem <= 0.6 && state.automixQueue.length) {
      setDeckFader(0, 1.0);
      loadNextIntoDeck(0, true);
    }
  }

  // ---- Resizable Browser Panes (persisted in localStorage) ----
  const savedWidths = (() => { try { return JSON.parse(localStorage.getItem("fdj_pane_widths") || "{}"); } catch { return {}; } })();
  for (const [id, w] of Object.entries(savedWidths)) {
    const el = document.getElementById(id);
    if (el && w >= 120 && w <= 620) el.style.width = `${w}px`;
  }
  document.querySelectorAll(".pane-splitter").forEach((sp) => {
    sp.addEventListener("mousedown", (e) => {
      e.preventDefault();
      sp.classList.add("dragging");
      const targetId = sp.dataset.left || sp.dataset.right;
      const dir = sp.dataset.dir;
      const el = document.getElementById(targetId);
      const startX = e.clientX, startW = el.getBoundingClientRect().width;
      const onMove = (ev) => {
        const dx = ev.clientX - startX;
        const newW = Math.max(120, Math.min(580, dir === "left" ? startW + dx : startW - dx));
        el.style.width = `${Math.round(newW)}px`;
      };
      const onUp = () => {
        sp.classList.remove("dragging");
        savedWidths[targetId] = Math.round(el.getBoundingClientRect().width);
        try { localStorage.setItem("fdj_pane_widths", JSON.stringify(savedWidths)); } catch {}
        window.removeEventListener("mousemove", onMove);
        window.removeEventListener("mouseup", onUp);
      };
      window.addEventListener("mousemove", onMove);
      window.addEventListener("mouseup", onUp);
    });
  });

  // ---- Automix Bottom Transport Bar (Prev | Play/Pause | Stop | Next — instant pointerdown!) ----
  document.getElementById("amxPrev").onpointerdown = (e) => {
    if (e.button !== 0) return;
    const active = state.xf <= 0.5 ? 0 : 1;
    post({ cmd: "seek", deck: active, sec: 0 });
  };
  document.getElementById("amxPlay").onpointerdown = (e) => {
    if (e.button !== 0) return;
    const p0 = state.decks[0].playing, p1 = state.decks[1].playing;
    if (!p0 && !p1) {
      if (state.automixQueue.length || state.decks[0].path) startAutomix();
      else if (state.decks[1].path) post({ cmd: "play", deck: 1 });
    } else {
      const active = p0 && !p1 ? 0 : (p1 && !p0 ? 1 : (state.xf <= 0.5 ? 0 : 1));
      post({ cmd: "togglePlay", deck: active });
    }
  };
  document.getElementById("amxStop").onpointerdown = (e) => {
    if (e.button !== 0) return;
    state.automix = false;
    state.automixPhase = "idle";
    state.automixFading = false;
    setDeckFader(0, 1.0);
    post({ cmd: "pause", deck: 0 });
    post({ cmd: "pause", deck: 1 });
    renderSideview();
  };
  document.getElementById("amxNext").onpointerdown = (e) => { if (e.button === 0) triggerMixNow(); };

  // Allow Drag & Drop from Browser OR directly from Windows Explorer / Desktop into Automix!
  const svPane = document.getElementById("sideview-pane");
  svPane.addEventListener("dragover", (e) => {
    e.preventDefault(); e.stopPropagation();
    e.dataTransfer.dropEffect = (e.dataTransfer.types && e.dataTransfer.types.includes("Files")) ? "copy" : "move";
    svPane.classList.add("drag-over");
  });
  svPane.addEventListener("dragleave", () => svPane.classList.remove("drag-over"));
  svPane.addEventListener("drop", (e) => {
    e.preventDefault(); e.stopPropagation(); svPane.classList.remove("drag-over");
    document.body.classList.remove("is-dragging");
    const p = e.dataTransfer.getData("text/plain");
    if (p) { addToAutomix(p); return; }
    if (e.dataTransfer.files && e.dataTransfer.files.length > 0) {
      postFiles({ cmd: "externalDrop", target: "automix" }, e.dataTransfer.files);
    }
  });

  // SideView Tabs
  document.querySelectorAll(".svt").forEach((b) => {
    b.classList.toggle("active", b.dataset.sv === state.svTab);
    b.onclick = () => {
      document.querySelectorAll(".svt").forEach((x) => x.classList.remove("active"));
      b.classList.add("active"); state.svTab = b.dataset.sv; renderSideview(); saveSession();
    };
  });
  function renderSideview() {
    const body = document.getElementById("sideviewBody");
    if (state.svTab === "sampler") {
      body.innerHTML = `<div class="smp-grid">${state.samplerPads.map((n, i) => `<button class="hw-btn" data-smp="${i}">${n}</button>`).join("")}</div>`;
      body.querySelectorAll("[data-smp]").forEach((b) => b.onclick = () => post({ cmd: "sampler", pad: parseInt(b.dataset.smp, 10) }));
    } else if (state.svTab === "automix") {
      const qHtml = state.automixQueue.length
        ? `<div class="amx-list">${state.automixQueue.map((it, i) => `
            <div class="amx-item">
              <span class="amx-num">${i + 1}.</span>
              <span class="amx-name" title="${it.title}">${it.title}</span>
              <button data-amx-up="${i}" title="Move Up">&uarr;</button>
              <button data-amx-dn="${i}" title="Move Down">&darr;</button>
              <button data-amx-rm="${i}" title="Remove">&times;</button>
            </div>`).join("")}</div>`
        : `<div class="sv-empty" style="height:110px"><div>Drag songs here or click <strong>+</strong><br>to build your Automix playlist</div></div>`;
      body.innerHTML = `
        <div class="amx-ctrl">
          <div class="amx-row">
            <button class="hw-btn ${state.automix ? "active-cyan" : ""}" style="flex:1" id="amxBtn">${state.automix ? "AUTOMIX: ON" : "START AUTOMIX"}</button>
            <button class="hw-btn sm" id="amxNowBtn" title="Crossfade to next song now">MIX NOW</button>
          </div>
          <div class="amx-row">
            <button class="hw-btn sm ${state.automixFadeOn ? "active-cyan" : ""}" id="amxFadeOnBtn" title="Fundir salida y entrada en Deck A">FUNDIR</button>
            <select id="amxFadeSel" class="dark-sel" style="flex:1" title="Segundos de fundido en Deck A">
              <option value="1" ${state.automixFadeSec==1?"selected":""}>1 seg</option>
              <option value="2" ${state.automixFadeSec==2?"selected":""}>2 seg</option>
              <option value="3" ${state.automixFadeSec==3?"selected":""}>3 seg</option>
              <option value="4" ${state.automixFadeSec==4?"selected":""}>4 seg</option>
              <option value="6" ${state.automixFadeSec==6?"selected":""}>6 seg</option>
              <option value="8" ${state.automixFadeSec==8?"selected":""}>8 seg</option>
            </select>
            <button class="hw-btn sm ${state.automixLoop ? "active-amber" : ""}" id="amxLoopBtn" title="Repeat playlist">LOOP</button>
            <button class="hw-btn sm" id="amxClrBtn" title="Clear list">CLR</button>
          </div>
          <div class="amx-status" id="amxStatus">${state.automix ? "Automix Deck A activo..." : `Cola Deck A: ${state.automixQueue.length} pistas`}</div>
        </div>
        ${qHtml}`;
      document.getElementById("amxBtn").onclick = () => {
        if (state.automix) { state.automix = false; state.automixPhase = "idle"; state.automixFading = false; setDeckFader(0, 1.0); renderSideview(); }
        else startAutomix();
      };
      document.getElementById("amxNowBtn").onclick = () => triggerMixNow();
      document.getElementById("amxFadeOnBtn").onclick = () => { state.automixFadeOn = !state.automixFadeOn; renderSideview(); saveSession(); };
      document.getElementById("amxFadeSel").onchange = (e) => { state.automixFadeSec = parseInt(e.target.value, 10); saveSession(); };
      document.getElementById("amxLoopBtn").onclick = () => { state.automixLoop = !state.automixLoop; renderSideview(); saveSession(); };
      document.getElementById("amxClrBtn").onclick = () => { state.automixQueue = []; renderSideview(); saveSession(); };
      body.querySelectorAll("[data-amx-up]").forEach((b) => b.onclick = () => {
        const i = parseInt(b.dataset.amxUp, 10);
        if (i > 0) { [state.automixQueue[i-1], state.automixQueue[i]] = [state.automixQueue[i], state.automixQueue[i-1]]; renderSideview(); saveSession(); }
      });
      body.querySelectorAll("[data-amx-dn]").forEach((b) => b.onclick = () => {
        const i = parseInt(b.dataset.amxDn, 10);
        if (i < state.automixQueue.length - 1) { [state.automixQueue[i+1], state.automixQueue[i]] = [state.automixQueue[i], state.automixQueue[i+1]]; renderSideview(); saveSession(); }
      });
      body.querySelectorAll("[data-amx-rm]").forEach((b) => b.onclick = () => {
        state.automixQueue.splice(parseInt(b.dataset.amxRm, 10), 1); renderSideview(); saveSession();
      });
    } else if (state.svTab === "images") {
      const noneSv = `<div class="sv-img-card ${!activeImgId && lyricsState.mode === "image" ? "live" : ""}" id="svNoneImg" title="Sin Imagen (Negro)">
          <div class="none-icon-box">${NONE_ICON_SVG}</div>
          <div class="sv-iname">Sin Imagen</div>
        </div>`;
      const gridHtml = `<div class="sv-img-grid">${noneSv}${imagesDb.map((it) => `
            <div class="sv-img-card ${it.id === activeImgId && lyricsState.mode === "image" ? "live" : ""}" data-svimg="${it.id}" title="${it.name}">
              <img src="${state.mediaBase}/media?p=${encodeURIComponent(it.path)}" alt="">
              <div class="sv-iname">${it.name}</div>
            </div>`).join("")}</div>`;
      body.innerHTML = `
        <div class="amx-row" style="margin-bottom:6px">
          <button class="hw-btn sm cyan-btn" style="flex:1" id="svAddImg">+ Cargar Im&aacute;genes</button>
          <button class="hw-btn sm" id="svOpenImgStudio">Galer&iacute;a</button>
        </div>
        ${gridHtml}`;
      document.getElementById("svAddImg").onclick = () => post({ cmd: "pickImages" });
      document.getElementById("svOpenImgStudio").onclick = () => openImagesStudio();
      document.getElementById("svNoneImg").onclick = () => {
        activeImgId = null; lyricsState.imgPath = ""; lyricsState.mode = "image";
        pushLyricsState(); renderImagesGallery(); renderSideview();
      };
      body.querySelectorAll("[data-svimg]").forEach((el) => {
        el.onclick = () => {
          const item = imagesDb.find((x) => x.id === el.dataset.svimg);
          if (item) showImageOnTv(item);
        };
      });
    } else {
      body.innerHTML = `<div class="sv-empty"><svg viewBox="0 0 24 24" width="38" height="38" fill="#464d59"><path d="M10 4H4c-1.1 0-2 .9-2 2v12c0 1.1.9 2 2 2h16c1.1 0 2-.9 2-2V8c0-1.1-.9-2-2-2h-8l-2-2z"/></svg><div>DRAG SONGS HERE FOR AUTOMIX<br>OR CLICK <strong>+</strong> ON ANY TRACK</div></div>`;
    }
  }
  renderSideview();

  // ---- Native C++20 Messages ----
  if (window.chrome && window.chrome.webview) {
    window.chrome.webview.addEventListener("message", (ev) => {
      const m = ev.data;
      if (m.type === "init") {
        state.mediaBase = m.mediaBase;
        state.samplerPads = m.samplerPads || [];
        document.getElementById("audioBadge").textContent = "AUDIO: 48.0kHz";
        document.getElementById("modalAudioStatus").textContent = m.audioStatus;
        const sel = document.getElementById("audioDevSel");
        sel.innerHTML = m.audioDevices.map((n, i) => `<option value="${i}">${n}</option>`).join("");
        const msel = document.getElementById("monitorSel");
        msel.innerHTML = (m.monitors || ["Auto (HDMI / 2nd Monitor)"]).map((n, i) => `<option value="${i}">${n}</option>`).join("");
        imagesDb = m.images || [];
        bgCollections = m.bgCollections || [];
        biblesDir = m.biblesDir || "";
        if (bgCollections.length && !activeBgColId) activeBgColId = bgCollections[0].id;
        renderImagesGallery(); renderBgCollections(); renderBgBinGrid(); pushLyricsState();
        if (m.songsFile) {
          fetch(`${state.mediaBase}/media?p=${encodeURIComponent(m.songsFile)}`)
            .then((r) => r.json())
            .then((arr) => {
              songsDb = Array.isArray(arr) ? arr : [];
              if (songsDb.length && !activeSongId) activeSongId = songsDb[0].id;
              renderArtistFolders(); renderSongList(); renderSlides();
            }).catch(() => {});
        }
        const ft = document.getElementById("folderTree");
        ft.innerHTML = `<div class="ft-sec">Library</div>
          <div class="ft-item" data-dir="${m.folders.downloads}">&#11015; Descargas</div>
          <div class="ft-item" data-dir="${m.folders.videos}">&#127916; Videos</div>
          <div class="ft-item" data-dir="${m.folders.music}">&#9835; Music Library</div>
          <div class="ft-item" data-dir="${m.folders.desktop}">&#128421; Desktop</div>
          <div class="ft-item" data-dir="${m.folders.tests}">&#9889; Test WAVs</div>
          <div class="ft-sec">Drives</div>` +
          m.drives.map((dr) => `<div class="ft-item" data-dir="${dr}">&#128191; Local Disk (${dr})</div>`).join("");
        ft.querySelectorAll(".ft-item").forEach((el) => {
          el.onclick = () => {
            ft.querySelectorAll(".ft-item").forEach((x) => x.classList.remove("active"));
            el.classList.add("active");
            post({ cmd: "listDir", dir: el.dataset.dir });
          };
        });
        // Restore last session (Automix queue, File Organizer sort/pinned files, Skin, Layout, Decks)
        const sess = m.session || {};
        if (sess.fileSort) { state.fileSort = sess.fileSort; if (fileSortSel) fileSortSel.value = sess.fileSort; }
        if (Array.isArray(sess.pinnedFiles)) state.pinnedFiles = sess.pinnedFiles;
        if (Array.isArray(sess.automixQueue)) state.automixQueue = sess.automixQueue;
        if (sess.automixFadeOn !== undefined) state.automixFadeOn = !!sess.automixFadeOn;
        if (sess.automixFadeSec) state.automixFadeSec = sess.automixFadeSec;
        if (sess.automixLoop !== undefined) state.automixLoop = !!sess.automixLoop;
        if (sess.svTab) {
          state.svTab = sess.svTab;
          document.querySelectorAll(".svt").forEach((x) => x.classList.toggle("active", x.dataset.sv === state.svTab));
        }
        if (sess.skin) applySkin(sess.skin);
        if (sess.layout) applyLayout(sess.layout);
        applyZoom(sess.uiZoom || "auto");
        renderSideview();
        if (sess.deck0) post({ cmd: "load", deck: 0, path: sess.deck0 });
        if (sess.deck1) post({ cmd: "load", deck: 1, path: sess.deck1 });
        sessionRestored = true;
      } else if (m.type === "externalFilesDropped") {
        const items = m.items || [];
        if (m.target === "browser") {
          const now = Math.floor(Date.now() / 1000);
          for (const it of items) {
            if (!state.pinnedFiles.some((x) => x.path === it.path)) {
              state.pinnedFiles.unshift({ name: it.title, title: it.title, path: it.path, ext: it.path.split(".").pop(), isDir: false, isVideo: /\.(mp4|mov|m4v|wmv|mkv|webm)$/i.test(it.path), mtime: now, size: 0 });
            }
          }
          renderFileTable();
          saveSession();
        } else {
          for (const it of items) addToAutomix(it.path, it.title);
        }
      } else if (m.type === "dirListing") {
        state.currentDir = m.dir; state.parentDir = m.parent; state.items = m.items;
        renderFileTable();
        saveSession();
      } else if (m.type === "deckLoading") {
        document.getElementById(`title${m.deck}`).textContent = `Loading ${m.name}...`;
      } else if (m.type === "deckLoaded") {
        const dk = state.decks[m.deck];
        dk.title = m.title; dk.path = m.path; dk.isVideo = m.isVideo;
        dk.bpm = m.bpm; dk.firstBeat = m.firstBeat; dk.dur = m.duration;
        dk.waveform = m.waveform || []; dk.wfRms = m.wfRms || []; dk.wfHigh = m.wfHigh || [];
        document.getElementById(`title${m.deck}`).textContent = m.title;
        document.getElementById(`bpm${m.deck}`).textContent = m.bpm > 0 ? m.bpm.toFixed(2) : "--.--";
        document.getElementById(`jogBpm${m.deck}`).textContent = m.bpm > 0 ? m.bpm.toFixed(2) : "--.--";
        loadVideoMedia(m.deck, m.path, m.isVideo);
        saveSession();
        state.automixLoading[m.deck] = false;
        if (state.automixPendingPlay[m.deck]) {
          state.automixPendingPlay[m.deck] = false;
          post({ cmd: "rate", deck: m.deck, val: 1.0 });
          if (m.deck === 0 && state.automixPhase === "waiting_load" && state.automixFadeOn && state.automixFadeSec > 0) {
            setDeckFader(0, 0);
            post({ cmd: "play", deck: 0 });
            state.automixPhase = "fadein";
            state.automixStartMs = performance.now();
          } else {
            setDeckFader(m.deck, 1.0);
            post({ cmd: "play", deck: m.deck });
            state.automixPhase = "idle";
            state.automixFading = false;
          }
        }
      } else if (m.type === "videoOutState") {
        hdmiOpen = !!m.open;
        for (const id of ["btnHdmiOut", "lsHdmiBtn", "imgHdmiBtn", "bibHdmiBtn"]) {
          const b = document.getElementById(id);
          if (b) { b.classList.toggle("active-cyan", hdmiOpen); b.textContent = hdmiOpen ? "HDMI ON" : (id === "btnHdmiOut" ? "HDMI" : "HDMI TV"); }
        }
      } else if (m.type === "songsImported") {
        let added = 0;
        for (const f of (m.files || [])) {
          const ext = (f.ext || "").toLowerCase();
          if (ext === ".json") {
            try {
              const parsed = JSON.parse(f.content);
              const list = Array.isArray(parsed) ? parsed : [parsed];
              for (const it of list) {
                if (!it || !it.title) continue;
                songsDb.unshift({
                  id: it.id || `imp_${Date.now()}_${added}`,
                  title: String(it.title).trim(),
                  artist: String(it.artist || "Importadas").trim(),
                  raw: String(it.raw || it.lyrics || "")
                });
                added++;
              }
            } catch {}
          } else {
            let artist = activeArtist !== "__ALL__" ? activeArtist : "Importadas";
            let title = f.name || "Sin Título";
            if (title.includes(" - ")) {
              const parts = title.split(" - ");
              artist = parts[0].trim() || artist;
              title = parts.slice(1).join(" - ").trim() || title;
            }
            let raw = (f.content || "").replace(/\r\n/g, "\n");
            if (ext === ".lrc") {
              raw = raw.replace(/\[\d{1,2}:\d{2}(?:\.\d{1,3})?\]/g, "").replace(/\[(?:ti|ar|al|by|offset):[^\]]*\]/gi, "").trim();
            }
            if (!/^\[.+\]/m.test(raw)) raw = autoFormatLyrics(raw);
            songsDb.unshift({ id: `imp_${Date.now()}_${added}`, title, artist, raw });
            added++;
          }
        }
        if (added > 0) {
          activeSongId = songsDb[0].id;
          for (let k = 0; k < added; k++) post({ cmd: "upsertSong", song: songsDb[k] });
          renderArtistFolders(); renderSongList(); renderSlides();
        }
      } else if (m.type === "imagesPicked") {
        const added = (m.items || []).map((it, i) => ({ id: `img_${Date.now()}_${i}`, name: it.name, path: it.path }));
        imagesDb.push(...added);
        post({ cmd: "saveImages", images: imagesDb });
        renderImagesGallery();
        if (state.svTab === "images") renderSideview();
      } else if (m.type === "bgMediaPicked") {
        const col = getActiveBgCol();
        if (col) {
          col.items = col.items || [];
          const added = (m.items || []).map((it, i) => ({ id: `bgm_${Date.now()}_${i}`, name: it.name, path: it.path, kind: it.kind || "image" }));
          col.items.push(...added);
          post({ cmd: "saveBgCollections", collections: bgCollections });
          renderBgCollections(); renderBgBinGrid();
        }
      } else if (m.type === "bgPicked") {
        lyricsState.bgType = m.kind;
        lyricsState.bgMedia = m.path;
        document.getElementById("bgMediaLabel").textContent = `${m.kind === "video" ? "Video" : "Imagen"}: ${m.path.split(/[\\/]/).pop()}`;
        pushLyricsState();
      } else if (m.type === "updateInfo") {
        if (m.available && m.url) {
          latestUpdateUrl = m.url;
          if (updLbl) updLbl.textContent = `¡Nueva versión ${m.latest} disponible! (actual v${m.current})`;
          btnInstallUpd.classList.remove("hidden");
          btnUpdPill.classList.remove("hidden");
          btnUpdPill.textContent = `\u21BB ACTUALIZAR ${m.latest}`;
        } else if (m.ok) {
          if (updLbl) updLbl.textContent = `Actualizado (v${m.current} — última versión en GitHub)`;
        } else {
          if (updLbl) updLbl.textContent = `No se pudo comprobar (${m.error || "sin conexión"})`;
        }
      } else if (m.type === "b2Manifest") {
        if (window.FreedomCloud && window.FreedomCloud.onCloudBgCollections && Array.isArray(m.collections)) {
          window.FreedomCloud.onCloudBgCollections(m.collections);
        }
      } else if (m.type === "updateProgress") {
        if (updLbl) updLbl.textContent = m.status || `Descargando ${m.pct}%...`;
      } else if (m.type === "audioStatus") {
        document.getElementById("modalAudioStatus").textContent = m.text;
      } else if (m.type === "tick") {
        for (let d = 0; d < 2; d++) {
          const s = m.decks[d], dk = state.decks[d];
          dk.pos = s.pos; dk.dur = s.dur; dk.playing = s.playing; dk.rate = s.rate; dk.vu = s.vu;
          dk.loop = s.loop; dk.keyLock = s.keyLock; dk.slip = s.slip;

          document.getElementById(`rem${d}`).textContent = fmtTime(Math.max(0, s.dur - s.pos));
          if (s.bpm > 0) {
            document.getElementById(`bpm${d}`).textContent = s.bpm.toFixed(2);
            document.getElementById(`jogBpm${d}`).textContent = s.bpm.toFixed(2);
          }
          // Spin metallic vinyl platter smoothly at 33.3 RPM (or update Digital HUD in DIGITAL skin!)
          const deg = (s.pos * (33.333 / 60) * 360) % 360;
          document.getElementById(`vinyl${d}`).style.transform = `rotate(${deg}deg)`;
          document.getElementById(`jogLbl${d}`).style.transform = `rotate(${-deg}deg)`;
          jogVids[d].style.transform = `rotate(${-deg}deg)`;

          if (document.body.dataset.skin === "digital") {
            const dhSt = document.getElementById(`dhState${d}`);
            if (dhSt) { dhSt.textContent = s.playing ? "ON AIR" : (s.dur > 0 ? "READY" : "STANDBY"); dhSt.classList.toggle("playing", s.playing); }
            const elapStr = fmtTime(s.pos);
            const remStr = "-" + fmtTime(Math.max(0, s.dur - s.pos));
            document.getElementById(`dhBigTime${d}`).textContent = dhCountdown[d] ? remStr : elapStr;
            document.getElementById(`dhAltTime${d}`).textContent = dhCountdown[d] ? elapStr : remStr;
            document.getElementById(`dhBpm${d}`).textContent = s.bpm > 0 ? s.bpm.toFixed(2) : "--.--";
            const pct = ((s.rate - 1) * 100);
            document.getElementById(`dhPitch${d}`).textContent = `${pct >= 0 ? "+" : ""}${pct.toFixed(1)}%`;
            document.getElementById(`dhProgFill${d}`).style.width = `${s.dur > 0 ? Math.min(100, (s.pos / s.dur) * 100) : 0}%`;
            document.getElementById(`dhLoop${d}`).classList.toggle("on", s.loop);
            document.getElementById(`dhKey${d}`).classList.toggle("on", s.keyLock);
            document.getElementById(`dhSlip${d}`).classList.toggle("on", s.slip);
            const bars = document.querySelectorAll(`#dhBars${d} i`);
            const tNow = performance.now() * 0.008;
            bars.forEach((bar, bi) => {
              const h = s.playing ? Math.max(12, Math.min(100, (s.vu * 95) * (0.55 + 0.45 * Math.abs(Math.sin(tNow + bi * 0.65 + d * 2))))) : 10;
              bar.style.height = `${h}%`;
            });
          }

          document.getElementById(`playBtn${d}`).classList.toggle(d === 0 ? "active-cyan" : "active-red", s.playing);
          document.getElementById(`klBtn${d}`).classList.toggle("active-cyan", s.keyLock);
          document.getElementById(`slipBtn${d}`).classList.toggle("active-cyan", s.slip);
          document.getElementById(`loopVal${d}`).classList.toggle("active-amber", s.loop);

          const pads = document.querySelectorAll(`#pads${d} .hw-pad`);
          s.hotCues.forEach((has, i) => { if (dk.padMode === 0 && pads[i]) pads[i].classList.toggle("lit", has); });

          // Beat keeper 4-beat pills
          const bkDots = document.querySelectorAll(`#bk${d} .bk-dot`);
          const bIdx = (s.playing && dk.bpm > 0) ? (Math.floor((s.pos - dk.firstBeat) * dk.bpm / 60) & 3) : -1;
          bkDots.forEach((dot, i) => dot.classList.toggle("lit", i === bIdx));
        }

        paintVu("vuA0", m.decks[0].vu); paintVu("vuA1", m.decks[0].vu * 0.92);
        paintVu("vuB0", m.decks[1].vu); paintVu("vuB1", m.decks[1].vu * 0.92);
        paintVu("vuM0", m.masterVu);    paintVu("vuM1", m.masterVu * 0.96);

        document.getElementById("btnSandbox").classList.toggle("active", m.sandbox);
        const recBtn = document.getElementById("btnRec");
        recBtn.classList.toggle("rec-on", m.rec);
        recBtn.textContent = m.rec ? `REC ${fmtTime(m.recSec)}` : "REC";

        const anyPlay = m.decks[0].playing || m.decks[1].playing;
        const amxPlayBtn = document.getElementById("amxPlay");
        if (amxPlayBtn) {
          amxPlayBtn.innerHTML = anyPlay ? "&#10074;&#10074;" : "&#9654;";
          amxPlayBtn.classList.toggle("active-cyan", anyPlay);
        }

        syncVideos();
        stepAutomix();
        drawRhythmWave();
        drawOverview(0); drawOverview(1);
      }
    });
  }

  // Smart Responsive UI Zoom for Laptops & Monitors (AUTO / 100% / 90% / 85% / 80% / 75%)
  const zoomSel = document.getElementById("zoomSel");
  function computeAutoZoom() {
    const w = window.innerWidth, h = window.innerHeight;
    if (w >= 1780 && h >= 960) return 1.0;
    if (w >= 1420 && h >= 800) return 0.84;
    if (w >= 1220 && h >= 680) return 0.76;
    return 0.70;
  }
  function applyZoom(val) {
    state.uiZoom = val || "auto";
    if (zoomSel) zoomSel.value = state.uiZoom;
    const z = state.uiZoom === "auto" ? computeAutoZoom() : Math.max(0.65, Math.min(1.15, parseFloat(state.uiZoom) || 1));
    document.documentElement.style.setProperty("--ui-zoom", String(z));
    try { localStorage.setItem("fdj_zoom", state.uiZoom); } catch {}
    saveSession();
  }
  if (zoomSel) {
    zoomSel.onchange = (e) => applyZoom(e.target.value);
    applyZoom(localStorage.getItem("fdj_zoom") || "auto");
  }
  window.addEventListener("resize", () => {
    if (state.uiZoom === "auto") {
      document.documentElement.style.setProperty("--ui-zoom", String(computeAutoZoom()));
    }
  });

  // Live Layout Switcher (PRO DECK, STARTER, ESSENTIALS, PERFORMANCE)
  const layoutSel = document.getElementById("layoutSel");
  function applyLayout(ly) {
    const valid = ["pro", "starter", "essentials", "perf"].includes(ly) ? ly : "pro";
    document.body.dataset.layout = valid;
    if (layoutSel) layoutSel.value = valid;
    try { localStorage.setItem("fdj_layout", valid); } catch {}
    saveSession();
  }
  if (layoutSel) {
    layoutSel.onchange = (e) => applyLayout(e.target.value);
    applyLayout(localStorage.getItem("fdj_layout") || "pro");
  }

  // Live Winamp-style Skin Switcher (Dark, Light, Metal, Militar, Digital)
  const skinSel = document.getElementById("skinSel");
  function applySkin(sk) {
    const valid = ["dark", "light", "metal", "militar", "digital", "vintage", "modern", "space"].includes(sk) ? sk : "dark";
    document.body.dataset.skin = valid;
    if (skinSel) skinSel.value = valid;
    try { localStorage.setItem("fdj_skin", valid); } catch {}
    saveSession();
  }
  if (skinSel) {
    skinSel.onchange = (e) => applySkin(e.target.value);
    applySkin(localStorage.getItem("fdj_skin") || "dark");
  }
  // Click Digital HUD big time to toggle Elapsed <-> Countdown, and progress bar to seek!
  const dhCountdown = [false, false];
  [0, 1].forEach((d) => {
    const bigT = document.getElementById(`dhBigTime${d}`);
    const modeL = document.getElementById(`dhModeLbl${d}`);
    const toggleTimeMode = () => {
      dhCountdown[d] = !dhCountdown[d];
      if (modeL) modeL.textContent = dhCountdown[d] ? "RESTANTE" : "RECORRIDO";
    };
    if (bigT) bigT.onclick = toggleTimeMode;
    if (modeL && modeL.parentElement) modeL.parentElement.onclick = toggleTimeMode;
    const prog = document.getElementById(`dhProg${d}`);
    if (prog) {
      prog.onclick = (e) => {
        if (state.decks[d].dur <= 0) return;
        const r = prog.getBoundingClientRect();
        const t = Math.max(0, Math.min(1, (e.clientX - r.left) / r.width));
        post({ cmd: "seek", deck: d, sec: t * state.decks[d].dur });
      };
    }
  });

  // System clock + keyboard shortcuts
  setInterval(() => { document.getElementById("sysClock").textContent = new Date().toTimeString().slice(0, 8); }, 1000);
  window.addEventListener("keydown", (e) => {
    if (document.activeElement.tagName === "INPUT" || document.activeElement.tagName === "TEXTAREA") return;
    if (!bibStudio.classList.contains("hidden")) {
      if (e.key === "ArrowRight" || e.key === "ArrowDown") { e.preventDefault(); document.getElementById("bibNextVerse").click(); return; }
      if (e.key === "ArrowLeft" || e.key === "ArrowUp") { e.preventDefault(); document.getElementById("bibPrevVerse").click(); return; }
    }
    if (e.key === "1") post({ cmd: "togglePlay", deck: 0 });
    else if (e.key === "2") post({ cmd: "cue", deck: 0 });
    else if (e.key === "q" || e.key === "Q") post({ cmd: "sync", deck: 0 });
    else if (e.key === "7") post({ cmd: "togglePlay", deck: 1 });
    else if (e.key === "8") post({ cmd: "cue", deck: 1 });
    else if (e.key === "u" || e.key === "U") post({ cmd: "sync", deck: 1 });
    else if (e.key === "ArrowLeft") setXf(state.xf - 0.05);
    else if (e.key === "ArrowRight") setXf(state.xf + 0.05);
  });

  // Tell native C++20 host we're ready!
  post({ cmd: "ready" });
})();
