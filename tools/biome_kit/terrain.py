"""Periodic ground tiles, carpets and stone overlays."""

from __future__ import annotations

from pathlib import Path

import numpy as np
from PIL import Image

from .model import Anchor, GroundTiles, PackSpec, Sprite
from .sampling import diamond_coordinates, load_pixels, make_seamless_wrap, sample_bilinear_wrap


def grade_ground_rgb(arr: np.ndarray, brightness: float = 1.0, contrast: float = 1.0) -> np.ndarray:
    out = arr * brightness
    if contrast != 1.0:
        mean = out.mean(axis=(0, 1), keepdims=True)
        out = mean + (out - mean) * contrast
    return np.clip(out, 0.0, 255.0)


def make_seamless_ground_tiles(
    src_path: Path,
    tile_w: int,
    tile_h: int,
    period: int = 4,
    tex_repeat: float = 1.0,
    brightness: float = 1.0,
    contrast: float = 1.0,
) -> GroundTiles:
    raw = grade_ground_rgb(load_pixels(src_path).astype(np.float32), brightness, contrast)
    # Always sample the full seamlessly-wrapped source across the 4x4 periodic grid so organic
    # dirt/loam/grass terrains never show 1-tile seam grids or degenerate macro-wave lattices.
    tex = make_seamless_wrap(raw)

    return material_tiles(tex, tile_w, tile_h, period=period, tex_repeat=tex_repeat)


def material_tiles(
    tex: np.ndarray, tile_w: int, tile_h: int, *, period: int = 4, tex_repeat: float = 1.0, elevation: int = 0
) -> GroundTiles:
    fx, fy, inside = diamond_coordinates(tile_w, tile_h)
    tiles: GroundTiles = {}
    for ty in range(period):
        for tx in range(period):
            u = ((tx + fx) / float(period)) * tex_repeat
            v = ((ty + fy) / float(period)) * tex_repeat
            rgb = sample_bilinear_wrap(tex, u, v)

            tiles[tx, ty] = ground_sprite(rgb, inside, (tile_w, tile_h + elevation))
    return tiles


def ground_sprite(rgb: np.ndarray, inside: np.ndarray, anchor: Anchor) -> Sprite:
    rgba = np.empty((*inside.shape, 4), dtype=np.uint8)
    rgba[..., :3] = np.clip(np.round(rgb), 0, 255).astype(np.uint8)
    rgba[..., 3] = np.where(inside, 255, 0)
    return Image.fromarray(rgba), anchor


def periodic_sprites(first: int, tiles: GroundTiles) -> dict[int, Sprite]:
    """Runtime periodic materials always occupy a row-major 4x4 block."""
    return {first + x + 4 * y: item for (x, y), item in tiles.items()}


def ground_sprites(
    first: int,
    spec: PackSpec,
    source: str,
    *,
    brightness: float = 1.0,
    contrast: float = 1.0,
    tex_repeat: float = 1.0,
) -> dict[int, Sprite]:
    tiles = make_seamless_ground_tiles(
        spec.source(source), *spec.tile_size, brightness=brightness, contrast=contrast, tex_repeat=tex_repeat
    )
    return periodic_sprites(first, tiles)


def bank_materials(spec: PackSpec) -> tuple[GroundTiles, GroundTiles, GroundTiles]:
    """Use identical water, dirt and grass phases in the river battlefield and ferry hub."""
    river = make_seamless_ground_tiles(spec.source("water"), *spec.tile_size)
    dirt = make_seamless_ground_tiles(
        spec.source("bank_earth"), *spec.tile_size, brightness=0.96, contrast=1.06
    )
    grass = make_seamless_ground_tiles(spec.source("bank_grass"), *spec.tile_size)
    return river, dirt, grass


