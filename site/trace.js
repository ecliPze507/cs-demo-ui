// KSCERATO's speed (u/s) and keys per tick, FURIA vs NaVi, Nuke, round 22, AK-47.
// Ticks -90 to +12 around his shot at demo tick 195303 of the HLTV demo, read with tools/reference.
// The panel shows "stopped 31 ms before" for this shot.
(function () {
  "use strict";

  const SPEED = [174.4,178.1,178.2,170.4,162.3,156.9,153.7,152.3,152.5,153.7,155.8,154.7,147.7,143.4,141.3,141.2,
    142.5,136.4,129.3,125.3,123.9,124.7,127.2,130.8,135.1,139.8,144.7,149.6,154.5,159.2,163.8,168.2,172.4,176.4,180.1,
    183.6,182.5,186.1,189.5,192.5,195.3,197.9,200.3,202.5,204.5,206.3,208.1,209.6,211.1,212.4,213.6,214.8,215.0,185.7,
    186.7,187.5,188.3,189.1,178.7,173.9,159.7,137.3,114.2,95.1,80.4,71.0,66.6,67.2,71.7,79.0,87.9,97.3,106.6,115.6,
    124.1,132.1,139.6,146.5,152.9,158.8,164.3,169.4,174.0,178.3,182.3,185.9,177.2,144.3,50.6,25.8,2.2,14.2,26.2,38.1,
    44.9,45.7,46.5,47.3,48.1,48.9,49.1,46.1,43.0];
  const BUTTONS = [512,528,528,16,16,16,16,16,16,16,16,1040,1040,1040,1040,1040,1040,1024,1024,1024,1024,1024,1024,
    1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,
    1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1024,1536,1536,512,512,512,512,512,512,512,512,512,
    512,512,512,512,512,512,512,512,512,512,512,512,512,512,512,512,1024,1024,1024,1024,1025,1025,1025,1025,1029,1029,
    1029,1029,1029,1029,1029,1029,1029];
  const FIRST = -90;
  const LAST = FIRST + SPEED.length - 1;
  const LIMIT = 73.1;            // 34% of the AK-47's 215
  const MAX_SPEED = 215;
  const RED_FRACTION = 0.95;     // kHudFullInaccuracyFraction
  const SLACK = 0.05;            // kHudThresholdSlack
  const LATE_STOP_TICKS = 32;    // kHudLateStopTicks: 0.5 s
  const TICK_MS = 15.625;

  const KEYS = [["W", 8], ["A", 512], ["S", 16], ["D", 1024]];

  // Layout in CSS pixels: the graph is drawn at its real width, so its text keeps its size on a phone.
  let W = 960;
  const H = 330, L = 34, R = 12;
  const TOP = 22, BASE = 198, SCALE_MAX = 230;
  const LANE_Y = 220, LANE_STEP = 17, LANE_H = 7;
  const AXIS_Y = 314;

  const NS = "http://www.w3.org/2000/svg";
  const root = document.querySelector("[data-trace]");
  if (!root) return;
  const svg = root.querySelector(".graph");
  const timingEl = root.querySelector(".timing");
  const iconEl = root.querySelector(".icon");
  const wordEl = root.querySelector(".word");
  const speedEl = root.querySelector(".speed");
  const verdictEl = root.querySelector(".verdict");
  const resetBtn = root.querySelector(".reset");

  const x = (tick) => L + ((tick - FIRST) / (LAST - FIRST)) * (W - L - R);
  const y = (speed) => BASE - (speed / SCALE_MAX) * (BASE - TOP);
  const speedAt = (tick) => SPEED[tick - FIRST];
  const el = (name, attrs, parent) => {
    const node = document.createElementNS(NS, name);
    for (const k in attrs) node.setAttribute(k, attrs[k]);
    (parent || svg).appendChild(node);
    return node;
  };
  const isAccurate = (tick) => speedAt(tick) < LIMIT - SLACK;

  // The panel's rule (hud_shots.cpp): accurate on the ground under the limit; the timing is whole ticks since the
  // accurate stretch began, or until it begins, up to 0.5 s.
  function judge(tick) {
    if (isAccurate(tick)) {
      let start = tick;
      while (start - 1 >= FIRST && isAccurate(start - 1)) start--;
      return { accurate: true, ticks: tick - start, from: start, to: tick };
    }
    for (let t = tick + 1; t <= LAST; t++) {
      if (t - tick > LATE_STOP_TICKS) break;
      if (isAccurate(t)) return { accurate: false, ticks: t - tick, from: tick, to: t };
    }
    return { accurate: false, ticks: -1 };
  }

  function timingText(j) {
    const ms = Math.round(j.ticks * TICK_MS);
    if (j.accurate) return j.ticks === 0 ? "stopped just before" : "stopped " + ms + " ms before";
    return j.ticks < 0 ? "no stop within 0.5 s" : ms + " ms too early";
  }

  let cursor, span, spanLabel, mark;

  function build() {
    W = Math.max(300, Math.round(svg.getBoundingClientRect().width)) || 960;
    svg.textContent = "";
    svg.setAttribute("viewBox", "0 0 " + W + " " + H);

    // Static layers.
    const defs = el("defs", {});
    const bands = [
      ["below", y(LIMIT), BASE + 4, "#f2f2f2"],
      ["over", y(MAX_SPEED * RED_FRACTION), y(LIMIT), "#f2b33d"],
      ["full", 0, y(MAX_SPEED * RED_FRACTION), "#ef4b3f"],
    ];
    for (const [id, y0, y1] of bands) {
      const clip = el("clipPath", { id: "clip-" + id }, defs);
      el("rect", { x: 0, y: y0, width: W, height: y1 - y0 }, clip);
    }

    let line = "";
    for (let t = FIRST; t <= LAST; t++) line += (t === FIRST ? "M" : "L") + x(t).toFixed(1) + " " + y(speedAt(t)).toFixed(1);
    el("path", { d: line + "L" + x(LAST) + " " + BASE + "L" + x(FIRST) + " " + BASE + "Z", fill: "rgba(255,255,255,0.045)" });
    el("line", { x1: L, x2: W - R, y1: BASE, y2: BASE, stroke: "rgba(255,255,255,0.12)" });

    el("line", { x1: L, x2: W - R, y1: y(LIMIT), y2: y(LIMIT), stroke: "rgba(255,255,255,0.45)", "stroke-dasharray": "5 5" });
    el("text", { x: L - 8, y: y(LIMIT) + 4, "text-anchor": "end" }).textContent = "73";

    const lineGroup = el("g", { class: "line" });
    for (const [id, , , color] of bands) {
      el("path", {
        d: line, fill: "none", stroke: color, "stroke-width": 2.4, "stroke-linejoin": "round", "stroke-linecap": "round",
        "clip-path": "url(#clip-" + id + ")", pathLength: 1,
      }, lineGroup);
    }

    KEYS.forEach(([name, bit], i) => {
      const ly = LANE_Y + i * LANE_STEP;
      el("text", { x: L - 8, y: ly + LANE_H, "text-anchor": "end" }).textContent = name;
      el("line", { x1: L, x2: W - R, y1: ly + LANE_H / 2, y2: ly + LANE_H / 2, stroke: "rgba(255,255,255,0.06)" });
      let start = null;
      for (let t = FIRST; t <= LAST + 1; t++) {
        const held = t <= LAST && (BUTTONS[t - FIRST] & bit) !== 0;
        if (held && start === null) start = t;
        if (!held && start !== null) {
          el("rect", { x: x(start), y: ly, width: Math.max(2, x(t - 1) - x(start) + (W - L - R) / (LAST - FIRST)), height: LANE_H, fill: "rgba(225,225,225,0.78)" });
          start = null;
        }
      }
    });

    for (const [tick, label] of [[-64, "−1 s"], [-32, "−0.5 s"]]) {
      el("line", { x1: x(tick), x2: x(tick), y1: TOP, y2: LANE_Y + 3 * LANE_STEP + LANE_H, stroke: "rgba(255,255,255,0.05)" });
      el("text", { x: x(tick), y: AXIS_Y, "text-anchor": "middle" }).textContent = label;
    }
    el("line", { x1: x(0), x2: x(0), y1: LANE_Y + 3 * LANE_STEP + LANE_H + 6, y2: AXIS_Y - 14, stroke: "rgba(255,255,255,0.35)" });
    el("text", { x: x(0), y: AXIS_Y, "text-anchor": "middle", class: "lbl-shot" }).textContent = "his shot";

    // Moving layers.
    cursor = el("line", { y1: TOP - 10, y2: LANE_Y + 3 * LANE_STEP + LANE_H, stroke: "rgba(255,255,255,0.3)" });
    span = el("line", { "stroke-width": 3, "stroke-linecap": "butt" });
    spanLabel = el("text", { class: "lbl-span" });
    mark = el("g", {});
  }

  const ICON_CHECK = '<svg viewBox="0 0 12 12"><path d="M1.5 6.5 4.6 9.5 10.5 2.5" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="square"/></svg>';
  const ICON_CROSS = '<svg viewBox="0 0 12 12"><path d="M2 2 10 10M10 2 2 10" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="square"/></svg>';

  let shown = null;
  function show(tick, force) {
    tick = Math.max(FIRST, Math.min(LAST, Math.round(tick)));
    if (tick === shown && !force) return;
    shown = tick;
    const j = judge(tick);
    const color = j.accurate ? "#a3e35b" : "#f2b33d";
    const sx = x(tick), sy = y(speedAt(tick));

    cursor.setAttribute("x1", sx);
    cursor.setAttribute("x2", sx);

    if (j.ticks > 0) {
      const ly = y(LIMIT);
      span.setAttribute("x1", x(j.from));
      span.setAttribute("x2", x(j.to));
      span.setAttribute("y1", ly);
      span.setAttribute("y2", ly);
      span.setAttribute("stroke", color);
      span.style.display = "";
      spanLabel.textContent = Math.round(j.ticks * TICK_MS) + " ms";
      // Beside the span, away from the shot's line; inside the graph.
      const leftOf = j.accurate || x(j.to) + 56 > W - R;
      spanLabel.setAttribute("x", leftOf ? x(j.from) - 8 : x(j.to) + 8);
      spanLabel.setAttribute("text-anchor", leftOf ? "end" : "start");
      spanLabel.setAttribute("y", j.accurate ? ly + 18 : ly - 8);
      spanLabel.setAttribute("fill", color);
      spanLabel.style.display = "";
    } else {
      span.style.display = "none";
      spanLabel.style.display = "none";
    }

    mark.textContent = "";
    if (j.accurate) {
      el("circle", { cx: sx, cy: sy, r: 6.5, fill: color, stroke: "#000", "stroke-opacity": 0.7, "stroke-width": 1.5 }, mark);
    } else {
      const d = "M" + (sx - 6) + " " + (sy - 6) + "L" + (sx + 6) + " " + (sy + 6) + "M" + (sx + 6) + " " + (sy - 6) + "L" + (sx - 6) + " " + (sy + 6);
      el("path", { d, stroke: "#000", "stroke-opacity": 0.7, "stroke-width": 5.5, "stroke-linecap": "square" }, mark);
      el("path", { d, stroke: color, "stroke-width": 3, "stroke-linecap": "square" }, mark);
    }

    verdictEl.style.color = color;
    iconEl.innerHTML = j.accurate ? ICON_CHECK : ICON_CROSS;
    timingEl.textContent = timingText(j);
    wordEl.textContent = j.accurate ? "ACCURATE" : "MOVING";
    wordEl.style.color = color;
    speedEl.textContent = Math.round(speedAt(tick)) + " u/s";

    const ms = Math.round(tick * TICK_MS);
    svg.setAttribute("aria-valuenow", tick);
    svg.setAttribute("aria-valuetext", (tick === 0 ? "his shot" : (ms < 0 ? -ms + " ms before his shot" : ms + " ms after his shot")) + ": " + timingText(j));
    resetBtn.hidden = tick === 0;
  }

  function tickFromEvent(e) {
    const r = svg.getBoundingClientRect();
    const vx = ((e.clientX - r.left) / r.width) * W;
    return FIRST + ((vx - L) / (W - L - R)) * (LAST - FIRST);
  }

  let dragging = false;
  svg.addEventListener("pointerdown", (e) => {
    dragging = true;
    svg.setPointerCapture(e.pointerId);
    show(tickFromEvent(e));
  });
  svg.addEventListener("pointermove", (e) => {
    if (dragging || e.pointerType === "mouse") show(tickFromEvent(e));
  });
  const stop = () => { dragging = false; };
  svg.addEventListener("pointerup", stop);
  svg.addEventListener("pointercancel", stop);

  svg.addEventListener("keydown", (e) => {
    const step = e.shiftKey ? 8 : 1;
    let next = null;
    if (e.key === "ArrowLeft" || e.key === "ArrowDown") next = shown - step;
    else if (e.key === "ArrowRight" || e.key === "ArrowUp") next = shown + step;
    else if (e.key === "Home") next = FIRST;
    else if (e.key === "End") next = LAST;
    else if (e.key === "Escape" || e.key === "0") next = 0;
    if (next !== null) {
      e.preventDefault();
      show(next);
    }
  });
  resetBtn.addEventListener("click", () => show(0));

  build();
  show(0);
  if ("ResizeObserver" in window) {
    new ResizeObserver(() => {
      if (Math.round(svg.getBoundingClientRect().width) === W) return;
      build();
      show(shown, true);
    }).observe(svg);
  }

  // Draw the line once when it first comes into view.
  const reduce = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
  if (!reduce && "IntersectionObserver" in window) {
    svg.classList.add("pending");
    const io = new IntersectionObserver((entries) => {
      if (entries.some((en) => en.isIntersecting)) {
        svg.classList.remove("pending");
        svg.classList.add("drawn");
        io.disconnect();
      }
    }, { threshold: 0.15 });
    io.observe(svg);
  }
})();
