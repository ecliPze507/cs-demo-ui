import { useEffect, useId, useRef, useState } from "react";
import type { DragEvent } from "react";
import type { Demo, FromWorker, Graph, PlayerReport, Shot, ToWorker } from "../lib/report/types";

import { compareShots, timingGroup, noStop, noTiming, groupName, movement, weaponName, windows, type Dimension } from "../lib/report/stats";

// The panel's colours (hud_panel_model.h).
const INK = "#f2f2f2";
const WARN = "#f2b33d";
const BAD = "#ef4b3f";
// Keeps chart text readable where it crosses a line.
const HALO = { paintOrder: "stroke", stroke: "#0d1013", strokeWidth: 4, strokeLinejoin: "round" } as const;

// The panel's words for a bad shot (hud_panel_model.cpp).
const VERDICT: Record<string, [string, string]> = {
  moving: ["MOVING", "text-warn"],
  recovering: ["RECOVERING", "text-warn"],
  in_air: ["IN AIR", "text-bad"],
};

type State =
  | { step: "idle" }
  | { step: "reading"; name: string; done: number; total: number }
  | { step: "error"; message: string; detail: string }
  | { step: "ready"; name: string; demo: Demo; isCutShort: boolean; seconds: number };

const megabytes = (bytes: number) => `${Math.round(bytes / 1e6)} MB`;

// As the panel's kill list writes it: "R7 1:23", "R7 bomb". Nothing when the kills don't prove the round.
const roundOf = (shot: Shot) => (shot.round > 0 ? `R${shot.round}${shot.round_clock ? ` ${shot.round_clock}` : ""} · ` : "");

// The shots the score counts, as compareShots counts them.
const isJudged = (shot: Shot) => shot.in_match === 1 && shot.verdict !== "unknown" && shot.verdict !== "borderline";
const toneOf = (shot: Shot) => (shot.verdict === "accurate" ? "ok" : shot.verdict === "moving" ? "warn" : "air");

// Charts are drawn at their box's width, so their text keeps its size on a phone.
function useWidth<T extends HTMLElement>(max: number) {
  const box = useRef<T>(null);
  const [width, setWidth] = useState(max);
  useEffect(() => {
    const observer = new ResizeObserver(([entry]) => setWidth(Math.min(max, Math.floor(entry.contentRect.width))));
    if (box.current) observer.observe(box.current);
    return () => observer.disconnect();
  }, [max]);
  return [box, width] as const;
}

const MAX_W = 780;
// The ticks around a shot that report.cpp sends (kReportGraphTicksBefore and After). The axis always spans them, so
// the shot sits at the same place in every graph, also where the demo starts or ends inside them.
const BEFORE = 64;
const AFTER = 40;
const L = 50;
const R = 10;
const TOP = 14;
const BASE = 112;
const LANE_Y = 124;
const LANE_STEP = 13;
const LANE_H = 5;
const LANES: [string, (keys: number, ground: number) => boolean][] = [
  ["A", (keys) => keys >= 0 && (keys & 2) !== 0],
  ["D", (keys) => keys >= 0 && (keys & 8) !== 0],
  ["W", (keys) => keys >= 0 && (keys & 1) !== 0],
  ["S", (keys) => keys >= 0 && (keys & 4) !== 0],
  ["AIR", (_, ground) => ground === 0],
];
const AXIS_Y = LANE_Y + LANES.length * LANE_STEP + 12;
const H = AXIS_Y + 4;
const label = "rep-lbl";

function speedPath(graph: Graph, x: (tick: number) => number, y: (speed: number) => number) {
  let path = "";
  let isDrawing = false;
  graph.speed.forEach((speed, i) => {
    if (speed === null) {
      isDrawing = false;
      return;
    }
    path += `${isDrawing ? "L" : "M"}${x(graph.from + i).toFixed(1)} ${y(speed).toFixed(1)}`;
    isDrawing = true;
  });
  return path;
}

