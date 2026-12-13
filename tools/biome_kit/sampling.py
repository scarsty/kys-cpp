"""Texture loading, bilinear filters and diamond projection shared by the biome kits."""

from __future__ import annotations

from pathlib import Path
from typing import Literal

import numpy as np
from PIL import Image


def load_pixels(path: Path, mode: Literal["RGB", "RGBA"] = "RGB") -> np.ndarray:
    with Image.open(path) as image:
        return np.asarray(image.convert(mode))


def diamond_coordinates(
    tile_w: int, tile_h: int, *, padding: int = 0, center: float = 0.5, extent: float = 1.035
) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Map pixel centers to local tile coordinates, with slight overdraw for opaque ground seams."""
    yy, xx = np.mgrid[: 2 * (tile_h + padding), : 2 * tile_w].astype(np.float32)
    dx = (xx + 0.5 - tile_w) / float(tile_w)
    dy = (yy + 0.5 - (tile_h + padding)) / float(tile_h)
    return 0.5 * (dx + dy) + center, 0.5 * (dy - dx) + center, (np.abs(dx) + np.abs(dy)) <= extent


def smoothstep(t: np.ndarray) -> np.ndarray:
    t = np.clip(t, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _axis(coord: np.ndarray, size: int, wrap: bool) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    # Periodic textures wrap around the half-texel edge. Elevations clamp at the end samples.
    p = (coord % 1.0) * size - 0.5 if wrap else np.clip(coord, 0.0, 1.0) * (size - 1)
    lo = np.floor(p).astype(np.int32)
    fraction = (p - lo)[..., None]
    if wrap:
        return lo % size, (lo + 1) % size, fraction
    return lo, np.minimum(lo + 1, size - 1), fraction


def _bilinear(img: np.ndarray, u: np.ndarray, v: np.ndarray, wrap_u: bool, wrap_v: bool) -> np.ndarray:
    h, w = img.shape[:2]
    x0, x1, tx = _axis(u, w, wrap_u)
    y0, y1, ty = _axis(v, h, wrap_v)
    return (img[y0, x0] * (1.0 - tx) + img[y0, x1] * tx) * (1.0 - ty) + (
        img[y1, x0] * (1.0 - tx) + img[y1, x1] * tx
    ) * ty


def sample_bilinear_wrap(img: np.ndarray, u: np.ndarray, v: np.ndarray) -> np.ndarray:
    return _bilinear(img, u, v, True, True)


def sample_bilinear_clamp(img: np.ndarray, u: np.ndarray, v: np.ndarray, wrap_u: bool = True) -> np.ndarray:
    return _bilinear(img, u, v, wrap_u, False)


def make_seamless_wrap(tex: np.ndarray, blend_frac: float = 0.14, *, vertical: bool = True) -> np.ndarray:
    """Blend a horizontal repeat and optionally repeat vertically for ground tiles."""
    h, w = tex.shape[:2]
    # Remove any broad left-to-right or top-to-bottom linear lighting ramp so opposite edges
    # share the same average brightness and hue before crossfading.
    arr = tex.astype(np.float32, copy=True)
    col_mean = arr.mean(axis=0)  # (w, 3)
    x_norm = np.linspace(-0.5, 0.5, w, dtype=np.float32)[:, None]
    x_slope = col_mean[-max(4, w // 16) :].mean(axis=0) - col_mean[: max(4, w // 16)].mean(axis=0)
    corrected = arr - x_norm[None, :, :] * x_slope[None, None, :]
    if vertical:
        row_mean = arr.mean(axis=1)
        y_norm = np.linspace(-0.5, 0.5, h, dtype=np.float32)[:, None]
        y_slope = row_mean[-max(4, h // 16) :].mean(axis=0) - row_mean[: max(4, h // 16)].mean(axis=0)
        corrected -= y_norm[:, None, :] * y_slope[None, None, :]
    arr = np.clip(corrected, 0.0, 255.0)

    bw = max(6, int(w * blend_frac))
    # Horizontal seamless pass: roll seam to x = w // 2 and blend smoothly to 1.0 at the seam.
    shifted_x = np.roll(arr, w // 2, axis=1)
    out = shifted_x.copy()
    xs = np.arange(w // 2 - bw, w // 2 + bw)
    tx = (xs - (w // 2 - bw)) / float(max(1, 2 * bw - 1))
    wx = 0.5 * (1.0 - np.cos(np.pi * (1.0 - np.abs(2.0 * tx - 1.0))))
    out[:, xs] = out[:, xs] * (1.0 - wx[None, :, None]) + arr[:, xs] * wx[None, :, None]
    out = np.roll(out, -(w // 2), axis=1)
    if not vertical:
        return out

    # Vertical seamless pass: roll seam to y = h // 2 and blend smoothly to 1.0 at the seam.
    bh = max(6, int(h * blend_frac))
    shifted_y = np.roll(out, h // 2, axis=0)
    out_y = shifted_y.copy()
    ys = np.arange(h // 2 - bh, h // 2 + bh)
    ty = (ys - (h // 2 - bh)) / float(max(1, 2 * bh - 1))
    wy = 0.5 * (1.0 - np.cos(np.pi * (1.0 - np.abs(2.0 * ty - 1.0))))
    out_y[ys, :] = out_y[ys, :] * (1.0 - wy[:, None, None]) + out[ys, :] * wy[:, None, None]
    return np.roll(out_y, -(h // 2), axis=0)
