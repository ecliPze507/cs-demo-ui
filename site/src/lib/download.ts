import { RELEASES, ZIP } from "../panorama/site";

const start = document.querySelector<HTMLAnchorElement>(".hm-launch a")!;
const download = document.querySelector<HTMLAnchorElement>("#download-zip")!;
const status = document.querySelector<HTMLElement>("#download-status")!;
const verify = document.querySelector<HTMLDetailsElement>("#verify-zip")!;

const waitSeconds = 10;
let cancel: AbortController | undefined;
function updateDownload() {
  const open = location.hash === "#cope" || location.hash === "#safe";
  start.setAttribute("aria-expanded", String(open));
  if (!open) {
    if (cancel && location.hash === "#start") start.focus({ preventScroll: true });
    cancel?.abort();
    cancel = undefined;
    download.removeAttribute("href");
    download.setAttribute("aria-disabled", "true");
    status.textContent = "";
    return;
  }
  if (location.hash === "#safe") verify.open = true;
  if (cancel) return;
  cancel = new AbortController();
  const { signal } = cancel;
  const deadline = performance.now() + waitSeconds * 1000;
  download.style.setProperty("--wait", `${waitSeconds}s`);
  download.hidden = false;
  status.textContent = `The Windows download will unlock in ${waitSeconds} seconds.`;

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