def make_carpet_tiles(carpet_path: Path, tile_w: int, tile_h: int) -> tuple[GroundTiles, dict[int, Sprite]]:
    tex = make_seamless_wrap(load_pixels(carpet_path).astype(np.float32))
    fx, fy, inside = diamond_coordinates(tile_w, tile_h)

    gold_hi = np.array([224.0, 184.0, 86.0], dtype=np.float32)
    gold_lo = np.array([172.0, 126.0, 44.0], dtype=np.float32)
    trim_dk = np.array([98.0, 22.0, 18.0], dtype=np.float32)

    def render_one(tx: int, ty: int, bmask: int) -> Sprite:
        rgb = sample_bilinear_wrap(tex, (tx + fx) / 4.0, (ty + fy) / 4.0)
        if bmask:
            d = np.full_like(fx, 10.0)
            if bmask & 1:
                d = np.minimum(d, fy)
            if bmask & 2:
                d = np.minimum(d, 1.0 - fx)
            if bmask & 4:
                d = np.minimum(d, 1.0 - fy)
            if bmask & 8:
                d = np.minimum(d, fx)
            rgb = np.where((d < 0.06)[..., None], trim_dk, rgb)
            rgb = np.where(((d >= 0.06) & (d < 0.145))[..., None], gold_hi, rgb)
            rgb = np.where(((d >= 0.145) & (d < 0.18))[..., None], trim_dk, rgb)
            rgb = np.where(((d >= 0.18) & (d < 0.22))[..., None], gold_lo, rgb)
        return ground_sprite(rgb, inside, (tile_w, tile_h))

    interior = {(tx, ty): render_one(tx, ty, 0) for ty in range(4) for tx in range(4)}
    borders = {bm: render_one(0, 0, bm) for bm in range(1, 16)}
    return interior, borders


def make_curb_ground_overlay(tile_w: int, tile_h: int, mask_nesw: int) -> Sprite:
    fx, fy, inside = diamond_coordinates(tile_w, tile_h)
    rgba = np.zeros((*inside.shape, 4), dtype=np.float32)
    border_w = 0.14
    if mask_nesw & 1:
        rgba[inside & (fy < border_w)] = [218, 210, 195, 215]
    if mask_nesw & 8:
        rgba[inside & (fx < border_w)] = [210, 202, 187, 215]
    if mask_nesw & 2:
        rgba[inside & (fx > 1.0 - border_w)] = [118, 110, 99, 230]
    if mask_nesw & 4:
        rgba[inside & (fy > 1.0 - border_w)] = [142, 134, 122, 230]
    return Image.fromarray(np.clip(rgba, 0, 255).astype(np.uint8)), (tile_w, tile_h)


def make_stairs_sprites(terrace_src: Path, tile_w: int, tile_h: int) -> dict[str, Sprite]:
    tex = load_pixels(terrace_src).astype(np.float32)
    stairs: dict[str, Sprite] = {}
    w_img, h_img = tile_w * 2, tile_h * 2 + 12
    ax, ay = tile_w, tile_h + 6
    fx, fy, inside = diamond_coordinates(tile_w, tile_h, padding=6)
    stone = sample_bilinear_wrap(tex, fx * 0.25 + 0.06, fy * 0.25 + 0.06)
    for name, axis in [("stairs_e", "fx"), ("stairs_s", "fy")]:
        coord = fx if axis == "fx" else fy
        n_steps = 4.0
        step_idx = np.floor(np.clip(coord, 0.0, 0.999) * n_steps)
        frac = coord * n_steps - step_idx
        is_nosing = frac < 0.14
        is_tread = (frac >= 0.14) & (frac < 0.74)
        shade = np.where(is_nosing, 1.15, np.where(is_tread, 1.03 - step_idx * 0.03, 0.64))
        col = stone * shade[..., None]
        rgba = np.zeros((h_img, w_img, 4), dtype=np.uint8)
        rgba[:, :, :3] = np.clip(col, 0, 255).astype(np.uint8)
        rgba[:, :, 3] = np.where(inside, 255, 0).astype(np.uint8)
        stairs[name] = (Image.fromarray(rgba), (ax, ay))
    return stairs
