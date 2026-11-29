"""Create content-addressed bundles for the browser's on-demand game filesystem."""

from collections import defaultdict
import gzip
import hashlib
import json
from pathlib import Path
import sys


BUNDLE_LIMIT = 4 * 1024 * 1024


def asset_group(relative):
    folder, *parts = relative.parts
    if not parts:
        return "core",
    if folder == "resource":
        return folder, parts[0] if len(parts) > 1 else relative.stem
    if folder == "save":
        stem = relative.stem.lower()
        slot = stem.removeprefix("s").removeprefix("d")
        return folder, slot if slot.isdecimal() else "base"
    if folder == "font":
        return folder, relative.name
    return folder,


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
            groups[asset_group(relative)].append((path, relative))

    bundles = []
    for group, files in sorted(groups.items()):
        chunk = []
        chunk_size = 0
        for path, relative in files:
            size = path.stat().st_size
            if chunk and chunk_size + size > BUNDLE_LIMIT:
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
