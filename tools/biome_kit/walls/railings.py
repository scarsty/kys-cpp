"""Marble balustrades and open wooden fences."""

from __future__ import annotations

import numpy as np
from PIL import Image

from ..model import Sprite
from ..sampling import sample_bilinear_clamp
from .geometry import Box, WallRaster, arm_boxes, connections


def _panel(
    raster: WallRaster,
    sw: bool,
    start: float,
    end: float,
    fixed: float,
    z0: float,
    z1: float,
    material: np.ndarray,
    shade: np.ndarray,
    *,
    wrap: bool = True,
    cutout: int | None = None,
    z_margin: float = 1e-4,
) -> None:
    """Draw a solid rail, a textured face or an open lattice with a keyed alpha channel."""
    along, z, depth, visible = raster.side(sw, start, end, fixed, z0, z1, z_margin=z_margin)
    if not visible.any():
        return
    if material.ndim == 1:
        raster.paint(visible, depth, material * shade)
        return
    u = along[visible] % 1.0 if wrap else np.clip((along[visible] - start) / (end - start), 0, 1)
    v = 1.0 - np.clip((z[visible] - z0) / (z1 - z0), 0, 1)
    samples = sample_bilinear_clamp(material, u, v, wrap_u=wrap)
    if cutout is not None:
        solid = samples[:, 3] > cutout
        visible[visible] = solid
        samples = samples[solid, :3]
    raster.paint(visible, depth, samples * shade)


def _beam(
    raster: WallRaster,
    box: Box,
    z0: float,
    z1: float,
    material: np.ndarray,
    top: np.ndarray,
    sw: np.ndarray,
    se: np.ndarray,
    *,
    bias: float,
    wrap: bool = True,
    bevel: bool = False,
) -> None:
    u0, u1, v0, v1 = box
    _panel(raster, True, u0, u1, v1, z0, z1, material, sw, wrap=wrap)
    _panel(raster, False, v0, v1, u1, z0, z1, material, se, wrap=wrap)
    if bevel:
        marble = top.astype(np.float64)
        raster.top(box, z1, marble * 1.02, bias=bias, rim_width=0.025, rim_rgb=marble * 0.93)
    else:
        raster.top(box, z1, top, bias=bias)


