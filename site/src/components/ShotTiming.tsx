import { useEffect, useId, useRef, useState } from "react";
import type { KeyboardEvent, PointerEvent } from "react";
import {
  BUTTONS,
  FIRST,
  KEYS,
  LAST,
  LIMIT,
  MAX_SPEED,
  RED_FRACTION,
  SPEED,
  clampTick,
  judge,
  milliseconds,
  speedAt,
  timingText,
} from "../lib/trace";

// The panel's colours (hud_panel_model.h).
const INK = "#f2f2f2";
const OK = "#a3e35b";
const WARN = "#f2b33d";
const BAD = "#ef4b3f";

// Layout in CSS pixels: the graph is drawn at its real width, so its text keeps its size on a phone.
const H = 330;
const L = 34;
const R = 12;
const TOP = 22;
const BASE = 198;
const SCALE_MAX = 230;
const LANE_Y = 220;
const LANE_STEP = 17;
const LANE_H = 7;
const LANES_END = LANE_Y + 3 * LANE_STEP + LANE_H;
const AXIS_Y = 314;

const label = "font-head font-semibold text-[13px] tracking-[0.06em] fill-faint";

function Check() {
  return (
    <svg viewBox="0 0 12 12" className="block size-full">
      <path d="M1.5 6.5 4.6 9.5 10.5 2.5" fill="none" stroke="currentColor" strokeWidth="2.4" strokeLinecap="square" />
    </svg>
  );
}

function Cross() {
  return (
    <svg viewBox="0 0 12 12" className="block size-full">
      <path d="M2 2 10 10M10 2 2 10" fill="none" stroke="currentColor" strokeWidth="2.4" strokeLinecap="square" />
    </svg>
  );
}

