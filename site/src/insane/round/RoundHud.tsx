// Round mode's HUD: score bar with the bomb clock and the defuse count, health, the panel's speed graph, the brief
// before the round and the round-end screen after it.
import { useEffect, useRef, useState } from "react";
import type { ReactNode } from "react";
import { LIMIT, MAX_SPEED, RED_FRACTION, accurateSpeed, judge, speedAt, timingText } from "../../lib/trace";
import { local } from "../../lib/storage";
import { NAME } from "../../lib/credits";
import { DOWNLOAD, INSANE } from "../../panorama/site";
import { BAD, OK, WARN } from "../contract";
import { MAX_MULTIPLIER, BOMB_SECONDS, MAX_SENSITIVITY, MIN_SENSITIVITY, RECENT, STREAK_TO_DEFUSE } from "./game";
import type { RoundGame, Summary } from "./game";

const PRO = judge(0); // KSCERATO's shot, as in the intro
const GRAPH_W = 240;
const GRAPH_H = 56;
const GRAPH_TOP = 240; // u/s at the top of the graph

interface Props {
  game: RoundGame;
  waiting: string | null;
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
  waiting,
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
  const rush = game.mode === "rush";
  const recordKey = "csdu-best-" + game.mode;
  const [record, setRecord] = useState(() => Number(local.get(recordKey)) || 0);
  const [newBest, setNewBest] = useState(false);
  const dot = useRef<SVGCircleElement>(null);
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
      if (dot.current) {
        const { x, y, visible } = game.radar;
        const scale = 43 / Math.max(48, Math.hypot(x, y));
        dot.current.style.opacity = visible ? "1" : "0";
        dot.current.setAttribute("cx", String(x * scale));
        dot.current.setAttribute("cy", String(y * scale));
      }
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

  useEffect(() => {
    setCopied(false);
    setNewBest(false);
    const previous = Number(local.get(recordKey)) || 0;
    const value = rush ? game.score : Math.round(game.time * 10) / 10;
    if (game.status === "won" && value > 0 && (!previous || (rush ? value > previous : value < previous))) {
      setRecord(value);
      setNewBest(true);
      local.set(recordKey, String(value));
    } else setRecord(previous);
  }, [game, game.status, recordKey, rush]);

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
    <div className="hud round-hud" data-live={live && !paused}>
      <svg className="round-radar" viewBox="-52 -52 104 104" aria-label="Cutout radar">
        <circle r="49" fill="#070e19cc" stroke="#ffffff55" />
        <path d="M0 0 -33 -36 A49 49 0 0 1 33 -36Z" fill="#b5dbff26" />
        <circle r="25" fill="none" stroke="#ffffff35" />
        <path d="M-49 0H49 M0 -49V49" stroke="#ffffff35" />
        <path d="M0 -5 4 4 0 2 -4 4Z" fill="white" />
        <circle ref={dot} r="3.5" fill="#ffb332" stroke="#fff1bc" opacity="0" />
      </svg>
      <div className="scorebar" data-no-shoot>
        <div className="team ct">
          <b>{game.kills}</b>
          <span>Kills</span>
        </div>
        <div className={`clock planted${live && game.seconds <= 10 ? " hot" : ""}`}>
          {!rush && <Bomb />}
          <span>{`0:${String(game.seconds).padStart(2, "0")}`}</span>
        </div>
        <div className="team t">
          <b>{rush ? game.score : game.moving}</b>
          <span>{rush ? "Points" : "Moving"}</span>
        </div>
      </div>

