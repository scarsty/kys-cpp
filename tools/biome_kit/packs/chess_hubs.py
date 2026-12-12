"""Go camp stations, garden and observatory landmarks, paving and ferry bank."""

from __future__ import annotations

import numpy as np
from PIL import Image

from ..model import PackSpec, Sprite
from ..props import chroma_key_magenta, crop_scale_shadow, sheet_cell
from ..sampling import diamond_coordinates, load_pixels, sample_bilinear_wrap, smoothstep
from ..terrain import bank_materials, ground_sprite, ground_sprites


def build(spec: PackSpec) -> dict[int, Sprite]:
    sprites: dict[int, Sprite] = {}
    _stations(spec, sprites)
    _landmarks(spec, sprites)
    _lamps(spec, sprites)
    _riverbank(spec, sprites)
    sprites.update(ground_sprites(40, spec, "peach_paving"))
    sprites.update(ground_sprites(56, spec, "star_paving"))
    _star_chart(spec, sprites)
    return sprites


def despill_warm_edges(rgba: np.ndarray) -> np.ndarray:
    out = rgba.astype(np.float32)
    alpha = out[:, :, 3]
    edge = (alpha > 0) & (alpha < 252)
    if np.any(edge):
        r, g, b = out[edge, 0], out[edge, 1], out[edge, 2]
        # Suppress residual magenta spill (excess B on warm stone/wood/flame edges).
        out[edge, 2] = np.minimum(b, np.maximum(g, r * 0.55))
    return np.clip(np.round(out), 0, 255).astype(np.uint8)


