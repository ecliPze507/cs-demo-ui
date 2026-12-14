import { GITHUB, RELEASES, ZIP } from "../panorama/site";

const start = document.querySelector<HTMLAnchorElement>(".hm-launch a")!;
const download = document.querySelector<HTMLAnchorElement>("#download-zip")!;
const sums = document.querySelector<HTMLAnchorElement>("#download-sums")!;
const accessNote = document.querySelector<HTMLElement>("#private-release")!;
const status = document.querySelector<HTMLElement>("#download-status")!;

const version = document.querySelector<HTMLElement>("#download-version")!;

// Resolve once per page so the headline, confirmation and checksum agree.
async function latestTag() {
  try {
    const response = await fetch("/api/release", { signal: AbortSignal.timeout(6000) });
    if (response.ok) {
      const tag = await response.text();
      if (/^v\d+\.\d+\.\d+$/.test(tag)) return tag;
    }
  } catch {
    // Metadata is optional. GitHub's latest URLs work without it.
  }
  return "";
}

const release = latestTag();
release.then(tag => { version.textContent = tag ? " " + tag : ""; });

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
  let base = RELEASES + "/download";
  let label = "";
  download.hidden = false;
  status.textContent = "The Windows download will unlock in 10 seconds.";
  sums.removeAttribute("href");
  accessNote.hidden = true;
  release.then(tag => {
    if (signal.aborted || download.hasAttribute("href")) return;
    if (tag) {
      base = GITHUB + "/releases/download/" + tag;
      label = " " + tag;
    }
    accessNote.hidden = !!tag;
    sums.href = base + "/SHA256SUMS.txt";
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
    download.href = base + "/" + ZIP;
    download.removeAttribute("aria-disabled");
    download.textContent = `I understand, download${label} anyway`;
    status.textContent = "The Windows download is ready.";
  }
  tick();
}

window.addEventListener("hashchange", updateDownload);
updateDownload();
