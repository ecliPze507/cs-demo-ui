import { MEANING, NAME } from "../lib/credits";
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
        <div className="landing-logo" title={MEANING}>
          <svg viewBox="0 0 42 42" aria-hidden="true">
            <circle cx="21" cy="21" r="15" strokeWidth="3" />
            <path d="M21 0V12 M21 30V42 M0 21H12 M30 21H42 M19 21H23" strokeWidth="4" />
          </svg>
          {NAME}
        </div>
        <nav aria-label="Demo tools">
          <a href="/guide/">Guide</a>
          <a href="/report/">Demo report</a>
          <a className="landing-download" href={download}>
            <svg viewBox="0 0 20 20" aria-hidden="true">
              <path d="M10 1V13 M5 8L10 13L15 8 M2 13V18H18V13" />
            </svg>
            Download <span>for Windows</span>
          </a>
        </nav>
      </header>
      <div className="landing-copy">
        <p className="landing-kicker">CS2 &amp; CS:GO <i /> Demo analyzer</p>
        <h1>Still <em>moving?</em></h1>
        <p className="landing-deck">
          Check your speed at the exact tick you fired. See how many milliseconds stood between you and an accurate shot.
        </p>
        <div className="landing-actions">
          <a href={play ?? "#download"}>
            <svg viewBox="0 0 16 18" aria-hidden="true"><path d="M1 1L15 9L1 17Z" /></svg>
            {play ? "Play a round" : "Explore COPE"}
          </a>
          {onDemo ? (
            <button onClick={onDemo} aria-label="Counter-strafe" title="Watch the counter-strafe demo (A then D)">
              <svg viewBox="0 0 24 20" aria-hidden="true">
                <path d="M1 10H6L10 2L14 18L18 10H23" />
              </svg>
              Counter-strafe
            </button>
          ) : (
            <a href="/plain/">Plain page</a>
          )}
        </div>
      </div>
      <div className="landing-location">
        <svg viewBox="0 0 20 24" aria-hidden="true">
          <path d="M18 9Q18 14 10 22Q2 14 2 9A8 8 0 0 1 18 9Z" />
          <circle cx="10" cy="9" r="3" />
        </svg>
        Paris <i /> Courtyard
      </div>
    </div>
  );
}
