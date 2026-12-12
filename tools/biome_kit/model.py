"""Types shared by sprite generators, pack recipes and the archive writer."""

from __future__ import annotations

from collections.abc import Mapping
from dataclasses import dataclass
from pathlib import Path
from typing import TypeAlias

from PIL import Image

LOGICAL_TILE_W = 36
LOGICAL_TILE_H = 18

Anchor: TypeAlias = tuple[int, int]
Sprite: TypeAlias = tuple[Image.Image, Anchor]
Animation: TypeAlias = tuple[list[Image.Image], Anchor]
SpriteMap: TypeAlias = Mapping[int, Sprite | Animation]
GroundTiles: TypeAlias = dict[tuple[int, int], Sprite]


@dataclass(frozen=True)
class PackSpec:
    name: str
    sources: Mapping[str, Path]
    output_zip: Path
    scale: int
    quality: int
    layout: Path | None = None

    def source(self, key: str) -> Path:
        try:
            return self.sources[key]
        except KeyError as exc:
            raise ValueError(f"[{self.name}] Missing manifest source '{key}'") from exc

    @property
    def tile_size(self) -> tuple[int, int]:
        """Physical half-width and half-height of one isometric diamond."""
        return LOGICAL_TILE_W * self.scale, LOGICAL_TILE_H * self.scale
