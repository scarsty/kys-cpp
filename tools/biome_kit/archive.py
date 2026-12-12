"""Deterministic WebP/ZIP serialization for TextureManager."""

from __future__ import annotations

import io
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from tempfile import TemporaryDirectory
from time import sleep
from zipfile import ZipFile, ZipInfo

from PIL import Image

from .manifest import ROOT
from .model import LOGICAL_TILE_H, PackSpec, SpriteMap

SCHEMA = "biome-kit-v5"
# Classic maps reference the base of the tile, 16 logical pixels below its center.
CENTER_OFFSET_Y = LOGICAL_TILE_H - 2


def encode_webp(image: Image.Image, quality: int) -> bytes:
    buf = io.BytesIO()
    image.save(buf, format="WEBP", quality=quality, alpha_quality=100, method=6)
    return buf.getvalue()


def _write(zf: ZipFile, name: str, payload: bytes) -> None:
    # ZipInfo defaults to the ZIP epoch, unlike writestr(name, ...) which uses the current time.
    info = ZipInfo(name)
    info.create_system = 3
    info.external_attr = 0o100644 << 16
    zf.writestr(info, payload)


def _publish(pending: Path, output: Path) -> None:
    # Rebuilding identical art should leave the installed pack and its mtime alone.
    if output.is_file() and output.read_bytes() == pending.read_bytes():
        return
    # On Windows a recently published ZIP can be locked for several seconds.
    # Retry only the atomic rename. Never unlink the old pack to work around a lock.
    for delay in (0.1, 0.5, 1.0, 2.0, 3.0):
        try:
            pending.replace(output)
            return
        except PermissionError as exc:
            if getattr(exc, "winerror", None) not in (5, 32):
                raise
            sleep(delay)
    pending.replace(output)


def write_kit_zip(spec: PackSpec, sprites: SpriteMap) -> int:
    """Publish only after every frame is encoded and the archive is closed. Return the WebP count."""
    images: dict[str, Image.Image] = {}
    index = []
    for sid, (frames, (ax, ay)) in sorted(sprites.items()):
        if isinstance(frames, list):
            if not frames or any(frame.size != frames[0].size for frame in frames):
                raise ValueError(f"[{spec.name}] Sprite {sid} needs nonempty, equal-size animation frames")
            for i, frame in enumerate(frames):
                images[f"{sid}_{i}.webp"] = frame
        else:
            images[f"{sid}.webp"] = frames
        index.append(f"{sid}: {round(ax / spec.scale)}, {round(ay / spec.scale) + CENTER_OFFSET_Y}\n")

    out = spec.output_zip
    out.parent.mkdir(parents=True, exist_ok=True)
    scratch = ROOT / "tmp"
    scratch.mkdir(exist_ok=True)
    with TemporaryDirectory(dir=scratch) as directory:
        pending = Path(directory) / "pack.tmp"
        with ZipFile(pending, "w") as zf, ThreadPoolExecutor() as pool:
            names = sorted(images)
            encoded = pool.map(lambda key: encode_webp(images[key], spec.quality), names)
            for name, payload in zip(names, encoded, strict=True):
                _write(zf, name, payload)
            _write(zf, "index.txt", "".join(index).encode())
            _write(zf, "kit_schema.txt", f"{SCHEMA}\n".encode())
        _publish(pending, out)
    return len(images)
