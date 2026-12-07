import { defineConfig } from "astro/config";
import react from "@astrojs/react";
import tailwindcss from "@tailwindcss/vite";
import remarkDocLinks from "./src/lib/remark-doc-links.mjs";

export default defineConfig({
  integrations: [react()],
  markdown: { remarkPlugins: [remarkDocLinks], syntaxHighlight: false },
  // A CSP meta tag with hashes for Astro's inline script; frame-ancestors is in public/_headers.
  security: {
    csp: {
      directives: ["default-src 'self'", "img-src 'self' data:", "object-src 'none'", "base-uri 'none'", "form-action 'none'"],
    },
  },
  vite: { plugins: [tailwindcss()] },
});
