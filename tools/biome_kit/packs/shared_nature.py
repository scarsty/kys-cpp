"""Meadow and earth materials, transitions, decals, trees and boulders."""

from __future__ import annotations

import numpy as np
from PIL import Image

from ..model import PackSpec, Sprite
from ..props import chroma_key_magenta, crop_scale_shadow, flip_prop, sheet_cell, visible_crop
from ..sampling import load_pixels
from ..terrain import ground_sprites
from ..transitions import soil_sprites


def build(spec: PackSpec) -> dict[int, Sprite]:
    sprites = ground_sprites(0, spec, "ground_grass")
    sprites.update(ground_sprites(16, spec, "ground_dirt", brightness=0.96, contrast=1.06))
    sprites.update(soil_sprites(80, spec, "ground_dirt", brightness=0.96))
    _decals(spec, sprites)
    _trees(spec, sprites)
    _understory(spec, sprites)
    return sprites


def _decals(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    # 248..251: Subtle flat non-blocking ground accent decals (stepping stones, fallen leaves, pebbles, low clover tuft)
    raw_dec = load_pixels(spec.source("ground_decals_2x2"))
    dec_std = chroma_key_magenta(raw_dec, lo=16.0, hi=85.0, foliage_mode="none")
    dec_aut = chroma_key_magenta(raw_dec, lo=14.0, hi=75.0, foliage_mode="autumn")
    dec_grn = chroma_key_magenta(raw_dec, lo=12.0, hi=68.0, foliage_mode="green")

    def make_flat_decal(
        cell_rgba: np.ndarray,
        target_w_log: int,
        alpha_mul: float,
        rgb_tint: tuple[float, float, float] = (1.0, 1.0, 1.0),
    ) -> Sprite:
        im = Image.fromarray(visible_crop(cell_rgba, threshold=22))
        tw = max(4, int(round(target_w_log * scale)))
        th = max(4, int(round(im.height * (tw / im.width))))
        im_s = im.resize((tw, th), Image.Resampling.LANCZOS)
        tint = np.array((*rgb_tint, alpha_mul), dtype=np.float32)
        pixels = np.asarray(im_s, dtype=np.float32) * tint
        im_s = Image.fromarray(np.clip(pixels.round(), 0, 255).astype(np.uint8))
        return im_s, (tw // 2, th // 2)

    sprites[248] = make_flat_decal(
        sheet_cell(dec_std, 0), 50, 0.78, (0.90, 0.87, 0.80)
    )  # sunken weathered flagstones
    sprites[249] = make_flat_decal(
        sheet_cell(dec_aut, 1), 48, 0.82, (0.92, 0.86, 0.78)
    )  # subtle fallen autumn leaves
    sprites[250] = make_flat_decal(
        sheet_cell(dec_std, 2), 48, 0.82, (0.94, 0.91, 0.86)
    )  # courtyard gravel & pebbles
    sprites[251] = make_flat_decal(
        sheet_cell(dec_grn, 3), 46, 0.80, (0.90, 0.92, 0.84)
    )  # low natural clover & grass tuft
    sprites[252] = flip_prop(sprites[248])  # flipped stepping flagstones


def _trees(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    # 64..66: Towering courtyard pine, cypress, and autumn maple trees
    raw_t = load_pixels(spec.source("trees_2x2"))
    t_grn = chroma_key_magenta(raw_t, lo=10.0, hi=58.0, foliage_mode="green")
    t_aut = chroma_key_magenta(raw_t, lo=14.0, hi=72.0, foliage_mode="autumn")
    for index, (height, radius) in enumerate(((248, 48), (262, 42), (232, 48))):
        cell = sheet_cell(t_aut if index == 2 else t_grn, index)
        sprites[64 + index] = crop_scale_shadow(
            cell, height * scale, 0.94, radius * scale, radius * scale // 2, scale
        )

    # 67 & 256..261: Tall, slender, airy emerald bamboo grove variants (upright, arching, twin-tiered, curving + flips)
    raw_b = load_pixels(spec.source("bamboo_grove_2x2"))
    b_grn = chroma_key_magenta(raw_b, lo=18.0, hi=72.0, foliage_mode="green").astype(np.float32)
    # Rich emerald-jade color grade & anti-halo defringe on fine pointed leaves (eliminates pale magenta/grey edge fringe).
    b_rgb = b_grn[:, :, :3]
    b_a = b_grn[:, :, 3]
    b_rgb[:, :, 0] *= 0.86
    b_rgb[:, :, 1] *= 1.05
    b_rgb[:, :, 2] *= 0.82
    edge_m = (b_a > 0.0) & (b_a < 235.0)
    if np.any(edge_m):
        b_rgb[edge_m, 0] *= 0.65
        b_rgb[edge_m, 1] *= 0.84
        b_rgb[edge_m, 2] *= 0.60
    b_grn[:, :, :3] = np.clip(b_rgb, 0.0, 255.0)
    b_grn = np.round(b_grn).astype(np.uint8)
    for index, (sid, height) in enumerate(((67, 274), (256, 260), (257, 282), (258, 254))):
        sprites[sid] = crop_scale_shadow(
            sheet_cell(b_grn, index), height * scale, 0.94, 28 * scale, 14 * scale, scale
        )
    sprites[259] = flip_prop(sprites[256])
    sprites[260] = flip_prop(sprites[257])
    sprites[261] = flip_prop(sprites[258])


def _understory(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    # 68..73: Tall meadow grass, wildflowers & mossy boulders
    raw_n = load_pixels(spec.source("props_nature_2x2"))
    rn_g = chroma_key_magenta(raw_n, lo=10.0, hi=55.0, foliage_mode="green")
    rn_f = chroma_key_magenta(raw_n, lo=14.0, hi=72.0, foliage_mode="autumn")
    sprites[68] = crop_scale_shadow(sheet_cell(rn_g, 0), 64 * scale, 0.84, 28 * scale, 14 * scale, scale)
    sprites[69] = flip_prop(sprites[68])
    sprites[70] = crop_scale_shadow(sheet_cell(rn_f, 1), 66 * scale, 0.84, 28 * scale, 14 * scale, scale)
    sprites[71] = flip_prop(sprites[70])
    sprites[72] = crop_scale_shadow(sheet_cell(rn_g, 2), 66 * scale, 0.82, 32 * scale, 16 * scale, scale)
    sprites[73] = crop_scale_shadow(sheet_cell(rn_g, 3), 64 * scale, 0.82, 32 * scale, 16 * scale, scale)

    # 74: Taihu scholar rock from props_ext_3x3 (row 1, col 0)
    raw_ext = load_pixels(spec.source("props_ext_3x3"))
    rock = chroma_key_magenta(sheet_cell(raw_ext, 3, side=3), lo=10, hi=55, foliage_mode="green")
    sprites[74] = crop_scale_shadow(rock, 92 * scale, 0.88, 26 * scale, 13 * scale, scale)
