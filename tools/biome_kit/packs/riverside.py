"""Compile the shared C++ terrain layout to blended banks, bridges and animated water."""

from __future__ import annotations

from pathlib import Path

import numpy as np
from PIL import Image

from ..model import Animation, PackSpec, Sprite, SpriteMap
from ..props import chroma_key_magenta, crop_scale_shadow, sheet_cell
from ..sampling import diamond_coordinates, load_pixels, smoothstep
from ..terrain import bank_materials, ground_sprite, make_seamless_ground_tiles

GRID = 64


def read_layout(layout_path: Path) -> np.ndarray:
    """Return the layout with a one-cell neighborhood border. Rail tiles use the bridge deck."""
    rows = layout_path.read_text(encoding="utf-8").strip().removeprefix('R"(').removesuffix(')"').splitlines()
    if len(rows) != GRID or any(len(row) != GRID or set(row) - set("GDWFBR") for row in rows):
        raise ValueError(f"[kit-riverside] Invalid {GRID}x{GRID} material grid in {layout_path}")
    if len(set(rows[:5])) != 1 or len(set(rows[-5:])) != 1:
        raise ValueError(f"[kit-riverside] The outer five rows at each river end must match in {layout_path}")
    return np.pad(np.array([list(row.replace("R", "B")) for row in rows]), 1, mode="edge")


def wet_corner_mask(neighbors: np.ndarray) -> int:
    """Bits NW, NE, SE, SW: every cell touching a wet corner must be deep water."""
    wet = neighbors == "W"
    corners = (wet[:2, :2], wet[:2, 1:], wet[1:, 1:], wet[1:, :2])
    return sum(1 << i for i, corner in enumerate(corners) if corner.all())


def make_riverside_water_frames(tile_w: int, tile_h: int, tx: int, ty: int, mask: int) -> list[Image.Image]:
    """Make six synchronized glint overlays whose alpha tapers to zero at dry edges."""
    fx, fy, inside = diamond_coordinates(tile_w, tile_h, extent=1.0)
    x, y = np.clip(fx, 0.0, 1.0), np.clip(fy, 0.0, 1.0)
    nw, ne, se, sw = (float(bool(mask & (1 << i))) for i in range(4))
    corner_depth = (nw * (1 - x) + ne * x) * (1 - y) + (sw * (1 - x) + se * x) * y
    interior = 16.0 * x * (1 - x) * y * (1 - y)
    depth = np.clip(1.45 * corner_depth + 0.42 * interior, 0.0, 1.0)
    depth *= depth * (3.0 - 2.0 * depth)

    tau = 2.0 * np.pi
    u, v = tau * (tx + fx) / 4, tau * (ty + fy) / 4
    drift = 8.0 * u + 5.0 * v + 1.25 * np.cos(2.0 * u - 2.0 * v) + 0.55 * np.sin(3.0 * u + 7.0 * v)
    broken = np.clip(0.52 + 0.32 * np.cos(2.0 * u + 3.0 * v) + 0.24 * np.sin(5.0 * u - 3.0 * v), 0.0, 1.0)
    surface_detail = 13.0 * u + 7.0 * v + 0.7 * np.sin(4.0 * u + 2.0 * v)
    rgba = np.zeros((tile_h * 2, tile_w * 2, 4), dtype=np.uint8)
    rgba[..., :3] = (161, 224, 218)
    frames = []
    for frame in range(6):
        phase = tau * frame / 6
        crest = (0.5 + 0.5 * np.cos(drift - phase)) ** 8
        fine = (0.5 + 0.5 * np.cos(surface_detail - phase)) ** 10
        alpha = depth * (0.16 * crest * broken + 0.038 * fine)
        rgba[..., 3] = np.where(inside, np.round(255.0 * alpha), 0).astype(np.uint8)
        frames.append(Image.fromarray(rgba.copy()))
    return frames


