"""Opaque Paper 2.5D wall faces and caps cut from the same elevation sheets as Classic."""

from __future__ import annotations

import numpy as np
from PIL import Image

from ..model import Sprite


def make_paper_wall_face(
    rgb_or_rgba: np.ndarray,
    out_w: int,
    out_h: int,
    backing_top: tuple[float, float, float] | None = None,
    backing_bot: tuple[float, float, float] | None = None,
    bottom_ao: float = 0.0,
) -> Sprite:
    """Build an opaque Paper 2.5D wall face texture from an elevation crop."""
    arr = rgb_or_rgba.astype(np.float32)
    if arr.shape[2] == 4:
        alpha = np.clip(arr[:, :, 3:4] / 255.0, 0.0, 1.0)
        h = arr.shape[0]
        t = np.linspace(0.0, 1.0, h, dtype=np.float32)[:, None, None]
        top_c = np.array(backing_top or (56.0, 50.0, 44.0), dtype=np.float32)
        bot_c = np.array(backing_bot or (36.0, 32.0, 28.0), dtype=np.float32)
        bg = top_c * (1.0 - t) + bot_c * t
        rgb = arr[:, :, :3] * alpha + bg * (1.0 - alpha)
    else:
        rgb = arr[:, :, :3].copy()

    if bottom_ao > 0.0:
        h = rgb.shape[0]
        y_frac = np.linspace(0.0, 1.0, h, dtype=np.float32)
        ao = 1.0 - np.clip((y_frac - 0.80) / 0.20, 0.0, 1.0) * bottom_ao
        rgb *= ao[:, None, None]

    out = np.clip(np.round(rgb), 0, 255).astype(np.uint8)
    im = Image.fromarray(out).resize((out_w, out_h), Image.Resampling.LANCZOS).convert("RGBA")
    return im, (0, 0)


def make_paper_wall_cap(
    rgb_patch: np.ndarray,
    size: int = 64,
    bevel_strength: float = 0.14,
    tint_rgb: tuple[float, float, float] | None = None,
) -> Sprite:
    """Build an opaque square Paper 2.5D wall top-cap texture with subtle edge bevel."""
    rgb = rgb_patch[:, :, :3].astype(np.float32)
    if tint_rgb is not None:
        mean = np.maximum(1.0, rgb.mean(axis=(0, 1)))
        rgb = rgb * (np.array(tint_rgb, dtype=np.float32) / mean)
    im = Image.fromarray(np.clip(np.round(rgb), 0, 255).astype(np.uint8)).resize(
        (size, size), Image.Resampling.LANCZOS
    )
    arr = np.asarray(im, dtype=np.float32)
    if bevel_strength > 0.0:
        yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
        edge = np.minimum(np.minimum(xx, size - 1 - xx), np.minimum(yy, size - 1 - yy))
        margin = max(2.0, size * 0.10)
        factor = 1.0 - np.clip((margin - edge) / margin, 0.0, 1.0) * bevel_strength
        arr *= factor[:, :, None]
    out = np.clip(np.round(arr), 0, 255).astype(np.uint8)
    return Image.fromarray(out).convert("RGBA"), (0, 0)
