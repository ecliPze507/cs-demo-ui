// Round mode's HUD: score bar with the bomb clock and the defuse count, health, the panel's speed graph, the brief
// before the round and the round-end screen after it.
import { useEffect, useRef, useState } from "react";
import type { ReactNode } from "react";
import { LIMIT, MAX_SPEED, RED_FRACTION, accurateSpeed, judge, speedAt, timingText } from "../../lib/trace";
import { NAME } from "../../lib/credits";
import { BAD, OK, WARN } from "../contract";
import { MAX_SENSITIVITY, MIN_SENSITIVITY, RECENT, STREAK_TO_DEFUSE } from "./game";
import type { RoundGame, Summary } from "./game";

const RELEASES = "https://github.com/kauffinger/cs-demo-ui/releases/latest";
const PRO = judge(0); // KSCERATO's shot, as in the intro
const GRAPH_W = 240;
const GRAPH_H = 56;
const GRAPH_TOP = 240; // u/s at the top of the graph

interface Props {
  game: RoundGame;
  /** Bumped by the game whenever health, streak, clock or status change. */
  version: number;
  feed: ReactNode;
  ammo: ReactNode;
  hurt: number;
  /** The mouse was let go mid-round. */
  paused: boolean;
  /** The last first shot's verdict, shown under the crosshair. */
  verdict: { id: number; text: string; ok: boolean } | null;
  onStart: () => void;
  onResume: () => void;
  onSensitivity: (value: number) => void;
  /** Raw mouse counts, or the system's pointer movement; null before the mouse is first captured. */
  raw: boolean | null;
  /** The Raw input setting. */
  rawWanted: boolean;
  onRaw: (on: boolean) => void;
}

const tone = (speed: number) => (accurateSpeed(speed) ? OK : speed >= MAX_SPEED * RED_FRACTION ? BAD : WARN);

/** CS2's mouse settings: sensitivity, on CS2's scale, and raw input. */
interface MouseProps {
  value: number;
  raw: boolean | null;
  rawWanted: boolean;
  onChange: (v: number) => void;
  onRaw: (on: boolean) => void;
}

function Mouse({ value, raw, rawWanted, onChange, onRaw }: MouseProps) {
  const [draft, setDraft] = useState(String(value));
  useEffect(() => setDraft(String(value)), [value]);
  const take = (text: string) => {
    setDraft(text);
    const v = Number(text);
    if (text !== "" && v >= MIN_SENSITIVITY && v <= MAX_SENSITIVITY) onChange(v);
  };
  return (
    <div className="round-sens">
      <label htmlFor="round-sens-range">Sensitivity</label>
      <input
        id="round-sens-range"
        type="range"
        min={MIN_SENSITIVITY}
        max={MAX_SENSITIVITY}
        step={0.01}
        value={value}
        onChange={(e) => take(e.target.value)}
      />
      <input
        type="number"
        aria-label="Sensitivity"
        min={MIN_SENSITIVITY}
        max={MAX_SENSITIVITY}
        step={0.01}
        value={draft}
        onChange={(e) => take(e.target.value)}
        onBlur={() => setDraft(String(value))}
      />
      <label htmlFor="round-raw">Raw input</label>
      <input id="round-raw" type="checkbox" checked={rawWanted} onChange={(e) => onRaw(e.target.checked)} />
      <span />
      <p className="round-sens-note">
        {!rawWanted
          ? "Raw input off: the system's pointer speed and acceleration apply."
          : raw === false
            ? "This browser gives no raw input: the system's pointer speed applies."
            : "Raw input: same scale as CS2, use your in-game number."}
      </p>
    </div>
  );
}