// The speed line is white under the limit and orange above it.
function SpeedLine({ path, ly, width, height, strokeWidth }: { path: string; ly: number; width: number; height: number; strokeWidth: number }) {
  const clip = useId().replace(/:/g, "");
  return (
    <>
      <defs>
        <clipPath id={`${clip}-under`}>
          <rect x={0} y={ly} width={width} height={height - ly} />
        </clipPath>
        <clipPath id={`${clip}-over`}>
          <rect x={0} y={0} width={width} height={ly} />
        </clipPath>
      </defs>
      <path d={path} fill="none" stroke={INK} strokeWidth={strokeWidth} strokeLinejoin="round" clipPath={`url(#${clip}-under)`} />
      <path d={path} fill="none" stroke={WARN} strokeWidth={strokeWidth} strokeLinejoin="round" clipPath={`url(#${clip}-over)`} />
    </>
  );
}

function ShotGraph({ shot, demo, width: W }: { shot: Shot; demo: Demo; width: number }) {
  const graph = shot.graph;
  if (!graph) return null;
  const count = graph.speed.length;
  const last = graph.from + count - 1;
  const top = Math.max(260, shot.line * 1.2, ...graph.speed.map((s) => s ?? 0));
  const x = (tick: number) => L + ((tick - shot.tick + BEFORE) / (BEFORE + AFTER)) * (W - L - R);
  const y = (speed: number) => BASE - (speed / top) * (BASE - TOP);
  const tickWidth = (W - L - R) / (BEFORE + AFTER);
  const ly = y(shot.line);

  const lanes = LANES.map(([name, isOn], row) => {
    const bars: [number, number][] = [];
    let start = -1;
    for (let i = 0; i <= count; i++) {
      const on = i < count && isOn(graph.keys[i], graph.ground[i]);
      if (on && start < 0) start = i;
      if (!on && start >= 0) {
        bars.push([graph.from + start, graph.from + i - 1]);
        start = -1;
      }
    }
    return { name, top: LANE_Y + row * LANE_STEP, bars };
  });

  const sx = x(shot.tick);
  const sy = y(shot.speed);
  const perHalfSecond = Math.round(0.5 / demo.tick_interval);
  const marks: [number, string][] = [
    [shot.tick - 2 * perHalfSecond, "−1 s"],
    [shot.tick - perHalfSecond, "−0.5 s"],
    [shot.tick + perHalfSecond, "+0.5 s"],
  ];
  const stop = shot.until_accurate > 0 ? shot.tick + shot.until_accurate : -1;
  const early = /^\d+ ms/.exec(shot.timing)?.[0];

  return (
    <svg viewBox={`0 0 ${W} ${H}`} width={W} height={H} className="rep-svg" role="img" aria-label={`Speed around the shot: ${shot.timing || shot.verdict}`}>
      <line x1={L} x2={W - R} y1={BASE} y2={BASE} stroke="rgba(255,255,255,0.12)" />
      <line x1={L} x2={W - R} y1={ly} y2={ly} stroke="rgba(255,255,255,0.45)" strokeDasharray="4 4" />
      <text x={L - 6} y={ly + 4} textAnchor="end" className={label}>
        {Math.round(shot.line)} u/s
      </text>
      <SpeedLine path={speedPath(graph, x, y)} ly={ly} width={W} height={BASE + 4} strokeWidth={1.8} />
      {lanes.map(({ name, top: laneTop, bars }) => (
        <g key={name}>
          <text x={L - 6} y={laneTop + LANE_H + 1} textAnchor="end" className={label}>
            {name}
          </text>
          <line x1={L} x2={W - R} y1={laneTop + LANE_H / 2} y2={laneTop + LANE_H / 2} stroke="rgba(255,255,255,0.06)" />
          {bars.map(([a, b]) => (
            <rect key={a} x={x(a)} y={laneTop} width={Math.max(2, x(b) - x(a) + tickWidth)} height={LANE_H} fill={name === "AIR" ? BAD : "rgba(225,225,225,0.78)"} />
          ))}
        </g>
      ))}
      {marks
        .filter(([tick]) => tick >= shot.tick - BEFORE && tick <= shot.tick + AFTER)
        .map(([tick, text]) => (
          <text key={text} x={x(tick)} y={AXIS_Y} textAnchor="middle" className={label}>
            {text}
          </text>
        ))}
      <text x={sx} y={AXIS_Y} textAnchor="middle" className={`${label} is-shot`}>
        shot
      </text>
      <line x1={sx} x2={sx} y1={TOP - 6} y2={LANE_Y + LANES.length * LANE_STEP - 4} stroke="rgba(255,255,255,0.3)" />
      {stop > 0 && stop <= last && (
        <>
          <line x1={sx} x2={x(stop)} y1={ly} y2={ly} stroke={WARN} strokeWidth={3} />
          {early && (
            <text x={(sx + x(stop)) / 2} y={ly + 15} textAnchor="middle" className={`${label} is-shot`} style={HALO}>
              {early}
            </text>
          )}
        </>
      )}
      <g strokeLinecap="square">
        <path d={`M${sx - 5} ${sy - 5}L${sx + 5} ${sy + 5}M${sx + 5} ${sy - 5}L${sx - 5} ${sy + 5}`} stroke="#000" strokeOpacity={0.7} strokeWidth={5} />
        <path d={`M${sx - 5} ${sy - 5}L${sx + 5} ${sy + 5}M${sx + 5} ${sy - 5}L${sx - 5} ${sy + 5}`} stroke={shot.verdict === "in_air" ? BAD : WARN} strokeWidth={2.6} />
      </g>
      <text x={sx + 10} y={sy - 8} className={`${label} is-shot`} style={HALO}>
        {Math.round(shot.speed)} u/s
      </text>
    </svg>
  );
}

