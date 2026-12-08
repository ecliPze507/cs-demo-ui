import { useEffect, useRef, useState } from "react";
import type { FormEvent } from "react";

interface Props {
  onCommand: (command: string) => string[];
  onClose: () => void;
  onKey: () => void;
}

const GREETING = [
  "cs-demo-ui developer console",
  "Type help for the commands.",
];

export default function Console({ onCommand, onClose, onKey }: Props) {
  const [lines, setLines] = useState<string[]>(GREETING);
  const [value, setValue] = useState("");
  const history = useRef<string[]>([]);
  const cursor = useRef(0);
  const input = useRef<HTMLInputElement>(null);
  const log = useRef<HTMLDivElement>(null);

  useEffect(() => input.current?.focus(), []);
  useEffect(() => {
    log.current?.scrollTo(0, log.current.scrollHeight);
  }, [lines]);

  const submit = (e: FormEvent) => {
    e.preventDefault();
    const command = value;
    setValue("");
    if (command.trim()) history.current = [...history.current, command];
    cursor.current = history.current.length;
    const out = onCommand(command);
    if (out[0] === "\u0000clear") setLines([]);
    else setLines((l) => [...l, `] ${command}`, ...out].slice(-200));
  };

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
            if (e.key === "Escape") onClose();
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
    </div>
  );
}
