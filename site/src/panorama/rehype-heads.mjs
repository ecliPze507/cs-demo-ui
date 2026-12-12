const el = (tagName, properties, children) => ({ type: "element", tagName, properties, children });
function head(h2, n) {
  const num = String(n).padStart(2, "0");
  h2.properties = { ...h2.properties, className: ["sh-title"] };
  return el("header", { className: ["sh"], dataN: num, dataReveal: "" }, [
    h2,
  ]);
}

export default function rehypeHeads() {
  return (tree) => {
    let n = 0;
    tree.children = tree.children.map((node) => (node.type === "element" && node.tagName === "h2" ? head(node, ++n) : node));
  };
}