export default function RoundHud({
  game,
  version,
  feed,
  ammo,
  hurt,
  paused,
  verdict,
  onStart,
  onResume,
  onSensitivity,
  raw,
  rawWanted,
  onRaw,
}: Props) {
  const graph = useRef<HTMLCanvasElement>(null);
  const speedText = useRef<HTMLElement>(null);
  const word = useRef<HTMLElement>(null);
  const [copied, setCopied] = useState(false);

  // The graph and the speed follow every frame, outside React.
  useEffect(() => {
    const c = graph.current;
    const ctx = c?.getContext("2d");
    if (!c || !ctx) return;
    const pr = Math.min(2, window.devicePixelRatio || 1);
    c.width = GRAPH_W * pr;
    c.height = GRAPH_H * pr;
    const y = (v: number) => GRAPH_H - (Math.min(v, GRAPH_TOP) / GRAPH_TOP) * (GRAPH_H - 2) - 1;
    let raf = 0;
    const draw = () => {
      raf = requestAnimationFrame(draw);
      const s = game.recent;
      ctx.setTransform(pr, 0, 0, pr, 0, 0);
      ctx.clearRect(0, 0, GRAPH_W, GRAPH_H);
      ctx.strokeStyle = "rgb(163 227 91 / 0.55)";
      ctx.setLineDash([4, 4]);
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(0, Math.round(y(LIMIT)) + 0.5);
      ctx.lineTo(GRAPH_W, Math.round(y(LIMIT)) + 0.5);
      ctx.stroke();
      ctx.setLineDash([]);
      ctx.lineWidth = 1.5;
      const step = GRAPH_W / (RECENT - 1);
      const x0 = GRAPH_W - (s.length - 1) * step;
      for (let i = 1; i < s.length; i++) {
        ctx.strokeStyle = tone(s[i]);
        ctx.beginPath();
        ctx.moveTo(x0 + (i - 1) * step, y(s[i - 1]));
        ctx.lineTo(x0 + i * step, y(s[i]));
        ctx.stroke();
      }
      const v = game.speed;
      if (speedText.current) speedText.current.textContent = String(Math.round(v));
      if (word.current) {
        word.current.textContent = accurateSpeed(v) ? "ACCURATE" : "MOVING";
        word.current.style.setProperty("color", tone(v));
      }
    };
    raf = requestAnimationFrame(draw);
    return () => cancelAnimationFrame(raf);
  }, [game]);

  useEffect(() => setCopied(false), [game.status]);

  const live = game.status === "live";
  const summary = game.status === "won" || game.status === "lost" ? game.summary() : null;
  void version;

  const copy = async (s: Summary) => {
    try {
      await navigator.clipboard.writeText(resultText(s));
      setCopied(true);
    } catch {
      setCopied(false);
    }
  };

  return (
    <div className="hud round-hud">
      <div className="scorebar" data-no-shoot>
        <div className="team ct">
          <b>{game.kills}</b>
          <span>Kills</span>
        </div>
        <div className={`clock planted${live && game.seconds <= 10 ? " hot" : ""}`}>
          <Bomb />
          <span>{`0:${String(game.seconds).padStart(2, "0")}`}</span>
        </div>
        <div className="team t">
          <b>{game.moving}</b>
          <span>Moving</span>
        </div>
      </div>

      <div className="round-defuse" data-no-shoot>
        <span>Defuse</span>
        {Array.from({ length: STREAK_TO_DEFUSE }, (_, i) => (
          <i key={i} className={i < game.streak ? "on" : ""} />
        ))}
      </div>

      {feed}

      <div className="round-panel" data-no-shoot aria-hidden="true">
        <canvas ref={graph} />
        <p>
          <b ref={speedText}>0</b>
          <small>u/s</small>
          <em ref={word}>ACCURATE</em>
        </p>
      </div>

      <div className="round-hp" data-no-shoot>
        <svg viewBox="0 0 20 20" aria-hidden="true">
          <path d="M7 2h6v5h5v6h-5v5H7v-5H2V7h5z" fill="currentColor" />
        </svg>
        <b className={game.hp <= 30 ? "low" : ""}>{game.hp}</b>
      </div>

      {ammo}

      {hurt > 0 && <div key={hurt} className="round-hurt" aria-hidden="true" />}

      {verdict && (
        <p key={verdict.id} className={`round-verdict ${verdict.ok ? "tone-ok" : "tone-warn"}`} aria-hidden="true">
          {verdict.text}
        </p>
      )}

      {paused && (
        <section className="round-brief" data-no-shoot aria-labelledby="round-paused">
          <h1 id="round-paused" className="intro-title">
            Paused
          </h1>
          <div className="accept">
            <button className="cs-btn accept-btn" onClick={onResume} autoFocus>
              Resume
            </button>
          </div>
          <p className="intro-hint">
            or press <span className="cs-key">Enter</span>
          </p>
          <p className="hud-cta">
            <a className="cs-btn-ghost" href="/">
              Cancel round
            </a>
          </p>
          <Mouse value={game.sensitivity} raw={raw} rawWanted={rawWanted} onChange={onSensitivity} onRaw={onRaw} />
        </section>
      )}

      {game.status === "ready" && (
        <section className="round-brief" data-no-shoot aria-labelledby="round-title">
          <p className="cs-eyebrow">Radio · The bomb has been planted</p>
          <h1 id="round-title" className="intro-title">
            Defuse it
          </h1>
          <p className="round-rules">
            {STREAK_TO_DEFUSE} accurate first-shot kills in a row defuse the bomb. A first shot on the move resets the
            count.
          </p>
          <p className="round-rules">
            Move with <span className="cs-key">W</span> <span className="cs-key">A</span>{" "}
            <span className="cs-key">S</span> <span className="cs-key">D</span>, aim with the mouse. Peek, stop, then
            shoot. Take cover when the arrow turns red.
          </p>
          <div className="accept">
            <button className="cs-btn accept-btn" onClick={onStart} autoFocus>
              Start round
            </button>
          </div>
          <p className="intro-hint">
            or press <span className="cs-key">Enter</span>
          </p>
          <Mouse value={game.sensitivity} raw={raw} rawWanted={rawWanted} onChange={onSensitivity} onRaw={onRaw} />
          <p className="round-note">
            CS2's ground movement at 64 tick. Each first shot judged by the panel's rule. <span className="cs-key">Esc</span>{" "}
            pauses.
          </p>
          <p className="round-touch">Needs a keyboard and a mouse.</p>
          <p className="hud-cta">
            <a className="cs-btn-ghost" href="/">
              Home
            </a>
          </p>
        </section>
      )}

      {summary && (
        <section className="round-over" data-no-shoot aria-labelledby="round-over-title">
          <div className={`round-end ${summary.ending === "defused" ? "ok" : "bad"}`}>
            <p id="round-over-title" className="round-end-title">
              {summary.ending === "defused" ? "Bomb defused" : summary.ending === "dead" ? "You died" : "Bomb exploded"}
            </p>
            <p className="round-end-line">
              {summary.ending === "defused" ? "Counter-terrorists win · MVP: you" : "Terrorists win"}
            </p>
          </div>
          <dl className="round-stats">
            <dt>First shots accurate</dt>
            <dd>
              {summary.accurate} of {summary.firstShots}
            </dd>
            <dt>Closest to the stop</dt>
            <dd>
              {summary.best === null ? "none accurate" : summary.best === 0 ? "stopped just before" : `stopped ${summary.best} ms before`}
              <small>
                KSCERATO: {timingText(PRO)}, {speedAt(0).toFixed(1)} u/s
              </small>
            </dd>
            {summary.early !== null && (
              <>
                <dt>Shots on the move</dt>
                <dd>{summary.early} ms too early on average</dd>
              </>
            )}
            <dt>Kills</dt>
            <dd>
              {summary.kills}
              {summary.heads > 0 && <small>{summary.heads} in the head</small>}
            </dd>
            <dt>Health left</dt>
            <dd>{summary.hp}</dd>
            <dt>Time</dt>
            <dd>{summary.seconds} s</dd>
          </dl>
          <p className="hud-cta">
            <button className="cs-btn" onClick={onStart} autoFocus>
              Play again
            </button>
            <button className="cs-btn-ghost" onClick={() => void copy(summary)}>
              {copied ? "Copied" : "Copy result"}
            </button>
            <a className="cs-btn-ghost" href={RELEASES}>
              Download the panel
            </a>
            <a className="cs-btn-ghost" href="/">
              Home
            </a>
          </p>
        </section>
      )}
    </div>
  );
}

function resultText(s: Summary): string {
  const how =
    s.ending === "defused" ? `Bomb defused in ${s.seconds} s` : s.ending === "dead" ? "Died" : "The bomb exploded";
  const best = s.best === null ? "" : `, closest stopped ${s.best} ms before (KSCERATO: ${timingText(PRO)})`;
  return `${NAME} round: ${how}. ${s.accurate} of ${s.firstShots} first shots accurate${best}. ${location.origin}/?mode=round`;
}

function Bomb() {
  return (
    <svg className="bomb" viewBox="0 0 20 20" aria-hidden="true">
      <rect x="2" y="6" width="16" height="11" fill="none" stroke="currentColor" strokeWidth="2" />
      <path d="M6 6V3h8v3M6 10h3M11 10h3M6 13h8" stroke="currentColor" strokeWidth="2" fill="none" />
    </svg>
  );
}
