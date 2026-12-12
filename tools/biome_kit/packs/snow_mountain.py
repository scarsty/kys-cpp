"""Snowfield tiles, alpine evergreens and snow-capped boulders."""

from __future__ import annotations

from ..model import PackSpec, Sprite
from ..props import chroma_key_magenta, crop_scale_shadow, flip_prop, sheet_cell
from ..sampling import load_pixels
from ..terrain import ground_sprites


def build(spec: PackSpec) -> dict[int, Sprite]:
    scale = spec.scale
    sprites = ground_sprites(0, spec, "ground_snow")

    # 32..41: 3 snow evergreen trees (+ flips) and snow-capped granite boulders (3 sizes + flip)
    raw_st = load_pixels(spec.source("snow_trees_rocks_2x2"))
    st_std = chroma_key_magenta(raw_st, lo=16.0, hi=82.0, foliage_mode="none")
    for index, (height, radius) in enumerate(((268, 44), (252, 44), (244, 48))):
        sprite = crop_scale_shadow(
            sheet_cell(st_std, index), height * scale, 0.94, radius * scale, radius * scale // 2, scale
        )
        sprites[32 + index * 2] = sprite
        sprites[33 + index * 2] = flip_prop(sprite)
    boulder_cell = sheet_cell(st_std, 3)
    sprites[38] = crop_scale_shadow(boulder_cell, 72 * scale, 0.80, 32 * scale, 16 * scale, scale)
    sprites[39] = flip_prop(sprites[38])
    sprites[40] = crop_scale_shadow(boulder_cell, 50 * scale, 0.80, 24 * scale, 12 * scale, scale)
    sprites[41] = crop_scale_shadow(boulder_cell, 34 * scale, 0.80, 18 * scale, 9 * scale, scale)

    return sprites
