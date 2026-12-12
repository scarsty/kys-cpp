"""Timber and bamboo bays use the same projection, with different posts and trim."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Literal

import numpy as np
from PIL import Image

from ..model import Sprite
from ..sampling import sample_bilinear_clamp
from .geometry import WallRaster, arm_boxes, connections


@dataclass(frozen=True)
class TimberStyle:
    wall_width: float
    cap_width: float
    top: tuple[int, int, int]
    rim: tuple[int, int, int]
    rim_width: float
    depth_bias: float
    sw: tuple[float, float, float]
    se: tuple[float, float, float]
    contact_color: tuple[int, int, int]
    contact_radius: float
    contact_opacity: float
    center_post: bool


PALACE = TimberStyle(
    wall_width=0.22,
    cap_width=0.255,
    top=(108, 74, 52),
    rim=(82, 54, 38),
    rim_width=0.045,
    depth_bias=0.01,
    sw=(1.09, 1.05, 0.96),
    se=(0.64, 0.67, 0.76),
    contact_color=(20, 16, 14),
    contact_radius=0.22,
    contact_opacity=0.40,
    center_post=False,
)
BAMBOO = TimberStyle(
    wall_width=0.17,
    cap_width=0.20,
    top=(154, 120, 74),
    rim=(112, 84, 50),
    rim_width=0.032,
    depth_bias=0.008,
    sw=(1.10, 1.06, 0.96),
    se=(0.63, 0.66, 0.76),
    contact_color=(22, 18, 14),
    contact_radius=0.20,
    contact_opacity=0.36,
    center_post=True,
)


def build_int_timber_wall_tile(
    source: np.ndarray, tile_w: int, tile_h: int, wall_px_h: int, bitmask: int, is_door: bool = False
) -> Sprite:
    bay = source[126:756, 468:876, :3] if is_door else source[126:756, 24:422, :3]
    return _render_bay(
        tile_w,
        tile_h,
        wall_px_h,
        bitmask,
        PALACE,
        bay.astype(np.float32),
        source[126:756, 426:466, :3].astype(np.float32),
        source[126:164, 24:422, :3].astype(np.float32),
        fit_bay=is_door,
    )


def build_bamboo_wall_tile(
    source: np.ndarray,
    tile_w: int,
    tile_h: int,
    wall_px_h: int,
    bitmask: int,
    variant: Literal["plain", "window", "door"] = "plain",
) -> Sprite:
    window = source[120:635, 108:562, :3].astype(np.float32)
    if variant == "plain":
        # Replace the window with the uninterrupted pole weave from the lower half.
        bay = window.copy()
        poles = Image.fromarray(window[276:488].astype(np.uint8))
        bay[24:284] = np.asarray(poles.resize((window.shape[1], 260), Image.Resampling.LANCZOS))
    elif variant == "door":
        bay = source[120:635, 781:1235, :3].astype(np.float32)
    else:
        bay = window
    return _render_bay(
        tile_w,
        tile_h,
        wall_px_h,
        bitmask,
        BAMBOO,
        bay,
        window[:, :26],
        window[:26],
        fit_bay=variant != "plain",
    )


def _render_bay(
    tile_w: int,
    tile_h: int,
    height: int,
    mask: int,
    style: TimberStyle,
    bay: np.ndarray,
    post: np.ndarray,
    cornice: np.ndarray,
    *,
    fit_bay: bool,
) -> Sprite:
    raster = WallRaster(tile_w, tile_h, height)
    north, east, south, west = connections(mask)
    boxes = arm_boxes(mask, style.wall_width)
    raster.contact(
        boxes,
        offset=(0.09, 0.05),
        radius=style.contact_radius,
        opacity=style.contact_opacity,
        color=style.contact_color,
    )
    sw, se = np.array(style.sw, dtype=np.float32), np.array(style.se, dtype=np.float32)

    def face(
        southwest: bool,
        fixed: float,
        start: float,
        end: float,
        z0: float,
        z1: float,
        texture: np.ndarray,
        shade: np.ndarray,
        connected_start: bool,
        connected_end: bool,
    ) -> None:
        along, z, d, visible = raster.side(southwest, start, end, fixed, z0, z1)
        if not visible.any():
            return
        p = along[visible]
        v = 1.0 - np.clip((z[visible] - z0) / (z1 - z0), 0, 1)
        u = np.clip((p - start) / (end - start), 0, 1) if fit_bay else p % 1.0
        color = sample_bilinear_clamp(texture, u, v, wrap_u=not fit_bay) * shade
        if not fit_bay and z0 == 0:
            if style.center_post:
                on_post = np.abs(p - 0.5) < 0.085
                post_u = (p[on_post] - (0.5 - 0.085)) / 0.17
            else:
                width = 0.11
                on_post = (
                    (p < width)
                    | (p > 1 - width)
                    | ((not connected_start) & (p - start < width))
                    | ((not connected_end) & (end - p < width))
                )
                post_u = (p[on_post] % width) / width
            if on_post.any():
                color[on_post] = (
                    sample_bilinear_clamp(post, np.clip(post_u, 0, 1), v[on_post], wrap_u=False) * shade
                )
        raster.paint(visible, d, color)

    for u0, u1, v0, v1 in boxes:
        face(True, v1, u0, u1, 0, 0.94, bay, sw, west, east)
        face(False, u1, v0, v1, 0, 0.94, bay, se, north, south)

    for u0, u1, v0, v1 in arm_boxes(mask, style.cap_width):
        face(True, v1, u0, u1, 0.94, 1, cornice, sw * 1.04, west, east)
        face(False, u1, v0, v1, 0.94, 1, cornice, se * 1.04, north, south)
        raster.top(
            (u0, u1, v0, v1),
            1.0,
            np.asarray(style.top),
            bias=style.depth_bias,
            rim_width=style.rim_width,
            rim_rgb=np.asarray(style.rim),
        )
    return raster.sprite()
