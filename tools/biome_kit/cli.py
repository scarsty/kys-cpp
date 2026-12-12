"""Select packs and coordinate the build. Recipes do not parse arguments or write files."""

from __future__ import annotations

import argparse
from collections.abc import Callable, Sequence
from pathlib import Path

from .archive import write_kit_zip
from .manifest import DEFAULT_MANIFEST, load_packs
from .model import PackSpec, SpriteMap
from .packs import (
    chess_hubs,
    mountain_cave,
    mountain_sect,
    palace_estate,
    riverside,
    shared_nature,
    snow_mountain,
)

BUILDERS: dict[str, Callable[[PackSpec], SpriteMap]] = {
    "kit-palace-estate": palace_estate.build,
    "kit-shared-nature": shared_nature.build,
    "kit-mountain-sect": mountain_sect.build,
    "kit-snow-mountain": snow_mountain.build,
    "kit-mountain-cave": mountain_cave.build,
    "kit-riverside": riverside.build,
    "kit-chess-hubs": chess_hubs.build,
}


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Compile 2x HiDPI modular biome kit WebP Q80 archives.")
    parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
    parser.add_argument("--pack", default="all", choices=["all", *BUILDERS])
    args = parser.parse_args(argv)
    try:
        for spec in load_packs(args.manifest, args.pack, BUILDERS):
            sprites = BUILDERS[spec.name](spec)
            count = write_kit_zip(spec, sprites)
            print(
                f"Built {spec.output_zip} ({spec.output_zip.stat().st_size / 1024:.1f} KiB, "
                f"{count} files / {len(sprites)} sprites, scale={spec.scale}x, Q{spec.quality})"
            )
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    return 0