      <div className="round-defuse" data-no-shoot>
        <span>{rush ? `Combo ×${Math.max(1, Math.min(MAX_MULTIPLIER, game.streak))}` : "Defuse"}</span>
        {Array.from({ length: rush ? MAX_MULTIPLIER : STREAK_TO_DEFUSE }, (_, i) => (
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

      {!rush && <div className="round-hp" data-no-shoot>
        <svg viewBox="0 0 20 20" aria-hidden="true">
          <path d="M7 2h6v5h5v6h-5v5H7v-5H2V7h5z" fill="currentColor" />
        </svg>
        <b className={game.hp <= 30 ? "low" : ""}>{game.hp}</b>
      </div>}

      {ammo}

      {hurt > 0 && <div key={hurt} className="round-hurt" aria-hidden="true" />}

      {verdict?.ok && live && (
        <svg key={verdict.id} className="round-hit" viewBox="-20 -20 40 40" aria-hidden="true">
          <path d="M-17 -17L-9 -9 M17 -17L9 -9 M-17 17L-9 9 M17 17L9 9" />
        </svg>
      )}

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
            <a className="cs-btn-ghost" href={INSANE}>
              Cancel round
            </a>
          </p>
          <Mouse value={game.sensitivity} raw={raw} rawWanted={rawWanted} onChange={onSensitivity} onRaw={onRaw} />
        </section>
      )}

      {game.status === "ready" && (
        <section className="round-brief round-lobby" data-no-shoot aria-labelledby="round-title">
          <div className="round-menu">
            <p className="round-map">Paris &nbsp; / &nbsp; Courtyard &nbsp; · &nbsp; {BOMB_SECONDS} s</p>
            <h1 id="round-title">{rush ? "Score Rush" : "Defuse"}</h1>
            <div className="round-modes" role="group" aria-label="Challenge">
              {(["defuse", "rush"] as const).map((mode) => (
                <button key={mode} aria-pressed={game.mode === mode} onClick={() => game.select(mode)}>
                  {mode === "defuse" ? "01　Defuse" : "02　Score Rush"}
                </button>
              ))}
            </div>
            <p className="round-rules">
              {rush
                ? "Accurate first-shot hits earn 100 points, or 150 for a headshot. Chain hits for up to 5×. Miss, fire on the move or take a hit and the combo resets."
                : `Land ${STREAK_TO_DEFUSE} accurate first-shot kills to defuse the bomb. A first shot on the move resets your progress. Use the crates for cover.`}
            </p>
            <p className="round-guide">Use <span className="cs-key">WASD</span> to peek. Stop, then click. Take cover when the arrow turns red. <span className="cs-key">Esc</span> pauses.</p>
            <p className="round-record">Personal best　<b>{record ? record + (rush ? " pts" : " s") : "—"}</b></p>
            <button className="cs-btn" onClick={onStart} disabled={!!waiting} autoFocus>
              {waiting ?? <>Start round <span className="cs-key">Enter</span></>}
            </button>
            <a className="cs-btn-ghost" href={INSANE}>Home</a>
            <details>
              <summary>Mouse settings</summary>
              <Mouse value={game.sensitivity} raw={raw} rawWanted={rawWanted} onChange={onSensitivity} onRaw={onRaw} />
            </details>
            <p className="round-touch">Needs a keyboard and a mouse.</p>
          </div>
        </section>
      )}

      {summary && (
        <section className="round-over" data-no-shoot aria-labelledby="round-over-title">
          <div className={`round-end ${rush || summary.ending === "defused" ? "ok" : "bad"}`}>
            <p id="round-over-title" className="round-end-title">
              {rush ? `${summary.score} pts` : summary.ending === "defused" ? "Bomb defused" : summary.ending === "dead" ? "You died" : "Bomb exploded"}
            </p>
            <p className="round-end-line">
              {newBest ? "New personal best" : rush ? "Score Rush complete" : summary.ending === "defused" ? "Counter-terrorists win" : "Terrorists win"}
              {record > 0 && !newBest && ` · Best ${record}${rush ? " pts" : " s"}`}
            </p>
          </div>
          <dl className="round-stats">
            <dt>First shots under {LIMIT} u/s</dt>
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
            <dt>{rush ? "Longest combo" : "Health left"}</dt>
            <dd>{rush ? summary.longest : summary.hp}</dd>
            <dt>Time</dt>
            <dd>{summary.seconds} s</dd>
          </dl>
          <p className="hud-cta">
            <button className="cs-btn" onClick={onStart} autoFocus>
              Play again
            </button>
            <button className="cs-btn-ghost" onClick={() => game.select(game.mode)}>Change mode</button>
            <button className="cs-btn-ghost" onClick={() => void copy(summary)}>
              {copied ? "Copied" : "Copy result"}
            </button>
            <a className="cs-btn-ghost" href={DOWNLOAD}>
              Download the panel
            </a>
            <a className="cs-btn-ghost" href={INSANE}>
              Home
            </a>
          </p>
        </section>
      )}
    </div>
  );
}

function resultText(s: Summary): string {
  if (s.ending === "finished")
    return `${NAME} Score Rush · ${s.score} pts · Best combo ${s.longest} · ${location.origin}${INSANE}?mode=round&challenge=rush`;
  const how =
    s.ending === "defused" ? `Bomb defused in ${s.seconds} s` : s.ending === "dead" ? "Died" : "The bomb exploded";
  const best = s.best === null ? "" : `, closest stopped ${s.best} ms before (KSCERATO: ${timingText(PRO)})`;
  return `${NAME} round: ${how}. ${s.accurate} of ${s.firstShots} first shots accurate${best}. ${location.origin}${INSANE}?mode=round`;
}

function Bomb() {
  return (
    <svg className="bomb" viewBox="0 0 20 20" aria-hidden="true">
      <rect x="2" y="6" width="16" height="11" fill="none" stroke="currentColor" strokeWidth="2" />
      <path d="M6 6V3h8v3M6 10h3M11 10h3M6 13h8" stroke="currentColor" strokeWidth="2" fill="none" />
    </svg>
  );
}
