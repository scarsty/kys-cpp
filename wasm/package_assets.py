"""Create content-addressed bundles for the browser's on-demand game filesystem."""

from collections import defaultdict
import gzip
import hashlib
import json
from pathlib import Path
import sys


BUNDLE_LIMIT = 4 * 1024 * 1024
TILE_LIMIT = 512 * 1024


def asset_group(relative):
    folder, *parts = relative.parts
    if not parts:
        return "core",
    if folder == "resource":
        if len(parts) > 2 and parts[0] in ("fight", "eft"):
            return folder, parts[0], parts[1]  # Keep one actor or effect with its frame tables.
        if len(parts) > 2 and parts[1] in ("variants", "connected", "masks", "stances"):
            return folder, parts[0], parts[1]
        return folder, parts[0] if len(parts) > 1 else relative.stem
    if folder == "save":
        stem = relative.stem.lower()
        slot = stem.removeprefix("s").removeprefix("d")
        return folder, slot if slot.isdecimal() else "base"
    if folder == "biomes":
        return folder, relative.suffix
    if folder == "music" and relative.suffix.lower() == ".mp3":
        return folder, relative.name
    if folder == "font":
        return folder, relative.name
    return folder,


def file_order(entry):
    relative = entry[1]
    # A map usually needs neighbouring IDs. Avoid scattering 1, 2, 3 across
    # different downloads when a bank contains thousands of loose files.
    number = relative.stem.split("_", 1)[0]
    return int(number) if number.isdecimal() else -1, relative.as_posix()


def write_bundle(target, category, files):
    data = bytearray()
    entries = []
    for source, relative in files:
        offset = len(data)
        data.extend(source.read_bytes())
        entries.append([relative.as_posix(), offset, len(data) - offset,
                        source.stat().st_mtime_ns // 1_000_000])
    compressed = gzip.compress(data, compresslevel=6, mtime=0)
    digest = hashlib.sha256(compressed).hexdigest()[:24]
    bundle = target / f"{digest}.pack"
    if not bundle.is_file() or bundle.stat().st_size != len(compressed):
        temporary = bundle.with_suffix(".tmp")
        temporary.write_bytes(compressed)
        temporary.replace(bundle)
    return [bundle.name, category, len(compressed), entries]


def package(source, target):
    target.mkdir(parents=True, exist_ok=True)
    groups = defaultdict(list)
    for path in sorted(source.rglob("*")):
        if path.is_file():
            relative = path.relative_to(source)
            # A playable desktop install may already contain personal saves
            # or the scratch DB. Only slot zero belongs in a web release.
            if relative.parts[0].lower() == "save" and relative.as_posix().lower() not in {
                "save/0.zip", "save/0.db", "save/allsin.grp", "save/alldef.grp",
            }:
                continue
            groups[asset_group(relative)].append((path, relative))

    bundles = []
    for group, files in sorted(groups.items()):
        # A scene touches a handful of IDs spread across large banks. Keep
        # those downloads small, while reading an animation strip together.
        limit = BUNDLE_LIMIT
        if group[0] == "biomes" or (group[0] == "resource" and group[1] in
                                   ("smap", "mmap", "battle", "head", "item", "title")):
            limit = TILE_LIMIT
        if group[0] == "resource":
            files.sort(key=file_order)
        chunk = []
        chunk_size = 0
        for path, relative in files:
            size = path.stat().st_size
            if chunk and chunk_size + size > limit:
                bundles.append(write_bundle(target, group[0], chunk))
                chunk, chunk_size = [], 0
            chunk.append((path, relative))
            chunk_size += size
        if chunk:
            bundles.append(write_bundle(target, group[0], chunk))

    # Existing tabs can still fetch the immutable bundles in their manifests.
    manifest = target / "manifest.json.tmp"
    manifest.write_text(json.dumps(bundles, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    manifest.replace(target / "manifest.json")
    print(f"Packaged {sum(len(group) for group in groups.values()):,} game files in {len(bundles)} bundles")


def bundles_present(target):
    try:
        bundles = json.loads((target / "manifest.json").read_bytes())
        return all((target / filename).stat().st_size == size for filename, _, size, _ in bundles)
    except (FileNotFoundError, ValueError):
        return False


if __name__ == "__main__":
    source, target = map(Path, sys.argv[1:3])
    if "--ensure" not in sys.argv or not bundles_present(target):
        package(source, target)
