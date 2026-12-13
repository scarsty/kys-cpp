"""Basalt cliff faces, elevated caps and cave floors."""

from __future__ import annotations

import numpy as np

from ..model import PackSpec, Sprite
from ..sampling import load_pixels, make_seamless_wrap, sample_bilinear_clamp, sample_bilinear_wrap
from ..terrain import ground_sprites, material_tiles, periodic_sprites
from ..walls.geometry import WallRaster, connections
from ..walls.paper import make_paper_wall_cap, make_paper_wall_face


def build_cave_cliff_tiles(
    cliff_tex: np.ndarray, cap_tex: np.ndarray, tile_w: int, tile_h: int, cliff_px_h: int
) -> dict[int, Sprite]:
    # 16 4-bit autotiled solid full-cell cave cliff blocks (bitmask: N=1, E=2, S=4, W=8 are solid rock)
    sw_sh = np.array([1.06, 1.06, 1.08], dtype=np.float32)
    se_sh = np.array([0.74, 0.76, 0.82], dtype=np.float32)
    rim_hi = np.array([128.0, 132.0, 138.0], dtype=np.float32)

    cliff_tiles: dict[int, Sprite] = {}
    for bm in range(16):
        conn_n, conn_e, conn_s, conn_w = connections(bm)

        raster = WallRaster(tile_w, tile_h, cliff_px_h, padding=(12, 12, 10))
        zbuf = raster.depth
        px, py = raster.px, raster.py
        # South and east faces share the same projection with opposite horizontal axes.
        for hidden, sw, phase, shade in (
            (conn_s, True, 0.0, sw_sh),
            (conn_e, False, 0.5, se_sh),
        ):
            if hidden:
                continue
            along, z, depth, win = raster.side(sw, 0, 1, 1, 0, 1)
            zw = z[win]
            tv = 1.0 - np.clip(zw, 0.0, 1.0)
            col = sample_bilinear_clamp(cliff_tex, (along[win] + phase) * 0.5, tv) * shade
            base_ao = 1.0 - np.clip((0.18 - zw) / 0.18, 0.0, 1.0) * 0.35
            raster.paint(win, depth, col * base_ao[..., None])

        # Top obsidian rock cap at z = 1.0 with crisp craggy rim highlight along edges bordering open floor
        dy_s = (py + float(cliff_px_h)) / float(tile_h)
        dx_s = px / float(tile_w)
        u = 0.5 * (dx_s + dy_s)
        v = 0.5 * (dy_s - dx_s)
        m = (u >= -0.02) & (u <= 1.02) & (v >= -0.02) & (v <= 1.02)
        depth = u + v + 0.02
        win = m & (depth > zbuf)
        if np.any(win):
            uw, vw = u[win], v[win]
            col = sample_bilinear_wrap(cap_tex, uw * 0.25, vw * 0.25)
            rim_d = np.full_like(uw, 10.0)
            if not conn_n:
                rim_d = np.minimum(rim_d, vw)
            if not conn_e:
                rim_d = np.minimum(rim_d, 1.0 - uw)
            if not conn_s:
                rim_d = np.minimum(rim_d, 1.0 - vw)
            if not conn_w:
                rim_d = np.minimum(rim_d, uw)
            rim_w = np.clip((0.14 - rim_d) / 0.14, 0.0, 1.0) * 0.65
            col = col * (1.0 - rim_w[..., None]) + rim_hi[None, :] * rim_w[..., None]
            raster.paint(win, depth, col)

        cliff_tiles[bm] = raster.sprite()
    return cliff_tiles


def build(spec: PackSpec) -> dict[int, Sprite]:
    scale = spec.scale
    tile_w, tile_h = spec.tile_size

    sprites = ground_sprites(0, spec, "ground_cave_floor")
    atlas_rgb = load_pixels(spec.source("cave_cliff_atlas"))
    ah = atlas_rgb.shape[0]
    cliff_tex = make_seamless_wrap(atlas_rgb[8 : ah // 2 - 12, :, :].astype(np.float32))
    cap_tex = make_seamless_wrap(atlas_rgb[ah // 2 + 16 : ah - 8, :, :].astype(np.float32)) * 0.72

    height = 88 * scale
    sprites.update(periodic_sprites(16, material_tiles(cap_tex, tile_w, tile_h, elevation=height)))
    for mask, sprite in build_cave_cliff_tiles(cliff_tex, cap_tex, tile_w, tile_h, height).items():
        sprites[32 + mask] = sprite
    # 48..49: Paper 2.5D extruded basalt cliff face & obsidian rock cap
    sprites[48] = make_paper_wall_face(cliff_tex[:, 128:448], 128, 208, bottom_ao=0.30)
    sprites[49] = make_paper_wall_cap(cap_tex[:, 128:616], size=128, bevel_strength=0.08)
    # Four consecutive faces in both views. Keep the heat at the foot of the wall.
    basalt = make_seamless_wrap(load_pixels(spec.source("sanctum_basalt")), 0.04, vertical=False)
    # Preserve the painted embers when the strip shrinks to 144 screen pixels.
    depth = np.linspace(0, 1, basalt.shape[0], dtype=np.float32)[:, None]
    heat = np.maximum(basalt[..., 0] - basalt[..., 1] - 3, 0) * np.clip((depth - 0.45) * 3, 0, 1)
    basalt += heat[..., None] * np.array([5.5, 1.45, 0.0], dtype=np.float32)
    sprites[50] = make_paper_wall_face(basalt, 4 * 128, 208, bottom_ao=0.08)
    return sprites