// A word-sized copy of the shot graph's speed line. Every row shares one scale, so rows compare at a glance.
const SPARK_W = 120;
const SPARK_H = 30;
const SPARK_TOP = 260;

function Spark({ shot }: { shot: Shot }) {
  if (!shot.graph) return <span />;
  const x = (tick: number) => ((tick - shot.tick + BEFORE) / (BEFORE + AFTER)) * SPARK_W;
  const y = (speed: number) => SPARK_H - 1 - (Math.min(speed, SPARK_TOP) / SPARK_TOP) * (SPARK_H - 2);
  const ly = y(shot.line);
  const sx = x(shot.tick);
  return (
    <svg className="rep-spark" viewBox={`0 0 ${SPARK_W} ${SPARK_H}`} aria-hidden="true">
      <line x1={0} x2={SPARK_W} y1={ly} y2={ly} stroke="rgba(255,255,255,0.4)" strokeDasharray="2 2" />
      <line x1={sx} x2={sx} y1={0} y2={SPARK_H} stroke="rgba(255,255,255,0.22)" />
      <SpeedLine path={speedPath(shot.graph, x, y)} ly={ly} width={SPARK_W} height={SPARK_H} strokeWidth={1.3} />
      <circle cx={sx} cy={y(shot.speed)} r={2.2} fill={shot.verdict === "in_air" ? BAD : WARN} />
    </svg>
  );
}

// Every judged first shot in match order, accurate above the line and not accurate below, rounds apart.
const STRIP_LEFT = 88;
const STRIP_MID = 22;
const STRIP_MARK = 15;

