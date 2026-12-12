// Links in the repo's docs, as rendered on the site: a doc the site has goes to its page, anything else in the
// repo goes to GitHub. Paths are relative to docs/.
import path from "node:path";

export const DOC_PAGES = { "how-to-use.md": "/guide/full/", "validation.md": "/validation/full/" };
const REPO = "https://github.com/kauffinger/cs-demo-ui/blob/main/";

function rewrite(url) {
  // The full guide shares the homepage's pre-download explanation.
  if (url === "https://github.com/kauffinger/cs-demo-ui/releases/latest/download/cs-demo-ui-windows-x64.zip") return "/#cope";
  if (/^[a-z][a-z0-9+.-]*:/i.test(url) || url.startsWith("#") || url.startsWith("/")) return url;
  const [file, hash] = url.split("#");
  const repoPath = path.posix.normalize(path.posix.join("docs", file));
  const page = DOC_PAGES[path.posix.relative("docs", repoPath)];
  const target = page ?? REPO + repoPath;
  return hash ? `${target}#${hash}` : target;
}

function visit(node) {
  if (node.type === "link" || node.type === "definition") node.url = rewrite(node.url);
  for (const child of node.children ?? []) visit(child);
}

export default function remarkDocLinks() {
  return (tree) => visit(tree);
}
