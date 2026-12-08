// The findings table at the top of docs/validation.md's Findings section, one row per finding:
// | [N](#anchor) | Finding | State | Code |
export interface Finding {
  number: number;
  anchor: string;
  /** The finding's line, split on backticks: odd parts are code. */
  parts: string[];
  state: string;
}

const ROW = /^\| \[(\d+)\]\(#([^)]+)\) \| (.+?) \| (.+?) \|.*\|$/;

export function findings(markdown: string): Finding[] {
  const rows = markdown.split("\n").flatMap((line) => {
    const m = ROW.exec(line.trim());
    if (!m) return [];
    const text = m[3].replace(/\[([^\]]+)\]\([^)]+\)/g, "$1");
    return [{ number: Number(m[1]), anchor: m[2], parts: text.split("`"), state: m[4] }];
  });
  if (rows.length === 0) throw new Error("docs/validation.md: no findings table");
  rows.forEach((row, i) => {
    if (row.number !== i + 1) throw new Error(`docs/validation.md: finding ${i + 1} is missing from the table`);
  });
  return rows;
}