function MatchStrip({ shots, pick }: { shots: Shot[]; pick: (shot: Shot) => void }) {
  const [box, width] = useWidth<HTMLDivElement>(900);
  const marks = shots.filter(isJudged).sort((a, b) => a.tick - b.tick);
  const at: number[] = [];
  let unit = 0;
  marks.forEach((shot, i) => {
    if (i > 0 && shot.round !== marks[i - 1].round) unit += 1;
    at.push(unit);
    unit += 1;
  });
  const step = Math.max(2, Math.min(9, (width - STRIP_LEFT - 24) / Math.max(unit, 1)));
  const x = (i: number) => STRIP_LEFT + at[i] * step;
  const mark = Math.max(1.5, step * 0.62);
  // Round numbers at the first shot of a round, spaced out, the last round always.
  const labels: [number, string][] = [];
  const lastRound = marks.length ? marks[marks.length - 1].round : 0;
  marks.forEach((shot, i) => {
    if ((i > 0 && shot.round === marks[i - 1].round) || shot.round <= 0) return;
    const gap = labels.length ? x(i) - labels[labels.length - 1][0] : Infinity;
    if (shot.round === lastRound && gap < 34) labels.pop();
    if (shot.round === lastRound || gap >= 56) labels.push([x(i), `R${shot.round}`]);
  });
  const accurate = marks.filter((shot) => shot.verdict === "accurate").length;
  const end = marks.length ? x(marks.length - 1) + mark : STRIP_LEFT;
  return (
    <div className="rep-strip" ref={box}>
      <h2>First shots in match order</h2>
      <svg width={width} height={STRIP_MID + STRIP_MARK + 18} role="img"
        aria-label={`${accurate} accurate and ${marks.length - accurate} not accurate, in match order`}>
        <text x={0} y={STRIP_MID - 5} className={label}>accurate</text>
        <text x={0} y={STRIP_MID + 13} className={label}>not accurate</text>
        <line x1={STRIP_LEFT - 3} x2={end + 3} y1={STRIP_MID} y2={STRIP_MID} stroke="rgba(255,255,255,0.18)" />
        {marks.map((shot, i) => {
          const isAccurate = shot.verdict === "accurate";
          const [word] = VERDICT[shot.verdict] ?? ["Accurate"];
          return (
            <g key={shot.tick} className={shot.bad ? "is-bad" : undefined} onClick={shot.bad ? () => pick(shot) : undefined}>
              <title>{`${roundOf(shot)}${weaponName(shot.weapon)} · ${isAccurate ? "accurate" : `${word.toLowerCase()}, ${shot.timing.toLowerCase()}`}`}</title>
              <rect x={x(i) - (step - mark) / 2} y={STRIP_MID - STRIP_MARK - 2} width={step} height={2 * STRIP_MARK + 4} fill="transparent" />
              <rect className={`rep-m is-${toneOf(shot)}`} x={x(i)} y={isAccurate ? STRIP_MID - 1 - STRIP_MARK : STRIP_MID + 1} width={mark} height={STRIP_MARK} />
            </g>
          );
        })}
        {labels.map(([lx, text]) => (
          <text key={text} x={lx} y={STRIP_MID + STRIP_MARK + 15} className={label}>{text}</text>
        ))}
      </svg>
    </div>
  );
}

type Filter = { by: Dimension | "Timing"; name: string };

// A row of first shots: its name, a bar as long as its count with the verdicts in order, then the numbers.
function Row({ name, parts, most, numbers, isSplit, onClick, label: aria }: {
  name: string; parts: [number, string][]; most: number; numbers: [string, string]; isSplit?: boolean;
  onClick: () => void; label: string;
}) {
  const total = parts.reduce((sum, [n]) => sum + n, 0);
  const isDone = parts.every(([n, tone]) => tone === "ok" || n === 0);
  return (
    <button disabled={isDone} className={`rep-group${isSplit ? " is-split" : ""}`} aria-label={aria} onClick={onClick}>
      <span>{name}</span>
      <span className="rep-stack">
        <span style={{ width: `${(100 * total) / most}%` }}>
          {parts.filter(([n]) => n > 0).map(([n, tone]) => <i key={tone} className={`is-${tone}`} style={{ flexGrow: n }} />)}
        </span>
      </span>
      <span>{numbers[0]}</span><span>{numbers[1]}</span><span>{!isDone && "›"}</span>
    </button>
  );
}

