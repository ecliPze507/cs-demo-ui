import { MEANING, NAME } from "../lib/credits";
import { CARDS } from "./contract";
import "../styles/landing.css";

interface Props {
  onDemo?: () => void;
  play?: string;
  download: string;
}

export default function Landing({ onDemo, play, download }: Props) {
  return (
    <div className="landing">
      <header className="landing-header">
        <div className="landing-brand">
          <b>{NAME}</b>
          <span>{MEANING}</span>
        </div>
        <nav aria-label="Demo tools">
          <a href="/guide/">Guide</a>
          <a href="/report/">Demo report</a>
        </nav>
      </header>

      <nav className="landing-sections" aria-label="Courtyard cards">
        {CARDS.map((card) => <a key={card.id} href={`#${card.id}`}>{card.title}</a>)}
      </nav>

      <div className="landing-copy">
        <h1 className="hud-title">Were you still moving?</h1>
        <p className="hud-sub">Check your speed at the exact tick you fired in CS2 and CS:GO demos.</p>
        <div className="hud-cta landing-actions">
          <a className="cs-btn" href={download}>Download for Windows</a>
          <a className="cs-btn-ghost" href={play ?? "#download"}>{play ? "Play a round" : "Explore COPE"}</a>
          {onDemo ? (
            <button className="cs-btn-ghost" onClick={onDemo} title="Watch the counter-strafe demo (A then D)">
              Counter-strafe
            </button>
          ) : (
            <a className="cs-btn-ghost" href="/plain/">Plain page</a>
          )}
        </div>
      </div>
    </div>
  );
}