def build(spec: PackSpec) -> SpriteMap:
    tile_w, tile_h = spec.tile_size

    assert spec.layout is not None
    layout = read_layout(spec.layout)
    sprites: dict[int, Sprite | Animation] = {}
    river, dirt, grass = bank_materials(spec)
    stones = make_seamless_ground_tiles(spec.source("ford_stone"), tile_w, tile_h, brightness=1.16)
    ford = {}
    for (tx, ty), (surface, anchor) in river.items():
        periodic = tx + ty * 4
        sprites[periodic] = surface, anchor
        ford[tx, ty] = Image.blend(stones[(tx, ty)][0], surface, 0.44), anchor
        sprites[16 + periodic] = ford[tx, ty]

    wood = make_seamless_ground_tiles(spec.source("bridge_wood"), tile_w, tile_h)
    materials = {"G": grass, "D": dirt, "W": river, "F": ford, "B": wood}
    # Reuse the 16 material phases at every bank and bridge joint.
    palette = {
        phase: {
            kind: np.asarray(tiles[phase][0], dtype=np.float32)[..., :3] for kind, tiles in materials.items()
        }
        for phase in river
    }

    fx, fy, inside = diamond_coordinates(tile_w, tile_h, center=0.0)
    tau = 2.0 * np.pi
    water_tiles = set()
    for y in range(GRID):
        for x in range(GRID):
            neighbors = layout[y : y + 3, x : x + 3]
            phase = (x % 4, y % 4)
            if neighbors[1, 1] == "W":
                water_tiles.add((wet_corner_mask(neighbors), *phase))
            if np.all(neighbors == neighbors[1, 1]):
                continue
            u = tau * (phase[0] + fx) / 4
            v = tau * (phase[1] + fy) / 4
            if neighbors[1, 1] == "B":
                rgb = _bridge_wear(neighbors, palette[phase], fx, fy, u, v)
                if rgb is None:
                    continue
            else:
                rgb = _shore(neighbors, palette[phase], fx, fy, u, v)
            sprites[32 + x + y * GRID] = ground_sprite(rgb, inside, spec.tile_size)

    for mask, tx, ty in sorted(water_tiles):
        sprites[4160 + mask * 16 + tx + ty * 4] = (
            make_riverside_water_frames(tile_w, tile_h, tx, ty, mask),
            (tile_w, tile_h),
        )

    sprites.update(_bridge_and_props(spec))
    return sprites


def _bridge_wear(
    neighbors: np.ndarray,
    palette: dict[str, np.ndarray],
    fx: np.ndarray,
    fy: np.ndarray,
    u: np.ndarray,
    v: np.ndarray,
) -> np.ndarray | None:
    dry = ("D", "G")
    if not any(bank in dry for bank in (neighbors[1, 0], neighbors[1, 2], neighbors[0, 1], neighbors[2, 1])):
        return None
    rgb = palette["B"].copy()
    end_wear = 0.55 + 0.09 * np.sin(3.0 * v + 0.6) + 0.04 * np.sin(7.0 * v + 2.0 * u)
    side_wear = 0.46 + 0.07 * np.sin(3.0 * u - 0.4) + 0.04 * np.sin(7.0 * u + 2.0 * v)
    edges = (
        (neighbors[:, 0], fx + 0.5, fy, end_wear),
        (neighbors[:, 2], 0.5 - fx, fy, end_wear),
        (neighbors[0, :], fy + 0.5, fx, side_wear),
        (neighbors[2, :], 0.5 - fy, fx, side_wear),
    )
    for (before, bank, after), distance, along, wear_depth in edges:
        if bank not in dry:
            continue
        # Keep the dirt under the rail on dry ground, and taper it where the bank ends under the deck.
        dust = smoothstep(1.0 - distance / wear_depth)
        if before not in dry:
            dust *= smoothstep((along + 0.5) / 0.50)
        if after not in dry:
            dust *= smoothstep((0.5 - along) / 0.50)
        rgb = rgb * (1.0 - dust[..., None]) + palette[bank] * dust[..., None]
    return rgb


