import { RELEASES, ZIP } from "../panorama/site";

const start = document.querySelector<HTMLAnchorElement>(".hm-launch a")!;
const download = document.querySelector<HTMLAnchorElement>("#download-zip")!;
const status = document.querySelector<HTMLElement>("#download-status")!;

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
  download.hidden = false;
  status.textContent = "The Windows download will unlock in 10 seconds.";

  function tick() {
    if (signal.aborted) return;
    const remaining = deadline - performance.now();
    if (remaining > 0) {
      const seconds = Math.ceil(remaining / 1000);
      download.textContent = `Download available in ${seconds}s`;
      window.setTimeout(tick, Math.ceil(remaining - (seconds - 1) * 1000));
      return;
    }
    download.href = RELEASES + "/download/" + ZIP;
    download.removeAttribute("aria-disabled");
    download.textContent = "I understand, download anyway";
    status.textContent = "The Windows download is ready.";
  }
  tick();
}

window.addEventListener("hashchange", updateDownload);
updateDownload();