function Breakdown({ report, interval, review }: { report: PlayerReport; interval: number; review: (filter: Filter) => void }) {
  const [by, setBy] = useState<Dimension>("Movement");
  const groups = compareShots(report.shots, by);
  const most = Math.max(...groups.map((group) => group.total));
  const { too_early, median_too_early_ms, kept_moving, moving_other } = report.summary;
  const timings = report.shots.map((shot) => timingGroup(shot, interval));
  const early: [string, string, number][] = [
    ...windows.map((name): [string, string, number] => [name, name, timings.filter((bucket) => bucket === name).length]),
    [noStop, noStop, kept_moving],
    [noTiming, noTiming, moving_other],
  ];
  const mostEarly = Math.max(1, ...early.map(([, , n]) => n));
  return (
    <div className="rep-panels">
      <section className="rep-panel">
        <h2>First shots by {by.toLowerCase()}</h2>
        <div className="rep-tabs" role="group" aria-label="Compare first shots by">
          {(["Movement", "Weapon", "Round"] as const).map((dimension) =>
            <button key={dimension} aria-pressed={by === dimension} onClick={() => setBy(dimension)}>{dimension}</button>
          )}
        </div>
        <div className="rep-key">
          <span className="is-ok">Accurate</span><span className="is-warn">Moving</span><span className="is-air">Air / recovery</span>
        </div>
        <div className="rep-groups" key={by}>
          {groups.map(({ name, total, accurate, moving }) => (
            <Row key={name} name={name} most={most}
              parts={[[accurate, "ok"], [moving, "warn"], [total - accurate - moving, "air"]]}
              numbers={[`${accurate}/${total}`, `${Math.round((100 * accurate) / total)}%`]}
              label={`${name}, ${accurate} of ${total} accurate, ${moving} moving, ${total - accurate - moving} in air or recovering${accurate === total ? "" : ". Review shots"}`}
              onClick={() => review({ by, name })} />
          ))}
        </div>
        <p className="rep-muted">{by === "Movement" ? "Opposite key taps suggest a counter-strafe. " : ""}Bars are as long as the number of shots. Select a row to review shots that weren’t accurate.</p>
      </section>
      <section className="rep-panel">
        <h2>How early? {too_early > 0 && <small>median {median_too_early_ms} ms</small>}</h2>
        <p className="rep-muted">Time from the first shot until speed dropped below the accuracy limit, for each moving first shot.</p>
        <div className="rep-groups">
          {early.map(([name, text, n], i) => (
            <Row key={name} name={text} most={mostEarly} parts={[[n, "warn"]]} numbers={["", String(n)]} isSplit={i === windows.length}
              label={`Review ${n} shots: ${text}`} onClick={() => review({ by: "Timing", name })} />
          ))}
        </div>
      </section>
    </div>
  );
}

function ShotDetail({ shot, demo }: { shot: Shot; demo: Demo }) {
  const [chart, width] = useWidth<HTMLDivElement>(MAX_W);
  return (
    <div className="rep-graph" ref={chart}>
      <div className="rep-row">
        <h3>{roundOf(shot)}{weaponName(shot.weapon)}</h3>
        <span className="rep-k">Tick {shot.tick}{shot.in_duel === 1 && " · Duel"}</span>
      </div>
      <p>{movement[shot.keys]} · {shot.timing} · {shot.shots === 1 ? "single shot" : `${shot.shots}-shot burst`}</p>
      {shot.graph && <ShotGraph shot={shot} demo={demo} width={width} />}
    </div>
  );
}

