# Upstream sync

`plugin/` is CS Demo Manager's `cs2-server-plugin/` folder, imported with `git subtree` so its history and authorship are kept.

- Upstream: https://github.com/akiver/cs-demo-manager
- Imported from: `main` @ `cdb45a8` (2 Nov 2026), split commit `afd65d6`

## Pulling upstream changes

Splitting needs a full clone of CSDM. It walks the whole history, which takes about 10 minutes.

```bash
git -C ../upstream/cs-demo-manager pull
git -C ../upstream/cs-demo-manager subtree split --prefix=cs2-server-plugin -b split/cs2-server-plugin
git subtree pull --prefix=plugin ../upstream/cs-demo-manager split/cs2-server-plugin
```

Then update `.gitmodules` if upstream added or moved submodules, since the split doesn't carry `.gitmodules`.

## Rules that keep rebases cheap

- New code goes in new `hud_*` files.
- Upstream files get only small hook points, guarded by the `HUD_MINIMAL` build flag.
- Fixes useful to CSDM, such as #1458, go upstream as PRs from a separate plain fork, `kauffinger/cs-demo-manager`.

## Release age

Pin submodules, Actions and tools to releases at least 3 days old.
