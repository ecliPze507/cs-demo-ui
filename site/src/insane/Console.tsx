import { useEffect, useRef, useState } from "react";
import type { SubmitEvent } from "react";

const commands = [
  "noclip [0|1]       toggle free flight",
  "play               open round mode",
  "mp_restartgame 1   restart the round in one second",
  "disconnect         leave the round",
  "sensitivity N      round mouse sensitivity",
  "volume [0-1]       master volume",
  "snd_mute           mute sound",
  "snd_unmute         enable sound",
  "sv_cheats [0|1]    toggle scene chaos",
  "demo_gototick N    speed at tick 195213-195315",
  "csdm_ui            open the panel",
  "download           the latest release",
  "bomb               plant again",
  "rush_b             toggle chaos",
  "cope               check an excuse",
  "paris              light up the tower",
  "posture_check      check your posture",
  "kill               restart immediately",
  "echo TEXT          print text",
  "clear              clear the log",
  "find TEXT          search commands",
  "help               list commands",
];

export function commandHelp(query: string) {
  const matches = commands.filter(line => line.toLowerCase().includes(query.toLowerCase()));
  return matches.length ? matches : [`No commands matching "${query}".`];
}

interface Props {
  open: boolean;
  onCommand: (command: string) => string[];
  onClose: () => void;
  onKey: () => void;
}

const GREETING = [
  "COPE developer console",
  "Type help or press Tab to complete a command.",
];

export default function Console({ open, onCommand, onClose, onKey }: Props) {
  const [lines, setLines] = useState<string[]>(GREETING);
  const [value, setValue] = useState("");
  const history = useRef<string[]>([]);
  const cursor = useRef(0);
  const input = useRef<HTMLInputElement>(null);
  const log = useRef<HTMLDivElement>(null);

  useEffect(() => {
    if (open) input.current?.focus();
    else setValue("");
    cursor.current = history.current.length;
  }, [open]);
  useEffect(() => {
    log.current?.scrollTo(0, log.current.scrollHeight);
  }, [lines, open]);

  const submit = (e: SubmitEvent) => {
    e.preventDefault();
    const command = value;
    setValue("");
    if (!command.trim()) return;
    history.current = [...history.current, command].slice(-100);
    cursor.current = history.current.length;
    const out = onCommand(command);
    if (out[0] === "\u0000clear") setLines([]);
    else setLines((l) => [...l, `] ${command}`, ...out].slice(-200));
  };

  if (!open) return null;
  const prefix = value.trimStart().toLowerCase();
  const matches = prefix ? commands.filter(line => line.startsWith(prefix)) : [];

  return (
    <div className="console" role="dialog" aria-label="Console" data-no-shoot>
      <div className="console-bar">
        <span>Console</span>
        <button onClick={onClose} aria-label="Close the console">
          ×
        </button>
      </div>
      <div className="console-log" ref={log}>
        {lines.map((l, i) => (
          <p key={i} className={l.startsWith("] ") ? "echo" : ""}>
            {l}
          </p>
        ))}
      </div>
      <form onSubmit={submit} className="console-form">
        <span aria-hidden="true">]</span>
        <input
          ref={input}
          value={value}
          spellCheck={false}
          autoComplete="off"
          aria-label="Command"
          onChange={(e) => {
            setValue(e.target.value.replace(/[`~^]/g, ""));
            onKey();
          }}
          onKeyDown={(e) => {
            if (e.key === "Escape") {
              e.stopPropagation();
              onClose();
            }
            if (e.key === "Tab" && !e.shiftKey && matches.length) {
              e.preventDefault();
              setValue(matches[0].split(" ")[0] + " ");
            }
            if (e.key === "ArrowUp" && history.current.length) {
              e.preventDefault();
              cursor.current = Math.max(0, cursor.current - 1);
              setValue(history.current[cursor.current] ?? "");
            }
            if (e.key === "ArrowDown" && history.current.length) {
              e.preventDefault();
              cursor.current = Math.min(history.current.length, cursor.current + 1);
              setValue(history.current[cursor.current] ?? "");
            }
          }}
        />
      </form>
      {matches.length > 0 && (
        <div className="console-matches">
          {matches.slice(0, 5).map(line => (
            <button key={line} onClick={() => {
              setValue(line.split(" ")[0] + " ");
              input.current?.focus();
            }}>{line}</button>
          ))}
        </div>
      )}
    </div>
  );
}