def build_balustrade_tile(
    bal_rgba: np.ndarray, tile_w: int, tile_h: int, bal_px_h: int, bitmask: int, with_post: bool = True
) -> Sprite:
    conn_n, conn_e, conn_s, conn_w = connections(bitmask)

    bay_curb = bal_rgba[630:756, 48:408, :3].astype(np.float32)
    bay_panel = bal_rgba[486:630, 48:408, :3].astype(np.float32)
    bay_open = bal_rgba[388:486, 48:408, :].astype(np.float32)
    bay_rail = bal_rgba[356:388, 48:408, :3].astype(np.float32)
    post_shaft = bal_rgba[356:756, 422:474, :3].astype(np.float32)
    finial_rgba = bal_rgba[204:356, 416:480, :].astype(np.float32)

    raster = WallRaster(tile_w, tile_h, bal_px_h)
    curb_t, panel_t, rail_t, post_t = 0.17, 0.105, 0.135, 0.165
    z_curb, z_sill, z_rail_bot, z_rail_top, z_post_top = 0.226, 0.487, 0.665, 0.725, 0.750

    raster.contact(
        arm_boxes(bitmask, curb_t), offset=(0.08, 0.05), radius=0.20, opacity=0.36, color=(28, 25, 22)
    )

    sw_sh = np.array([1.08, 1.05, 0.97], dtype=np.float32)
    se_sh = np.array([0.68, 0.70, 0.79], dtype=np.float32)
    top_marble = np.array([232.0, 226.0, 215.0], dtype=np.float32)
    sill_marble = np.array([218.0, 211.0, 198.0], dtype=np.float32)
    curb_top_marble = np.array([212.0, 205.0, 192.0], dtype=np.float32)
    post_cap_marble = np.array([238.0, 233.0, 223.0], dtype=np.float32)

    for box in arm_boxes(bitmask, curb_t):
        _beam(raster, box, 0, z_curb, bay_curb, curb_top_marble, sw_sh, se_sh, bias=0.004)
    for box in arm_boxes(bitmask, panel_t):
        _beam(raster, box, z_curb, z_sill, bay_panel, sill_marble, sw_sh, se_sh, bias=0.004)

    if conn_w or conn_e:
        u0 = 0.0 if conn_w else (0.5 - panel_t)
        u1 = 1.0 if conn_e else (0.5 + panel_t)
        for s_idx, dv in enumerate(np.linspace(-panel_t, +panel_t, 5)):
            sh = sw_sh if s_idx == 4 else sw_sh * (0.70 + 0.06 * s_idx)
            _panel(raster, True, u0, u1, 0.5 + float(dv), z_sill, z_rail_bot, bay_open, sh, cutout=128)
    if conn_n or conn_s:
        v0 = 0.0 if conn_n else (0.5 - panel_t)
        v1 = 1.0 if conn_s else (0.5 + panel_t)
        for s_idx, du in enumerate(np.linspace(-panel_t, +panel_t, 5)):
            sh = se_sh if s_idx == 4 else se_sh * (0.74 + 0.05 * s_idx)
            _panel(raster, False, v0, v1, 0.5 + float(du), z_sill, z_rail_bot, bay_open, sh, cutout=128)

    for box in arm_boxes(bitmask, rail_t):
        _beam(raster, box, z_rail_bot, z_rail_top, bay_rail, top_marble, sw_sh, se_sh, bias=0.004, bevel=True)
    if with_post or bitmask not in (5, 10):
        post = arm_boxes(0, post_t)[0]
        _beam(
            raster,
            post,
            0,
            z_post_top,
            post_shaft,
            post_cap_marble,
            sw_sh * 1.02,
            se_sh * 1.02,
            bias=0.004,
            wrap=False,
            bevel=True,
        )
        anchor_x, anchor_y = raster.anchor
        canvas = raster.canvas
        fin_h = max(8, int(round((1.0 - z_post_top) * bal_px_h * 1.15)))
        fin_w = max(6, int(round(finial_rgba.shape[1] * fin_h / finial_rgba.shape[0])))
        fin_im = Image.fromarray(np.clip(finial_rgba, 0, 255).astype(np.uint8)).resize(
            (fin_w, fin_h), Image.Resampling.LANCZOS
        )
        fin_arr = np.asarray(fin_im, dtype=np.float32)
        cx_p = int(round(anchor_x))
        cy_p = int(round(anchor_y - z_post_top * bal_px_h))
        lx = cx_p - fin_w // 2
        ty = cy_p - fin_h + max(2, fin_h // 10)
        # Composite the carved finial in one pass, preserving the soft outline.
        dest = canvas[ty : ty + fin_h, lx : lx + fin_w]
        assert dest.shape == fin_arr.shape
        mask = fin_arr[..., 3] > 0.02 * 255
        src_alpha = fin_arr[mask, 3:4] / 255.0
        dst_alpha = dest[mask, 3:4] / 255.0
        alpha = src_alpha + dst_alpha * (1.0 - src_alpha)
        dest[mask, :3] = (
            fin_arr[mask, :3] * src_alpha + dest[mask, :3] * dst_alpha * (1.0 - src_alpha)
        ) / alpha
        dest[mask, 3:4] = alpha * 255.0

    return raster.sprite()


def build_wood_fence_tile(
    fence_rgba: np.ndarray, tile_w: int, tile_h: int, fence_px_h: int, bitmask: int
) -> Sprite:
    """Build a solid 3D 4-bit autotiled rustic wooden courtyard rail fence with continuous beams and posts."""

    bay_rgba = fence_rgba[178:366, 78:434, :].astype(np.float32)
    post_rgb = fence_rgba[168:368, 44:72, :3].astype(np.float32)
    wood_top = np.array([112.0, 78.0, 48.0], dtype=np.float32)
    wood_side = np.array([86.0, 58.0, 35.0], dtype=np.float32)
    post_top = np.array([134.0, 96.0, 62.0], dtype=np.float32)

    raster = WallRaster(tile_w, tile_h, fence_px_h)
    bay_t = 0.075
    rail_t = 0.105
    post_t = 0.145
    sw_sh = np.array([1.08, 1.04, 0.96], dtype=np.float32)
    se_sh = np.array([0.65, 0.67, 0.75], dtype=np.float32)

    raster.contact(
        arm_boxes(bitmask, rail_t),
        offset=(0.09, 0.05),
        radius=0.18,
        opacity=0.34,
        color=(22, 18, 14),
        exponent=1.4,
    )

    # Three parallel slices give the open timber panels their thickness.
    for u0, u1, v0, v1 in arm_boxes(bitmask, bay_t):
        sw = (u1 - u0) > (v1 - v0)
        start, end = (u0, u1) if sw else (v0, v1)
        for offset in (-bay_t, 0.0, bay_t):
            shade = (sw_sh if sw else se_sh) * (1.0 if offset > 0 else 0.78)
            _panel(raster, sw, start, end, 0.5 + offset, 0.04, 0.88, bay_rgba, shade, cutout=110, z_margin=0)
    for box in arm_boxes(bitmask, rail_t):
        _beam(raster, box, 0.78, 0.90, wood_side, wood_top, sw_sh, se_sh, bias=0.01)
        _beam(raster, box, 0.08, 0.18, wood_side * 0.9, wood_top * 0.88, sw_sh, se_sh, bias=0.01)
    post = arm_boxes(0, post_t)[0]
    _beam(raster, post, 0, 1, post_rgb, post_top, sw_sh, se_sh, bias=0.01, wrap=False)
    return raster.sprite()
