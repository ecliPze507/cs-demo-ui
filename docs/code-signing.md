# Code signing and release integrity

**Releases aren't code-signed yet,** so Windows SmartScreen may warn the first time `hud-launcher.exe` runs. Every release can be checked against its checksums; releases built while the repository is public also against GitHub build attestations.

## How releases are built

- **Only GitHub Actions builds release files,** from a version tag, in [`release.yml`](../.github/workflows/release.yml). Locally built binaries are never published.
- **Every input is pinned:** Actions and submodules by commit, the Go toolchain by version (`GOTOOLCHAIN`, downloaded and checked against Go's checksum database), Go modules by `go.sum`. All were at least 3 days old when adopted.
- **Every build runs twice,** in two folders, and must produce byte-identical `server.dll`, `hud-launcher.exe` and `hud-history.exe`. Nothing in them depends on the machine or folder: the same tag with the same compilers gives the same bytes.
- **Each release lists what built it:** commit, runner image, MSVC, Windows SDK and Go versions, and the three binaries' hashes.
- **Releases start as drafts.** A person reviews and publishes each one.

## Checking a download

- **Checksums:** `SHA256SUMS.txt` lists every file on the release page.
- **The launcher's check:** `hud-launcher --version` prints the SHA-256 of the only `server.dll` it installs and the only `hud-history.exe` it runs. It refuses any other (without `hud-history.exe`, the graph keeps only what was watched after a seek).
- **Attestations,** for releases built while the repository is public:

  ```bash
  gh attestation verify server.dll -R kauffinger/cs-demo-ui
  gh attestation verify hud-launcher.exe -R kauffinger/cs-demo-ui
  gh attestation verify hud-history.exe -R kauffinger/cs-demo-ui
  gh attestation verify cs-demo-ui-1.0.0-windows-x64.zip -R kauffinger/cs-demo-ui
  ```

  The SBOM (third-party code inside) is attested to the binaries too: add `--predicate-type https://cyclonedx.org/bom`.

  On this GitHub plan only public repositories get attestations, and the repository went private again on 3 Nov 2026. Releases built while it's private have none; their notes and `README.txt` leave this check out.

- **Rebuild it yourself:** check out the release's commit with its submodules and build from a clean `out\` folder (see the README) with the MSVC and Windows SDK versions in its notes, passing `-p:HudVersion=<version>` to the launcher build. You get the same `server.dll` and `hud-launcher.exe`, byte for byte (checked 3 Nov 2026: a local Build Tools install matched CI). Incremental builds can differ in the build-hash fields. `tools\history\build.ps1` gives the same `hud-history.exe` on any machine with Go 1.21 or later; it fetches the pinned toolchain itself.

## Code signing plan

After v1.0 the project will apply to the [SignPath Foundation](https://signpath.org) for free open-source code signing, which needs the repository public again.

- **Disclosure:** `server.dll` is built against Valve's Source 2 SDK headers, which aren't open source (see [THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md)). The application will say so up front.
- **If the DLL can't be signed,** only `hud-launcher.exe` will be.
- **If neither can,** releases stay unsigned and attested.

Once signing is in place, this page will carry SignPath's required statement and the signing roles:

- Free code signing provided by SignPath.io, certificate by SignPath Foundation.
- Committers, reviewers and approvers: Konstantin Auffinger (kauffinger).
- Every signing request is approved by hand.

## Privacy

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it. None of `hud-launcher.exe`, `server.dll` and `hud-history.exe` links a networking library; CI checks this on every build. `hud-history.exe` is Go, where networking would be Go's own `net` package, not a DLL: its build leaves out the demo parser's live-broadcast reader (the only code that used `net`) and fails if any `net` package remains.

Local files it writes:

- `%LOCALAPPDATA%\cs-demo-ui\sessions\`: a journal while a session runs, deleted afterwards.
- `%LOCALAPPDATA%\cs-demo-ui\history\`: what `hud-history.exe` read from the five newest demos, up to about 60 MB each, for the graph after a seek.
- `<demo>.kills.xlsx` next to the demo (or in `%LOCALAPPDATA%\cs-demo-ui\sheets\`): the kill sheet, one row per kill, written by `server.dll` when the panel's menu asks for it, or by `hud-launcher --sheet`; never over an existing one.
- `game\csgo\cs_demo_ui\`: the plugin, removed when CS2 closes.
- `Videos\cs-demo-ui\`, or the `recordings` folder in `hud-launcher.ini`: `startmovie` recordings. CS2 writes them into the plugin folder; the launcher moves them here before removing it.
- `game\bin\win64\csdm.log`: the plugin's log.
- `game\csgo\cfg\csdm_settings.json`: the panel's position and visibility.
- `hud-ticks.csv` and `hud-players.csv` next to `cs2.exe`, only when per-tick logging is on.