def _shore(
    neighbors: np.ndarray,
    palette: dict[str, np.ndarray],
    fx: np.ndarray,
    fy: np.ndarray,
    u: np.ndarray,
    v: np.ndarray,
) -> np.ndarray:
    nearby_materials = np.unique(neighbors)
    # World-space warping and interpolation give both sides of every shore seam the same weights.
    sx = fx + 0.16 * np.sin(v + 0.3) + 0.06 * np.sin(2.0 * u + 3.0 * v)
    sy = fy + 0.14 * np.sin(u - 0.5) + 0.05 * np.cos(3.0 * u - 2.0 * v)
    ix = np.clip(np.floor(sx).astype(np.int32), -1, 0)
    iy = np.clip(np.floor(sy).astype(np.int32), -1, 0)
    wx = smoothstep(sx - ix)
    wy = smoothstep(sy - iy)
    weights = {kind: np.zeros_like(fx) for kind in nearby_materials}
    for ox, oy, sample_weight in (
        (0, 0, (1 - wx) * (1 - wy)),
        (1, 0, wx * (1 - wy)),
        (0, 1, (1 - wx) * wy),
        (1, 1, wx * wy),
    ):
        sampled = neighbors[iy + oy + 1, ix + ox + 1]
        for kind in nearby_materials:
            weights[kind] += sample_weight * (sampled == kind)

    # The deck casts a contact shadow in the water.
    board = np.minimum(weights.pop("B", 0.0), 0.98)
    for kind in weights:
        weights[kind] /= 1.0 - board

    rgb = sum(palette[kind] * weight[..., None] for kind, weight in weights.items())
    water_weight = weights.get("W", 0.0)
    shallow = 4.0 * water_weight * (weights.get("D", 0) + 0.65 * weights.get("F", 0))
    rgb += np.expand_dims(shallow, axis=-1) * np.array([5, 15, 15], dtype=np.float32)
    rgb *= np.expand_dims(1.0 - 0.36 * smoothstep(board) * water_weight, axis=-1)
    return rgb


def _bridge_and_props(spec: PackSpec) -> dict[int, Sprite]:
    sprites: dict[int, Sprite] = {}
    tile_w, _ = spec.tile_size
    scale = spec.scale
    # Paper projects the open timber face down the bridge axis. Each section has a centered post.
    rail_raw = load_pixels(spec.source("bridge_rail"))
    rail = Image.fromarray(chroma_key_magenta(rail_raw, lo=18.0, hi=85.0))
    rail_height = 52 * scale
    bay = rail.crop((78, 178, 434, 366)).resize((2 * tile_w, 44 * scale), Image.Resampling.LANCZOS)
    post = rail.crop((41, 164, 76, 373)).resize((15 * scale, rail_height), Image.Resampling.LANCZOS)
    for mask in (2, 8, 10):
        face = Image.new("RGBA", (2 * tile_w, rail_height))
        if mask & 8:
            face.alpha_composite(bay.crop((0, 0, tile_w, bay.height)), (0, 6 * scale))
        if mask & 2:
            face.alpha_composite(bay.crop((tile_w, 0, bay.width, bay.height)), (tile_w, 6 * scale))
        face.alpha_composite(post, (tile_w - post.width // 2, 0))
        sprites[32 + GRID * GRID + mask] = face, (tile_w, rail_height)

    raw_props = load_pixels(spec.source("shore_props"))
    for idx, (height, anchor_y, shadow_x, shadow_y) in enumerate(
        (
            (49, 0.91, 14, 8),
            (31, 0.77, 19, 9),
            (43, 0.89, 15, 8),
            (37, 0.85, 19, 9),
        )
    ):
        cell = chroma_key_magenta(
            sheet_cell(raw_props, idx), lo=12.0, hi=70.0, foliage_mode="green" if idx in (0, 3) else "none"
        )
        sprites[4144 + idx] = crop_scale_shadow(
            cell, height * scale, anchor_y, shadow_x * scale, shadow_y * scale, scale
        )

    return sprites