def _stations(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    # Reading order on each 2x2 sheet: logical height, pivot fraction, shadow radii.
    stations = (
        (82, 0.84, 24, 12),  # stele
        (74, 0.80, 34, 17),  # forge
        (82, 0.82, 32, 16),  # shop
        (92, 0.84, 32, 16),  # drum
    )
    landmarks = (
        (76, 0.72, 38, 17),  # ferry
        (102, 0.84, 32, 16),  # gong
        (64, 0.78, 26, 13),  # campfire
        (86, 0.82, 28, 14),  # altar
    )
    for first, name, items in ((0, "hub_stations_2x2", stations), (4, "hub_landmarks_2x2", landmarks)):
        pixels = load_pixels(spec.source(name))
        for idx, (height, anchor, rx, ry) in enumerate(items):
            cell = sheet_cell(pixels, idx)
            rgba = despill_warm_edges(chroma_key_magenta(cell, lo=10.0, hi=68.0))
            sprites[first + idx] = crop_scale_shadow(
                rgba, height * scale, anchor, rx * scale, ry * scale, scale
            )


def _landmarks(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    # Transparent masters, in reading order. The pale peach leans well to the right of its roots.
    for first, sheet, specs in (
        (8, "peach_valley", ((196, 0.93, 30), (171, 0.94, 19), (139, 0.89, 38), (66, 0.91, 15))),
        (12, "star_terrace", ((145, 0.86, 45), (114, 0.93, 18), (193, 0.95, 28), (73, 0.91, 17))),
    ):
        pixels = load_pixels(spec.source(sheet), "RGBA")
        for i, (height, anchor, radius) in enumerate(specs):
            cell = sheet_cell(pixels, i).copy()
            # The pale studio haze between branches can be almost opaque. Key on both
            # chroma and opacity so the cream stamens and fine branches survive.
            alpha = cell[:, :, 3].astype(np.float32)
            coverage = np.clip((alpha - 42) / 213, 0, 1)
            if first + i in (8, 9):
                rgb = cell[:, :, :3].astype(np.float32)
                chroma = rgb.max(axis=2) - rgb.min(axis=2)
                detail = np.maximum((chroma - 28) / 30, (185 - rgb[:, :, 1]) / 46)
                keep = np.maximum(detail, (alpha - 232) / 15)
                coverage *= np.clip(keep, 0, 1)
            cell[:, :, 3] = np.round(coverage * 255).astype(np.uint8)
            sprites[first + i] = crop_scale_shadow(
                cell,
                height * scale,
                anchor,
                radius * scale,
                radius * scale // 2,
                scale,
                0.22 if first + i == 9 else 0.5,
            )
            if first + i == 15:
                sprites[136] = crop_scale_shadow(cell, 42 * scale, 0.92, 9 * scale, 4 * scale, scale)


def _lamps(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    # Put the luminous core in the lantern glass or crystal, never at the foot of the
    # pedestal. A low-alpha fringe travels with the sprite and obeys its depth ordering.
    for sid, rise, radius in ((11, 34, 28), (12, 83, 44), (13, 91, 40), (15, 34, 42), (136, 20, 36)):
        im, (ax, ay) = sprites[sid]
        pad = radius * scale
        plate = Image.new("RGBA", (im.width + 2 * pad, im.height + 2 * pad))
        plate.alpha_composite(im, (pad, pad))
        yy, xx = np.mgrid[-pad:pad, -pad:pad].astype(np.float32) / pad
        falloff = np.maximum(0, 1 - np.hypot(xx, yy))
        rgb = (82, 237, 255) if sid in (12, 13) else (255, 183, 69)
        glow = Image.new("RGBA", (2 * pad, 2 * pad), rgb)
        glow.putalpha(Image.fromarray((falloff**2 * 152).astype(np.uint8)))
        plate.alpha_composite(glow, (ax, ay - rise * scale))
        sprites[sid] = plate, (ax + pad, ay + pad)


def _riverbank(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    tile_w, tile_h = spec.tile_size
    # Organic meandering riverbank transition strip (3 rows y=23..25 x 8 columns) seamlessly
    # joining kit-riverside water (y<=22) with kit-shared-nature grass (y>=26) via damp bank earth.

    river, dirt, grass = bank_materials(spec)
    fx, fy, inside = diamond_coordinates(tile_w, tile_h, center=0.0)
    tau8 = 2.0 * np.pi / 8.0
    for row in range(3):
        tile_y = 23 + row
        ty = tile_y % 4
        wy = tile_y + fy
        for col in range(8):
            tx = col % 4
            wx = col + fx
            phase = (tx, ty)
            rgb_w = np.asarray(river[phase][0], dtype=np.float32)[..., :3]
            rgb_d = np.asarray(dirt[phase][0], dtype=np.float32)[..., :3]
            rgb_g = np.asarray(grass[phase][0], dtype=np.float32)[..., :3]

            # Continuous C-infinity meandering waterline across the 8-tile repeating span.
            shore = (
                23.88
                + 0.24 * np.sin(tau8 * wx + 0.4)
                + 0.10 * np.cos(2.0 * tau8 * wx - 0.7)
                + 0.05 * np.sin(3.0 * tau8 * wx + 1.3)
            )
            micro = 0.05 * np.sin(4.0 * tau8 * wx + 2.4 * wy) + 0.03 * np.cos(5.0 * tau8 * wx - 3.1 * wy)
            s = wy - shore + micro

            # Water -> wet shoreline earth with shallow turquoise translucency and damp mud rim.
            t_bank = smoothstep((s + 0.62) / 0.78)
            shallow = 4.0 * (1.0 - t_bank) * t_bank
            rgb_water_edge = rgb_w + shallow[..., None] * np.array([8.0, 22.0, 20.0], dtype=np.float32)
            wetness = smoothstep(1.0 - np.clip((s + 0.15) / 0.65, 0.0, 1.0))
            rgb_d_wet = rgb_d * (1.0 - 0.24 * wetness[..., None])
            rgb_wd = rgb_water_edge * (1.0 - t_bank[..., None]) + rgb_d_wet * t_bank[..., None]
            ripple = np.exp(-(((s + 0.08) / 0.11) ** 2)) * (0.55 + 0.45 * np.sin(5.0 * tau8 * wx + 1.2))
            rgb_wd = rgb_wd + ripple[..., None] * np.array([12.0, 18.0, 16.0], dtype=np.float32)

            # Damp/dry bank earth -> lush grass modulated by blade greenness for organic tufts.
            g_blade = np.clip((rgb_g[..., 1] - rgb_g[..., 0] * 0.75) / 80.0, 0.0, 1.0)
            t_grass = smoothstep((s + 0.18 * (g_blade - 0.5) - 0.18) / 0.74)
            rgb = rgb_wd * (1.0 - t_grass[..., None]) + rgb_g * t_grass[..., None]

            sprites[16 + row * 8 + col] = ground_sprite(rgb, inside, spec.tile_size)


def _star_chart(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    fx, fy, _ = diamond_coordinates(*spec.tile_size, center=0.0)
    # One inlaid 8x8 star chart, registered to the same stone and mortar phases as its surround.
    inlay = load_pixels(spec.source("star_inlay"), "RGBA").astype(np.float32)
    for y in range(8):
        for x in range(8):
            slab, pivot = sprites[56 + x % 4 + (y % 4) * 4]
            ink = sample_bilinear_wrap(inlay, (x + fx + 0.5) / 8, (y + fy + 0.5) / 8)
            plate = np.asarray(slab, dtype=np.float32).copy()
            plate[:, :, :3] += (ink[:, :, :3] - plate[:, :, :3]) * (ink[:, :, 3:] * (0.60 / 255))
            sprites[72 + x + y * 8] = Image.fromarray(plate.round().astype(np.uint8)), pivot