function Player({ report, demo }: { report: PlayerReport; demo: Demo }) {
  const [duelsOnly, setDuelsOnly] = useState(false);
  const [filter, setFilter] = useState<Filter | null>(null);
  const [tick, setTick] = useState<number | null>(null);
  const review = useRef<HTMLElement>(null);
  const list = useRef<HTMLOListElement>(null);
  useEffect(() => {
    const row = list.current?.querySelector<HTMLElement>('[aria-pressed="true"]');
    if (list.current && row) list.current.scrollTop = row.offsetTop - (list.current.clientHeight - row.offsetHeight) / 2;
  }, [tick, filter, duelsOnly]);
  function resetView() {
    setTick(null);
    list.current?.scrollTo(0, 0);
  }
  function show() {
    review.current?.focus();
    review.current?.scrollIntoView({ block: "start" });
  }
  function inspect(selection: Filter) {
    setFilter(selection);
    setDuelsOnly(false);
    resetView();
    show();
  }
  function pick(shot: Shot) {
    setFilter(null);
    setDuelsOnly(false);
    setTick(shot.tick);
    show();
  }
  if (report.summary.first_shots === 0) {
    return <p className="rep-none">No first shots for this player in the match. Choose another player.</p>;
  }
  if (report.percent === null) {
    return <p className="rep-none" data-report="unjudged">Score unavailable. None of this player's first shots could be judged.</p>;
  }
  const bad = report.shots.filter((shot) => shot.bad === 1 && shot.in_match === 1);
  const shown = bad.filter((shot) => {
    if (duelsOnly && !shot.in_duel) return false;
    if (!filter) return true;
    return (filter.by === "Timing" ? timingGroup(shot, demo.tick_interval) : groupName(shot, filter.by)) === filter.name;
  });
  const selected = shown.find((shot) => shot.tick === tick) ?? shown[0];
  const { accurate, judged, tagged, first_shots } = report.summary;
  const duels = bad.filter((shot) => shot.in_duel).length;
  return (
    <>
      <div className="rep-score">
        <div className="rep-hero">
          <h2>Accurate first shots</h2>
          <strong data-report="percent">{report.percent}%</strong>
          <p>{accurate} of {judged} judged first shots</p>
        </div>
        <MatchStrip shots={report.shots} pick={pick} />
      </div>
      <div className="rep-context">
        <p>Accurate means on the ground, under the speed limit and recovered from any landing, draw or scope. Whether the shot hit doesn’t count. {first_shots > judged && `${first_shots - judged} unjudged.`}</p>
        <details>
          <summary>How it’s scored</summary>
          <p>Only the first shot of each burst counts. Check the sample size before comparing percentages. Warmup and shots marked AT LIMIT or UNKNOWN are left out. {tagged > 0 && "Tagged means a hit slowed the player down."} <a href="/faq/#accurate">When is a shot accurate?</a></p>
          <p data-report="score">{accurate} of {judged} first shots accurate{tagged > 0 ? `, ${tagged} of them tagged` : ""}</p>
          <p data-report="breakdown">{report.breakdown}.</p>
        </details>
      </div>
      {report.practise && <p className="rep-practise" data-report="practise">{report.practise}</p>}
      <Breakdown report={report} interval={demo.tick_interval} review={inspect} />
      <section ref={review} tabIndex={-1} className="rep-review" aria-label="Shot review">
        <div className="rep-row rep-filter">
          <h2>Shot review <small>{shown.length} / {bad.length}</small></h2>
          {filter && <button aria-label={`Clear ${filter.name} filter`} className="rep-clear" onClick={() => { setFilter(null); resetView(); }}>{filter.name}{filter.by === "Timing" && windows.includes(filter.name) && " early"} ×</button>}
          <label><input type="checkbox" checked={duelsOnly} onChange={(e) => { setDuelsOnly(e.target.checked); resetView(); }} /> Duels only · {duels}</label>
        </div>
        <p className="rep-muted">Duels include rifle or Deagle shots within 2 seconds before a kill or death. The line in each row is the speed around the shot, against the dashed accuracy limit.</p>
        {!selected && <p className="rep-none">{duelsOnly ? "No shots match. Turn off Duels only to see more." : "Every judged first shot was accurate."}</p>}
        <div className="rep-inspector">
          <ol ref={list} className="rep-shots">
            {shown.map((shot) => {
              const [word, tone] = VERDICT[shot.verdict] ?? [shot.verdict, ""];
              return (
                <li key={shot.tick} data-report="shot" data-tick={shot.tick}>
                  <button aria-pressed={shot === selected} onClick={() => setTick(shot.tick)}>
                    <span>{roundOf(shot)}{weaponName(shot.weapon)}</span>
                    <span className={tone} data-report="verdict">{word}</span>
                    <small>{movement[shot.keys]}</small>
                    <small data-report="timing">{shot.timing}</small>
                    <Spark shot={shot} />
                  </button>
                </li>
              );
            })}
          </ol>
          {selected && <ShotDetail shot={selected} demo={demo} />}
        </div>
      </section>
    </>
  );
}

