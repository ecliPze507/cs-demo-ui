const el = (tagName, properties, children) => ({ type: "element", tagName, properties, children });
function head(h2) {
  h2.properties = { ...h2.properties, className: ["sh-title"] };
  return el("header", { className: ["sh"], dataReveal: "" }, [
    h2,
  ]);
}

export default function rehypeHeads() {
  return (tree) => {
    tree.children = tree.children.map((node) => (node.type === "element" && node.tagName === "h2" ? head(node) : node));
  };
}
