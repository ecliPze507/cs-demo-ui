import { defineCollection } from "astro:content";
import { glob } from "astro/loaders";

// The repo's own docs, so the site's guide is the one in the repo.
export const collections = {
  docs: defineCollection({
    loader: glob({ pattern: ["how-to-use.md", "validation.md"], base: "../docs" }),
  }),
};
