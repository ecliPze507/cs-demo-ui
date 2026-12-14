"""Exact keys for linked Windows CI targets on a fresh checkout."""

import hashlib
import os
import subprocess

# Include whole source trees so edits to headers, resources and submodule pins count.
# The other three HUD targets compile sources from the CS2 plugin too.
HUD = ("plugin/", "shared/", "fonts/", ".github/workflows/build.yml")
INPUTS = {
    "hud": HUD,
    "csgo": HUD + ("csgo-plugin/",),
    "tests": HUD + ("tests/", "launcher/core/", "launcher/src/"),
    "preview": HUD + ("tools/hud_preview/", "launcher/core/", "launcher/window/"),
    "upstream": ("plugin/", ".github/workflows/build-upstream.yml"),
}
COMMON = (".github/actions/msvc-cache/", ".github/actions/plugin-deps/", "tools/build.ps1",
          "tools/common.psm1", "tools/ci_targets.py")


def keys(tree, image):
    hashes = {name: hashlib.sha256(image.encode()) for name in INPUTS}
    for entry in tree.rstrip(b"\0").split(b"\0"):
        path = entry.split(b"\t", 1)[1].decode("utf-8")
        # Include root settings MSBuild can discover above a project.
        root_setting = "/" not in path and path.lower().endswith((".props", ".targets", ".rsp", ".gitattributes", ".gitmodules"))
        for name, sources in INPUTS.items():
            if root_setting or path.startswith(COMMON + sources):
                hashes[name].update(b"\0" + entry)
    return {name: f"msvc-{name}-{digest.hexdigest()}" for name, digest in hashes.items()}


if __name__ == "__main__":
    # Git records file names, modes and blob IDs, including gitlinks before checkout of submodules.
    tree = subprocess.check_output(["git", "ls-tree", "-rz", "HEAD"])
    image = "/".join(os.environ[k] for k in ("ImageOS", "ImageVersion", "RUNNER_ARCH"))
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
        for name, key in keys(tree, image).items():
            print(f"{name}={key}", file=output)
