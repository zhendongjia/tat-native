"""Run after rendering: python assemble.py D:/TATNative [--assets-only]."""

import argparse
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from zipfile import ZipFile, ZipInfo


PROMO = Path(__file__).resolve().parent
INSTALLERS = (
    "TatNative-Windows-x64.zip",
    "TatNative-macOS-arm64.zip",
    "TatNative-Ubuntu24.04-x64.tar.gz",
)
SOURCES = ("index.html", "style.css", "app.js", "mark.svg")
TOKEN = "__THREAD_EXAMPLE_JSON__"


def assemble(root: Path, assets_only: bool) -> None:
    work, site = root / "promo-work", root / "site"
    sums = (root / "SHA256SUMS.txt").read_bytes()
    entries = [line.split(maxsplit=1) for line in sums.decode("utf-8-sig").splitlines() if line.strip()]
    hashes = {name.removeprefix("*"): digest.lower() for digest, name in entries}
    if len(entries) != len(INSTALLERS) or set(hashes) != set(INSTALLERS):
        raise ValueError("SHA256SUMS.txt must list exactly the three installers")
    for name in INSTALLERS:
        if sha256((root / name).read_bytes()).hexdigest() != hashes[name]:
            raise ValueError(f"SHA-256 mismatch: {name}")

    (site / "assets").mkdir(parents=True, exist_ok=True)
    (site / "downloads").mkdir(exist_ok=True)
    members = {}

    def add(name: str, data: bytes) -> None:
        dest = site / name
        dest.write_bytes(data)
        if not data or dest.read_bytes() != data:
            raise OSError(f"Empty or incorrect output: {dest}")
        members[name] = sha256(data).digest()

    for name in INSTALLERS:
        add("downloads/" + name, (root / name).read_bytes())
    add("downloads/SHA256SUMS.txt", sums)
    add("downloads/thread-example.zip", (work / "thread-example.zip").read_bytes())
    video = (work / "tat-native.mp4").read_bytes()
    add("assets/tat-native.mp4", video)
    add("assets/poster.jpg", (work / "poster.jpg").read_bytes())
    movie = root / "TAT-Native.mp4"
    movie.write_bytes(video)
    if movie.read_bytes() != video:
        raise OSError(f"Video copy mismatch: {movie}")

    for stem in ("stack", "all", "compare", "edit", "filtered"):
        src = (work if stem == "stack" else work / "shots") / (stem + ".png")
        name = f"assets/{stem}.webp"
        # BGRA avoids YUV subsampling and carries the stack illustration's alpha.
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", src, "-frames:v", "1",
                        "-c:v", "libwebp", "-pix_fmt", "bgra", "-lossless", "1",
                        site / name], check=True)
        members[name] = sha256((site / name).read_bytes()).digest()

    print(f"Prepared {len(members)} assets and downloads in {site}")
    if assets_only:
        return

    lines = (PROMO.parent / "examples/thread.txt").read_text(encoding="utf-8").splitlines()
    for name in SOURCES:
        data = (PROMO / "site" / name).read_bytes()
        if name == "app.js":
            js = data.decode("utf-8")
            if len(lines) != 9 or js.count(TOKEN) != 1:
                raise ValueError("Expected nine example lines and one JSON placeholder")
            data = js.replace(TOKEN, json.dumps(lines, ensure_ascii=False)).encode("utf-8")
        add(name, data)

    bundle = root / "TAT-Native-site.zip"
    with ZipFile(bundle, "w") as archive:
        for name in members:
            entry = ZipInfo(name)
            entry.create_system = 3
            entry.external_attr = 0o100644 << 16
            archive.writestr(entry, (site / name).read_bytes())
    with ZipFile(bundle) as archive:
        if archive.namelist() != list(members):
            raise ValueError("Unexpected ZIP entries")
        for name, digest in members.items():
            if sha256(archive.read(name)).digest() != digest:
                raise ValueError(f"ZIP hash mismatch: {name}")
    print(f"Verified {len(members)} files in {bundle}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="directory with promo-work/ and the installers")
    parser.add_argument("--assets-only", action="store_true", help="skip site source files and ZIP")
    args = parser.parse_args()
    assemble(args.root.resolve(), args.assets_only)
