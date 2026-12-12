"""Chroma keying, physical sprite anchors, footprint slicing and banner animation."""

from __future__ import annotations

from typing import Literal

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from .model import Animation, Sprite


def chroma_key_magenta(
    rgb_u8: np.ndarray,
    lo: float = 18.0,
    hi: float = 82.0,
    foliage_mode: Literal["none", "green", "autumn"] = "none",
) -> np.ndarray:
    """Despill pure #FF00FF chroma key into crisp RGBA uint8 with zero magenta halo."""
    rgb = rgb_u8.astype(np.float32)
    r, g, b = rgb[:, :, 0], rgb[:, :, 1], rgb[:, :, 2]
    m_excess = np.minimum(r, b) - g
    alpha = np.clip((hi - m_excess) / (hi - lo), 0.0, 1.0)
    alpha = np.where(alpha < 0.07, 0.0, alpha)
    alpha = np.where(alpha > 0.96, 1.0, alpha)

    despill = rgb.copy()
    if foliage_mode == "green":
        spill = np.maximum(0.0, m_excess - 2.0)
        despill[:, :, 0] = np.clip(r - spill, 0.0, 255.0)
        despill[:, :, 2] = np.clip(b - spill, 0.0, 255.0)
        edge = (alpha > 0.0) & (alpha < 0.98) & (b > g)
        if np.any(edge):
            despill[:, :, 2] = np.where(edge, np.minimum(despill[:, :, 2], g * 0.92), despill[:, :, 2])
            despill[:, :, 0] = np.where(edge, np.minimum(despill[:, :, 0], g * 1.05), despill[:, :, 0])
    elif foliage_mode == "autumn":
        spill = np.maximum(0.0, m_excess - 2.0)
        despill[:, :, 2] = np.clip(b - spill * 1.15, 0.0, 255.0)
        despill[:, :, 0] = np.clip(r - spill * 0.45, 0.0, 255.0)
        edge = (alpha > 0.0) & (alpha < 0.98) & (b > g * 0.85)
        if np.any(edge):
            despill[:, :, 2] = np.where(edge, np.minimum(despill[:, :, 2], g * 0.65), despill[:, :, 2])
    else:
        fringe = m_excess > 10.0
        if np.any(fringe):
            spill = np.maximum(0.0, m_excess - 10.0)
            despill[:, :, 0] = np.clip(r - spill * 0.95, 0.0, 255.0)
            despill[:, :, 2] = np.clip(b - spill * 0.95, 0.0, 255.0)
            edge = fringe & (alpha > 0.0) & (alpha < 0.98)
            if np.any(edge):
                target = g * 1.05
                w = np.clip((1.0 - alpha) * 0.78, 0.0, 0.78)
                for c in (0, 2):
                    despill[:, :, c] = np.where(
                        edge, despill[:, :, c] * (1.0 - w) + target * w, despill[:, :, c]
                    )

    out = np.zeros((rgb.shape[0], rgb.shape[1], 4), dtype=np.uint8)
    out[:, :, :3] = np.clip(despill, 0.0, 255.0).astype(np.uint8)
    out[:, :, 3] = np.clip(np.round(alpha * 255.0), 0, 255).astype(np.uint8)
    return out


def sheet_cell(pixels: np.ndarray, index: int, side: int = 2) -> np.ndarray:
    """Read a square atlas in row-major order, excluding any trailing gutter."""
    row, col = divmod(index, side)
    h, w = pixels.shape[0] // side, pixels.shape[1] // side
    return pixels[row * h : (row + 1) * h, col * w : (col + 1) * w]


def visible_crop(cell: np.ndarray, threshold: int = 20) -> np.ndarray:
    """Ignore residual keying noise when locating the art in an atlas cell."""
    ys, xs = np.where(cell[:, :, 3] > threshold)
    if not ys.size:
        raise ValueError("No visible pixels in sprite cell after keying")
    return cell[ys.min() : ys.max() + 1, xs.min() : xs.max() + 1]


def crop_scale_shadow(
    cell_rgba: np.ndarray, target_h: int, ay_frac: float, srx: int, sry: int, scale: int, ax_frac: float = 0.5
) -> Sprite:
    im = Image.fromarray(visible_crop(cell_rgba))
    target_w = max(4, int(round(im.width * (target_h / im.height))))
    im_scaled = im.resize((target_w, target_h), Image.Resampling.LANCZOS)

    pad = 16 * scale
    cw_out = target_w + pad * 2
    ch_out = target_h + pad * 2
    base_im = Image.new("RGBA", (cw_out, ch_out), (0, 0, 0, 0))
    ax = pad + int(target_w * ax_frac)
    ay = pad + int(round(target_h * ay_frac))
    sh = Image.new("RGBA", (cw_out, ch_out), (0, 0, 0, 0))
    draw = ImageDraw.Draw(sh)
    # Only bake a small, neutral contact. The moving sun supplies direction and cast length.
    rx, ry = round(0.74 * srx), round(0.66 * sry)
    draw.ellipse((ax - rx, ay - ry, ax + rx, ay + ry), fill=(18, 18, 24, 46))
    sh = sh.filter(ImageFilter.GaussianBlur(radius=2.5 * scale))
    base_im.alpha_composite(sh)
    base_im.alpha_composite(im_scaled, (pad, pad))

    arr_o = np.asarray(base_im)
    oy, ox = np.where(arr_o[:, :, 3] > 2)
    y0, y1 = int(oy.min()), int(oy.max()) + 1
    x0, x1 = int(ox.min()), int(ox.max()) + 1
    return base_im.crop((x0, y0, x1, y1)), (ax - x0, ay - y0)