export default function Report() {
  const [state, setState] = useState<State>({ step: "idle" });
  const [player, setPlayer] = useState(-1);
  const [report, setReport] = useState<PlayerReport | null>(null);
  const [steamId, setSteamId] = useState("");
  const [isOver, setIsOver] = useState(false);
  const worker = useRef<Worker | null>(null);
  const [readerId, setReaderId] = useState(0);
  const requested = useRef(-1);
  const name = useRef("");
  const input = useRef<HTMLInputElement>(null);

  const send = (message: ToWorker) => worker.current?.postMessage(message);
  const choose = (index: number) => {
    requested.current = index;
    setPlayer(index);
    setReport(null);
    if (index >= 0) send({ type: "player", index });
  };

  useEffect(() => {
    const made = new Worker(new URL("../lib/report/worker.ts", import.meta.url), { type: "module" });
    worker.current = made;
    made.onmessage = (event: MessageEvent<FromWorker>) => {
      const message = event.data;
      if (message.type === "progress") {
        setState({ step: "reading", name: name.current, done: message.done, total: message.total });
      } else if (message.type === "error") {
        setState({ step: "error", message: message.message, detail: message.detail });
      } else if (message.type === "demo") {
        setState({ step: "ready", name: name.current, demo: message.demo, isCutShort: message.isCutShort, seconds: message.seconds });
        requested.current = message.demo.most_first_shots;
        setPlayer(requested.current);
        setReport(null);
        if (message.demo.most_first_shots >= 0) made.postMessage({ type: "player", index: message.demo.most_first_shots } satisfies ToWorker);
      } else if (message.type === "player" && message.index === requested.current) {
        setReport(message.report);
      }
    };
    made.onerror = () => setState({ step: "error", message: "The reader stopped. Reload the page and try again.", detail: "" });
    return () => made.terminate();
  }, [readerId]);

  function cancel() {
    // Parsing is synchronous inside the worker. Stop it and start fresh for the next file.
    worker.current?.terminate();
    setReaderId((id) => id + 1);
    setState({ step: "idle" });
  }

  const read = (file: File | undefined) => {
    if (!file || state.step === "reading") return;
    requested.current = -1;
    setReport(null);
    name.current = file.name;
    setSteamId("");
    setState({ step: "reading", name: file.name, done: 0, total: file.size });
    send({ type: "file", file });
  };

  const onDrop = (event: DragEvent) => {
    event.preventDefault();
    setIsOver(false);
    read(event.dataTransfer.files[0]);
  };

  const isReading = state.step === "reading";
  const demo = state.step === "ready" ? state.demo : null;
  const bySteamId = demo && steamId.trim() ? demo.players.findIndex((p) => p.steamid === steamId.trim()) : -1;

  return (
    <div onDragOver={(event) => { event.preventDefault(); if (!isReading) setIsOver(true); }}
      onDragLeave={() => setIsOver(false)} onDrop={onDrop} className={isOver ? "rep-over" : ""}>
      <input ref={input} type="file" accept=".dem" hidden data-report="file"
        onChange={(event) => { read(event.target.files?.[0]); event.target.value = ""; }} />
      {state.step !== "ready" && (
        <div className="rep-start">
          <p className="rep-k">CS2 &nbsp; / &nbsp; Online demo checker &nbsp; · &nbsp; Preview</p>
          <h1 id="title">How clean are your <em>strafes?</em></h1>
          <p>Check whether you slowed down in time for the first shot of each burst.</p>
          <div className="rep-drop">
            <div className="rep-target">
              {state.step === "reading" ? (
                <div data-report="reading" role="status">
                  <h2>{state.done >= state.total ? "Scoring first shots…" : "Reading your demo…"}</h2>
                  <progress value={state.done} max={state.total || 1} />
                  <p>{state.name} · {megabytes(state.done)} of {megabytes(state.total)}</p>
                  <button type="button" className="cs-btn-ghost" onClick={cancel}>Cancel</button>
                </div>
              ) : (
                <>
                  <svg width="48" height="48" viewBox="0 0 48 48" fill="none" stroke="currentColor" strokeWidth="2" aria-hidden="true">
                    <path d="M5 29v12h38V29M24 33V6m-12 12L24 6l12 12"/>
                  </svg>
                  <h2>Drop a CS2 .dem file here</h2>
                  <button type="button" onClick={() => input.current?.click()} className="cs-btn">Choose demo</button>
                  {state.step === "error" && (
                    <div role="alert" data-report="error">
                      <p>{state.message}</p>
                      {state.detail && <p>{state.detail}</p>}
                    </div>
                  )}
                </>
              )}
              <p className="rep-muted">Your demo stays in this tab. Nothing is uploaded.</p>
            </div>
            <ol>
              <li><b>Find your name</b><p>Choose your player or paste your SteamID64.</p></li>
              <li><b>Compare your stops</b><p>See how often you were accurate by movement, weapon and round.</p></li>
              <li><b>Review early shots</b><p>Line up your keys and speed with the exact tick you fired.</p></li>
            </ol>
          </div>
          <details>
            <summary>Where do I find my demo?</summary>
            <p>Download a recent match from CS2’s Watch menu. In Steam, browse CS2’s local files and open <code>game/csgo/replays</code>. If you have a compressed file, extract the .dem first.</p>
          </details>
        </div>
      )}
      {state.step === "ready" && demo && (
        <div data-report="ready">
          <div className="rep-row rep-title">
            <div>
              <p className="rep-k">Online demo checker &nbsp; · &nbsp; Preview</p>
              <h1 id="title">{demo.map.replace(/^de_/, "") || "CS2"}</h1>
              <p className="rep-muted" data-report="read">{state.name} · {demo.map} · read in {state.seconds.toFixed(1)} s</p>
            </div>
            <button type="button" onClick={() => input.current?.click()} className="cs-btn-ghost">Change demo</button>
          </div>
          {state.isCutShort && <p className="rep-none">The recording ends abruptly. Only the available portion is scored.</p>}
          {demo.speeds_unavailable ? (
            <p className="rep-none" data-report="speeds-unavailable">
              This demo lacks reliable movement data, so we can't show a score or shot timings. This can happen with older recordings.
            </p>
          ) : demo.most_first_shots < 0 ? (
            <p className="rep-none" data-report="empty">No first shots found in this demo's match.</p>
          ) : (
            <>
              {!demo.shot_records && <p className="rep-none">No shot records in this demo. Scores are based on player speed.</p>}
              <div className="rep-pick">
                <label className="rep-field">
                  <span className="rep-k">Player</span>
                  <select value={player} data-report="player" onChange={(event) => { setSteamId(""); choose(Number(event.target.value)); }}>
                    {demo.players.map((p, index) => (
                      <option key={index} value={index}>{p.name || p.steamid} ({Math.max(0, p.first_shots)} first shots)</option>
                    ))}
                  </select>
                </label>
                <label className="rep-field">
                  <span className="rep-k">or SteamID64</span>
                  <input value={steamId} inputMode="numeric" placeholder="7656…"
                    onChange={(event) => {
                      const value = event.target.value;
                      setSteamId(value);
                      const found = demo.players.findIndex((p) => p.steamid === value.trim());
                      if (found >= 0 && found !== player) choose(found);
                    }} />
                </label>
                <p className="rep-muted" role="status">{steamId.trim() && bySteamId < 0 ? "No match. Showing the selected player." :
                  player === demo.most_first_shots && !steamId && "Starts with the player who took the most first shots."}</p>
              </div>
              {report && <Player key={player} report={report} demo={demo} />}
            </>
          )}
        </div>
      )}
    </div>
  );
}
