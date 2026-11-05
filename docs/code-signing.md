# Code signing and release integrity

**Releases aren't code-signed yet,** so Windows SmartScreen may warn the first time `hud-launcher.exe` runs. Until they are, every release can be checked against its checksums, and releases built while the repository is public also against GitHub build attestations.

## How releases are built

- **Only GitHub Actions builds release files,** from a version tag, in [`release.yml`](../.github/workflows/release.yml). A locally built binary is never published.
- **Every input is pinned:** each Action by commit, each submodule by commit, the Go toolchain by version (`GOTOOLCHAIN`, downloaded and checked against Go's checksum database) and each Go module by `go.sum`, all of them at least 3 days old when adopted.
- **Every build runs twice,** in two different folders, and must produce byte-identical `server.dll`, `hud-launcher.exe` and `hud-history.exe`. Nothing in them depends on the machine or the folder, so the same tag built with the same compilers gives the same bytes.
- **Each release says what built it:** the commit, the runner image, the MSVC, Windows SDK and Go versions, and the hashes of the three binaries.
- **Releases start as drafts.** A person reviews and publishes each one.

## Checking a download

- **Checksums:** `SHA256SUMS.txt` lists every file on the release page.
- **The launcher's own check:** `hud-launcher --version` prints the SHA-256 of the one `server.dll` it accepts and of the one `hud-history.exe` it runs. It refuses to install any other DLL, and to run any other `hud-history.exe` (the graph then keeps only what was watched after a seek).
- **Attestations,** for releases built while the repository is public:

  ```bash
  gh attestation verify server.dll -R kauffinger/cs-demo-ui
  gh attestation verify hud-launcher.exe -R kauffinger/cs-demo-ui
  gh attestation verify hud-history.exe -R kauffinger/cs-demo-ui
  gh attestation verify cs-demo-ui-1.0.0-windows-x64.zip -R kauffinger/cs-demo-ui
  ```

  The SBOM, listing the third-party code inside, is attested to the binaries too: add `--predicate-type https://cyclonedx.org/bom`.

  On this GitHub plan only public repositories get attestations, and the repository went private again on 3 Nov 2026. Releases built while it's private have none, so their notes and `README.txt` leave this check out.

- **Rebuilding it yourself:** check out the release's commit with its submodules and build it from clean (see the README) with the MSVC and Windows SDK versions in its notes. Pass `-p:HudVersion=<version>` to the launcher build. You get the same `server.dll` and `hud-launcher.exe`, byte for byte. This was checked on 3 Nov 2026: a local Build Tools install matched the CI build exactly. Incremental builds can differ in the build-hash fields, so start from a clean `out\` folder. `tools\history\build.ps1` gives the same `hud-history.exe` on any machine with Go 1.21 or later: it fetches the pinned toolchain itself.

## Code signing plan

After v1.0 the project will apply to the [SignPath Foundation](https://signpath.org) for free code signing. That's for open-source projects, so it needs the repository to be public again.

- **Disclosure:** `server.dll` is built against Valve's Source 2 SDK headers, which are not open source (see [THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md)). The application will say so up front.
- **If the DLL can't be signed,** only `hud-launcher.exe` will be.
- **If neither can,** releases stay unsigned and attested.

Once signing is in place, this page will carry SignPath's required statement and the signing roles:

- Free code signing provided by SignPath.io, certificate by SignPath Foundation.
- Committers, reviewers and approvers: Konstantin Auffinger (kauffinger).
- Every signing request is approved by hand.

## Privacy

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it. None of `hud-launcher.exe`, `server.dll` and `hud-history.exe` links a networking library, and CI checks this on every build. `hud-history.exe` is Go, where networking would be Go's own `net` package rather than a DLL: its build leaves out the demo parser's live-broadcast reader, the only code that used it, and fails if any `net` package is still in it.

It writes only these local files:

- `%LOCALAPPDATA%\cs-demo-ui\sessions\`: a journal while a session runs, deleted afterwards.
- `%LOCALAPPDATA%\cs-demo-ui\history\`: what `hud-history.exe` read from the five newest demos, up to about 60 MB each, so the graph keeps the seconds before a seek.
- `game\csgo\cs_demo_ui\`: the plugin, removed when CS2 closes.
- `Videos\cs-demo-ui\`, or the `recordings` folder set in `hud-launcher.ini`: recordings made with CS2's `startmovie` command. CS2 writes them into the plugin folder, and the launcher moves them here before removing that folder.
- `game\bin\win64\csdm.log`: the plugin's log.
- `game\csgo\cfg\csdm_settings.json`: the panel's position and visibility.
- `hud-ticks.csv` and `hud-players.csv` next to `cs2.exe`, only when per-tick logging is switched on.