def flip_prop(prop: Sprite) -> Sprite:
    im, (ax, ay) = prop
    return im.transpose(Image.Transpose.FLIP_LEFT_RIGHT), (im.width - ax, ay)


def split_prop(sprite: Sprite, tile_w: int, tile_h: int, *, axis: Literal["x", "y"]) -> tuple[Sprite, Sprite]:
    """Split on a vertical plane. The front slice owns the seam, so alpha is never doubled."""
    image, (ax, ay) = sprite
    pixels = np.asarray(image)
    columns = np.arange(image.width)
    front_mask = columns >= ax if axis == "x" else columns <= ax
    offset = tile_w // 2 if axis == "x" else -(tile_w // 2)
    back, front = pixels.copy(), pixels.copy()
    back[:, front_mask, 3] = 0
    front[:, ~front_mask, 3] = 0
    return (Image.fromarray(back), (ax - offset, ay - tile_h // 2)), (
        Image.fromarray(front),
        (ax + offset, ay + tile_h // 2),
    )


def make_waving_banner_frames(
    sprite: Sprite,
    scale: int,
    frame_count: int = 6,
) -> Animation:
    """Synthesize seamless looping wind-wave frames for a hanging crimson war banner while locking its pole & base."""
    im, (ax, ay) = sprite
    pad = 8 * scale
    w, h = im.size
    pw, ph = w + pad * 2, h + pad * 2
    base = np.zeros((ph, pw, 4), dtype=np.float32)
    base[pad : pad + h, pad : pad + w] = np.asarray(im, dtype=np.float32)
    yy, xx = np.mgrid[0:ph, 0:pw].astype(np.float32)

    ny = (yy - pad) / max(1.0, float(h))
    nx = (xx - pad) / max(1.0, float(w))
    v_top = np.clip((ny - 0.22) / 0.14, 0.0, 1.0)
    v_bot = np.clip((0.76 - ny) / 0.08, 0.0, 1.0)
    tail_bias = 0.40 + 0.60 * np.clip((ny - 0.26) / 0.42, 0.0, 1.0)
    # Isolate bright crimson/gold banner cloth & ribbons while locking the dark brown wooden shaft completely straight.
    r_c, b_c, a_c = base[:, :, 0], base[:, :, 2], base[:, :, 3]
    is_cloth_hue = ((r_c - b_c) > 48.0) & (r_c > 118.0) & (a_c > 20.0)
    # Protect the lower vertical spear shaft column below the hanging fabric so it stays ramrod straight.
    pole_guard = 1.0 - np.clip((0.065 - np.abs(nx - 0.35)) / 0.03, 0.0, 1.0) * np.clip(
        (ny - 0.48) / 0.12, 0.0, 1.0
    )
    cloth_im = Image.fromarray(is_cloth_hue.astype(np.uint8) * 255).filter(
        ImageFilter.GaussianBlur(radius=2.5 * scale)
    )
    cloth_w = np.asarray(cloth_im, dtype=np.float32) / 255.0
    env = v_top * v_bot * tail_bias * np.clip(cloth_w * 1.35, 0.0, 1.0) * pole_guard

    frames: list[Image.Image] = []
    amp_x = 4.6 * scale
    amp_y = 1.6 * scale
    for f in range(frame_count):
        phase = 2.0 * np.pi * float(f) / float(frame_count)
        wave = np.sin(ny * 7.5 + nx * 2.2 - phase)
        wave2 = 0.35 * np.sin(ny * 13.0 - phase * 2.0)
        dx_f = (wave + wave2) * amp_x * env
        dy_f = np.cos(ny * 7.5 + nx * 2.2 - phase) * amp_y * env
        sx = np.clip(xx - dx_f, 0.0, pw - 1.001)
        sy = np.clip(yy - dy_f, 0.0, ph - 1.001)
        x0 = np.floor(sx).astype(np.int32)
        y0 = np.floor(sy).astype(np.int32)
        fx = (sx - x0)[..., None]
        fy = (sy - y0)[..., None]
        x1 = np.minimum(x0 + 1, pw - 1)
        y1 = np.minimum(y0 + 1, ph - 1)
        out = (
            base[y0, x0] * (1.0 - fx) * (1.0 - fy)
            + base[y0, x1] * fx * (1.0 - fy)
            + base[y1, x0] * (1.0 - fx) * fy
            + base[y1, x1] * fx * fy
        )
        shade = 1.0 + 0.08 * wave * env
        out[:, :, :3] = np.clip(out[:, :, :3] * shade[..., None], 0.0, 255.0)
        frames.append(Image.fromarray(np.clip(np.round(out), 0, 255).astype(np.uint8)))
    return frames, (ax + pad, ay + pad)
