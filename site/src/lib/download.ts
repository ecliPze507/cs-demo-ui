import { GITHUB, RELEASE_API, RELEASES, ZIP } from "../panorama/site";

const start = document.querySelector<HTMLAnchorElement>(".hm-launch a")!;
const download = document.querySelector<HTMLAnchorElement>("#download-zip")!;
const sums = document.querySelector<HTMLAnchorElement>("#download-sums")!;
const accessNote = document.querySelector<HTMLElement>("#private-release")!;
const status = document.querySelector<HTMLElement>("#download-status")!;

// Resolve while the explanation is open. Pin the ZIP and its checksum to one
// release, even if a newer build ships between clicks. Never follow URLs from JSON.
async function releaseFiles(signal: AbortSignal) {
  const latest = { base: RELEASES + "/download", name: ZIP };
  try {
    const response = await fetch(RELEASE_API, { signal, credentials: "omit", referrerPolicy: "no-referrer" });
    // The last release before the stable filename is private. GitHub returns
    // 404 to anonymous API requests, even for signed-in website visitors.
    if (response.status === 404) {
      return { base: GITHUB + "/releases/download/v1.14.1", name: "cs-demo-ui-1.14.1-windows-x64.zip", restricted: true };
    }
    if (!response.ok) return latest;
    const { tag_name: tag, assets } = await response.json();
    if (typeof tag !== "string" || !/^v\d+\.\d+\.\d+$/.test(tag)) return latest;
    const names = new Set(assets.map((asset: { name: string }) => asset.name));
    const name = names.has(ZIP) ? ZIP : `cs-demo-ui-${tag.slice(1)}-windows-x64.zip`;
    if (names.has(name) && names.has("SHA256SUMS.txt")) {
      return { base: GITHUB + "/releases/download/" + tag, name };
    }
  } catch {
    // Offline, blocked or rate-limited metadata must not delay the button.
  }
  return latest;
}

let cancel: AbortController | undefined;
function updateDownload() {
  const open = location.hash === "#cope" || location.hash === "#safe";
  start.setAttribute("aria-expanded", String(open));
  if (!open) {
    cancel?.abort();
    cancel = undefined;
    download.removeAttribute("href");
    download.setAttribute("aria-disabled", "true");
    status.textContent = "";
    return;
  }
  if (cancel) return;
  cancel = new AbortController();
  const { signal } = cancel;
  const deadline = performance.now() + 10_000;
  let url = RELEASES + "/download/" + ZIP;
  download.hidden = false;
  status.textContent = "The Windows download will unlock in 10 seconds.";
  sums.removeAttribute("href");
  accessNote.hidden = true;
  releaseFiles(signal).then(files => {
    if (signal.aborted || download.hasAttribute("href")) return;
    accessNote.hidden = !("restricted" in files);
    url = files.base + "/" + files.name;
    sums.href = files.base + "/SHA256SUMS.txt";
  });

  function tick() {
    if (signal.aborted) return;
    const remaining = deadline - performance.now();
    if (remaining > 0) {
      const seconds = Math.ceil(remaining / 1000);
      download.textContent = `Download available in ${seconds}s`;
      window.setTimeout(tick, Math.ceil(remaining - (seconds - 1) * 1000));
      return;
    }
    if (!sums.hasAttribute("href")) sums.href = RELEASES + "/download/SHA256SUMS.txt";
    download.href = url;
    download.removeAttribute("aria-disabled");
    download.textContent = "I understand, download anyway";
    status.textContent = "The Windows download is ready.";
  }
  tick();
}

window.addEventListener("hashchange", updateDownload);
updateDownload();
