// The findings table at the top of docs/validation.md's Findings section, one row per finding:
// | [N](#anchor) | Finding | State | Code |
export interface Finding {
  number: number;
  anchor: string;
  /** The finding's line, split on backticks: odd parts are code. */
  parts: string[];
  state: string;
  /** Listed under Open in the Status section. */
  open: boolean;
}

// The Status section's first bullets: the corpus run and the findings still open.
// - **Corpus:** the 15 demos ... (5 HLTV, 5 matchmaking, 5 FACEIT) pass every check: 64 segments,
//   217,102 eligible ticks (3 Nov 2026, CS2 1.41.9.4 and 1.41.9.5). ...
// - **Open:** [38](#...) ...; [44](#...) ...
export interface Status {
  demos: number;
  sources: string;
  ticks: string;
  date: string;
  builds: string;
  open: number[];
}

export function status(markdown: string): Status {
  const section = markdown.split(/^## /m).find((part) => part.startsWith("Status\n"));
  if (!section) throw new Error("docs/validation.md: no Status section");
  const text = section.replace(/\s+/g, " ");
  const corpus = /\*\*Corpus:\*\* the (\d+) demos [^(]*\(([^)]+)\) pass every check: [^,]+, ([\d,]+) eligible ticks \(([^,]+), (CS2 [^)]+)\)/.exec(text);
  if (!corpus) throw new Error("docs/validation.md: the Status section's Corpus line has changed");
  const open = /\*\*Open:\*\* (.*?)(?= - \*\*|$)/.exec(text);
  if (!open) throw new Error("docs/validation.md: the Status section has no Open line");
  return {
    demos: Number(corpus[1]),
    sources: corpus[2],
    ticks: corpus[3],
    date: corpus[4],
    builds: corpus[5],
    open: Array.from(open[1].matchAll(/\[(\d+)\]\(#/g), (m) => Number(m[1])),
  };
}

const ROW = /^\| \[(\d+)\]\(#([^)]+)\) \| (.+?) \| (.+?) \|.*\|$/;

export function findings(markdown: string): Finding[] {
  const { open } = status(markdown);
  const rows = markdown.split("\n").flatMap((line) => {
    const m = ROW.exec(line.trim());
    if (!m) return [];
    const text = m[3].replace(/\[([^\]]+)\]\([^)]+\)/g, "$1");
    const number = Number(m[1]);
    return [{ number, anchor: m[2], parts: text.split("`"), state: m[4], open: open.includes(number) }];
  });
  if (rows.length === 0) throw new Error("docs/validation.md: no findings table");
  rows.forEach((row, i) => {
    if (row.number !== i + 1) throw new Error(`docs/validation.md: finding ${i + 1} is missing from the table`);
  });
  return rows;
}