export default function ShotTiming() {
  const [tick, setTick] = useState(0);
  const [width, setWidth] = useState(960);
  const svgRef = useRef<SVGSVGElement>(null);
  const dragging = useRef(false);
  const clip = useId().replace(/:/g, "");

  useEffect(() => {
    const svg = svgRef.current;
    if (!svg) return;
    const measure = () => setWidth(Math.max(300, Math.round(svg.getBoundingClientRect().width)));
    measure();
    const observer = new ResizeObserver(measure);
    observer.observe(svg);
    return () => observer.disconnect();
  }, []);

  const x = (t: number) => L + ((t - FIRST) / (LAST - FIRST)) * (width - L - R);
  const y = (speed: number) => BASE - (speed / SCALE_MAX) * (BASE - TOP);
  const tickWidth = (width - L - R) / (LAST - FIRST);

  const j = judge(tick);
  const color = j.accurate ? OK : WARN;
  const tone = j.accurate ? "text-ok" : "text-warn";
  const sx = x(tick);
  const sy = y(speedAt(tick));
  const ly = y(LIMIT);

  const line = SPEED.map((s, i) => `${i === 0 ? "M" : "L"}${x(FIRST + i).toFixed(1)} ${y(s).toFixed(1)}`).join("");
  const bands: [string, number, number, string][] = [
    ["below", ly, BASE + 4, INK],
    ["over", y(MAX_SPEED * RED_FRACTION), ly, WARN],
    ["full", 0, y(MAX_SPEED * RED_FRACTION), BAD],
  ];

  const lanes = KEYS.map(([name, bit], i) => {
    const top = LANE_Y + i * LANE_STEP;
    const bars: [number, number][] = [];
    let start: number | null = null;
    for (let t = FIRST; t <= LAST + 1; t++) {
      const held = t <= LAST && (BUTTONS[t - FIRST] & bit) !== 0;
      if (held && start === null) start = t;
      if (!held && start !== null) {
        bars.push([start, t - 1]);
        start = null;
      }
    }
    return { name, top, bars };
  });

  // Beside the span, away from the shot's line, inside the graph.
  const spanLeft = j.accurate || x(j.to) + 56 > width - R;

  const fromEvent = (e: PointerEvent<SVGSVGElement>) => {
    const r = e.currentTarget.getBoundingClientRect();
    const vx = ((e.clientX - r.left) / r.width) * width;
    return clampTick(FIRST + ((vx - L) / (width - L - R)) * (LAST - FIRST));
  };

  const onKeyDown = (e: KeyboardEvent<SVGSVGElement>) => {
    const step = e.shiftKey ? 8 : 1;
    const next: Record<string, number> = {
      ArrowLeft: tick - step,
      ArrowDown: tick - step,
      ArrowRight: tick + step,
      ArrowUp: tick + step,
      Home: FIRST,
      End: LAST,
      Escape: 0,
      "0": 0,
    };
    if (e.key in next) {
      e.preventDefault();
      setTick(clampTick(next[e.key]));
    }
  };

  const ms = milliseconds(tick);
  const where = tick === 0 ? "his shot" : ms < 0 ? `${-ms} ms before his shot` : `${ms} ms after his shot`;

  return (
    <div className="border-t border-line pt-7">
      <div className="flex min-h-[88px] flex-wrap items-baseline justify-between gap-x-6 gap-y-1 md:min-h-16" aria-live="polite">
        <p
          className={`m-0 flex items-baseline gap-3.5 font-head text-[clamp(26px,3.4vw,38px)] font-bold tabular-nums ${tone}`}
        >
          <span className="size-[0.62em] flex-none self-center" aria-hidden="true">
            {j.accurate ? <Check /> : <Cross />}
          </span>
          <span>{timingText(j)}</span>
        </p>
        <p className="m-0 text-sm text-dim tabular-nums">
          <span className={`font-head font-bold tracking-[0.12em] ${tone}`}>
            {j.accurate ? "ACCURATE" : "MOVING"}
          </span>{" "}
          · {Math.round(speedAt(tick))} u/s · AK-47 limit 73
        </p>
      </div>

      <svg
        ref={svgRef}
        viewBox={`0 0 ${width} ${H}`}
        className="mt-4 block h-auto w-full cursor-ew-resize touch-pan-y select-none"
        role="slider"
        tabIndex={0}
        aria-label="When to fire"
        aria-valuemin={FIRST}
        aria-valuemax={LAST}
        aria-valuenow={tick}
        aria-valuetext={`${where}: ${timingText(j)}`}
        onPointerDown={(e) => {
          dragging.current = true;
          e.currentTarget.setPointerCapture(e.pointerId);
          setTick(fromEvent(e));
        }}
        onPointerMove={(e) => {
          if (dragging.current || e.pointerType === "mouse") setTick(fromEvent(e));
        }}
        onPointerUp={() => (dragging.current = false)}
        onPointerCancel={() => (dragging.current = false)}
        onKeyDown={onKeyDown}
      >
        <defs>
          {bands.map(([id, y0, y1]) => (
            <clipPath key={id} id={`${clip}-${id}`}>
              <rect x={0} y={y0} width={width} height={y1 - y0} />
            </clipPath>
          ))}
        </defs>

        <path d={`${line}L${x(LAST)} ${BASE}L${x(FIRST)} ${BASE}Z`} fill="rgba(255,255,255,0.045)" />
        <line x1={L} x2={width - R} y1={BASE} y2={BASE} stroke="rgba(255,255,255,0.12)" />
        <line x1={L} x2={width - R} y1={ly} y2={ly} stroke="rgba(255,255,255,0.45)" strokeDasharray="5 5" />
        <text x={L - 8} y={ly + 4} textAnchor="end" className={label}>
          73
        </text>

        {bands.map(([id, , , c]) => (
          <path
            key={id}
            d={line}
            fill="none"
            stroke={c}
            strokeWidth={2.4}
            strokeLinejoin="round"
            strokeLinecap="round"
            clipPath={`url(#${clip}-${id})`}
          />
        ))}

        {lanes.map(({ name, top, bars }) => (
          <g key={name}>
            <text x={L - 8} y={top + LANE_H} textAnchor="end" className={label}>
              {name}
            </text>
            <line x1={L} x2={width - R} y1={top + LANE_H / 2} y2={top + LANE_H / 2} stroke="rgba(255,255,255,0.06)" />
            {bars.map(([a, b]) => (
              <rect key={a} x={x(a)} y={top} width={Math.max(2, x(b) - x(a) + tickWidth)} height={LANE_H} fill="rgba(225,225,225,0.78)" />
            ))}
          </g>
        ))}

        {[
          [-64, "−1 s"],
          [-32, "−0.5 s"],
        ].map(([t, text]) => (
          <g key={t}>
            <line x1={x(+t)} x2={x(+t)} y1={TOP} y2={LANES_END} stroke="rgba(255,255,255,0.05)" />
            <text x={x(+t)} y={AXIS_Y} textAnchor="middle" className={label}>
              {text}
            </text>
          </g>
        ))}
        <line x1={x(0)} x2={x(0)} y1={LANES_END + 6} y2={AXIS_Y - 14} stroke="rgba(255,255,255,0.35)" />
        <text x={x(0)} y={AXIS_Y} textAnchor="middle" className={`${label} fill-dim`}>
          his shot
        </text>

        <line x1={sx} x2={sx} y1={TOP - 10} y2={LANES_END} stroke="rgba(255,255,255,0.3)" />
        {j.ticks > 0 && (
          <>
            <line x1={x(j.from)} x2={x(j.to)} y1={ly} y2={ly} stroke={color} strokeWidth={3} />
            <text
              x={spanLeft ? x(j.from) - 8 : x(j.to) + 8}
              y={j.accurate ? ly + 18 : ly - 8}
              textAnchor={spanLeft ? "end" : "start"}
              fill={color}
              stroke="#0f1012"
              strokeWidth={4}
              strokeLinejoin="round"
              paintOrder="stroke"
              className="font-head text-sm font-bold tracking-[0.06em]"
            >
              {milliseconds(j.ticks)} ms
            </text>
          </>
        )}
        {j.accurate ? (
          <circle cx={sx} cy={sy} r={6.5} fill={color} stroke="#000" strokeOpacity={0.7} strokeWidth={1.5} />
        ) : (
          <g strokeLinecap="square">
            <path d={`M${sx - 6} ${sy - 6}L${sx + 6} ${sy + 6}M${sx + 6} ${sy - 6}L${sx - 6} ${sy + 6}`} stroke="#000" strokeOpacity={0.7} strokeWidth={5.5} />
            <path d={`M${sx - 6} ${sy - 6}L${sx + 6} ${sy + 6}M${sx + 6} ${sy - 6}L${sx - 6} ${sy + 6}`} stroke={color} strokeWidth={3} />
          </g>
        )}
      </svg>

      <p className="mt-3 mb-0 flex flex-wrap items-baseline gap-x-6 gap-y-2 text-[13px] text-faint">
        {tick !== 0 && (
          <button
            type="button"
            onClick={() => setTick(0)}
            className="cursor-pointer border-0 border-b border-faint bg-transparent p-0 pb-[3px] text-sm font-semibold text-ink hover:border-ink"
          >
            Back to his shot
          </button>
        )}
        <span>Timing is counted in ticks of 15.6 ms. Below the graph: the keys he held.</span>
      </p>
    </div>
  );
}
