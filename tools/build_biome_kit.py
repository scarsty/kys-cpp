#!/usr/bin/env python3
"""Compile 2x HiDPI modular 2D biome kits into WebP Q80 archives for TextureManager.

Outputs integer-indexed <id>.webp sprites and logical 1x `index.txt` anchors
matching the sprite ID contract in `src/BiomeKit.h`:
  - work/game-dev/resource/kit-palace-estate.zip
  - work/game-dev/resource/kit-shared-nature.zip
  - work/game-dev/resource/kit-mountain-sect.zip
  - work/game-dev/resource/kit-snow-mountain.zip
  - work/game-dev/resource/kit-mountain-cave.zip
  - work/game-dev/resource/kit-riverside.zip
  - work/game-dev/resource/kit-chess-hubs.zip

Usage:
  python tools/build_biome_kit.py
  python tools/build_biome_kit.py --pack kit-palace-estate
"""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import io
import json
from pathlib import Path
import zipfile

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_MANIFEST = ROOT / "tools" / "biome_kit_manifest.json"
LOGICAL_TILE_W = 36
LOGICAL_TILE_H = 18


def encode_webp(im: Image.Image, quality: int) -> bytes:
    buf = io.BytesIO()
    im.save(buf, format="WEBP", quality=quality, alpha_quality=100, method=6)
    return buf.getvalue()


def make_paper_wall_face(
    rgb_or_rgba: np.ndarray,
    out_w: int,
    out_h: int,
    backing_top: tuple[float, float, float] | None = None,
    backing_bot: tuple[float, float, float] | None = None,
    bottom_ao: float = 0.0,
) -> tuple[Image.Image, tuple[int, int]]:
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
    im = Image.fromarray(out, "RGB").resize((out_w, out_h), Image.Resampling.LANCZOS).convert("RGBA")
    return im, (0, 0)


def make_paper_wall_cap(
    rgb_patch: np.ndarray,
    size: int = 64,
    bevel_strength: float = 0.14,
    tint_rgb: tuple[float, float, float] | None = None,
) -> tuple[Image.Image, tuple[int, int]]:
    """Build an opaque square Paper 2.5D wall top-cap texture with subtle edge bevel."""
    rgb = rgb_patch[:, :, :3].astype(np.float32)
    if tint_rgb is not None:
        mean = np.maximum(1.0, rgb.mean(axis=(0, 1)))
        rgb = rgb * (np.array(tint_rgb, dtype=np.float32) / mean)
    im = Image.fromarray(np.clip(np.round(rgb), 0, 255).astype(np.uint8), "RGB").resize(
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
    return Image.fromarray(out, "RGB").convert("RGBA"), (0, 0)


def sample_bilinear_wrap(img: np.ndarray, u: np.ndarray, v: np.ndarray) -> np.ndarray:
    h, w = img.shape[:2]
    fx = (u % 1.0) * w - 0.5
    fy = (v % 1.0) * h - 0.5
    x0 = np.floor(fx).astype(np.int32)
    y0 = np.floor(fy).astype(np.int32)
    tx = (fx - x0)[..., None]
    ty = (fy - y0)[..., None]
    x0 = x0 % w
    x1 = (x0 + 1) % w
    y0 = y0 % h
    y1 = (y0 + 1) % h
    return (
        (img[y0, x0] * (1.0 - tx) + img[y0, x1] * tx) * (1.0 - ty)
        + (img[y1, x0] * (1.0 - tx) + img[y1, x1] * tx) * ty
    )


def sample_bilinear_clamp(img: np.ndarray, u: np.ndarray, v: np.ndarray, wrap_u: bool = True) -> np.ndarray:
    h, w = img.shape[:2]
    if wrap_u:
        fx = (u % 1.0) * w - 0.5
        x0 = np.floor(fx).astype(np.int32)
        tx = (fx - x0)[..., None]
        x0 = x0 % w
        x1 = (x0 + 1) % w
    else:
        fx = np.clip(u, 0.0, 1.0) * (w - 1)
        x0 = np.floor(fx).astype(np.int32)
        tx = (fx - x0)[..., None]
        x0 = np.clip(x0, 0, w - 1)
        x1 = np.clip(x0 + 1, 0, w - 1)
    fy = np.clip(v, 0.0, 1.0) * (h - 1)
    y0 = np.floor(fy).astype(np.int32)
    ty = (fy - y0)[..., None]
    y0 = np.clip(y0, 0, h - 1)
    y1 = np.clip(y0 + 1, 0, h - 1)
    return (
        (img[y0, x0] * (1.0 - tx) + img[y0, x1] * tx) * (1.0 - ty)
        + (img[y1, x0] * (1.0 - tx) + img[y1, x1] * tx) * ty
    )


def chroma_key_magenta(
    rgb_u8: np.ndarray, lo: float = 18.0, hi: float = 82.0, foliage_mode: str = "none"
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
                    despill[:, :, c] = np.where(edge, despill[:, :, c] * (1.0 - w) + target * w, despill[:, :, c])

    out = np.zeros((rgb.shape[0], rgb.shape[1], 4), dtype=np.uint8)
    out[:, :, :3] = np.clip(despill, 0.0, 255.0).astype(np.uint8)
    out[:, :, 3] = np.clip(np.round(alpha * 255.0), 0, 255).astype(np.uint8)
    return out


def make_seamless_wrap(tex: np.ndarray, blend_frac: float = 0.14) -> np.ndarray:
    """Force C1-continuous wrap-around tiling across both axes with zero edge step."""
    h, w = tex.shape[:2]
    # Remove any broad left-to-right or top-to-bottom linear lighting ramp so opposite edges
    # share the same average brightness and hue before crossfading.
    arr = tex.astype(np.float32, copy=True)
    col_mean = arr.mean(axis=0)  # (w, 3)
    row_mean = arr.mean(axis=1)  # (h, 3)
    x_norm = np.linspace(-0.5, 0.5, w, dtype=np.float32)[:, None]
    y_norm = np.linspace(-0.5, 0.5, h, dtype=np.float32)[:, None]
    x_slope = (col_mean[-max(4, w // 16):].mean(axis=0) - col_mean[:max(4, w // 16)].mean(axis=0))
    y_slope = (row_mean[-max(4, h // 16):].mean(axis=0) - row_mean[:max(4, h // 16)].mean(axis=0))
    arr = np.clip(arr - x_norm[None, :, :] * x_slope[None, None, :] - y_norm[:, None, :] * y_slope[None, None, :], 0.0, 255.0)

    bw = max(6, int(w * blend_frac))
    bh = max(6, int(h * blend_frac))
    # Horizontal seamless pass: roll seam to x = w // 2 and blend smoothly to 1.0 at the seam.
    shifted_x = np.roll(arr, w // 2, axis=1)
    out = shifted_x.copy()
    xs = np.arange(w // 2 - bw, w // 2 + bw)
    tx = (xs - (w // 2 - bw)) / float(max(1, 2 * bw - 1))
    wx = 0.5 * (1.0 - np.cos(np.pi * (1.0 - np.abs(2.0 * tx - 1.0))))
    out[:, xs] = out[:, xs] * (1.0 - wx[None, :, None]) + arr[:, xs] * wx[None, :, None]
    out = np.roll(out, -(w // 2), axis=1)

    # Vertical seamless pass: roll seam to y = h // 2 and blend smoothly to 1.0 at the seam.
    shifted_y = np.roll(out, h // 2, axis=0)
    out_y = shifted_y.copy()
    ys = np.arange(h // 2 - bh, h // 2 + bh)
    ty = (ys - (h // 2 - bh)) / float(max(1, 2 * bh - 1))
    wy = 0.5 * (1.0 - np.cos(np.pi * (1.0 - np.abs(2.0 * ty - 1.0))))
    out_y[ys, :] = out_y[ys, :] * (1.0 - wy[:, None, None]) + out[ys, :] * wy[:, None, None]
    return np.roll(out_y, -(h // 2), axis=0)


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
) -> dict[tuple[int, int], tuple[Image.Image, tuple[int, int]]]:
    raw = grade_ground_rgb(np.asarray(Image.open(src_path).convert("RGB"), dtype=np.float32), brightness, contrast)
    # Always sample the full seamlessly-wrapped source across the 4x4 periodic grid so organic
    # dirt/loam/grass terrains never show 1-tile seam grids or degenerate macro-wave lattices.
    tex = make_seamless_wrap(raw)
    w_img, h_img = tile_w * 2, tile_h * 2
    yy, xx = np.mgrid[0:h_img, 0:w_img].astype(np.float32)
    dx = (xx + 0.5 - tile_w) / float(tile_w)
    dy = (yy + 0.5 - tile_h) / float(tile_h)
    fx = 0.5 * (dx + dy) + 0.5
    fy = 0.5 * (dy - dx) + 0.5
    inside = (np.abs(dx) + np.abs(dy)) <= 1.035
    tiles: dict[tuple[int, int], tuple[Image.Image, tuple[int, int]]] = {}
    for ty in range(period):
        for tx in range(period):
            u = ((tx + fx) / float(period)) * tex_repeat
            v = ((ty + fy) / float(period)) * tex_repeat
            rgb = sample_bilinear_wrap(tex, u, v)
            rgba = np.zeros((h_img, w_img, 4), dtype=np.uint8)
            rgba[:, :, :3] = np.clip(np.round(rgb), 0, 255).astype(np.uint8)
            rgba[:, :, 3] = np.where(inside, 255, 0).astype(np.uint8)
            tiles[(tx, ty)] = (Image.fromarray(rgba, "RGBA"), (tile_w, tile_h))
    return tiles


def make_carpet_tiles(
    carpet_path: Path, tile_w: int, tile_h: int
) -> tuple[dict[tuple[int, int], tuple[Image.Image, tuple[int, int]]], dict[int, tuple[Image.Image, tuple[int, int]]]]:
    tex = make_seamless_wrap(np.asarray(Image.open(carpet_path).convert("RGB"), dtype=np.float32))
    w_img, h_img = tile_w * 2, tile_h * 2
    yy, xx = np.mgrid[0:h_img, 0:w_img].astype(np.float32)
    dx = (xx + 0.5 - tile_w) / float(tile_w)
    dy = (yy + 0.5 - tile_h) / float(tile_h)
    fx = 0.5 * (dx + dy) + 0.5
    fy = 0.5 * (dy - dx) + 0.5
    inside = (np.abs(dx) + np.abs(dy)) <= 1.035

    gold_hi = np.array([224.0, 184.0, 86.0], dtype=np.float32)
    gold_lo = np.array([172.0, 126.0, 44.0], dtype=np.float32)
    trim_dk = np.array([98.0, 22.0, 18.0], dtype=np.float32)

    def render_one(tx: int, ty: int, bmask: int) -> tuple[Image.Image, tuple[int, int]]:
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
        rgba = np.zeros((h_img, w_img, 4), dtype=np.uint8)
        rgba[:, :, :3] = np.clip(np.round(rgb), 0, 255).astype(np.uint8)
        rgba[:, :, 3] = np.where(inside, 255, 0).astype(np.uint8)
        return Image.fromarray(rgba, "RGBA"), (tile_w, tile_h)

    interior = {(tx, ty): render_one(tx, ty, 0) for ty in range(4) for tx in range(4)}
    borders = {bm: render_one(0, 0, bm) for bm in range(1, 16)}
    return interior, borders


def make_curb_ground_overlay(tile_w: int, tile_h: int, mask_nesw: int) -> tuple[Image.Image, tuple[int, int]]:
    w_img, h_img = tile_w * 2, tile_h * 2
    yy, xx = np.mgrid[0:h_img, 0:w_img].astype(np.float32)
    dx = (xx + 0.5 - tile_w) / float(tile_w)
    dy = (yy + 0.5 - tile_h) / float(tile_h)
    fx = 0.5 * (dx + dy) + 0.5
    fy = 0.5 * (dy - dx) + 0.5
    inside = (np.abs(dx) + np.abs(dy)) <= 1.035
    rgba = np.zeros((h_img, w_img, 4), dtype=np.float32)
    border_w = 0.14
    if mask_nesw & 1:
        rgba[inside & (fy < border_w)] = [218, 210, 195, 215]
    if mask_nesw & 8:
        rgba[inside & (fx < border_w)] = [210, 202, 187, 215]
    if mask_nesw & 2:
        rgba[inside & (fx > 1.0 - border_w)] = [118, 110, 99, 230]
    if mask_nesw & 4:
        rgba[inside & (fy > 1.0 - border_w)] = [142, 134, 122, 230]
    return Image.fromarray(np.clip(rgba, 0, 255).astype(np.uint8), "RGBA"), (tile_w, tile_h)


def _reachable_corner_codes(self_val: int) -> list[tuple[int, tuple[int, int, int, int]]]:
    """Return sorted list of (base3_code, (q_nw, q_ne, q_se, q_sw)) reachable from all 256 8-neighbor masks."""
    seen: dict[int, tuple[int, int, int, int]] = {}
    for mask8 in range(256):
        n = (mask8 >> 0) & 1
        e = (mask8 >> 1) & 1
        s = (mask8 >> 2) & 1
        w = (mask8 >> 3) & 1
        ne = (mask8 >> 4) & 1
        se = (mask8 >> 5) & 1
        sw = (mask8 >> 6) & 1
        nw = (mask8 >> 7) & 1
        raw = (
            self_val + n + w + nw,
            self_val + n + e + ne,
            self_val + s + e + se,
            self_val + s + w + sw,
        )
        if self_val == 0:
            q = tuple(max(0, c - 1) for c in raw)
        else:
            q = tuple(max(0, 3 - c) for c in raw)
        code = q[0] + q[1] * 3 + q[2] * 9 + q[3] * 27
        if code > 0:
            seen[code] = q
    return sorted(seen.items())


def make_soil_blob_transitions(
    earth_path: Path,
    grass_path: Path,
    tile_w: int,
    tile_h: int,
    overlay_is_earth: bool,
    earth_brightness: float = 0.92,
    earth_contrast: float = 1.08,
    grass_brightness: float = 1.12,
    grass_contrast: float = 1.0,
) -> tuple[dict[int, tuple[Image.Image, tuple[int, int]]], dict[int, tuple[Image.Image, tuple[int, int]]]]:
    """Build C0-continuous 8-neighbor crisp blade-edge organic soil/grass transition overlays.

    Returns:
      - blob_sprites: dict[code (1..80), (Image, anchor)] for all 66 reachable corner states
      - straight_alt: dict[dir (0=N, 1=E, 2=S, 3=W), (Image, anchor)] parity-1 S-curve variants
    """
    earth_full = grade_ground_rgb(
        np.asarray(Image.open(earth_path).convert("RGB"), dtype=np.float32), earth_brightness, earth_contrast
    )
    grass_full = grade_ground_rgb(
        np.asarray(Image.open(grass_path).convert("RGB"), dtype=np.float32), grass_brightness, grass_contrast
    )
    # Match exact 1-tile texel scale (1024 / 4 = 256px), enforce C1 1-periodicity, and match mean tone to the wrapped 4x4 ground.
    earth_wrapped = make_seamless_wrap(earth_full)
    grass_wrapped = make_seamless_wrap(grass_full)
    he, we = earth_full.shape[:2]
    hg, wg = grass_full.shape[:2]
    earth_crop = make_seamless_wrap(earth_full[: he // 4 + 32, : we // 4 + 32])
    grass_crop = make_seamless_wrap(grass_full[: hg // 4 + 32, : wg // 4 + 32])
    earth_tile_tex = np.clip(earth_crop + (earth_wrapped.mean(axis=(0, 1)) - earth_crop.mean(axis=(0, 1))), 0.0, 255.0)
    grass_tile_tex = np.clip(grass_crop + (grass_wrapped.mean(axis=(0, 1)) - grass_crop.mean(axis=(0, 1))), 0.0, 255.0)

    w_img, h_img = tile_w * 2, tile_h * 2
    yy, xx = np.mgrid[0:h_img, 0:w_img].astype(np.float32)
    dx = (xx + 0.5 - tile_w) / float(tile_w)
    dy = (yy + 0.5 - tile_h) / float(tile_h)
    fx = 0.5 * (dx + dy) + 0.5
    fy = 0.5 * (dy - dx) + 0.5
    inside = (np.abs(dx) + np.abs(dy)) <= 1.035

    earth_rgb = sample_bilinear_wrap(earth_tile_tex, fx, fy)
    grass_rgb = sample_bilinear_wrap(grass_tile_tex, fx, fy)

    # High-pass local micro-detail height maps so organic blade edges never bias visible transition pixels brighter than base tiles.
    def local_highpass(field_2d: np.ndarray, radius: int = 4) -> np.ndarray:
        acc = np.zeros_like(field_2d)
        count = 0
        for oy in range(-radius, radius + 1, 2):
            for ox in range(-radius, radius + 1, 2):
                acc += np.roll(np.roll(field_2d, oy, axis=0), ox, axis=1)
                count += 1
        hp = field_2d - acc / float(count)
        return np.clip(hp / max(1e-4, hp.std()), -1.8, 1.8)

    g_blade = (grass_rgb[:, :, 1] - 0.5 * (grass_rgb[:, :, 0] + grass_rgb[:, :, 2])) + 0.45 * grass_rgb.mean(axis=2)
    h_grass = local_highpass(g_blade) * 0.45
    e_lum = earth_rgb.mean(axis=2)
    h_earth = local_highpass(e_lum) * 0.35

    # Strictly 1-periodic multi-octave organic boundary warp (identical at fx=0/1 and fy=0/1).
    tau = 2.0 * np.pi
    n_per = (
        np.sin(tau * fx + 0.7) * np.cos(tau * fy - 0.4) * 0.045
        + np.sin(tau * (2.0 * fx - fy) + 1.3) * 0.030
        + np.cos(tau * (fx + 2.0 * fy) - 0.9) * 0.022
        + np.sin(tau * (3.0 * fx + 2.0 * fy) + 2.1) * 0.015
    )
    bubble = 16.0 * np.clip(fx, 0.0, 1.0) * np.clip(1.0 - fx, 0.0, 1.0) * np.clip(fy, 0.0, 1.0) * np.clip(1.0 - fy, 0.0, 1.0)

    # Straight-edge codes: N=(1,1,0,0)=4, E=(0,1,1,0)=12, S=(0,0,1,1)=36, W=(1,0,0,1)=28
    straight_codes = {4: 0, 12: 1, 36: 2, 28: 3}

    def render_state(q: tuple[int, int, int, int], straight_dir: int | None, phase_sign: float) -> tuple[Image.Image, tuple[int, int]]:
        # Apply center bubble ONLY on isolated 1-tile blobs / narrow tips (sum(q) >= 6) so normal curves sweep smoothly without scalloping.
        q_sum = sum(q)
        bubble_w = 0.30 if q_sum >= 7 else (0.16 if q_sum == 6 else 0.0)
        if overlay_is_earth:
            c_nw, c_ne, c_se, c_sw = ((v + 1) * 0.25 for v in q)
            b_field = (
                (1.0 - fx) * (1.0 - fy) * c_nw
                + fx * (1.0 - fy) * c_ne
                + fx * fy * c_se
                + (1.0 - fx) * fy * c_sw
                - bubble_w * bubble
            )
        else:
            c_nw, c_ne, c_se, c_sw = ((3 - v) * 0.25 for v in q)
            b_field = (
                (1.0 - fx) * (1.0 - fy) * c_nw
                + fx * (1.0 - fy) * c_ne
                + fx * fy * c_se
                + (1.0 - fx) * fy * c_sw
                + bubble_w * bubble
            )

        if straight_dir is not None:
            # Interior-confined S-curve warp that vanishes identically on all 4 tile edges (fx in {0,1} or fy in {0,1}),
            # guaranteeing strict C0 continuity across any shared edge regardless of neighboring tile code.
            u_c = np.clip(fx, 0.0, 1.0)
            v_c = np.clip(fy, 0.0, 1.0)
            amp = phase_sign * 0.14
            if straight_dir == 0:
                b_field = b_field + amp * np.sin(np.pi * u_c) * (4.0 * v_c * (1.0 - v_c) * (1.0 - v_c))
            elif straight_dir == 1:
                b_field = b_field + amp * np.sin(np.pi * v_c) * (4.0 * u_c * u_c * (1.0 - u_c))
            elif straight_dir == 2:
                b_field = b_field + amp * np.sin(np.pi * u_c) * (4.0 * v_c * v_c * (1.0 - v_c))
            elif straight_dir == 3:
                b_field = b_field + amp * np.sin(np.pi * v_c) * (4.0 * u_c * (1.0 - u_c) * (1.0 - u_c))

        # Crisp blade-driven transition using identical symmetric blend on both sides so shared edges match cleanly.
        field = b_field + n_per + 0.115 * (h_earth - h_grass)
        width = 0.105
        t_earth = np.clip((field - (0.50 - width)) / (2.0 * width), 0.0, 1.0)
        a_earth = t_earth * t_earth * (3.0 - 2.0 * t_earth)
        if overlay_is_earth:
            a = a_earth
            col = earth_rgb
        else:
            a = 1.0 - a_earth
            col = grass_rgb

        rgba = np.zeros((h_img, w_img, 4), dtype=np.uint8)
        rgba[:, :, :3] = np.clip(np.round(col), 0, 255).astype(np.uint8)
        rgba[:, :, 3] = np.where(inside, np.clip(np.round(a * 255.0), 0, 255), 0).astype(np.uint8)
        return Image.fromarray(rgba, "RGBA"), (tile_w, tile_h)

    blob_sprites: dict[int, tuple[Image.Image, tuple[int, int]]] = {}
    straight_alt: dict[int, tuple[Image.Image, tuple[int, int]]] = {}
    self_val = 0 if overlay_is_earth else 1
    for code, q in _reachable_corner_codes(self_val):
        sdir = straight_codes.get(code)
        blob_sprites[code] = render_state(q, sdir, +1.0)
        if sdir is not None:
            straight_alt[sdir] = render_state(q, sdir, -1.0)
    return blob_sprites, straight_alt


def make_stairs_sprites(terrace_src: Path, tile_w: int, tile_h: int) -> dict[str, tuple[Image.Image, tuple[int, int]]]:
    tex = np.asarray(Image.open(terrace_src).convert("RGB"), dtype=np.float32)
    stairs: dict[str, tuple[Image.Image, tuple[int, int]]] = {}
    w_img, h_img = tile_w * 2, tile_h * 2 + 12
    ax, ay = tile_w, tile_h + 6
    yy, xx = np.mgrid[0:h_img, 0:w_img].astype(np.float32)
    dx = (xx + 0.5 - ax) / float(tile_w)
    dy = (yy + 0.5 - ay) / float(tile_h)
    fx = 0.5 * (dx + dy) + 0.5
    fy = 0.5 * (dy - dx) + 0.5
    inside = (np.abs(dx) + np.abs(dy)) <= 1.035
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
        stairs[name] = (Image.fromarray(rgba, "RGBA"), (ax, ay))
    return stairs


def build_ext_palace_wall_tile(
    wall_rgba: np.ndarray, tile_w: int, tile_h: int, wall_px_h: int, bitmask: int, bay_parity: int = 0
) -> tuple[Image.Image, tuple[int, int]]:
    conn_n = bool(bitmask & 1)
    conn_e = bool(bitmask & 2)
    conn_s = bool(bitmask & 4)
    conn_w = bool(bitmask & 8)
    is_straight = bitmask in (5, 10)

    ridge_band = wall_rgba[114:148, :, :3].astype(np.float32)
    roof_band = wall_rgba[152:274, :, :3].astype(np.float32)
    upper_body = wall_rgba[276:626, :, :3].astype(np.float32)
    plinth_band = wall_rgba[626:756, :, :3].astype(np.float32)
    corner_col_band = wall_rgba[276:626, 646:698, :3].astype(np.float32)
    eave_lip_band = wall_rgba[252:274, :, :3].astype(np.float32)
    plinth_top_col = np.array([196.0, 189.0, 177.0], dtype=np.float32)
    soffit_col = np.array([42.0, 34.0, 30.0], dtype=np.float32)

    pad_x = tile_w + 16
    pad_top = wall_px_h + tile_h * 2 + 18
    pad_bot = tile_h + 12
    img_w, img_h = pad_x * 2, pad_top + pad_bot
    anchor_x, anchor_y = pad_x, pad_top

    canvas = np.zeros((img_h, img_w, 4), dtype=np.float32)
    zbuf = np.full((img_h, img_w), -1e9, dtype=np.float32)

    plinth_t, wall_t, roof_t = 0.39, 0.33, 0.48
    z_plinth, z_eave, z_ridge = 0.21, 0.68, 1.00

    yy, xx = np.mgrid[0:img_h, 0:img_w].astype(np.float32)
    px = xx + 0.5 - anchor_x
    # Align wall diamond center (u=0.5, v=0.5, z=0) with ground diamond center (py_ground = 0).
    py = yy + 0.5 - anchor_y + float(tile_h)

    def arm_boxes(ht: float) -> list[tuple[float, float, float, float]]:
        u0 = 0.0 if conn_w else (0.5 - ht)
        u1 = 1.0 if conn_e else (0.5 + ht)
        v0 = 0.0 if conn_n else (0.5 - ht)
        v1 = 1.0 if conn_s else (0.5 + ht)
        out = []
        if conn_w or conn_e or (not conn_n and not conn_s):
            out.append((u0, u1, 0.5 - ht, 0.5 + ht))
        if conn_n or conn_s:
            out.append((0.5 - ht, 0.5 + ht, v0, v1))
        return out

    plinth_boxes = arm_boxes(plinth_t)
    wall_boxes = arm_boxes(wall_t)
    roof_boxes = arm_boxes(roof_t)

    g_dx = px / float(tile_w)
    g_dy = (py - float(tile_h)) / float(tile_h)
    gu = 0.5 * (g_dx + g_dy) + 0.5
    gv = 0.5 * (g_dy - g_dx) + 0.5
    sh_u, sh_v = gu - 0.12, gv - 0.07
    dist_ao = np.full((img_h, img_w), 10.0, dtype=np.float32)
    for (bu0, bu1, bv0, bv1) in plinth_boxes:
        du = np.maximum(0.0, np.maximum(bu0 - sh_u, sh_u - bu1))
        dv = np.maximum(0.0, np.maximum(bv0 - sh_v, sh_v - bv1))
        dist_ao = np.minimum(dist_ao, np.hypot(du, dv))
    ao = np.clip((0.28 - dist_ao) / 0.28, 0.0, 1.0) ** 1.5 * 0.44
    ao = np.where((gu >= -0.25) & (gu <= 1.25) & (gv >= -0.25) & (gv <= 1.25), ao, 0.0)
    canvas[:, :, :3] = np.array([20.0, 17.0, 15.0], dtype=np.float32)
    canvas[:, :, 3] = ao * 255.0

    sw_shade = np.array([1.09, 1.05, 0.96], dtype=np.float32)
    se_shade = np.array([0.63, 0.66, 0.76], dtype=np.float32)

    def raster_horiz(u0: float, u1: float, v0: float, v1: float, z_lvl: float, rgb: np.ndarray, bias: float = 0.0):
        dy_s = (py + z_lvl * float(wall_px_h)) / float(tile_h)
        dx_s = px / float(tile_w)
        u = 0.5 * (dx_s + dy_s)
        v = 0.5 * (dy_s - dx_s)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (v >= v0 - 1e-4) & (v <= v1 + 1e-4)
        depth = u + v + bias
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        canvas[win, :3] = rgb
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_vert_sw(
        u0: float, u1: float, v_c: float, z0: float, z1: float, tex: np.ndarray,
        shade: np.ndarray, eave_shadow: bool = False, pin_corner_col: bool = False,
    ):
        u = px / float(tile_w) + v_c
        z = ((u + v_c) * float(tile_h) - py) / float(wall_px_h)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
        depth = u + v_c
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        uw, zw = u[win], z[win]
        tex_v = 1.0 - np.clip((zw - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
        col = sample_bilinear_clamp(tex, (uw + float(bay_parity)) * 0.25, tex_v, wrap_u=True) * shade
        if pin_corner_col:
            col_w = 0.14
            on_col = np.zeros_like(uw, dtype=bool)
            if not conn_w:
                on_col |= (uw - u0) < col_w
            if not conn_e:
                on_col |= (u1 - uw) < col_w
            if not is_straight:
                on_col |= np.abs(uw - 0.5) < 0.09
            if np.any(on_col):
                cu = np.clip(((uw[on_col] - u0) % col_w) / col_w, 0.0, 1.0)
                col[on_col] = sample_bilinear_clamp(corner_col_band, cu, tex_v[on_col], wrap_u=False) * shade
        if eave_shadow:
            eave_sh = 1.0 - np.clip((zw - (z1 - 0.16)) / 0.16, 0.0, 1.0) * 0.36
            base_ao = 1.0 - np.clip((z0 + 0.06 - zw) / 0.06, 0.0, 1.0) * 0.18
            col *= (eave_sh * base_ao)[..., None]
        canvas[win, :3] = col
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_vert_se(
        u_c: float, v0: float, v1: float, z0: float, z1: float, tex: np.ndarray,
        shade: np.ndarray, eave_shadow: bool = False, pin_corner_col: bool = False,
    ):
        v = u_c - px / float(tile_w)
        z = ((u_c + v) * float(tile_h) - py) / float(wall_px_h)
        m = (v >= v0 - 1e-4) & (v <= v1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
        depth = u_c + v
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        vw, zw = v[win], z[win]
        tex_v = 1.0 - np.clip((zw - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
        col = sample_bilinear_clamp(tex, (vw + float(bay_parity)) * 0.25, tex_v, wrap_u=True) * shade
        if pin_corner_col:
            col_w = 0.14
            on_col = np.zeros_like(vw, dtype=bool)
            if not conn_n:
                on_col |= (vw - v0) < col_w
            if not conn_s:
                on_col |= (v1 - vw) < col_w
            if not is_straight:
                on_col |= np.abs(vw - 0.5) < 0.09
            if np.any(on_col):
                cv = np.clip(((vw[on_col] - v0) % col_w) / col_w, 0.0, 1.0)
                col[on_col] = sample_bilinear_clamp(corner_col_band, cv, tex_v[on_col], wrap_u=False) * shade
        if eave_shadow:
            eave_sh = 1.0 - np.clip((zw - (z1 - 0.16)) / 0.16, 0.0, 1.0) * 0.36
            base_ao = 1.0 - np.clip((z0 + 0.06 - zw) / 0.06, 0.0, 1.0) * 0.18
            col *= (eave_sh * base_ao)[..., None]
        canvas[win, :3] = col
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    for (bu0, bu1, bv0, bv1) in plinth_boxes:
        raster_vert_sw(bu0, bu1, bv1, 0.0, z_plinth, plinth_band, sw_shade)
        raster_vert_se(bu1, bv0, bv1, 0.0, z_plinth, plinth_band, se_shade)
        raster_horiz(bu0, bu1, bv0, bv1, z_plinth, plinth_top_col, bias=-0.002)

    for (bu0, bu1, bv0, bv1) in wall_boxes:
        raster_vert_sw(bu0, bu1, bv1, z_plinth, z_eave, upper_body, sw_shade, True, not is_straight)
        raster_vert_se(bu1, bv0, bv1, z_plinth, z_eave, upper_body, se_shade, True, not is_straight)

    for (bu0, bu1, bv0, bv1) in roof_boxes:
        raster_horiz(bu0, bu1, bv0, bv1, z_eave - 0.015, soffit_col, bias=-0.005)

    slope = (z_ridge - z_eave) / roof_t
    su0 = 0.0 if conn_w else 0.5
    su1 = 1.0 if conn_e else 0.5
    sv0 = 0.0 if conn_n else 0.5
    sv1 = 1.0 if conn_s else 0.5

    def roof_dist(u_arr: np.ndarray, v_arr: np.ndarray) -> np.ndarray:
        du_x = np.maximum(0.0, np.maximum(su0 - u_arr, u_arr - su1))
        d_x = np.maximum(du_x, np.abs(v_arr - 0.5))
        dv_y = np.maximum(0.0, np.maximum(sv0 - v_arr, v_arr - sv1))
        d_y = np.maximum(np.abs(u_arr - 0.5), dv_y)
        return np.minimum(d_x, d_y)

    def raster_roof_slope(a_u: float, b_v: float, c_const: float, dir_axis: str, shade: np.ndarray):
        k = float(wall_px_h) / float(tile_h)
        denom = 2.0 + k * (a_u + b_v)
        if abs(denom) < 1e-5:
            return
        dx_s = px / float(tile_w)
        dy_s = py / float(tile_h)
        v = (dy_s - dx_s * (1.0 + k * a_u) + k * c_const) / denom
        u = v + dx_s
        z = c_const - a_u * u - b_v * v
        d_skel = roof_dist(u, v)
        z_exact = z_ridge - slope * d_skel
        m = (d_skel <= roof_t + 0.008) & (z >= z_eave - 0.015) & (np.abs(z - z_exact) < 0.016)
        depth = u + v + 0.03
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        uw, vw, dw = u[win], v[win], d_skel[win]
        t_slope = np.clip(dw / roof_t, 0.0, 1.0)
        s_along = (uw + float(bay_parity)) * 0.25 if dir_axis == "u" else (vw + float(bay_parity)) * 0.25
        du_c = np.abs(uw - 0.5)
        dv_c = np.abs(vw - 0.5)
        on_main = t_slope < 0.14
        on_hip = (not is_straight) & (np.abs(du_c - dv_c) < 0.055) & (dw > 0.04) & (dw <= roof_t + 0.006)
        is_ridge = on_main | on_hip
        col = np.empty((uw.size, 3), dtype=np.float32)
        if np.any(is_ridge):
            r_u = np.where(on_hip[is_ridge], (du_c[is_ridge] + dv_c[is_ridge]) * 0.5, s_along[is_ridge])
            r_v = np.where(
                on_hip[is_ridge],
                np.clip(np.abs(du_c[is_ridge] - dv_c[is_ridge]) / 0.055, 0.0, 1.0),
                np.clip(t_slope[is_ridge] / 0.14, 0.0, 1.0),
            )
            col[is_ridge] = sample_bilinear_clamp(ridge_band, r_u, r_v, wrap_u=True) * (shade * 1.12)
        if np.any(~is_ridge):
            col[~is_ridge] = sample_bilinear_clamp(
                roof_band, s_along[~is_ridge], np.clip((t_slope[~is_ridge] - 0.14) / 0.86, 0.0, 1.0), wrap_u=True
            ) * shade
        at_drip = t_slope > 0.93
        if np.any(at_drip):
            col[at_drip] *= 0.80
        canvas[win, :3] = col
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    raster_roof_slope(0.0, +slope, z_ridge + 0.5 * slope, "u", np.array([1.08, 1.04, 0.95], dtype=np.float32))
    raster_roof_slope(0.0, -slope, z_ridge - 0.5 * slope, "u", np.array([0.92, 0.90, 0.87], dtype=np.float32))
    raster_roof_slope(+slope, 0.0, z_ridge + 0.5 * slope, "v", np.array([0.83, 0.81, 0.79], dtype=np.float32))
    raster_roof_slope(-slope, 0.0, z_ridge - 0.5 * slope, "v", np.array([1.10, 1.06, 0.99], dtype=np.float32))

    z_drip_bot = z_eave - 0.04
    for (bu0, bu1, bv0, bv1) in roof_boxes:
        raster_vert_sw(bu0, bu1, bv1, z_drip_bot, z_eave, eave_lip_band, np.array([0.96, 0.92, 0.84], dtype=np.float32))
        raster_vert_se(bu1, bv0, bv1, z_drip_bot, z_eave, eave_lip_band, np.array([0.74, 0.72, 0.68], dtype=np.float32))

    alpha_u8 = np.clip(np.round(canvas[:, :, 3]), 0, 255).astype(np.uint8)
    ys, xs = np.where(alpha_u8 > 0)
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    out = np.zeros((y1 - y0, x1 - x0, 4), dtype=np.uint8)
    out[:, :, :3] = np.clip(np.round(canvas[y0:y1, x0:x1, :3]), 0, 255).astype(np.uint8)
    out[:, :, 3] = alpha_u8[y0:y1, x0:x1]
    return Image.fromarray(out, "RGBA"), (anchor_x - x0, anchor_y - y0)


def build_balustrade_tile(
    bal_rgba: np.ndarray, tile_w: int, tile_h: int, bal_px_h: int, bitmask: int, with_post: bool = True
) -> tuple[Image.Image, tuple[int, int]]:
    conn_n = bool(bitmask & 1)
    conn_e = bool(bitmask & 2)
    conn_s = bool(bitmask & 4)
    conn_w = bool(bitmask & 8)

    bay_curb = bal_rgba[630:756, 48:408, :3].astype(np.float32)
    bay_panel = bal_rgba[486:630, 48:408, :3].astype(np.float32)
    bay_open = bal_rgba[388:486, 48:408, :].astype(np.float32)
    bay_rail = bal_rgba[356:388, 48:408, :3].astype(np.float32)
    post_shaft = bal_rgba[356:756, 422:474, :3].astype(np.float32)
    finial_rgba = bal_rgba[204:356, 416:480, :].astype(np.float32)

    pad_x = tile_w + 14
    pad_top = bal_px_h + tile_h * 2 + 14
    pad_bot = tile_h + 10
    img_w, img_h = pad_x * 2, pad_top + pad_bot
    anchor_x, anchor_y = pad_x, pad_top

    canvas = np.zeros((img_h, img_w, 4), dtype=np.float32)
    zbuf = np.full((img_h, img_w), -1e9, dtype=np.float32)

    curb_t, panel_t, rail_t, post_t = 0.17, 0.105, 0.135, 0.165
    z_curb, z_sill, z_rail_bot, z_rail_top, z_post_top = 0.226, 0.487, 0.665, 0.725, 0.750

    yy, xx = np.mgrid[0:img_h, 0:img_w].astype(np.float32)
    px = xx + 0.5 - anchor_x
    py = yy + 0.5 - anchor_y + float(tile_h)

    def arm_boxes(ht: float) -> list[tuple[float, float, float, float]]:
        u0 = 0.0 if conn_w else (0.5 - ht)
        u1 = 1.0 if conn_e else (0.5 + ht)
        v0 = 0.0 if conn_n else (0.5 - ht)
        v1 = 1.0 if conn_s else (0.5 + ht)
        out = []
        if conn_w or conn_e or (not conn_n and not conn_s):
            out.append((u0, u1, 0.5 - ht, 0.5 + ht))
        if conn_n or conn_s:
            out.append((0.5 - ht, 0.5 + ht, v0, v1))
        return out

    g_dx = px / float(tile_w)
    g_dy = (py - float(tile_h)) / float(tile_h)
    gu = 0.5 * (g_dx + g_dy) + 0.5
    gv = 0.5 * (g_dy - g_dx) + 0.5
    sh_u, sh_v = gu - 0.08, gv - 0.05
    dist_ao = np.full((img_h, img_w), 10.0, dtype=np.float32)
    for (bu0, bu1, bv0, bv1) in arm_boxes(curb_t):
        du = np.maximum(0.0, np.maximum(bu0 - sh_u, sh_u - bu1))
        dv = np.maximum(0.0, np.maximum(bv0 - sh_v, sh_v - bv1))
        dist_ao = np.minimum(dist_ao, np.hypot(du, dv))
    ao = np.clip((0.20 - dist_ao) / 0.20, 0.0, 1.0) ** 1.5 * 0.36
    canvas[:, :, :3] = np.array([28.0, 25.0, 22.0], dtype=np.float32)
    canvas[:, :, 3] = ao * 255.0

    sw_sh = np.array([1.08, 1.05, 0.97], dtype=np.float32)
    se_sh = np.array([0.68, 0.70, 0.79], dtype=np.float32)
    top_marble = np.array([232.0, 226.0, 215.0], dtype=np.float32)
    sill_marble = np.array([218.0, 211.0, 198.0], dtype=np.float32)
    curb_top_marble = np.array([212.0, 205.0, 192.0], dtype=np.float32)
    post_cap_marble = np.array([238.0, 233.0, 223.0], dtype=np.float32)

    def raster_box_top(u0: float, u1: float, v0: float, v1: float, z_lvl: float, rgb: np.ndarray, bevel: bool = False):
        dy_s = (py + z_lvl * float(bal_px_h)) / float(tile_h)
        dx_s = px / float(tile_w)
        u = 0.5 * (dx_s + dy_s)
        v = 0.5 * (dy_s - dx_s)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (v >= v0 - 1e-4) & (v <= v1 + 1e-4)
        depth = u + v + 0.004
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        if bevel:
            du_e = np.minimum(u[win] - u0, u1 - u[win])
            dv_e = np.minimum(v[win] - v0, v1 - v[win])
            hl = np.where(np.minimum(du_e, dv_e) < 0.025, 0.93, 1.02)
            col = rgb[None, :] * hl[:, None]
        else:
            col = rgb
        canvas[win, :3] = col
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_box_sw(u0: float, u1: float, v_c: float, z0: float, z1: float, tex: np.ndarray, shade: np.ndarray, wrap_u: bool = True):
        u = px / float(tile_w) + v_c
        z = ((u + v_c) * float(tile_h) - py) / float(bal_px_h)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
        depth = u + v_c
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        uw, zw = u[win], z[win]
        tex_v = 1.0 - np.clip((zw - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
        tex_u = (uw % 1.0) if wrap_u else np.clip((uw - u0) / max(1e-5, u1 - u0), 0.0, 1.0)
        canvas[win, :3] = sample_bilinear_clamp(tex, tex_u, tex_v, wrap_u=wrap_u) * shade
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_box_se(u_c: float, v0: float, v1: float, z0: float, z1: float, tex: np.ndarray, shade: np.ndarray, wrap_u: bool = True):
        v = u_c - px / float(tile_w)
        z = ((u_c + v) * float(tile_h) - py) / float(bal_px_h)
        m = (v >= v0 - 1e-4) & (v <= v1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
        depth = u_c + v
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        vw, zw = v[win], z[win]
        tex_v = 1.0 - np.clip((zw - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
        tex_u = (vw % 1.0) if wrap_u else np.clip((vw - v0) / max(1e-5, v1 - v0), 0.0, 1.0)
        canvas[win, :3] = sample_bilinear_clamp(tex, tex_u, tex_v, wrap_u=wrap_u) * shade
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_open_u(u0: float, u1: float, v_c: float, shade: np.ndarray):
        u = px / float(tile_w) + v_c
        z = ((u + v_c) * float(tile_h) - py) / float(bal_px_h)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (z >= z_sill - 1e-4) & (z <= z_rail_bot + 1e-4)
        depth = u + v_c
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        uw, zw = u[win], z[win]
        tex_v = 1.0 - np.clip((zw - z_sill) / (z_rail_bot - z_sill), 0.0, 1.0)
        samp = sample_bilinear_clamp(bay_open, uw % 1.0, tex_v, wrap_u=True)
        solid = samp[:, 3] > 128.0
        if not np.any(solid):
            return
        iy, ix = np.where(win)
        iy, ix = iy[solid], ix[solid]
        canvas[iy, ix, :3] = samp[solid, :3] * shade
        canvas[iy, ix, 3] = 255.0
        zbuf[iy, ix] = depth[iy, ix]

    def raster_open_v(u_c: float, v0: float, v1: float, shade: np.ndarray):
        v = u_c - px / float(tile_w)
        z = ((u_c + v) * float(tile_h) - py) / float(bal_px_h)
        m = (v >= v0 - 1e-4) & (v <= v1 + 1e-4) & (z >= z_sill - 1e-4) & (z <= z_rail_bot + 1e-4)
        depth = u_c + v
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        vw, zw = v[win], z[win]
        tex_v = 1.0 - np.clip((zw - z_sill) / (z_rail_bot - z_sill), 0.0, 1.0)
        samp = sample_bilinear_clamp(bay_open, vw % 1.0, tex_v, wrap_u=True)
        solid = samp[:, 3] > 128.0
        if not np.any(solid):
            return
        iy, ix = np.where(win)
        iy, ix = iy[solid], ix[solid]
        canvas[iy, ix, :3] = samp[solid, :3] * shade
        canvas[iy, ix, 3] = 255.0
        zbuf[iy, ix] = depth[iy, ix]

    for (bu0, bu1, bv0, bv1) in arm_boxes(curb_t):
        raster_box_sw(bu0, bu1, bv1, 0.0, z_curb, bay_curb, sw_sh)
        raster_box_se(bu1, bv0, bv1, 0.0, z_curb, bay_curb, se_sh)
        raster_box_top(bu0, bu1, bv0, bv1, z_curb, curb_top_marble)

    for (bu0, bu1, bv0, bv1) in arm_boxes(panel_t):
        raster_box_sw(bu0, bu1, bv1, z_curb, z_sill, bay_panel, sw_sh)
        raster_box_se(bu1, bv0, bv1, z_curb, z_sill, bay_panel, se_sh)
        raster_box_top(bu0, bu1, bv0, bv1, z_sill, sill_marble)

    if conn_w or conn_e:
        u0 = 0.0 if conn_w else (0.5 - panel_t)
        u1 = 1.0 if conn_e else (0.5 + panel_t)
        for s_idx, dv in enumerate(np.linspace(-panel_t, +panel_t, 5)):
            sh = sw_sh if s_idx == 4 else sw_sh * (0.70 + 0.06 * s_idx)
            raster_open_u(u0, u1, 0.5 + float(dv), sh)
    if conn_n or conn_s:
        v0 = 0.0 if conn_n else (0.5 - panel_t)
        v1 = 1.0 if conn_s else (0.5 + panel_t)
        for s_idx, du in enumerate(np.linspace(-panel_t, +panel_t, 5)):
            sh = se_sh if s_idx == 4 else se_sh * (0.74 + 0.05 * s_idx)
            raster_open_v(0.5 + float(du), v0, v1, sh)

    for (bu0, bu1, bv0, bv1) in arm_boxes(rail_t):
        raster_box_sw(bu0, bu1, bv1, z_rail_bot, z_rail_top, bay_rail, sw_sh)
        raster_box_se(bu1, bv0, bv1, z_rail_bot, z_rail_top, bay_rail, se_sh)
        raster_box_top(bu0, bu1, bv0, bv1, z_rail_top, top_marble, bevel=True)

    if with_post or bitmask not in (5, 10):
        pu0, pu1 = 0.5 - post_t, 0.5 + post_t
        pv0, pv1 = 0.5 - post_t, 0.5 + post_t
        raster_box_sw(pu0, pu1, pv1, 0.0, z_post_top, post_shaft, sw_sh * 1.02, wrap_u=False)
        raster_box_se(pu1, pv0, pv1, 0.0, z_post_top, post_shaft, se_sh * 1.02, wrap_u=False)
        raster_box_top(pu0, pu1, pv0, pv1, z_post_top, post_cap_marble, bevel=True)

        fin_h = max(8, int(round((1.0 - z_post_top) * bal_px_h * 1.15)))
        fin_w = max(6, int(round(finial_rgba.shape[1] * fin_h / finial_rgba.shape[0])))
        fin_im = Image.fromarray(np.clip(finial_rgba, 0, 255).astype(np.uint8), "RGBA").resize(
            (fin_w, fin_h), Image.Resampling.LANCZOS
        )
        fin_arr = np.asarray(fin_im, dtype=np.float32)
        cx_p = int(round(anchor_x))
        cy_p = int(round(anchor_y - z_post_top * bal_px_h))
        lx = cx_p - fin_w // 2
        ty = cy_p - fin_h + max(2, fin_h // 10)
        for dy_f in range(fin_h):
            yy_c = ty + dy_f
            if yy_c < 0 or yy_c >= img_h:
                continue
            for dx_f in range(fin_w):
                xx_c = lx + dx_f
                if xx_c < 0 or xx_c >= img_w:
                    continue
                a = fin_arr[dy_f, dx_f, 3] / 255.0
                if a <= 0.02:
                    continue
                dst_a = canvas[yy_c, xx_c, 3] / 255.0
                out_a = a + dst_a * (1.0 - a)
                canvas[yy_c, xx_c, :3] = (
                    fin_arr[dy_f, dx_f, :3] * a + canvas[yy_c, xx_c, :3] * dst_a * (1.0 - a)
                ) / max(1e-5, out_a)
                canvas[yy_c, xx_c, 3] = out_a * 255.0

    alpha_u8 = np.clip(np.round(canvas[:, :, 3]), 0, 255).astype(np.uint8)
    ys, xs = np.where(alpha_u8 > 0)
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    out = np.zeros((y1 - y0, x1 - x0, 4), dtype=np.uint8)
    out[:, :, :3] = np.clip(np.round(canvas[y0:y1, x0:x1, :3]), 0, 255).astype(np.uint8)
    out[:, :, 3] = alpha_u8[y0:y1, x0:x1]
    return Image.fromarray(out, "RGBA"), (anchor_x - x0, anchor_y - y0)


def build_int_timber_wall_tile(
    int_rgba: np.ndarray, tile_w: int, tile_h: int, wall_px_h: int, bitmask: int, is_door: bool = False
) -> tuple[Image.Image, tuple[int, int]]:
    conn_n = bool(bitmask & 1)
    conn_e = bool(bitmask & 2)
    conn_s = bool(bitmask & 4)
    conn_w = bool(bitmask & 8)

    wall_bay = int_rgba[126:756, 24:422, :3].astype(np.float32)
    door_bay = int_rgba[126:756, 468:876, :3].astype(np.float32)
    col_strip = int_rgba[126:756, 426:466, :3].astype(np.float32)
    cornice_strip = int_rgba[126:164, 24:422, :3].astype(np.float32)
    beam_top_rgb = np.array([108.0, 74.0, 52.0], dtype=np.float32)
    beam_edge_rgb = np.array([82.0, 54.0, 38.0], dtype=np.float32)
    active_bay = door_bay if is_door else wall_bay

    pad_x = tile_w + 14
    pad_top = wall_px_h + tile_h * 2 + 14
    pad_bot = tile_h + 10
    img_w, img_h = pad_x * 2, pad_top + pad_bot
    anchor_x, anchor_y = pad_x, pad_top

    canvas = np.zeros((img_h, img_w, 4), dtype=np.float32)
    zbuf = np.full((img_h, img_w), -1e9, dtype=np.float32)

    wall_t, cap_t = 0.22, 0.255
    z_top, z_cap = 0.94, 1.00

    yy, xx = np.mgrid[0:img_h, 0:img_w].astype(np.float32)
    px = xx + 0.5 - anchor_x
    py = yy + 0.5 - anchor_y + float(tile_h)

    def arm_boxes(ht: float) -> list[tuple[float, float, float, float]]:
        u0 = 0.0 if conn_w else (0.5 - ht)
        u1 = 1.0 if conn_e else (0.5 + ht)
        v0 = 0.0 if conn_n else (0.5 - ht)
        v1 = 1.0 if conn_s else (0.5 + ht)
        out = []
        if conn_w or conn_e or (not conn_n and not conn_s):
            out.append((u0, u1, 0.5 - ht, 0.5 + ht))
        if conn_n or conn_s:
            out.append((0.5 - ht, 0.5 + ht, v0, v1))
        return out

    boxes = arm_boxes(wall_t)
    cap_boxes = arm_boxes(cap_t)

    g_dx = px / float(tile_w)
    g_dy = (py - float(tile_h)) / float(tile_h)
    gu = 0.5 * (g_dx + g_dy) + 0.5
    gv = 0.5 * (g_dy - g_dx) + 0.5
    sh_u, sh_v = gu - 0.09, gv - 0.05
    dist_ao = np.full((img_h, img_w), 10.0, dtype=np.float32)
    for (bu0, bu1, bv0, bv1) in boxes:
        du = np.maximum(0.0, np.maximum(bu0 - sh_u, sh_u - bu1))
        dv = np.maximum(0.0, np.maximum(bv0 - sh_v, sh_v - bv1))
        dist_ao = np.minimum(dist_ao, np.hypot(du, dv))
    ao = np.clip((0.22 - dist_ao) / 0.22, 0.0, 1.0) ** 1.5 * 0.40
    canvas[:, :, :3] = np.array([20.0, 16.0, 14.0], dtype=np.float32)
    canvas[:, :, 3] = ao * 255.0

    sw_sh = np.array([1.09, 1.05, 0.96], dtype=np.float32)
    se_sh = np.array([0.64, 0.67, 0.76], dtype=np.float32)

    def raster_sw(u0: float, u1: float, v_c: float, z0: float, z1: float, tex: np.ndarray, shade: np.ndarray, use_col: bool):
        u = px / float(tile_w) + v_c
        z = ((u + v_c) * float(tile_h) - py) / float(wall_px_h)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
        depth = u + v_c
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        uw, zw = u[win], z[win]
        tv = 1.0 - np.clip((zw - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
        tu = np.clip((uw - u0) / max(1e-5, u1 - u0), 0.0, 1.0) if is_door else (uw % 1.0)
        col = sample_bilinear_clamp(tex, tu, tv, wrap_u=(not is_door)) * shade
        if use_col:
            cw = 0.11
            on_c = (uw < cw) | (uw > 1.0 - cw) | ((not conn_w) & (uw - u0 < cw)) | ((not conn_e) & (u1 - uw < cw))
            if np.any(on_c):
                cu = np.clip((uw[on_c] % cw) / cw, 0.0, 1.0)
                col[on_c] = sample_bilinear_clamp(col_strip, cu, tv[on_c], wrap_u=False) * shade
        canvas[win, :3] = col
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_se(u_c: float, v0: float, v1: float, z0: float, z1: float, tex: np.ndarray, shade: np.ndarray, use_col: bool):
        v = u_c - px / float(tile_w)
        z = ((u_c + v) * float(tile_h) - py) / float(wall_px_h)
        m = (v >= v0 - 1e-4) & (v <= v1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
        depth = u_c + v
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        vw, zw = v[win], z[win]
        tv = 1.0 - np.clip((zw - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
        tu = np.clip((vw - v0) / max(1e-5, v1 - v0), 0.0, 1.0) if is_door else (vw % 1.0)
        col = sample_bilinear_clamp(tex, tu, tv, wrap_u=(not is_door)) * shade
        if use_col:
            cw = 0.11
            on_c = (vw < cw) | (vw > 1.0 - cw) | ((not conn_n) & (vw - v0 < cw)) | ((not conn_s) & (v1 - vw < cw))
            if np.any(on_c):
                cv = np.clip((vw[on_c] % cw) / cw, 0.0, 1.0)
                col[on_c] = sample_bilinear_clamp(col_strip, cv, tv[on_c], wrap_u=False) * shade
        canvas[win, :3] = col
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_top(u0: float, u1: float, v0: float, v1: float, z_lvl: float):
        dy_s = (py + z_lvl * float(wall_px_h)) / float(tile_h)
        dx_s = px / float(tile_w)
        u = 0.5 * (dx_s + dy_s)
        v = 0.5 * (dy_s - dx_s)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (v >= v0 - 1e-4) & (v <= v1 + 1e-4)
        depth = u + v + 0.01
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        du = np.minimum(u[win] - u0, u1 - u[win])
        dv = np.minimum(v[win] - v0, v1 - v[win])
        on_rim = np.minimum(du, dv) < 0.045
        canvas[win, :3] = np.where(on_rim[:, None], beam_edge_rgb[None, :], beam_top_rgb[None, :])
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    for (bu0, bu1, bv0, bv1) in boxes:
        raster_sw(bu0, bu1, bv1, 0.0, z_top, active_bay, sw_sh, not is_door)
        raster_se(bu1, bv0, bv1, 0.0, z_top, active_bay, se_sh, not is_door)

    for (bu0, bu1, bv0, bv1) in cap_boxes:
        raster_sw(bu0, bu1, bv1, z_top, z_cap, cornice_strip, sw_sh * 1.04, False)
        raster_se(bu1, bv0, bv1, z_top, z_cap, cornice_strip, se_sh * 1.04, False)
        raster_top(bu0, bu1, bv0, bv1, z_cap)

    alpha_u8 = np.clip(np.round(canvas[:, :, 3]), 0, 255).astype(np.uint8)
    ys, xs = np.where(alpha_u8 > 0)
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    out = np.zeros((y1 - y0, x1 - x0, 4), dtype=np.uint8)
    out[:, :, :3] = np.clip(np.round(canvas[y0:y1, x0:x1, :3]), 0, 255).astype(np.uint8)
    out[:, :, 3] = alpha_u8[y0:y1, x0:x1]
    return Image.fromarray(out, "RGBA"), (anchor_x - x0, anchor_y - y0)


def build_bamboo_wall_tile(
    bamboo_rgba: np.ndarray,
    tile_w: int,
    tile_h: int,
    wall_px_h: int,
    bitmask: int,
    variant: str = "plain",
) -> tuple[Image.Image, tuple[int, int]]:
    """Build a 3D 4-bit autotiled golden bamboo cottage wall, octagonal-window bay, or double-door bay (+tile_h aligned)."""
    conn_n = bool(bitmask & 1)
    conn_e = bool(bitmask & 2)
    conn_s = bool(bitmask & 4)
    conn_w = bool(bitmask & 8)

    # Left panel: x=[108..562], y=[120..635] (window bay). Right panel: x=[781..1235], y=[120..635] (double-door bay).
    win_bay = bamboo_rgba[120:635, 108:562, :3].astype(np.float32)
    door_bay = bamboo_rgba[120:635, 781:1235, :3].astype(np.float32)
    # Synthesize clean plain woven-bamboo pole wall bay by tiling the clean lower bamboo pole weave cleanly under the top rail.
    plain_bay = win_bay.copy()
    bh_p, bw_p = plain_bay.shape[:2]
    # Top wooden beam is rows 0..24; lower solid bamboo poles are rows 280..488 -> mirror-blend into rows 24..280.
    lower_poles = win_bay[276:488, :, :]
    top_fill = np.asarray(
        Image.fromarray(np.clip(lower_poles, 0, 255).astype(np.uint8), "RGB").resize(
            (bw_p, 260), Image.Resampling.LANCZOS
        ),
        dtype=np.float32,
    )
    plain_bay[24:284, :, :] = top_fill
    col_strip = win_bay[:, 0:26, :]
    cornice_strip = win_bay[0:26, :, :]
    beam_top_rgb = np.array([154.0, 120.0, 74.0], dtype=np.float32)
    beam_edge_rgb = np.array([112.0, 84.0, 50.0], dtype=np.float32)
    active_bay = door_bay if variant == "door" else (win_bay if variant == "window" else plain_bay)

    pad_x = tile_w + 14
    pad_top = wall_px_h + tile_h * 2 + 14
    pad_bot = tile_h + 10
    img_w, img_h = pad_x * 2, pad_top + pad_bot
    anchor_x, anchor_y = pad_x, pad_top

    canvas = np.zeros((img_h, img_w, 4), dtype=np.float32)
    zbuf = np.full((img_h, img_w), -1e9, dtype=np.float32)

    wall_t, cap_t = 0.17, 0.20
    z_top, z_cap = 0.94, 1.00

    yy, xx = np.mgrid[0:img_h, 0:img_w].astype(np.float32)
    px = xx + 0.5 - anchor_x
    py = yy + 0.5 - anchor_y + float(tile_h)

    def arm_boxes(ht: float) -> list[tuple[float, float, float, float]]:
        u0 = 0.0 if conn_w else (0.5 - ht)
        u1 = 1.0 if conn_e else (0.5 + ht)
        v0 = 0.0 if conn_n else (0.5 - ht)
        v1 = 1.0 if conn_s else (0.5 + ht)
        out = []
        if conn_w or conn_e or (not conn_n and not conn_s):
            out.append((u0, u1, 0.5 - ht, 0.5 + ht))
        if conn_n or conn_s:
            out.append((0.5 - ht, 0.5 + ht, v0, v1))
        return out

    boxes = arm_boxes(wall_t)
    cap_boxes = arm_boxes(cap_t)

    g_dx = px / float(tile_w)
    g_dy = (py - float(tile_h)) / float(tile_h)
    gu = 0.5 * (g_dx + g_dy) + 0.5
    gv = 0.5 * (g_dy - g_dx) + 0.5
    sh_u, sh_v = gu - 0.09, gv - 0.05
    dist_ao = np.full((img_h, img_w), 10.0, dtype=np.float32)
    for (bu0, bu1, bv0, bv1) in boxes:
        du = np.maximum(0.0, np.maximum(bu0 - sh_u, sh_u - bu1))
        dv = np.maximum(0.0, np.maximum(bv0 - sh_v, sh_v - bv1))
        dist_ao = np.minimum(dist_ao, np.hypot(du, dv))
    ao = np.clip((0.20 - dist_ao) / 0.20, 0.0, 1.0) ** 1.5 * 0.36
    canvas[:, :, :3] = np.array([22.0, 18.0, 14.0], dtype=np.float32)
    canvas[:, :, 3] = ao * 255.0

    sw_sh = np.array([1.10, 1.06, 0.96], dtype=np.float32)
    se_sh = np.array([0.63, 0.66, 0.76], dtype=np.float32)
    is_special = variant in ("door", "window")

    def raster_sw(u0: float, u1: float, v_c: float, z0: float, z1: float, tex: np.ndarray, shade: np.ndarray, use_col: bool):
        u = px / float(tile_w) + v_c
        z = ((u + v_c) * float(tile_h) - py) / float(wall_px_h)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
        depth = u + v_c
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        uw, zw = u[win], z[win]
        tex_v = 1.0 - np.clip((zw - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
        tex_u = np.clip((uw - u0) / max(1e-5, u1 - u0), 0.0, 1.0) if is_special else (uw % 1.0)
        col = sample_bilinear_clamp(tex, tex_u, tex_v, wrap_u=not is_special) * shade
        if use_col:
            in_c = np.abs(uw - 0.5) < 0.085
            if np.any(in_c):
                cu = np.clip((uw[in_c] - (0.5 - 0.085)) / 0.17, 0.0, 1.0)
                col[in_c] = sample_bilinear_clamp(col_strip, cu, tex_v[in_c], wrap_u=False) * shade
        canvas[win, :3] = col
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_se(u_c: float, v0: float, v1: float, z0: float, z1: float, tex: np.ndarray, shade: np.ndarray, use_col: bool):
        v = u_c - px / float(tile_w)
        z = ((u_c + v) * float(tile_h) - py) / float(wall_px_h)
        m = (v >= v0 - 1e-4) & (v <= v1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
        depth = u_c + v
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        vw, zw = v[win], z[win]
        tex_v = 1.0 - np.clip((zw - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
        tex_u = np.clip((vw - v0) / max(1e-5, v1 - v0), 0.0, 1.0) if is_special else (vw % 1.0)
        col = sample_bilinear_clamp(tex, tex_u, tex_v, wrap_u=not is_special) * shade
        if use_col:
            in_c = np.abs(vw - 0.5) < 0.085
            if np.any(in_c):
                cv = np.clip((vw[in_c] - (0.5 - 0.085)) / 0.17, 0.0, 1.0)
                col[in_c] = sample_bilinear_clamp(col_strip, cv, tex_v[in_c], wrap_u=False) * shade
        canvas[win, :3] = col
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_top(u0: float, u1: float, v0: float, v1: float, z_lvl: float):
        dy_s = (py + z_lvl * float(wall_px_h)) / float(tile_h)
        dx_s = px / float(tile_w)
        u = 0.5 * (dx_s + dy_s)
        v = 0.5 * (dy_s - dx_s)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (v >= v0 - 1e-4) & (v <= v1 + 1e-4)
        depth = u + v + 0.008
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        du_e = np.minimum(u[win] - u0, u1 - u[win])
        dv_e = np.minimum(v[win] - v0, v1 - v[win])
        is_ed = np.minimum(du_e, dv_e) < 0.032
        canvas[win, :3] = np.where(is_ed[:, None], beam_edge_rgb[None, :], beam_top_rgb[None, :])
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    for (bu0, bu1, bv0, bv1) in boxes:
        raster_sw(bu0, bu1, bv1, 0.0, z_top, active_bay, sw_sh, not is_special)
        raster_se(bu1, bv0, bv1, 0.0, z_top, active_bay, se_sh, not is_special)

    for (bu0, bu1, bv0, bv1) in cap_boxes:
        raster_sw(bu0, bu1, bv1, z_top, z_cap, cornice_strip, sw_sh * 1.04, False)
        raster_se(bu1, bv0, bv1, z_top, z_cap, cornice_strip, se_sh * 1.04, False)
        raster_top(bu0, bu1, bv0, bv1, z_cap)

    alpha_u8 = np.clip(np.round(canvas[:, :, 3]), 0, 255).astype(np.uint8)
    ys, xs = np.where(alpha_u8 > 0)
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    out = np.zeros((y1 - y0, x1 - x0, 4), dtype=np.uint8)
    out[:, :, :3] = np.clip(np.round(canvas[y0:y1, x0:x1, :3]), 0, 255).astype(np.uint8)
    out[:, :, 3] = alpha_u8[y0:y1, x0:x1]
    return Image.fromarray(out, "RGBA"), (anchor_x - x0, anchor_y - y0)


def crop_scale_shadow(
    cell_rgba: np.ndarray, target_h: int, ay_frac: float, srx: int, sry: int, scale: int, ax_frac: float = .5
) -> tuple[Image.Image, tuple[int, int]]:
    ys, xs = np.where(cell_rgba[:, :, 3] > 20)
    crop = cell_rgba[ys.min() : ys.max() + 1, xs.min() : xs.max() + 1]
    im = Image.fromarray(crop, "RGBA")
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


def flip_prop(prop: tuple[Image.Image, tuple[int, int]]) -> tuple[Image.Image, tuple[int, int]]:
    im, (ax, ay) = prop
    return im.transpose(Image.Transpose.FLIP_LEFT_RIGHT), (im.width - ax, ay)


def slice_1x2_y(
    im: Image.Image, anchor: tuple[int, int], tile_w: int, tile_h: int
) -> tuple[tuple[Image.Image, tuple[int, int]], tuple[Image.Image, tuple[int, int]]]:
    """Slice a 1x2 prop spanning (x, y) [NE back] and (x, y+1) [SW front] along the vertical isometric plane."""
    arr = np.asarray(im)
    th, tw = arr.shape[:2]
    ax, ay = anchor
    _, xx = np.mgrid[0:th, 0:tw].astype(np.float32)
    is_front = xx <= float(ax)
    b = arr.copy()
    b[is_front, 3] = 0
    f = arr.copy()
    f[~is_front, 3] = 0
    return (
        (Image.fromarray(b, "RGBA"), (ax + tile_w // 2, ay - tile_h // 2)),
        (Image.fromarray(f, "RGBA"), (ax - tile_w // 2, ay + tile_h // 2)),
    )


def slice_2x1_x(
    im: Image.Image, anchor: tuple[int, int], tile_w: int, tile_h: int
) -> tuple[tuple[Image.Image, tuple[int, int]], tuple[Image.Image, tuple[int, int]]]:
    """Slice a 2x1 prop spanning (x, y) [NW back] and (x+1, y) [SE front] along the vertical isometric plane."""
    arr = np.asarray(im)
    th, tw = arr.shape[:2]
    ax, ay = anchor
    _, xx = np.mgrid[0:th, 0:tw].astype(np.float32)
    is_front = xx >= float(ax)
    b = arr.copy()
    b[is_front, 3] = 0
    f = arr.copy()
    f[~is_front, 3] = 0
    return (
        (Image.fromarray(b, "RGBA"), (ax - tile_w // 2, ay - tile_h // 2)),
        (Image.fromarray(f, "RGBA"), (ax + tile_w // 2, ay + tile_h // 2)),
    )


def make_waving_banner_frames(
    sprite: tuple[Image.Image, tuple[int, int]],
    scale: int,
    frame_count: int = 6,
) -> tuple[list[Image.Image], tuple[int, int]]:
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
    r_c, g_c, b_c, a_c = base[:, :, 0], base[:, :, 1], base[:, :, 2], base[:, :, 3]
    is_cloth_hue = ((r_c - b_c) > 48.0) & (r_c > 118.0) & (a_c > 20.0)
    # Protect the lower vertical spear shaft column below the hanging fabric so it stays ramrod straight.
    pole_guard = 1.0 - np.clip((0.065 - np.abs(nx - 0.35)) / 0.03, 0.0, 1.0) * np.clip((ny - 0.48) / 0.12, 0.0, 1.0)
    cloth_im = Image.fromarray((is_cloth_hue.astype(np.uint8) * 255), "L").filter(ImageFilter.GaussianBlur(radius=2.5 * scale))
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
        frames.append(Image.fromarray(np.clip(np.round(out), 0, 255).astype(np.uint8), "RGBA"))
    return frames, (ax + pad, ay + pad)


def write_kit_zip(
    out_zip: Path,
    sprites: dict[int, tuple[Image.Image | list[Image.Image], tuple[int, int]]],
    scale: int,
    quality: int,
) -> None:
    """Encode sprites (single-frame or multi-frame animations) at WebP Q80 and write deterministic ZIP with logical 1x `index.txt`."""
    out_zip.parent.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor() as pool:
        futures: dict[str, object] = {}
        for sid, (im_or_list, _) in sprites.items():
            if isinstance(im_or_list, list):
                for fi, frame_im in enumerate(im_or_list):
                    futures[f"{sid}_{fi}.webp"] = pool.submit(encode_webp, frame_im, quality)
            else:
                futures[f"{sid}.webp"] = pool.submit(encode_webp, im_or_list, quality)
        encoded = {fname: futures[fname].result() for fname in sorted(futures)}

    # Store logical 1x anchors aligned with classic KYS smap tile origin (36, 34 for a 72x36 diamond,
    # i.e. diamond center sits 16 logical pixels above the cell's world anchor y).
    classic_center_offset_y = LOGICAL_TILE_H - 2  # 16
    index_lines = [
        f"{sid}: {int(round(ax / float(scale)))}, {int(round(ay / float(scale))) + classic_center_offset_y}"
        for sid, (_, (ax, ay)) in sorted(sprites.items())
    ]
    tmp_zip = out_zip.with_suffix(".zip.tmp")
    with zipfile.ZipFile(tmp_zip, "w", compression=zipfile.ZIP_STORED) as zf:
        for fname, payload in encoded.items():
            zf.writestr(fname, payload)
        zf.writestr("index.txt", ("\n".join(index_lines) + "\n").encode("utf-8"))
        zf.writestr("kit_schema.txt", b"biome-kit-v5\n")
    if out_zip.is_file():
        out_zip.unlink()
    tmp_zip.replace(out_zip)
    print(f"Wrote {out_zip} ({out_zip.stat().st_size / 1024:.1f} KiB, {len(encoded)} files / {len(sprites)} sprites, scale={scale}x, Q{quality})")


def build_palace_estate_pack(spec: dict, scale: int, quality: int) -> None:
    src = {k: (ROOT / v).resolve() for k, v in spec["sources"].items()}
    for k, p in src.items():
        if not p.is_file():
            raise SystemExit(f"[kit-palace-estate] Missing source '{k}': {p}")

    tile_w = LOGICAL_TILE_W * scale
    tile_h = LOGICAL_TILE_H * scale
    sprites: dict[int, tuple[Image.Image, tuple[int, int]]] = {}

    # 0..15: Courtyard flagstones (4x4 periodic)
    for (tx, ty), item in make_seamless_ground_tiles(src["ground_courtyard"], tile_w, tile_h, 4, 1.0).items():
        sprites[tx + ty * 4] = item
    # 16..31: Terrace pavers (4x4 periodic)
    for (tx, ty), item in make_seamless_ground_tiles(src["ground_terrace"], tile_w, tile_h, 4, 0.5).items():
        sprites[16 + tx + ty * 4] = item
    # 32..47: Carpet interior, 48..62: Carpet gold-bordered edges (borderMask 1..15)
    carp_in, carp_bd = make_carpet_tiles(src["ground_carpet"], tile_w, tile_h)
    for (tx, ty), item in carp_in.items():
        sprites[32 + tx + ty * 4] = item
    for bm, item in carp_bd.items():
        sprites[48 + (bm - 1)] = item
    # 64..78: Terrace curbs (mask 1..15)
    for m in range(1, 16):
        sprites[64 + (m - 1)] = make_curb_ground_overlay(tile_w, tile_h, m)
    # 80..81: Carved stone stairs
    stairs = make_stairs_sprites(src["ground_terrace"], tile_w, tile_h)
    sprites[80] = stairs["stairs_e"]
    sprites[81] = stairs["stairs_s"]

    # 96..113: Exterior pitched-roof palace walls
    ext_wall_rgba = chroma_key_magenta(np.asarray(Image.open(src["elev_ext_wall"]).convert("RGB")), lo=28.0, hi=110.0)
    for bm in range(16):
        sprites[96 + bm] = build_ext_palace_wall_tile(ext_wall_rgba, tile_w, tile_h, 104 * scale, bm, bay_parity=0)
    sprites[112] = build_ext_palace_wall_tile(ext_wall_rgba, tile_w, tile_h, 104 * scale, 5, bay_parity=1)
    sprites[113] = build_ext_palace_wall_tile(ext_wall_rgba, tile_w, tile_h, 104 * scale, 10, bay_parity=1)

    # 128..145: Solid 3D marble balustrades
    bal_rgba = chroma_key_magenta(np.asarray(Image.open(src["elev_balustrade"]).convert("RGB")), lo=28.0, hi=110.0)
    for bm in range(16):
        sprites[128 + bm] = build_balustrade_tile(bal_rgba, tile_w, tile_h, 56 * scale, bm, with_post=True)
    sprites[144] = build_balustrade_tile(bal_rgba, tile_w, tile_h, 56 * scale, 5, with_post=False)
    sprites[145] = build_balustrade_tile(bal_rgba, tile_w, tile_h, 56 * scale, 10, with_post=False)

    # 160..177: Interior timber hall walls + palace double doors
    int_rgba = chroma_key_magenta(np.asarray(Image.open(src["elev_int_wall"]).convert("RGB")), lo=28.0, hi=110.0)
    for bm in range(16):
        sprites[160 + bm] = build_int_timber_wall_tile(int_rgba, tile_w, tile_h, 96 * scale, bm, is_door=False)
    sprites[176] = build_int_timber_wall_tile(int_rgba, tile_w, tile_h, 96 * scale, 10, is_door=True)
    sprites[177] = build_int_timber_wall_tile(int_rgba, tile_w, tile_h, 96 * scale, 5, is_door=True)

    # 192..222: Palace props & hero multi-tile prefabs
    raw_ext = np.asarray(Image.open(src["props_ext_3x3"]).convert("RGB"))
    re_std = chroma_key_magenta(raw_ext, lo=20.0, hi=90.0, foliage_mode="none")
    re_grn = chroma_key_magenta(raw_ext, lo=10.0, hi=55.0, foliage_mode="green")
    he, we = re_std.shape[:2]
    cew, ceh = we // 3, he // 3
    ext_map = [
        (192, 0, 0, 68, 0.85, 22, 11, "none"),   # brazier
        (193, 0, 1, 94, 0.90, 18, 9, "none"),    # lantern
        (194, 0, 2, 145, 0.90, 34, 17, "green"), # pine_dwarf
        (195, 1, 1, 82, 0.86, 26, 12, "none"),   # weapon_rack_se
        (197, 2, 0, 42, 0.84, 15, 8, "none"),    # stool
        (198, 2, 1, 52, 0.80, 22, 11, "none"),   # chest
        (199, 2, 2, 124, 0.92, 16, 8, "none"),   # standalone pillar (Field 23 east gate columns)
    ]
    for sid, r, c, th1, ayf, srx, sry, fm in ext_map:
        sheet = re_grn if fm == "green" else re_std
        sprites[sid] = crop_scale_shadow(
            sheet[r * ceh : (r + 1) * ceh, c * cew : (c + 1) * cew],
            int(round(th1 * scale)), ayf, int(srx * scale), int(sry * scale), scale,
        )
    # 227: Wall-crowned crimson pier + teal dougong finial seated directly atop the 96px wall cornice (y = -76..-122).
    # Keeping the base strictly above neighboring walls' -60px rooflines eliminates all column/wall occlusion conflicts.
    pil_cell = re_std[2 * ceh : 3 * ceh, 2 * cew : 3 * cew]
    ys_p, xs_p = np.where(pil_cell[:, :, 3] > 20)
    pil_crop = pil_cell[ys_p.min() : ys_p.max() + 1, xs_p.min() : xs_p.max() + 1]
    cap_cut = int(round(pil_crop.shape[0] * 0.44))
    pil_cap = pil_crop[:cap_cut, :, :].copy()
    collar_rows = max(2, int(round(pil_cap.shape[0] * 0.08)))
    for rr in range(collar_rows):
        t_c = float(rr) / float(collar_rows)
        row_i = pil_cap.shape[0] - collar_rows + rr
        pil_cap[row_i, :, :3] = np.clip(pil_cap[row_i, :, :3].astype(np.float32) * (0.72 - 0.18 * t_c), 0, 255).astype(np.uint8)
    cap_h = int(round(46 * scale))
    cap_w = max(4, int(round(pil_cap.shape[1] * (cap_h / pil_cap.shape[0]))))
    pil_im = Image.fromarray(pil_cap, "RGBA").resize((cap_w, cap_h), Image.Resampling.LANCZOS)
    sprites[227] = (pil_im, (cap_w // 2, cap_h + int(round(94 * scale))))

    sprites[196] = flip_prop(sprites[195])  # weapon_rack_sw
    tea_table = crop_scale_shadow(
        re_std[1 * ceh : 2 * ceh, 2 * cew : 3 * cew],
        int(round(74 * scale)), 0.72, int(38 * scale), int(19 * scale), scale,
    )
    sprites[213], sprites[214] = slice_1x2_y(*tea_table, tile_w, tile_h)
    sprites[223], sprites[224] = slice_2x1_x(*flip_prop(tea_table), tile_w, tile_h)

    raw_int = np.asarray(Image.open(src["props_int_3x3"]).convert("RGB"))
    ri_std = chroma_key_magenta(raw_int, lo=20.0, hi=90.0, foliage_mode="none")
    ri_grn = chroma_key_magenta(raw_int, lo=10.0, hi=55.0, foliage_mode="green")
    hi, wi = ri_std.shape[:2]
    ciw, cih = wi // 3, hi // 3
    int_map = [
        (200, 0, 0, 86, 0.85, 24, 12, "none"),  # war_drum
        (201, 0, 1, 72, 0.82, 20, 10, "none"),  # armchair_se
        (203, 0, 2, 98, 0.82, 22, 11, "none"),  # bookshelf_se
        (205, 1, 0, 104, 0.84, 24, 12, "none"), # wardrobe_se
        (207, 1, 1, 70, 0.82, 24, 12, "none"),  # desk_se
        (209, 1, 2, 104, 0.88, 24, 11, "none"), # screen_se
        (210, 2, 0, 92, 0.90, 16, 8, "green"),  # bonsai_stand
        (211, 2, 1, 108, 0.92, 14, 7, "none"),  # floor_lamp
        (212, 2, 2, 96, 0.85, 26, 13, "none"),  # stone_lion_se
    ]
    for sid, r, c, th1, ayf, srx, sry, fm in int_map:
        sheet = ri_grn if fm == "green" else ri_std
        sprites[sid] = crop_scale_shadow(
            sheet[r * cih : (r + 1) * cih, c * ciw : (c + 1) * ciw],
            int(round(th1 * scale)), ayf, int(srx * scale), int(sry * scale), scale,
        )
    sprites[202] = flip_prop(sprites[201])  # armchair_sw
    sprites[204] = flip_prop(sprites[203])  # bookshelf_sw
    sprites[206] = flip_prop(sprites[205])  # wardrobe_sw
    sprites[208] = flip_prop(sprites[207])  # desk_sw
    sprites[228] = flip_prop(sprites[212])  # stone_lion_sw

    raw_hero = np.asarray(Image.open(src["props_hero_2x2"]).convert("RGB"))
    rh = chroma_key_magenta(raw_hero, lo=18.0, hi=85.0, foliage_mode="none")
    hh, wh = rh.shape[:2]
    chw, chh = wh // 2, hh // 2
    throne = crop_scale_shadow(rh[0:chh, 0:chw], int(round(112 * scale)), 0.72, int(46 * scale), int(23 * scale), scale)
    throne_x = crop_scale_shadow(rh[0:chh, 0:chw], int(round(92 * scale)), 0.74, int(38 * scale), int(19 * scale), scale)
    sprites[215], sprites[216] = slice_1x2_y(*throne, tile_w, tile_h)
    sprites[225], sprites[226] = slice_2x1_x(*flip_prop(throne_x), tile_w, tile_h)
    paifang_x = crop_scale_shadow(rh[chh:hh, chw:wh], int(round(188 * scale)), 0.84, int(52 * scale), int(24 * scale), scale)
    sprites[217], sprites[218] = slice_1x2_y(*flip_prop(paifang_x), tile_w, tile_h)

    bed = crop_scale_shadow(rh[chh:hh, 0:chw], int(round(148 * scale)), 0.72, int(58 * scale), int(29 * scale), scale)
    bed_flip = flip_prop(bed)
    # Anchor uncut 2x2 hero sprites at frontmost footprint cell (x0+1, y0+1): shift anchor_y by +tile_h.
    sprites[221] = (bed[0], (bed[1][0], bed[1][1] + tile_h))
    sprites[222] = (bed_flip[0], (bed_flip[1][0], bed_flip[1][1] + tile_h))

    raw_tbl = np.asarray(Image.open(src["props_round_tables_2x1"]).convert("RGB"))
    rt = chroma_key_magenta(raw_tbl, lo=18.0, hi=85.0, foliage_mode="none")
    wtb = rt.shape[1]
    banq = crop_scale_shadow(rt[:, : wtb // 2], int(round(104 * scale)), 0.64, int(56 * scale), int(28 * scale), scale)
    marb = crop_scale_shadow(rt[:, wtb // 2 :], int(round(104 * scale)), 0.64, int(56 * scale), int(28 * scale), scale)
    sprites[219] = (banq[0], (banq[1][0], banq[1][1] + tile_h))
    sprites[220] = (marb[0], (marb[1][0], marb[1][1] + tile_h))

    # 240..245: Paper 2.5D extruded wall faces & top caps from the same palace elevations
    sprites[240] = make_paper_wall_face(int_rgba[126:756, 24:422, :3], 128, 200, bottom_ao=0.12)
    sprites[241] = make_paper_wall_face(int_rgba[126:756, 468:876, :3], 128, 200, bottom_ao=0.12)
    # Build a symmetrical architectural pier face from the palace timber column + carved cornice/plinth.
    col_core = int_rgba[126:756, 427:465, :3]
    col_jamb = int_rgba[126:756, 465:483, :3]
    pier_face = np.concatenate([col_jamb[:, ::-1, :], col_core, col_jamb], axis=1)
    sprites[242] = make_paper_wall_face(pier_face, 128, 208, bottom_ao=0.12)
    sprites[243] = make_paper_wall_cap(int_rgba[128:156, 40:400, :3], size=64, tint_rgb=(108.0, 74.0, 52.0))
    sprites[244] = make_paper_wall_face(
        bal_rgba[356:756, 48:474, :], 128, 96,
        backing_top=(96.0, 90.0, 82.0), backing_bot=(66.0, 61.0, 55.0), bottom_ao=0.14,
    )
    sprites[245] = make_paper_wall_cap(bal_rgba[360:380, 72:388, :3], size=64, tint_rgb=(228.0, 222.0, 211.0))
    # 246: Upright pillar finial anchored at its base for Paper 2.5D pillar cap attachment (dy = cap_h/scale - 2).
    sprites[246] = (pil_im, (cap_w // 2, cap_h - int(round(18 * scale))))

    write_kit_zip((ROOT / spec["output_zip"]).resolve(), sprites, scale, quality)


def build_shared_nature_pack(spec: dict, scale: int, quality: int) -> None:
    src = {k: (ROOT / v).resolve() for k, v in spec["sources"].items()}
    for k, p in src.items():
        if not p.is_file():
            raise SystemExit(f"[kit-shared-nature] Missing source '{k}': {p}")

    tile_w = LOGICAL_TILE_W * scale
    tile_h = LOGICAL_TILE_H * scale
    sprites: dict[int, tuple[Image.Image, tuple[int, int]]] = {}

    # 0..15: Semi-realistic HD sunlit meadow grass (4x4 periodic)
    for (tx, ty), item in make_seamless_ground_tiles(
        src["ground_grass"], tile_w, tile_h, 4, 1.0, brightness=1.0, contrast=1.0
    ).items():
        sprites[tx + ty * 4] = item
    # 16..31: Semi-realistic HD sunlit compacted courtyard earth (4x4 periodic)
    for (tx, ty), item in make_seamless_ground_tiles(
        src["ground_dirt"], tile_w, tile_h, 4, 1.0, brightness=0.96, contrast=1.06
    ).items():
        sprites[16 + tx + ty * 4] = item
    # 80..159: 8-neighbor crisp blade-edge dirt-on-grass transitions; 160..163: parity-1 straight S-curve variants
    dirt_blobs, dirt_alt = make_soil_blob_transitions(
        src["ground_dirt"], src["ground_grass"], tile_w, tile_h,
        overlay_is_earth=True, earth_brightness=0.96, earth_contrast=1.06, grass_brightness=1.0,
    )
    for code, item in dirt_blobs.items():
        sprites[80 + (code - 1)] = item
    for sdir, item in dirt_alt.items():
        sprites[160 + sdir] = item
    # 164..243: 8-neighbor crisp blade-edge grass-on-earth transitions (shared by Dirt & Loam); 244..247: parity-1 straight variants
    grass_blobs, grass_alt = make_soil_blob_transitions(
        src["ground_dirt"], src["ground_grass"], tile_w, tile_h,
        overlay_is_earth=False, earth_brightness=0.96, earth_contrast=1.06, grass_brightness=1.0,
    )
    for code, item in grass_blobs.items():
        sprites[164 + (code - 1)] = item
    for sdir, item in grass_alt.items():
        sprites[244 + sdir] = item

    # 248..251: Subtle flat non-blocking ground accent decals (stepping stones, fallen leaves, pebbles, low clover tuft)
    raw_dec = np.asarray(Image.open(src["ground_decals_2x2"]).convert("RGB"))
    dec_std = chroma_key_magenta(raw_dec, lo=16.0, hi=85.0, foliage_mode="none")
    dec_aut = chroma_key_magenta(raw_dec, lo=14.0, hi=75.0, foliage_mode="autumn")
    dec_grn = chroma_key_magenta(raw_dec, lo=12.0, hi=68.0, foliage_mode="green")
    hd, wd = raw_dec.shape[:2]
    hd2, wd2 = hd // 2, wd // 2

    def make_flat_decal(
        cell_rgba: np.ndarray,
        target_w_log: int,
        alpha_mul: float,
        rgb_tint: tuple[float, float, float] = (1.0, 1.0, 1.0),
    ) -> tuple[Image.Image, tuple[int, int]]:
        ys_d, xs_d = np.where(cell_rgba[:, :, 3] > 22)
        crop = cell_rgba[ys_d.min() : ys_d.max() + 1, xs_d.min() : xs_d.max() + 1]
        im = Image.fromarray(crop, "RGBA")
        tw = max(4, int(round(target_w_log * scale)))
        th = max(4, int(round(im.height * (tw / im.width))))
        im_s = im.resize((tw, th), Image.Resampling.LANCZOS)
        arr_d = np.asarray(im_s, dtype=np.float32).copy()
        arr_d[:, :, 0] = np.clip(arr_d[:, :, 0] * rgb_tint[0], 0, 255)
        arr_d[:, :, 1] = np.clip(arr_d[:, :, 1] * rgb_tint[1], 0, 255)
        arr_d[:, :, 2] = np.clip(arr_d[:, :, 2] * rgb_tint[2], 0, 255)
        arr_d[:, :, 3] = np.clip(arr_d[:, :, 3] * alpha_mul, 0, 255)
        im_s = Image.fromarray(np.round(arr_d).astype(np.uint8), "RGBA")
        return im_s, (tw // 2, th // 2)

    sprites[248] = make_flat_decal(dec_std[0:hd2, 0:wd2], 50, 0.78, (0.90, 0.87, 0.80))  # sunken weathered flagstones
    sprites[249] = make_flat_decal(dec_aut[0:hd2, wd2:wd], 48, 0.82, (0.92, 0.86, 0.78)) # subtle fallen autumn leaves
    sprites[250] = make_flat_decal(dec_std[hd2:hd, 0:wd2], 48, 0.82, (0.94, 0.91, 0.86)) # courtyard gravel & pebbles
    sprites[251] = make_flat_decal(dec_grn[hd2:hd, wd2:wd], 46, 0.80, (0.90, 0.92, 0.84))# low natural clover & grass tuft
    sprites[252] = flip_prop(sprites[248])                                                # flipped stepping flagstones

    # 64..66: Towering courtyard pine, cypress, and autumn maple trees
    raw_t = np.asarray(Image.open(src["trees_2x2"]).convert("RGB"))
    t_grn = chroma_key_magenta(raw_t, lo=10.0, hi=58.0, foliage_mode="green")
    t_aut = chroma_key_magenta(raw_t, lo=14.0, hi=72.0, foliage_mode="autumn")
    ht, wt = raw_t.shape[:2]
    tw2, th2 = wt // 2, ht // 2
    for sid, r, c, th1, srx, sry, fm in [
        (64, 0, 0, 248, 48, 24, "green"),   # tree_pine
        (65, 0, 1, 262, 42, 21, "green"),   # tree_cypress
        (66, 1, 0, 232, 48, 24, "autumn"),  # tree_maple
    ]:
        sheet = t_aut if fm == "autumn" else t_grn
        sprites[sid] = crop_scale_shadow(
            sheet[r * th2 : (r + 1) * th2, c * tw2 : (c + 1) * tw2],
            int(round(th1 * scale)), 0.94, int(srx * scale), int(sry * scale), scale,
        )

    # 67 & 256..261: Tall, slender, airy emerald bamboo grove variants (upright, arching, twin-tiered, curving + flips)
    raw_b = np.asarray(Image.open(src["bamboo_grove_2x2"]).convert("RGB"))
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
    hb, wb = raw_b.shape[:2]
    hb2, wb2 = hb // 2, wb // 2
    for sid, r, c, bh1, srx, sry in [
        (67,  0, 0, 274, 28, 14),   # kTreeBamboo (tall upright slender stalks)
        (256, 0, 1, 260, 28, 14),   # kTreeBambooArch (graceful right-arching culms)
        (257, 1, 0, 282, 28, 14),   # kTreeBambooCross (tall twin-tiered slender clump)
        (258, 1, 1, 254, 28, 14),   # kTreeBambooBush (airy curving slender bamboo)
    ]:
        sprites[sid] = crop_scale_shadow(
            b_grn[r * hb2 : (r + 1) * hb2, c * wb2 : (c + 1) * wb2],
            int(round(bh1 * scale)), 0.94, int(srx * scale), int(sry * scale), scale,
        )
    sprites[259] = flip_prop(sprites[256])
    sprites[260] = flip_prop(sprites[257])
    sprites[261] = flip_prop(sprites[258])

    # 68..73: Tall meadow grass, wildflowers & mossy boulders
    raw_n = np.asarray(Image.open(src["props_nature_2x2"]).convert("RGB"))
    rn_g = chroma_key_magenta(raw_n, lo=10.0, hi=55.0, foliage_mode="green")
    rn_f = chroma_key_magenta(raw_n, lo=14.0, hi=72.0, foliage_mode="autumn")
    hn, wn = raw_n.shape[:2]
    nw, nh = wn // 2, hn // 2
    sprites[68] = crop_scale_shadow(rn_g[0:nh, 0:nw], int(round(64 * scale)), 0.84, int(28 * scale), int(14 * scale), scale)
    sprites[69] = flip_prop(sprites[68])
    sprites[70] = crop_scale_shadow(rn_f[0:nh, nw:wn], int(round(66 * scale)), 0.84, int(28 * scale), int(14 * scale), scale)
    sprites[71] = flip_prop(sprites[70])
    sprites[72] = crop_scale_shadow(rn_g[nh:hn, 0:nw], int(round(66 * scale)), 0.82, int(32 * scale), int(16 * scale), scale)
    sprites[73] = crop_scale_shadow(rn_g[nh:hn, nw:wn], int(round(64 * scale)), 0.82, int(32 * scale), int(16 * scale), scale)

    # 74: Taihu scholar rock from props_ext_3x3 (row 1, col 0)
    raw_ext = np.asarray(Image.open(src["props_ext_3x3"]).convert("RGB"))
    re_grn = chroma_key_magenta(raw_ext, lo=10.0, hi=55.0, foliage_mode="green")
    he, we = re_grn.shape[:2]
    sprites[74] = crop_scale_shadow(
        re_grn[he // 3 : 2 * (he // 3), 0 : we // 3],
        int(round(92 * scale)), 0.88, int(26 * scale), int(13 * scale), scale,
    )

    write_kit_zip((ROOT / spec["output_zip"]).resolve(), sprites, scale, quality)


def build_pitched_sect_wall_tile(
    roof_band: np.ndarray,
    body_band: np.ndarray,
    plinth_band: np.ndarray,
    tile_w: int,
    tile_h: int,
    wall_px_h: int,
    bitmask: int,
    ridge_rgb: tuple[float, float, float] | None = None,
    flat_cap_rgb: tuple[float, float, float] | None = None,
    u_repeat: float = 0.5,
) -> tuple[Image.Image, tuple[int, int]]:
    """Build a watertight 4-bit autotiled 3D sect wall (either pitched tiled roof or flat cornice beam)."""
    conn_n = bool(bitmask & 1)
    conn_e = bool(bitmask & 2)
    conn_s = bool(bitmask & 4)
    conn_w = bool(bitmask & 8)
    is_straight = bitmask in (5, 10)

    pad_x = tile_w + 18
    pad_top = wall_px_h + tile_h * 2 + 18
    pad_bot = tile_h + 12
    img_w, img_h = pad_x * 2, pad_top + pad_bot
    anchor_x, anchor_y = pad_x, pad_top

    canvas = np.zeros((img_h, img_w, 4), dtype=np.float32)
    zbuf = np.full((img_h, img_w), -1e9, dtype=np.float32)

    plinth_t = 0.28 if flat_cap_rgb is None else 0.22
    wall_t = 0.24 if flat_cap_rgb is None else 0.22
    roof_t = 0.34 if flat_cap_rgb is None else 0.255
    z_plinth = 0.16
    z_eave = 0.80 if flat_cap_rgb is None else 0.94
    z_ridge = 1.00

    yy, xx = np.mgrid[0:img_h, 0:img_w].astype(np.float32)
    px = xx + 0.5 - anchor_x
    py = yy + 0.5 - anchor_y + float(tile_h)

    def arm_boxes(ht: float) -> list[tuple[float, float, float, float]]:
        u0 = 0.0 if conn_w else (0.5 - ht)
        u1 = 1.0 if conn_e else (0.5 + ht)
        v0 = 0.0 if conn_n else (0.5 - ht)
        v1 = 1.0 if conn_s else (0.5 + ht)
        out = []
        if conn_w or conn_e or (not conn_n and not conn_s):
            out.append((u0, u1, 0.5 - ht, 0.5 + ht))
        if conn_n or conn_s:
            out.append((0.5 - ht, 0.5 + ht, v0, v1))
        return out

    plinth_boxes = arm_boxes(plinth_t)
    wall_boxes = arm_boxes(wall_t)
    roof_boxes = arm_boxes(roof_t)

    # Ground contact shadow
    g_dx = px / float(tile_w)
    g_dy = (py - float(tile_h)) / float(tile_h)
    gu = 0.5 * (g_dx + g_dy) + 0.5
    gv = 0.5 * (g_dy - g_dx) + 0.5
    sh_u, sh_v = gu - 0.11, gv - 0.06
    dist_ao = np.full((img_h, img_w), 10.0, dtype=np.float32)
    for (bu0, bu1, bv0, bv1) in plinth_boxes:
        du = np.maximum(0.0, np.maximum(bu0 - sh_u, sh_u - bu1))
        dv = np.maximum(0.0, np.maximum(bv0 - sh_v, sh_v - bv1))
        dist_ao = np.minimum(dist_ao, np.hypot(du, dv))
    ao = np.clip((0.26 - dist_ao) / 0.26, 0.0, 1.0) ** 1.5 * 0.42
    ao = np.where((gu >= -0.25) & (gu <= 1.25) & (gv >= -0.25) & (gv <= 1.25), ao, 0.0)
    canvas[:, :, :3] = np.array([20.0, 17.0, 15.0], dtype=np.float32)
    canvas[:, :, 3] = ao * 255.0

    sw_shade = np.array([1.09, 1.05, 0.96], dtype=np.float32)
    se_shade = np.array([0.63, 0.66, 0.76], dtype=np.float32)
    plinth_top = np.clip(plinth_band[:12, :, :].mean(axis=(0, 1)) * 1.10, 0.0, 255.0)
    soffit_col = np.array([38.0, 32.0, 28.0], dtype=np.float32)

    def raster_horiz(u0: float, u1: float, v0: float, v1: float, z_lvl: float, rgb: np.ndarray, bias: float = 0.0):
        dy_s = (py + z_lvl * float(wall_px_h)) / float(tile_h)
        dx_s = px / float(tile_w)
        u = 0.5 * (dx_s + dy_s)
        v = 0.5 * (dy_s - dx_s)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (v >= v0 - 1e-4) & (v <= v1 + 1e-4)
        depth = u + v + bias
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        canvas[win, :3] = rgb
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    def raster_vert(axis: str, c0: float, c1: float, fixed: float, z0: float, z1: float, tex: np.ndarray, shade: np.ndarray, eave_sh: bool = False):
        if axis == "sw":
            coord = px / float(tile_w) + fixed
            z = ((coord + fixed) * float(tile_h) - py) / float(wall_px_h)
            depth = coord + fixed
        else:
            coord = fixed - px / float(tile_w)
            z = ((fixed + coord) * float(tile_h) - py) / float(wall_px_h)
            depth = fixed + coord
        m = (coord >= c0 - 1e-4) & (coord <= c1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
        win = m & (depth > zbuf)
        if not np.any(win):
            return
        cw, zw = coord[win], z[win]
        tv = 1.0 - np.clip((zw - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
        col = sample_bilinear_clamp(tex, cw * u_repeat, tv, wrap_u=True) * shade
        if eave_sh:
            esh = 1.0 - np.clip((zw - (z1 - 0.14)) / 0.14, 0.0, 1.0) * 0.30
            bao = 1.0 - np.clip((z0 + 0.06 - zw) / 0.06, 0.0, 1.0) * 0.16
            col *= (esh * bao)[..., None]
        canvas[win, :3] = col
        canvas[win, 3] = 255.0
        zbuf[win] = depth[win]

    for (bu0, bu1, bv0, bv1) in plinth_boxes:
        raster_vert("sw", bu0, bu1, bv1, 0.0, z_plinth, plinth_band, sw_shade)
        raster_vert("se", bv0, bv1, bu1, 0.0, z_plinth, plinth_band, se_shade)
        raster_horiz(bu0, bu1, bv0, bv1, z_plinth, plinth_top, bias=-0.002)

    for (bu0, bu1, bv0, bv1) in wall_boxes:
        raster_vert("sw", bu0, bu1, bv1, z_plinth, z_eave, body_band, sw_shade, True)
        raster_vert("se", bv0, bv1, bu1, z_plinth, z_eave, body_band, se_shade, True)

    if flat_cap_rgb is not None:
        cap_top = np.array(flat_cap_rgb, dtype=np.float32)
        for (bu0, bu1, bv0, bv1) in roof_boxes:
            raster_vert("sw", bu0, bu1, bv1, z_eave, z_ridge, roof_band, sw_shade)
            raster_vert("se", bv0, bv1, bu1, z_eave, z_ridge, roof_band, se_shade)
            raster_horiz(bu0, bu1, bv0, bv1, z_ridge, cap_top, bias=0.02)
    else:
        for (bu0, bu1, bv0, bv1) in roof_boxes:
            raster_horiz(bu0, bu1, bv0, bv1, z_eave - 0.015, soffit_col, bias=-0.005)
        slope = (z_ridge - z_eave) / roof_t
        su0 = 0.0 if conn_w else 0.5
        su1 = 1.0 if conn_e else 0.5
        sv0 = 0.0 if conn_n else 0.5
        sv1 = 1.0 if conn_s else 0.5
        ridge_col = np.array(ridge_rgb if ridge_rgb is not None else (160.0, 155.0, 148.0), dtype=np.float32)

        def roof_dist(u_arr: np.ndarray, v_arr: np.ndarray) -> np.ndarray:
            du_x = np.maximum(0.0, np.maximum(su0 - u_arr, u_arr - su1))
            d_x = np.maximum(du_x, np.abs(v_arr - 0.5))
            dv_y = np.maximum(0.0, np.maximum(sv0 - v_arr, v_arr - sv1))
            d_y = np.maximum(np.abs(u_arr - 0.5), dv_y)
            return np.minimum(d_x, d_y)

        def raster_roof_slope(a_u: float, b_v: float, c_const: float, dir_axis: str, shade: np.ndarray):
            k = float(wall_px_h) / float(tile_h)
            denom = 2.0 + k * (a_u + b_v)
            if abs(denom) < 1e-5:
                return
            dx_s = px / float(tile_w)
            dy_s = py / float(tile_h)
            v = (dy_s - dx_s * (1.0 + k * a_u) + k * c_const) / denom
            u = v + dx_s
            z = c_const - a_u * u - b_v * v
            d_skel = roof_dist(u, v)
            z_exact = z_ridge - slope * d_skel
            m = (d_skel <= roof_t + 0.008) & (z >= z_eave - 0.015) & (np.abs(z - z_exact) < 0.016)
            depth = u + v + 0.03
            win = m & (depth > zbuf)
            if not np.any(win):
                return
            uw, vw, dw = u[win], v[win], d_skel[win]
            t_slope = np.clip(dw / roof_t, 0.0, 1.0)
            s_along = uw * u_repeat if dir_axis == "u" else vw * u_repeat
            du_c = np.abs(uw - 0.5)
            dv_c = np.abs(vw - 0.5)
            on_ridge = (t_slope < 0.14) | ((not is_straight) & (np.abs(du_c - dv_c) < 0.055) & (dw > 0.04))
            col = sample_bilinear_clamp(roof_band, s_along, np.clip((t_slope - 0.10) / 0.90, 0.0, 1.0), wrap_u=True) * shade
            if np.any(on_ridge):
                col[on_ridge] = ridge_col * shade
            canvas[win, :3] = col
            canvas[win, 3] = 255.0
            zbuf[win] = depth[win]

        raster_roof_slope(0.0, -slope, z_ridge - slope * 0.5, "u", np.array([1.14, 1.12, 1.08], dtype=np.float32))
        raster_roof_slope(0.0, slope, z_ridge + slope * 0.5, "u", np.array([0.84, 0.85, 0.90], dtype=np.float32))
        raster_roof_slope(-slope, 0.0, z_ridge - slope * 0.5, "v", np.array([1.18, 1.15, 1.10], dtype=np.float32))
        raster_roof_slope(slope, 0.0, z_ridge + slope * 0.5, "v", np.array([0.74, 0.77, 0.84], dtype=np.float32))

    alpha_u8 = np.clip(np.round(canvas[:, :, 3]), 0, 255).astype(np.uint8)
    ys, xs = np.where(alpha_u8 > 0)
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    out = np.zeros((y1 - y0, x1 - x0, 4), dtype=np.uint8)
    out[:, :, :3] = np.clip(np.round(canvas[y0:y1, x0:x1, :3]), 0, 255).astype(np.uint8)
    out[:, :, 3] = alpha_u8[y0:y1, x0:x1]
    return Image.fromarray(out, "RGBA"), (anchor_x - x0, anchor_y - y0)


def build_wood_fence_tile(
    fence_rgba: np.ndarray, tile_w: int, tile_h: int, fence_px_h: int, bitmask: int
) -> tuple[Image.Image, tuple[int, int]]:
    """Build a solid 3D 4-bit autotiled rustic wooden courtyard rail fence with continuous beams and posts."""
    conn_n = bool(bitmask & 1)
    conn_e = bool(bitmask & 2)
    conn_s = bool(bitmask & 4)
    conn_w = bool(bitmask & 8)

    bay_rgba = fence_rgba[178:366, 78:434, :].astype(np.float32)
    post_rgb = fence_rgba[168:368, 44:72, :3].astype(np.float32)
    wood_top = np.array([112.0, 78.0, 48.0], dtype=np.float32)
    wood_side = np.array([86.0, 58.0, 35.0], dtype=np.float32)
    post_top = np.array([134.0, 96.0, 62.0], dtype=np.float32)

    pad_x = tile_w + 14
    pad_top = fence_px_h + tile_h * 2 + 14
    pad_bot = tile_h + 10
    img_w, img_h = pad_x * 2, pad_top + pad_bot
    anchor_x, anchor_y = pad_x, pad_top

    canvas = np.zeros((img_h, img_w, 4), dtype=np.float32)
    zbuf = np.full((img_h, img_w), -1e9, dtype=np.float32)
    yy, xx = np.mgrid[0:img_h, 0:img_w].astype(np.float32)
    px = xx + 0.5 - anchor_x
    py = yy + 0.5 - anchor_y + float(tile_h)

    def arm_boxes(ht: float) -> list[tuple[float, float, float, float]]:
        u0 = 0.0 if conn_w else (0.5 - ht)
        u1 = 1.0 if conn_e else (0.5 + ht)
        v0 = 0.0 if conn_n else (0.5 - ht)
        v1 = 1.0 if conn_s else (0.5 + ht)
        out = []
        if conn_w or conn_e:
            out.append((u0, u1, 0.5 - ht, 0.5 + ht))
        if conn_n or conn_s:
            out.append((0.5 - ht, 0.5 + ht, v0, v1))
        if not out:
            out.append((0.5 - ht, 0.5 + ht, 0.5 - ht, 0.5 + ht))
        return out

    bay_t = 0.075
    rail_t = 0.105
    post_t = 0.145
    sw_sh = np.array([1.08, 1.04, 0.96], dtype=np.float32)
    se_sh = np.array([0.65, 0.67, 0.75], dtype=np.float32)

    # Soft ground contact shadow
    g_dx = px / float(tile_w)
    g_dy = (py - float(tile_h)) / float(tile_h)
    gu = 0.5 * (g_dx + g_dy) + 0.5
    gv = 0.5 * (g_dy - g_dx) + 0.5
    sh_u, sh_v = gu - 0.09, gv - 0.05
    dist_ao = np.full((img_h, img_w), 10.0, dtype=np.float32)
    for (bu0, bu1, bv0, bv1) in arm_boxes(rail_t):
        du = np.maximum(0.0, np.maximum(bu0 - sh_u, sh_u - bu1))
        dv = np.maximum(0.0, np.maximum(bv0 - sh_v, sh_v - bv1))
        dist_ao = np.minimum(dist_ao, np.hypot(du, dv))
    ao = np.clip((0.18 - dist_ao) / 0.18, 0.0, 1.0) ** 1.4 * 0.34
    canvas[:, :, :3] = np.array([22.0, 18.0, 14.0], dtype=np.float32)
    canvas[:, :, 3] = ao * 255.0

    def raster_box(u0: float, u1: float, v0: float, v1: float, z0: float, z1: float, tex_rgb: np.ndarray | None, top_rgb: np.ndarray, side_rgb: np.ndarray):
        for axis, c0, c1, fixed, shade in [
            ("sw", u0, u1, v1, sw_sh),
            ("se", v0, v1, u1, se_sh),
        ]:
            if axis == "sw":
                coord = px / float(tile_w) + fixed
                z = ((coord + fixed) * float(tile_h) - py) / float(fence_px_h)
                depth = coord + fixed
            else:
                coord = fixed - px / float(tile_w)
                z = ((fixed + coord) * float(tile_h) - py) / float(fence_px_h)
                depth = fixed + coord
            m = (coord >= c0 - 1e-4) & (coord <= c1 + 1e-4) & (z >= z0 - 1e-4) & (z <= z1 + 1e-4)
            win = m & (depth > zbuf)
            if not np.any(win):
                continue
            if tex_rgb is not None:
                tu = np.clip((coord[win] - c0) / max(1e-5, c1 - c0), 0.0, 1.0)
                tv = 1.0 - np.clip((z[win] - z0) / max(1e-5, z1 - z0), 0.0, 1.0)
                canvas[win, :3] = sample_bilinear_clamp(tex_rgb, tu, tv, wrap_u=False) * shade
            else:
                canvas[win, :3] = side_rgb * shade
            canvas[win, 3] = 255.0
            zbuf[win] = depth[win]
        dy_s = (py + z1 * float(fence_px_h)) / float(tile_h)
        dx_s = px / float(tile_w)
        u = 0.5 * (dx_s + dy_s)
        v = 0.5 * (dy_s - dx_s)
        m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (v >= v0 - 1e-4) & (v <= v1 + 1e-4)
        depth = u + v + 0.01
        win = m & (depth > zbuf)
        if np.any(win):
            canvas[win, :3] = top_rgb
            canvas[win, 3] = 255.0
            zbuf[win] = depth[win]

    # Slatted picket panels extruded with 3 slices for crisp solid depth
    for (u0, u1, v0, v1) in arm_boxes(bay_t):
        is_ew = (u1 - u0) > (v1 - v0)
        for s_off in (-bay_t, 0.0, bay_t):
            if is_ew:
                v_c = 0.5 + s_off
                u = px / float(tile_w) + v_c
                z = ((u + v_c) * float(tile_h) - py) / float(fence_px_h)
                m = (u >= u0 - 1e-4) & (u <= u1 + 1e-4) & (z >= 0.04) & (z <= 0.88)
                depth = u + v_c
                coord = u
                shade = sw_sh * (1.0 if s_off > 0 else 0.78)
            else:
                u_c = 0.5 + s_off
                v = u_c - px / float(tile_w)
                z = ((u_c + v) * float(tile_h) - py) / float(fence_px_h)
                m = (v >= v0 - 1e-4) & (v <= v1 + 1e-4) & (z >= 0.04) & (z <= 0.88)
                depth = u_c + v
                coord = v
                shade = se_sh * (1.0 if s_off > 0 else 0.78)
            win = m & (depth > zbuf)
            if not np.any(win):
                continue
            tv = 1.0 - np.clip((z[win] - 0.04) / 0.84, 0.0, 1.0)
            samp = sample_bilinear_clamp(bay_rgba, (coord[win] % 1.0), tv, wrap_u=True)
            solid = samp[:, 3] > 110.0
            if not np.any(solid):
                continue
            ys_w, xs_w = np.where(win)
            ys_s, xs_s = ys_w[solid], xs_w[solid]
            canvas[ys_s, xs_s, :3] = samp[solid, :3] * shade
            canvas[ys_s, xs_s, 3] = 255.0
            zbuf[ys_s, xs_s] = depth[ys_s, xs_s]

    # Continuous solid top and bottom timber rails
    for (u0, u1, v0, v1) in arm_boxes(rail_t):
        raster_box(u0, u1, v0, v1, 0.78, 0.90, None, wood_top, wood_side)
        raster_box(u0, u1, v0, v1, 0.08, 0.18, None, wood_top * 0.88, wood_side * 0.9)

    # Sturdy square cedar fence post at center (always present on corners/endcaps/posts)
    raster_box(0.5 - post_t, 0.5 + post_t, 0.5 - post_t, 0.5 + post_t, 0.0, 1.0, post_rgb, post_top, wood_side)

    alpha_u8 = np.clip(np.round(canvas[:, :, 3]), 0, 255).astype(np.uint8)
    ys, xs = np.where(alpha_u8 > 0)
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    out = np.zeros((y1 - y0, x1 - x0, 4), dtype=np.uint8)
    out[:, :, :3] = np.clip(np.round(canvas[y0:y1, x0:x1, :3]), 0, 255).astype(np.uint8)
    out[:, :, 3] = alpha_u8[y0:y1, x0:x1]
    return Image.fromarray(out, "RGBA"), (anchor_x - x0, anchor_y - y0)


def build_cave_cliff_tiles(
    atlas_rgb: np.ndarray, tile_w: int, tile_h: int, cliff_px_h: int
) -> tuple[dict[tuple[int, int], tuple[Image.Image, tuple[int, int]]], dict[int, tuple[Image.Image, tuple[int, int]]]]:
    """Build 4x4 periodic obsidian cave cap tiles + 16 4-bit autotiled jagged basalt cliff walls."""
    ah, aw = atlas_rgb.shape[:2]
    cliff_tex = make_seamless_wrap(atlas_rgb[8 : ah // 2 - 12, :, :].astype(np.float32))
    cap_tex = make_seamless_wrap(atlas_rgb[ah // 2 + 16 : ah - 8, :, :].astype(np.float32)) * 0.72

    # 4x4 periodic elevated obsidian cap tiles (for solid interior rock mass, bitmask == 15)
    w_img, h_img = tile_w * 2, tile_h * 2
    yy_d, xx_d = np.mgrid[0:h_img, 0:w_img].astype(np.float32)
    dx_d = (xx_d + 0.5 - tile_w) / float(tile_w)
    dy_d = (yy_d + 0.5 - tile_h) / float(tile_h)
    fx_d = 0.5 * (dx_d + dy_d) + 0.5
    fy_d = 0.5 * (dy_d - dx_d) + 0.5
    inside_d = (np.abs(dx_d) + np.abs(dy_d)) <= 1.035
    cap_tiles: dict[tuple[int, int], tuple[Image.Image, tuple[int, int]]] = {}
    for ty in range(4):
        for tx in range(4):
            rgb = sample_bilinear_wrap(cap_tex, (tx + fx_d) / 4.0, (ty + fy_d) / 4.0)
            rgba = np.zeros((h_img, w_img, 4), dtype=np.uint8)
            rgba[:, :, :3] = np.clip(np.round(rgb), 0, 255).astype(np.uint8)
            rgba[:, :, 3] = np.where(inside_d, 255, 0).astype(np.uint8)
            # Elevate anchor_y by +cliff_px_h so interior rock caps sit flush with cliff rim tops at z=1.
            cap_tiles[(tx, ty)] = (Image.fromarray(rgba, "RGBA"), (tile_w, tile_h + cliff_px_h))

    # 16 4-bit autotiled solid full-cell cave cliff blocks (bitmask: N=1, E=2, S=4, W=8 are solid rock)
    pad_x = tile_w + 12
    pad_top = cliff_px_h + tile_h + 12
    pad_bot = tile_h + 10
    img_w, img_h = pad_x * 2, pad_top + pad_bot
    anchor_x, anchor_y = pad_x, pad_top
    yy, xx = np.mgrid[0:img_h, 0:img_w].astype(np.float32)
    px = xx + 0.5 - anchor_x
    # Shift py by +tile_h so cell diamond center (u=0.5, v=0.5, z=0) aligns identically with ground and cap_tiles.
    py = yy + 0.5 - anchor_y + float(tile_h)

    sw_sh = np.array([1.06, 1.06, 1.08], dtype=np.float32)
    se_sh = np.array([0.74, 0.76, 0.82], dtype=np.float32)
    rim_hi = np.array([128.0, 132.0, 138.0], dtype=np.float32)

    cliff_tiles: dict[int, tuple[Image.Image, tuple[int, int]]] = {}
    for bm in range(16):
        conn_n = bool(bm & 1)
        conn_e = bool(bm & 2)
        conn_s = bool(bm & 4)
        conn_w = bool(bm & 8)

        canvas = np.zeros((img_h, img_w, 4), dtype=np.float32)
        zbuf = np.full((img_h, img_w), -1e9, dtype=np.float32)

        # Exposed SW cliff face (when south neighbor is open cavern floor)
        if not conn_s:
            u = px / float(tile_w) + 1.0
            z = ((u + 1.0) * float(tile_h) - py) / float(cliff_px_h)
            m = (u >= -1e-4) & (u <= 1.0001) & (z >= -1e-4) & (z <= 1.0001)
            depth = u + 1.0
            win = m & (depth > zbuf)
            if np.any(win):
                uw, zw = u[win], z[win]
                tv = 1.0 - np.clip(zw, 0.0, 1.0)
                col = sample_bilinear_clamp(cliff_tex, uw * 0.5, tv, wrap_u=True) * sw_sh
                base_ao = 1.0 - np.clip((0.18 - zw) / 0.18, 0.0, 1.0) * 0.35
                col *= base_ao[..., None]
                canvas[win, :3] = col
                canvas[win, 3] = 255.0
                zbuf[win] = depth[win]

        # Exposed SE cliff face (when east neighbor is open cavern floor)
        if not conn_e:
            v = 1.0 - px / float(tile_w)
            z = ((1.0 + v) * float(tile_h) - py) / float(cliff_px_h)
            m = (v >= -1e-4) & (v <= 1.0001) & (z >= -1e-4) & (z <= 1.0001)
            depth = 1.0 + v
            win = m & (depth > zbuf)
            if np.any(win):
                vw, zw = v[win], z[win]
                tv = 1.0 - np.clip(zw, 0.0, 1.0)
                col = sample_bilinear_clamp(cliff_tex, (vw + 0.5) * 0.5, tv, wrap_u=True) * se_sh
                base_ao = 1.0 - np.clip((0.18 - zw) / 0.18, 0.0, 1.0) * 0.35
                col *= base_ao[..., None]
                canvas[win, :3] = col
                canvas[win, 3] = 255.0
                zbuf[win] = depth[win]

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
            canvas[win, :3] = col
            canvas[win, 3] = 255.0
            zbuf[win] = depth[win]

        alpha_u8 = np.clip(np.round(canvas[:, :, 3]), 0, 255).astype(np.uint8)
        ys, xs = np.where(alpha_u8 > 0)
        y0, y1 = int(ys.min()), int(ys.max()) + 1
        x0, x1 = int(xs.min()), int(xs.max()) + 1
        out = np.zeros((y1 - y0, x1 - x0, 4), dtype=np.uint8)
        out[:, :, :3] = np.clip(np.round(canvas[y0:y1, x0:x1, :3]), 0, 255).astype(np.uint8)
        out[:, :, 3] = alpha_u8[y0:y1, x0:x1]
        cliff_tiles[bm] = (Image.fromarray(out, "RGBA"), (anchor_x - x0, anchor_y - y0))

    return cap_tiles, cliff_tiles


def build_mountain_sect_pack(spec: dict, scale: int, quality: int) -> None:
    src = {k: (ROOT / v).resolve() for k, v in spec["sources"].items()}
    for k, p in src.items():
        if not p.is_file():
            raise SystemExit(f"[kit-mountain-sect] Missing source '{k}': {p}")

    tile_w = LOGICAL_TILE_W * scale
    tile_h = LOGICAL_TILE_H * scale
    sprites: dict[int, tuple[Image.Image, tuple[int, int]]] = {}

    # 0..15: Damp mountain chestnut loam (4x4 periodic)
    for (tx, ty), item in make_seamless_ground_tiles(
        src["ground_loam"], tile_w, tile_h, 4, 1.0, brightness=1.22, contrast=1.06
    ).items():
        sprites[tx + ty * 4] = item
    # 120..199: 8-neighbor crisp blade-edge loam-on-grass transitions; 200..203: parity-1 straight S-curve variants
    loam_blobs, loam_alt = make_soil_blob_transitions(
        src["ground_loam"], src["ground_grass"], tile_w, tile_h,
        overlay_is_earth=True, earth_brightness=1.22, earth_contrast=1.06, grass_brightness=1.0,
    )
    for code, item in loam_blobs.items():
        sprites[120 + (code - 1)] = item
    for sdir, item in loam_alt.items():
        sprites[200 + sdir] = item
    # 204..283: 8-neighbor grass-on-loam transitions matched 1:1 with loam-on-grass; 284..287: parity-1 variants
    grass_loam_blobs, grass_loam_alt = make_soil_blob_transitions(
        src["ground_loam"], src["ground_grass"], tile_w, tile_h,
        overlay_is_earth=False, earth_brightness=1.22, earth_contrast=1.06, grass_brightness=1.0,
    )
    for code, item in grass_loam_blobs.items():
        sprites[204 + (code - 1)] = item
    for sdir, item in grass_loam_alt.items():
        sprites[284 + sdir] = item

    # 288..351: Four biome-distinct 4x4 periodic ground sets (SubMap 53 cedar plank floor, Kongtong bluestone,
    # Shaolin temple flagstones, Taishan alpine granite slabs).
    for (tx, ty), item in make_seamless_ground_tiles(src["ground_wood_plank"], tile_w, tile_h, 4, 1.0).items():
        sprites[288 + tx + ty * 4] = item
    for (tx, ty), item in make_seamless_ground_tiles(src["ground_bluestone"], tile_w, tile_h, 4, 1.0).items():
        sprites[304 + tx + ty * 4] = item
    for (tx, ty), item in make_seamless_ground_tiles(src["ground_temple_stone"], tile_w, tile_h, 4, 1.0).items():
        sprites[320 + tx + ty * 4] = item
    for (tx, ty), item in make_seamless_ground_tiles(src["ground_granite_ridge"], tile_w, tile_h, 4, 1.0).items():
        sprites[336 + tx + ty * 4] = item

    # 352..371: 3D 4-bit autotiled bamboo cottage walls + octagonal window bays + bamboo double doors (SubMap 53)
    bamboo_rgba = chroma_key_magenta(np.asarray(Image.open(src["elev_bamboo_wall"]).convert("RGB")), lo=28.0, hi=110.0)
    for bm in range(16):
        sprites[352 + bm] = build_bamboo_wall_tile(bamboo_rgba, tile_w, tile_h, 92 * scale, bm, variant="plain")
    sprites[368] = build_bamboo_wall_tile(bamboo_rgba, tile_w, tile_h, 92 * scale, 10, variant="window")
    sprites[369] = build_bamboo_wall_tile(bamboo_rgba, tile_w, tile_h, 92 * scale, 5, variant="window")
    sprites[370] = build_bamboo_wall_tile(bamboo_rgba, tile_w, tile_h, 92 * scale, 10, variant="door")
    sprites[371] = build_bamboo_wall_tile(bamboo_rgba, tile_w, tile_h, 92 * scale, 5, variant="door")

    # 372..381: SubMap 53 bamboo cottage furniture & Su Xinghe Go hermitage sprites
    raw_cot = np.asarray(Image.open(src["props_cottage_2x2"]).convert("RGB"))
    cot_std = chroma_key_magenta(raw_cot, lo=18.0, hi=88.0, foliage_mode="none")
    hc, wc = raw_cot.shape[:2]
    hc2, wc2 = hc // 2, wc // 2
    cot_bed = crop_scale_shadow(cot_std[0:hc2, 0:wc2], int(round(92 * scale)), 0.72, int(44 * scale), int(22 * scale), scale)
    # Anchor uncut 2x2 cottage bed at frontmost footprint cell (x0+1, y0+1): shift anchor_y by +tile_h.
    sprites[372] = (cot_bed[0], (cot_bed[1][0], cot_bed[1][1] + tile_h))
    cot_stove = crop_scale_shadow(cot_std[0:hc2, wc2:wc], int(round(76 * scale)), 0.78, int(36 * scale), int(18 * scale), scale)
    sprites[373], sprites[374] = slice_2x1_x(*cot_stove, tile_w, tile_h)
    sprites[375] = crop_scale_shadow(cot_std[hc2:hc, 0:wc2], int(round(58 * scale)), 0.80, int(22 * scale), int(11 * scale), scale)
    cab_closed_src = cot_std[hc2:hc, wc2:wc]
    sprites[376] = crop_scale_shadow(cab_closed_src, int(round(68 * scale)), 0.82, int(22 * scale), int(11 * scale), scale)
    # Synthesize a true open-door cabinet facing the exact same SW orientation as 376:
    # reveal the shadowed interior shelving cavity and swing both slatted wooden doors outward along the front jambs.
    cab_open_src = cab_closed_src.copy()
    ys_c, xs_c = np.where(cab_closed_src[:, :, 3] > 20)
    cy0, cy1 = int(ys_c.min()), int(ys_c.max())
    cx0, cx1 = int(xs_c.min()), int(xs_c.max())
    cw_c, ch_c = cx1 - cx0 + 1, cy1 - cy0 + 1
    # Front SW door bay spans normalized u in [0.09..0.64], sloped parallel to the cabinet top/bottom rails (+0.18*ch_c).
    yy_c, xx_c = np.mgrid[0:cab_open_src.shape[0], 0:cab_open_src.shape[1]].astype(np.float32)
    nu = (xx_c - (cx0 + 0.09 * cw_c)) / max(1.0, 0.56 * cw_c)
    top_y = cy0 + 0.21 * ch_c + nu * (0.19 * ch_c)
    bot_y = cy0 + 0.67 * ch_c + nu * (0.19 * ch_c)
    nv = (yy_c - top_y) / np.maximum(1.0, bot_y - top_y)
    in_cavity = (nu >= 0.01) & (nu <= 0.99) & (nv >= 0.0) & (nv <= 1.0) & (cab_closed_src[:, :, 3] > 120)
    # Deep recessed interior wood shadow + warm horizontal mid-shelf + subtle inner side wall gradient.
    cab_f = cab_open_src.astype(np.float32)
    if np.any(in_cavity):
        u_in, v_in = nu[in_cavity], nv[in_cavity]
        shelf = (v_in >= 0.48) & (v_in <= 0.56)
        depth_shade = 0.24 + 0.14 * u_in + 0.08 * v_in
        r_in = np.where(shelf, 122.0, 48.0 * depth_shade * 2.1)
        g_in = np.where(shelf, 86.0, 34.0 * depth_shade * 2.1)
        b_in = np.where(shelf, 54.0, 22.0 * depth_shade * 2.1)
        cab_f[in_cavity, 0] = r_in
        cab_f[in_cavity, 1] = g_in
        cab_f[in_cavity, 2] = b_in
    # Left & right swung-open door leaves cleanly hinged inside the front jambs.
    left_leaf = (nu >= -0.04) & (nu <= 0.14) & (nv >= 0.02) & (nv <= 0.98)
    right_leaf = (nu >= 0.86) & (nu <= 1.04) & (nv >= 0.02) & (nv <= 0.98)
    for leaf_m, u0_l, shade_mul in ((left_leaf, -0.04, 1.04), (right_leaf, 0.86, 0.86)):
        ys_l, xs_l = np.where(leaf_m)
        if len(ys_l) > 0:
            src_u = np.clip((nu[ys_l, xs_l] - u0_l) / 0.18, 0.0, 1.0)
            src_x = np.clip(np.round(cx0 + (0.14 + src_u * 0.22) * cw_c).astype(int), 0, cab_open_src.shape[1] - 1)
            src_top = cy0 + 0.21 * ch_c + (0.09 + (0.05 + src_u * 0.22)) * (0.19 * ch_c)
            src_y = np.clip(np.round(src_top + nv[ys_l, xs_l] * (0.46 * ch_c)).astype(int), 0, cab_open_src.shape[0] - 1)
            valid_l = cab_closed_src[src_y, src_x, 3] > 80
            ys_l, xs_l, src_y, src_x = ys_l[valid_l], xs_l[valid_l], src_y[valid_l], src_x[valid_l]
            cab_f[ys_l, xs_l, :3] = np.clip(cab_closed_src[src_y, src_x, :3].astype(np.float32) * shade_mul, 0.0, 255.0)
            cab_f[ys_l, xs_l, 3] = 255.0
    cab_open_u8 = np.clip(np.round(cab_f), 0, 255).astype(np.uint8)
    sprites[377] = crop_scale_shadow(cab_open_u8, int(round(68 * scale)), 0.82, int(22 * scale), int(11 * scale), scale)

    raw_su = np.asarray(Image.open(src["props_suxinghe_go_2x2"]).convert("RGB"))
    su_std = chroma_key_magenta(raw_su, lo=18.0, hi=88.0, foliage_mode="none")
    su_grn = chroma_key_magenta(raw_su, lo=10.0, hi=55.0, foliage_mode="green")
    hs, ws = raw_su.shape[:2]
    hs2, ws2 = hs // 2, ws // 2
    go_tbl = crop_scale_shadow(su_std[0:hs2, 0:ws2], int(round(74 * scale)), 0.70, int(36 * scale), int(18 * scale), scale)
    # The table tile is 72 logical pixels left of Su Xinghe. Put its rim under
    # his fingertips, clear of the robe over his knees and the front stool.
    sprites[378] = (go_tbl[0], (go_tbl[1][0] - 4 * scale, go_tbl[1][1] + 8 * scale))
    sprites[379] = crop_scale_shadow(su_std[0:hs2, ws2:ws], int(round(36 * scale)), 0.80, int(14 * scale), int(7 * scale), scale)

    # Boost Su Xinghe's value contrast, saturation, and silhouette crispness so he reads cleanly against
    # the biome ground alongside the main character, and keep him centered on his own tile (hx, hy)
    # so the player standing on adjacent (hx+1, hy) never overlaps him.
    su_cell = su_std[hs2:hs, 0:ws2].astype(np.float32)
    su_opaque = su_cell[:, :, 3] > 20
    if np.any(su_opaque):
        rgb = su_cell[su_opaque, :3]
        luma = 0.299 * rgb[:, 0] + 0.587 * rgb[:, 1] + 0.114 * rgb[:, 2]
        # Expand tonal range (rich dark folds + luminous silver hair/highlights) and lift muted sage saturation.
        mean_l = float(np.median(luma))
        rgb = mean_l + (rgb - mean_l) * 1.48 - 10.0
        luma2 = (0.299 * rgb[:, 0] + 0.587 * rgb[:, 1] + 0.114 * rgb[:, 2])[:, None]
        rgb = luma2 + (rgb - luma2) * 1.55
        su_cell[su_opaque, :3] = np.clip(rgb, 0.0, 255.0)
    su_u8 = np.clip(np.round(su_cell), 0, 255).astype(np.uint8)
    su_img, su_anchor = crop_scale_shadow(su_u8, int(round(104 * scale)), 0.86, int(22 * scale), int(11 * scale), scale)
    # Add a crisp 1-logical-px dark ink silhouette rim around the figure (excluding the soft ground shadow).
    su_arr = np.asarray(su_img, dtype=np.uint8).copy()
    fig_mask = su_arr[:, :, 3] >= 160
    h_su, w_su = fig_mask.shape
    dilated = fig_mask.copy()
    rim_r = max(1, scale)
    for dy_r in range(-rim_r, rim_r + 1):
        for dx_r in range(-rim_r, rim_r + 1):
            if dx_r * dx_r + dy_r * dy_r > rim_r * rim_r + 1:
                continue
            src_y0 = max(0, -dy_r)
            src_y1 = h_su - max(0, dy_r)
            src_x0 = max(0, -dx_r)
            src_x1 = w_su - max(0, dx_r)
            dst_y0 = max(0, dy_r)
            dst_y1 = h_su - max(0, -dy_r)
            dst_x0 = max(0, dx_r)
            dst_x1 = w_su - max(0, -dx_r)
            dilated[dst_y0:dst_y1, dst_x0:dst_x1] |= fig_mask[src_y0:src_y1, src_x0:src_x1]
    rim = dilated & (~fig_mask)
    if np.any(rim):
        rim_alpha = np.maximum(su_arr[rim, 3], 215)
        su_arr[rim, 0] = 22
        su_arr[rim, 1] = 20
        su_arr[rim, 2] = 18
        su_arr[rim, 3] = rim_alpha
    sprites[380] = (Image.fromarray(su_arr, "RGBA"), (su_anchor[0] + 4 * scale, su_anchor[1] + 4 * scale))
    sprites[381] = crop_scale_shadow(su_grn[hs2:hs, ws2:ws], int(round(46 * scale)), 0.90, int(10 * scale), int(5 * scale), scale)

    # 384..389: Arena landmark props (Shaolin bronze cauldron, golden autumn ginkgo, PvP war banner, martial training dummy)
    raw_lm = np.asarray(Image.open(src["props_landmarks_2x2"]).convert("RGB"))
    lm_std = chroma_key_magenta(raw_lm, lo=18.0, hi=88.0, foliage_mode="none")
    hl, wl = raw_lm.shape[:2]
    hl2, wl2 = hl // 2, wl // 2
    sprites[384] = crop_scale_shadow(lm_std[0:hl2, 0:wl2], int(round(88 * scale)), 0.84, int(28 * scale), int(14 * scale), scale)
    # Tight chroma key + magenta-blue despill for golden ginkgo foliage so outer leaf tips never carry pink fringe.
    ginkgo_cell = chroma_key_magenta(raw_lm[0:hl2, wl2:wl], lo=8.0, hi=54.0, foliage_mode="none").astype(np.float32)
    a_g = ginkgo_cell[:, :, 3]
    # Suppress residual magenta spill (excess B over G/R on golden-yellow leaves) on translucent/edge pixels.
    edge_g = (a_g > 0) & (a_g < 252)
    if np.any(edge_g):
        r_e, g_e, b_e = ginkgo_cell[edge_g, 0], ginkgo_cell[edge_g, 1], ginkgo_cell[edge_g, 2]
        ginkgo_cell[edge_g, 2] = np.minimum(b_e, g_e * 0.42)
        ginkgo_cell[edge_g, 0] = np.where(r_e > g_e + 45.0, g_e + 35.0, r_e)
    ginkgo_cell = np.clip(np.round(ginkgo_cell), 0, 255).astype(np.uint8)
    sprites[385] = crop_scale_shadow(ginkgo_cell, int(round(244 * scale)), 0.92, int(48 * scale), int(24 * scale), scale)
    sprites[386] = flip_prop(sprites[385])
    banner_base = crop_scale_shadow(lm_std[hl2:hl, 0:wl2], int(round(132 * scale)), 0.92, int(18 * scale), int(9 * scale), scale)
    banner_frames, banner_anchor = make_waving_banner_frames(banner_base, scale, frame_count=6)
    sprites[387] = (banner_frames, banner_anchor)
    bw_f = banner_frames[0].width
    sprites[388] = ([f.transpose(Image.Transpose.FLIP_LEFT_RIGHT) for f in banner_frames], (bw_f - banner_anchor[0], banner_anchor[1]))
    sprites[389] = crop_scale_shadow(lm_std[hl2:hl, wl2:wl], int(round(92 * scale)), 0.88, int(20 * scale), int(10 * scale), scale)

    # 4 sect walls from 2x2 elevation atlas (1024x1024)
    walls_rgb = np.asarray(Image.open(src["sect_walls_2x2"]).convert("RGB"), dtype=np.float32)
    # 32..47: Whitewash green-tile wall (TL: 0..512, 0..512)
    for bm in range(16):
        sprites[32 + bm] = build_pitched_sect_wall_tile(
            walls_rgb[46:124, 8:504], walls_rgb[132:418, 8:504], walls_rgb[424:504, 8:504],
            tile_w, tile_h, 96 * scale, bm, ridge_rgb=(96.0, 134.0, 108.0),
        )
    # 48..63: Vermilion Shaolin temple wall (TR: 0..512, 512..1024)
    for bm in range(16):
        sprites[48 + bm] = build_pitched_sect_wall_tile(
            walls_rgb[40:124, 520:1016], walls_rgb[132:418, 520:1016], walls_rgb[424:504, 520:1016],
            tile_w, tile_h, 104 * scale, bm, ridge_rgb=(112.0, 114.0, 118.0),
        )
    # 64..79: Terracotta grilled sect wall (BL: 512..1024, 0..512)
    for bm in range(16):
        sprites[64 + bm] = build_pitched_sect_wall_tile(
            walls_rgb[554:626, 8:504], walls_rgb[632:928, 8:504], walls_rgb[934:1014, 8:504],
            tile_w, tile_h, 100 * scale, bm, ridge_rgb=(110.0, 112.0, 116.0),
        )
    # 80..95: Ashlar limestone temple hall wall matching InteriorWall height (96px) & mahogany cornice flush at every joint
    for bm in range(16):
        sprites[80 + bm] = build_pitched_sect_wall_tile(
            walls_rgb[522:610, 520:1016], walls_rgb[616:928, 520:1016], walls_rgb[934:1014, 520:1016],
            tile_w, tile_h, 96 * scale, bm, flat_cap_rgb=(108.0, 74.0, 52.0),
        )

    # 96..115: Rustic wooden rail fence + broadleaf elm/oak tree + meditation cushion + Shaolin plaque
    raw_pf = np.asarray(Image.open(src["sect_props_fence_2x2"]).convert("RGB"))
    pf_std = chroma_key_magenta(raw_pf, lo=18.0, hi=85.0, foliage_mode="none")
    pf_grn = chroma_key_magenta(raw_pf, lo=10.0, hi=55.0, foliage_mode="green")
    hp, wp = raw_pf.shape[:2]
    h2, w2 = hp // 2, wp // 2
    for bm in range(16):
        sprites[96 + bm] = build_wood_fence_tile(pf_std[0:h2, 0:w2], tile_w, tile_h, 52 * scale, bm)
    sprites[112] = crop_scale_shadow(pf_grn[0:h2, w2:wp], int(round(252 * scale)), 0.94, int(48 * scale), int(24 * scale), scale)
    sprites[113] = flip_prop(sprites[112])
    sprites[114] = crop_scale_shadow(pf_std[h2:hp, 0:w2], int(round(40 * scale)), 0.56, int(24 * scale), int(12 * scale), scale)
    # Shaolin plaque warped from \ angle to / SE wall face (sloping up-right at dy/dx = -0.5) and tucked under eaves.
    plq_cell = pf_std[h2:hp, w2:wp]
    ys_p, xs_p = np.where(plq_cell[:, :, 3] > 20)
    plq_crop = plq_cell[ys_p.min() : ys_p.max() + 1, xs_p.min() : xs_p.max() + 1].astype(np.float32)
    ph_s, pw_s = plq_crop.shape[:2]
    # Un-shear source \ (+0.48 slope) and re-shear to / (-0.50 slope) so characters stay upright & readable!
    out_w = int(round(96 * scale))
    out_h = int(round(92 * scale))
    yy_q, xx_q = np.mgrid[0:out_h, 0:out_w].astype(np.float32)
    nx = (xx_q + 0.5) / float(out_w)  # 0..1 left to right
    # Target / parallelogram: at nx=0 bottom-left, at nx=1 top-right shifted up by out_w * 0.48
    bar_h = float(out_h) - float(out_w) * 0.48
    y_top_dst = (1.0 - nx) * (float(out_w) * 0.48)
    ny = (yy_q + 0.5 - y_top_dst) / max(1.0, bar_h)
    # In source \ parallelogram: top edge goes down from 0 at nx=0 to ~0.46*ph_s at nx=1
    src_y_top = nx * (0.455 * ph_s)
    src_bar_h = ph_s * 0.545
    su = nx
    sv = (src_y_top + ny * src_bar_h) / float(ph_s)
    in_q = (ny >= 0.0) & (ny <= 1.0) & (sv >= 0.0) & (sv <= 1.0)
    plq_out = np.zeros((out_h, out_w, 4), dtype=np.uint8)
    if np.any(in_q):
        samp = sample_bilinear_clamp(plq_crop, su[in_q], sv[in_q], wrap_u=False)
        plq_out[in_q] = np.clip(np.round(samp), 0, 255).astype(np.uint8)
    plq_im_out = Image.fromarray(plq_out, "RGBA")
    # Attached to wall cell (37,41) [tile 2186] so it draws after both (37,40) and (37,41),
    # while anchoring up-right across the center of (37,40) cleanly below the curved eaves.
    sprites[115] = (plq_im_out, (out_w // 2 - 40 * scale, out_h + 33 * scale))

    # 400..409: Paper 2.5D extruded sect wall faces, wood fence face, & top caps
    sprites[400] = make_paper_wall_face(walls_rgb[46:504, 100:400], 128, 200, bottom_ao=0.12)
    sprites[401] = make_paper_wall_cap(walls_rgb[46:124, 100:400], size=64, bevel_strength=0.10)
    sprites[402] = make_paper_wall_face(walls_rgb[40:504, 578:940], 128, 200, bottom_ao=0.12)
    sprites[403] = make_paper_wall_cap(walls_rgb[40:124, 578:940], size=64, bevel_strength=0.10)
    sprites[404] = make_paper_wall_face(walls_rgb[554:1014, 100:400], 128, 200, bottom_ao=0.12)
    sprites[405] = make_paper_wall_cap(walls_rgb[554:626, 100:400], size=64, bevel_strength=0.10)
    sprites[406] = make_paper_wall_face(walls_rgb[522:1014, 594:916], 128, 200, bottom_ao=0.12)
    sprites[407] = make_paper_wall_cap(walls_rgb[524:544, 594:916], size=64, tint_rgb=(108.0, 74.0, 52.0))
    sprites[408] = make_paper_wall_face(
        pf_std[200:358, 42:468, :], 128, 96,
        backing_top=(62.0, 44.0, 29.0), backing_bot=(40.0, 28.0, 18.0), bottom_ao=0.14,
    )
    # Sample strictly inside the opaque horizontal wood top rail (no transparent magenta border rows).
    rail_band = pf_std[206:222, 90:420, :]
    opaque_rows = np.where(rail_band[:, :, 3].min(axis=1) > 240)[0]
    rail_rgb = rail_band[opaque_rows, :, :3] if len(opaque_rows) > 0 else pf_std[210:220, 90:420, :3]
    sprites[409] = make_paper_wall_cap(rail_rgb, size=64, tint_rgb=(112.0, 78.0, 48.0))
    # 410: Flat un-sheared Shaolin Temple plaque for Paper 2.5D wall-face attachment (no isometric skew).
    flat_w, flat_h = 192, 72
    yy_f, xx_f = np.mgrid[0:flat_h, 0:flat_w].astype(np.float32)
    su_f = (xx_f + 0.5) / float(flat_w)
    ny_f = (yy_f + 0.5) / float(flat_h)
    sv_f = (su_f * (0.455 * ph_s) + ny_f * (0.545 * ph_s)) / float(ph_s)
    flat_plq = sample_bilinear_clamp(plq_crop, su_f, sv_f, wrap_u=False)
    sprites[410] = (Image.fromarray(np.clip(np.round(flat_plq), 0, 255).astype(np.uint8), "RGBA"), (0, 0))

    write_kit_zip((ROOT / spec["output_zip"]).resolve(), sprites, scale, quality)


def build_snow_mountain_pack(spec: dict, scale: int, quality: int) -> None:
    src = {k: (ROOT / v).resolve() for k, v in spec["sources"].items()}
    for k, p in src.items():
        if not p.is_file():
            raise SystemExit(f"[kit-snow-mountain] Missing source '{k}': {p}")

    tile_w = LOGICAL_TILE_W * scale
    tile_h = LOGICAL_TILE_H * scale
    sprites: dict[int, tuple[Image.Image, tuple[int, int]]] = {}

    # 0..15: Sunlit alpine snow ground (4x4 periodic)
    for (tx, ty), item in make_seamless_ground_tiles(src["ground_snow"], tile_w, tile_h, 4, 1.0).items():
        sprites[tx + ty * 4] = item

    # 32..41: 3 snow evergreen trees (+ flips) and snow-capped granite boulders (3 sizes + flip)
    raw_st = np.asarray(Image.open(src["snow_trees_rocks_2x2"]).convert("RGB"))
    st_std = chroma_key_magenta(raw_st, lo=16.0, hi=82.0, foliage_mode="none")
    hs, ws = raw_st.shape[:2]
    h2, w2 = hs // 2, ws // 2
    sprites[32] = crop_scale_shadow(st_std[0:h2, 0:w2], int(round(268 * scale)), 0.94, int(44 * scale), int(22 * scale), scale)
    sprites[33] = flip_prop(sprites[32])
    sprites[34] = crop_scale_shadow(st_std[0:h2, w2:ws], int(round(252 * scale)), 0.94, int(44 * scale), int(22 * scale), scale)
    sprites[35] = flip_prop(sprites[34])
    sprites[36] = crop_scale_shadow(st_std[h2:hs, 0:w2], int(round(244 * scale)), 0.94, int(48 * scale), int(24 * scale), scale)
    sprites[37] = flip_prop(sprites[36])
    boulder_cell = st_std[h2:hs, w2:ws]
    sprites[38] = crop_scale_shadow(boulder_cell, int(round(72 * scale)), 0.80, int(32 * scale), int(16 * scale), scale)
    sprites[39] = flip_prop(sprites[38])
    sprites[40] = crop_scale_shadow(boulder_cell, int(round(50 * scale)), 0.80, int(24 * scale), int(12 * scale), scale)
    sprites[41] = crop_scale_shadow(boulder_cell, int(round(34 * scale)), 0.80, int(18 * scale), int(9 * scale), scale)

    write_kit_zip((ROOT / spec["output_zip"]).resolve(), sprites, scale, quality)


def build_mountain_cave_pack(spec: dict, scale: int, quality: int) -> None:
    src = {k: (ROOT / v).resolve() for k, v in spec["sources"].items()}
    for k, p in src.items():
        if not p.is_file():
            raise SystemExit(f"[kit-mountain-cave] Missing source '{k}': {p}")

    tile_w = LOGICAL_TILE_W * scale
    tile_h = LOGICAL_TILE_H * scale
    sprites: dict[int, tuple[Image.Image, tuple[int, int]]] = {}

    # 0..15: Ancient basalt cavern flagstones (4x4 periodic)
    for (tx, ty), item in make_seamless_ground_tiles(src["ground_cave_floor"], tile_w, tile_h, 4, 1.0).items():
        sprites[tx + ty * 4] = item

    # 16..31: Solid obsidian interior cavern rock cap (4x4 periodic), 32..47: 4-bit autotiled basalt cliff walls
    atlas_rgb = np.asarray(Image.open(src["cave_cliff_atlas"]).convert("RGB"))
    cap_tiles, cliff_tiles = build_cave_cliff_tiles(atlas_rgb, tile_w, tile_h, 88 * scale)
    for (tx, ty), item in cap_tiles.items():
        sprites[16 + tx + ty * 4] = item
    for bm, item in cliff_tiles.items():
        sprites[32 + bm] = item

    # 48..49: Paper 2.5D extruded basalt cliff face & obsidian rock cap
    ah = atlas_rgb.shape[0]
    cave_cliff_src = make_seamless_wrap(atlas_rgb[8 : ah // 2 - 12, :, :].astype(np.float32))
    cave_cap_src = make_seamless_wrap(atlas_rgb[ah // 2 + 16 : ah - 8, :, :].astype(np.float32)) * 0.72
    sprites[48] = make_paper_wall_face(cave_cliff_src[:, 128:448], 128, 208, bottom_ao=0.30)
    sprites[49] = make_paper_wall_cap(cave_cap_src[:, 128:616], size=128, bevel_strength=0.08)

    write_kit_zip((ROOT / spec["output_zip"]).resolve(), sprites, scale, quality)


def make_riverside_water_frames(tile_w: int, tile_h: int, tx: int, ty: int, mask: int) -> list[Image.Image]:
    """Make six synchronized glint overlays whose alpha tapers to zero at dry edges."""
    yy, xx = np.mgrid[0:tile_h * 2, 0:tile_w * 2].astype(np.float32)
    dx = (xx + 0.5 - tile_w) / tile_w
    dy = (yy + 0.5 - tile_h) / tile_h
    fx = 0.5 * (dx + dy) + 0.5
    fy = 0.5 * (dy - dx) + 0.5
    x, y = np.clip(fx, 0.0, 1.0), np.clip(fy, 0.0, 1.0)
    nw, ne, se, sw = (float(bool(mask & (1 << i))) for i in range(4))
    corner_depth = (nw * (1 - x) + ne * x) * (1 - y) + (sw * (1 - x) + se * x) * y
    interior = 16.0 * x * (1 - x) * y * (1 - y)
    depth = np.clip(1.45 * corner_depth + 0.42 * interior, 0.0, 1.0)
    depth *= depth * (3.0 - 2.0 * depth)
    inside = np.abs(dx) + np.abs(dy) <= 1.0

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
        frames.append(Image.fromarray(rgba.copy(), "RGBA"))
    return frames


def build_riverside_pack(spec: dict, scale: int, quality: int) -> None:
    src = {key: (ROOT / path).resolve() for key, path in spec["sources"].items()}
    for key, path in src.items():
        if not path.is_file():
            raise SystemExit(f"[kit-riverside] Missing source '{key}': {path}")

    tile_w = LOGICAL_TILE_W * scale
    tile_h = LOGICAL_TILE_H * scale
    sprites = {}
    river = make_seamless_ground_tiles(src["water"], tile_w, tile_h)
    stones = make_seamless_ground_tiles(src["ford_stone"], tile_w, tile_h, brightness=1.16)
    ford = {}
    for (tx, ty), (surface, anchor) in river.items():
        periodic = tx + ty * 4
        sprites[periodic] = surface, anchor
        ford[tx, ty] = Image.blend(stones[(tx, ty)][0], surface, 0.44), anchor
        sprites[16 + periodic] = ford[tx, ty]

    # Match the existing ground materials across tile boundaries.
    grass = make_seamless_ground_tiles(src["bank_grass"], tile_w, tile_h)
    dirt = make_seamless_ground_tiles(
        src["bank_earth"], tile_w, tile_h, brightness=0.96, contrast=1.06,
    )
    wood = make_seamless_ground_tiles(src["bridge_wood"], tile_w, tile_h)
    materials = {"G": grass, "D": dirt, "W": river, "F": ford, "B": wood}
    rgb_tiles = {
        kind: {phase: np.asarray(image, dtype=np.float32)[..., :3] for phase, (image, _) in tiles.items()}
        for kind, tiles in materials.items()
    }
    layout_path = ROOT / spec["layout"]
    rows = layout_path.read_text(encoding="utf-8").strip().removeprefix('R"(').removesuffix(')"').splitlines()
    grid = 64
    if len(rows) != grid or any(len(row) != grid or set(row) - set("GDWFBR") for row in rows):
        raise SystemExit(f"[kit-riverside] Invalid {grid}x{grid} material grid in {layout_path}")
    if len(set(rows[:5])) != 1 or len(set(rows[-5:])) != 1:
        raise SystemExit(f"[kit-riverside] The outer five rows at each river end must match in {layout_path}")
    layout = np.pad(np.array([list(row.replace("R", "B")) for row in rows]), 1, mode="edge")

    py, px = np.mgrid[0:tile_h * 2, 0:tile_w * 2].astype(np.float32)
    dx = (px + 0.5 - tile_w) / tile_w
    dy = (py + 0.5 - tile_h) / tile_h
    fx = 0.5 * (dx + dy)
    fy = 0.5 * (dy - dx)
    tau = 2.0 * np.pi

    def smoothstep(t):
        t = np.clip(t, 0.0, 1.0)
        return t * t * (3.0 - 2.0 * t)

    def make_ground_sprite(rgb, phase):
        tile = Image.fromarray(np.clip(np.round(rgb), 0, 255).astype(np.uint8), "RGB")
        tile.putalpha(river[phase][0].getchannel("A"))
        return tile, (tile_w, tile_h)

    water_tiles = set()
    for y in range(grid):
        for x in range(grid):
            neighbors = layout[y:y + 3, x:x + 3]
            phase = (x % 4, y % 4)
            if neighbors[1, 1] == "W":
                wet = neighbors == "W"
                corners = (wet[:2, :2], wet[:2, 1:], wet[1:, 1:], wet[1:, :2])
                mask = sum(1 << i for i, corner in enumerate(corners) if corner.all())
                water_tiles.add((mask, *phase))
            u = tau * (x % 4 + fx) / 4
            v = tau * (y % 4 + fy) / 4
            if neighbors[1, 1] == "B":
                dry = ("D", "G")
                if not any(bank in dry for bank in (neighbors[1, 0], neighbors[1, 2], neighbors[0, 1], neighbors[2, 1])):
                    continue
                rgb = rgb_tiles["B"][phase].copy()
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
                    rgb = rgb * (1.0 - dust[..., None]) + rgb_tiles[bank][phase] * dust[..., None]
                sprites[32 + x + y * grid] = make_ground_sprite(rgb, phase)
                continue

            nearby_materials = np.unique(neighbors)
            if len(nearby_materials) == 1:
                continue

            # World-space warping and interpolation give both sides of every shore seam the same weights.
            sx = fx + 0.16 * np.sin(v + 0.3) + 0.06 * np.sin(2.0 * u + 3.0 * v)
            sy = fy + 0.14 * np.sin(u - 0.5) + 0.05 * np.cos(3.0 * u - 2.0 * v)
            ix = np.clip(np.floor(sx).astype(np.int32), -1, 0)
            iy = np.clip(np.floor(sy).astype(np.int32), -1, 0)
            wx = smoothstep(sx - ix)
            wy = smoothstep(sy - iy)
            weights = {kind: np.zeros_like(fx) for kind in nearby_materials}
            for ox, oy, sample_weight in (
                (0, 0, (1 - wx) * (1 - wy)), (1, 0, wx * (1 - wy)),
                (0, 1, (1 - wx) * wy), (1, 1, wx * wy),
            ):
                sampled = neighbors[iy + oy + 1, ix + ox + 1]
                for kind in nearby_materials:
                    weights[kind] += sample_weight * (sampled == kind)

            # The deck casts a contact shadow in the water.
            board = np.minimum(weights.pop("B", 0.0), 0.98)
            for kind in weights:
                weights[kind] /= 1.0 - board

            rgb = sum(rgb_tiles[kind][phase] * weight[..., None] for kind, weight in weights.items())
            water_weight = weights.get("W", 0.0)
            shallow = 4.0 * water_weight * (weights.get("D", 0) + 0.65 * weights.get("F", 0))
            rgb += np.expand_dims(shallow, axis=-1) * np.array([5, 15, 15], dtype=np.float32)
            rgb *= np.expand_dims(1.0 - 0.36 * smoothstep(board) * water_weight, axis=-1)
            sprites[32 + x + y * grid] = make_ground_sprite(rgb, phase)

    for mask, tx, ty in sorted(water_tiles):
        sprites[4160 + mask * 16 + tx + ty * 4] = (
            make_riverside_water_frames(tile_w, tile_h, tx, ty, mask), (tile_w, tile_h)
        )

    # Paper projects the open timber face down the bridge axis. Each section has a centered post.
    rail_raw = np.asarray(Image.open(src["bridge_rail"]).convert("RGB"))
    rail = Image.fromarray(chroma_key_magenta(rail_raw, lo=18.0, hi=85.0, foliage_mode="none"), "RGBA")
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
        sprites[32 + grid * grid + mask] = face, (tile_w, rail_height)

    raw_props = np.asarray(Image.open(src["shore_props"]).convert("RGB"))
    ph, pw = (dimension // 2 for dimension in raw_props.shape[:2])
    for idx, (height, anchor_y, shadow_x, shadow_y) in enumerate((
        (49, 0.91, 14, 8), (31, 0.77, 19, 9), (43, 0.89, 15, 8), (37, 0.85, 19, 9),
    )):
        x, y = idx % 2 * pw, idx // 2 * ph
        cell = chroma_key_magenta(raw_props[y:y + ph, x:x + pw], lo=12.0, hi=70.0,
                                  foliage_mode="green" if idx in (0, 3) else "none")
        sprites[4144 + idx] = crop_scale_shadow(cell, height * scale, anchor_y, shadow_x * scale, shadow_y * scale, scale)

    write_kit_zip((ROOT / spec["output_zip"]).resolve(), sprites, scale, quality)


def build_chess_hubs_pack(spec: dict, scale: int, quality: int) -> None:
    """Pack bespoke thematic camp stations & regional landmarks into kit-chess-hubs.zip."""
    src = {k: (ROOT / v).resolve() for k, v in spec["sources"].items()}
    for k, p in src.items():
        if not p.is_file():
            raise SystemExit(f"[kit-chess-hubs] Missing source '{k}': {p}")

    sprites: dict[int, tuple[Image.Image, tuple[int, int]]] = {}

    def despill_warm_edges(rgba: np.ndarray) -> np.ndarray:
        out = rgba.astype(np.float32)
        alpha = out[:, :, 3]
        edge = (alpha > 0) & (alpha < 252)
        if np.any(edge):
            r, g, b = out[edge, 0], out[edge, 1], out[edge, 2]
            # Suppress residual magenta spill (excess B on warm stone/wood/flame edges).
            out[edge, 2] = np.minimum(b, np.maximum(g, r * 0.55))
        return np.clip(np.round(out), 0, 255).astype(np.uint8)

    raw_st = np.asarray(Image.open(src["hub_stations_2x2"]).convert("RGB"))
    sh, sw = raw_st.shape[:2]
    sh2, sw2 = sh // 2, sw // 2
    station_specs = (
        # (sprite_id, row, col, target_height_logical, anchor_y_frac, shadow_rx, shadow_ry)
        (0, 0, 0, 82, 0.84, 24, 12),  # kNeigongStele: carved martial inscription stele + censer
        (1, 0, 1, 74, 0.80, 34, 17),  # kForgeAnvil: stone hearth forge + anvil + sword rack
        (2, 1, 0, 82, 0.82, 32, 16),  # kDivineStall: rosewood treasure table + lantern post
        (3, 1, 1, 92, 0.84, 32, 16),  # kMilestoneDrumStand: grand war drum + twin banners
    )
    for sid, r, c, h_log, anchor_y, srx, sry in station_specs:
        quad = raw_st[r * sh2:(r + 1) * sh2, c * sw2:(c + 1) * sw2]
        rgba = despill_warm_edges(chroma_key_magenta(quad, lo=10.0, hi=68.0, foliage_mode="none"))
        sprites[sid] = crop_scale_shadow(rgba, int(round(h_log * scale)), anchor_y, int(srx * scale), int(sry * scale), scale)

    raw_lm = np.asarray(Image.open(src["hub_landmarks_2x2"]).convert("RGB"))
    lh, lw = raw_lm.shape[:2]
    lh2, lw2 = lh // 2, lw // 2
    landmark_specs = (
        (4, 0, 0, 76, 0.72, 38, 17),  # kRiversideBoat: Jiangnan canopy ferry boat
        (5, 0, 1, 102, 0.84, 32, 16), # kSectGongStand: vermilion bronze tournament gong archway
        (6, 1, 0, 64, 0.78, 26, 13),  # kSnowCampfire: alpine snow campfire & kettle
        (7, 1, 1, 86, 0.82, 28, 14),  # kSanctumAltar: obsidian dragon-ring fire altar
    )
    for sid, r, c, h_log, anchor_y, srx, sry in landmark_specs:
        quad = raw_lm[r * lh2:(r + 1) * lh2, c * lw2:(c + 1) * lw2]
        rgba = despill_warm_edges(chroma_key_magenta(quad, lo=10.0, hi=68.0, foliage_mode="none"))
        sprites[sid] = crop_scale_shadow(rgba, int(round(h_log * scale)), anchor_y, int(srx * scale), int(sry * scale), scale)

    # Transparent masters, in reading order. The pale peach leans well to the right of its roots.
    for first, sheet, specs in (
        (8, "peach_valley", ((196, .93, 30), (171, .94, 19), (139, .89, 38), (66, .91, 15))),
        (12, "star_terrace", ((145, .86, 45), (114, .93, 18), (193, .95, 28), (73, .91, 17))),
    ):
        pixels = np.asarray(Image.open(src[sheet]).convert("RGBA"))
        for i, (height, anchor, radius) in enumerate(specs):
            row, col = divmod(i, 2)
            half_h, half_w = pixels.shape[0] // 2, pixels.shape[1] // 2
            cell = pixels[row*half_h:(row+1)*half_h, col*half_w:(col+1)*half_w].copy()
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
            sprites[first + i] = crop_scale_shadow(cell, height * scale, anchor, radius * scale,
                                                   radius * scale // 2, scale, .22 if first + i == 9 else .5)
            if first + i == 15:
                sprites[136] = crop_scale_shadow(cell, 42 * scale, .92, 9 * scale, 4 * scale, scale)

    # Put the luminous core in the lantern glass or crystal, never at the foot of the
    # pedestal. A low-alpha fringe travels with the sprite and obeys its depth ordering.
    for sid, rise, radius in ((11, 34, 28), (12, 83, 44), (13, 91, 40), (15, 34, 42), (136, 20, 36)):
        im, (ax, ay) = sprites[sid]
        pad = radius * scale
        plate = Image.new('RGBA', (im.width + 2 * pad, im.height + 2 * pad))
        plate.alpha_composite(im, (pad, pad))
        yy, xx = np.mgrid[-pad:pad, -pad:pad].astype(np.float32) / pad
        falloff = np.maximum(0, 1 - np.hypot(xx, yy))
        rgb = (82, 237, 255) if sid in (12, 13) else (255, 183, 69)
        glow = Image.new('RGBA', (2 * pad, 2 * pad), rgb)
        glow.putalpha(Image.fromarray((falloff**2 * 152).astype(np.uint8)))
        plate.alpha_composite(glow, (ax, ay - rise * scale))
        sprites[sid] = plate, (ax + pad, ay + pad)

    # Organic meandering riverbank transition strip (3 rows y=23..25 x 8 columns) seamlessly
    # joining kit-riverside water (y<=22) with kit-shared-nature grass (y>=26) via damp bank earth.
    tile_w = LOGICAL_TILE_W * scale
    tile_h = LOGICAL_TILE_H * scale
    river = make_seamless_ground_tiles(src["water"], tile_w, tile_h)
    grass = make_seamless_ground_tiles(src["bank_grass"], tile_w, tile_h)
    dirt = make_seamless_ground_tiles(
        src["bank_earth"], tile_w, tile_h, brightness=0.96, contrast=1.06,
    )
    for first, name in ((40, "peach_paving"), (56, "star_paving")):
        for (x, y), sprite in make_seamless_ground_tiles(src[name], tile_w, tile_h).items():
            sprites[first + x + 4*y] = sprite

    py, px = np.mgrid[0:tile_h * 2, 0:tile_w * 2].astype(np.float32)
    dx = (px + 0.5 - tile_w) / tile_w
    dy = (py + 0.5 - tile_h) / tile_h
    fx = 0.5 * (dx + dy)
    fy = 0.5 * (dy - dx)

    def smoothstep(t: np.ndarray) -> np.ndarray:
        t = np.clip(t, 0.0, 1.0)
        return t * t * (3.0 - 2.0 * t)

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
            micro = (
                0.05 * np.sin(4.0 * tau8 * wx + 2.4 * wy)
                + 0.03 * np.cos(5.0 * tau8 * wx - 3.1 * wy)
            )
            s = wy - shore + micro

            # Water -> wet shoreline earth with shallow turquoise translucency and damp mud rim.
            t_bank = smoothstep((s + 0.62) / 0.78)
            shallow = 4.0 * (1.0 - t_bank) * t_bank
            rgb_water_edge = rgb_w + shallow[..., None] * np.array([8.0, 22.0, 20.0], dtype=np.float32)
            wetness = smoothstep(1.0 - np.clip((s + 0.15) / 0.65, 0.0, 1.0))
            rgb_d_wet = rgb_d * (1.0 - 0.24 * wetness[..., None])
            rgb_wd = rgb_water_edge * (1.0 - t_bank[..., None]) + rgb_d_wet * t_bank[..., None]
            ripple = np.exp(-((s + 0.08) / 0.11) ** 2) * (0.55 + 0.45 * np.sin(5.0 * tau8 * wx + 1.2))
            rgb_wd = rgb_wd + ripple[..., None] * np.array([12.0, 18.0, 16.0], dtype=np.float32)

            # Damp/dry bank earth -> lush grass modulated by blade greenness for organic tufts.
            g_blade = np.clip((rgb_g[..., 1] - rgb_g[..., 0] * 0.75) / 80.0, 0.0, 1.0)
            t_grass = smoothstep((s + 0.18 * (g_blade - 0.5) - 0.18) / 0.74)
            rgb = rgb_wd * (1.0 - t_grass[..., None]) + rgb_g * t_grass[..., None]

            tile = Image.fromarray(np.clip(np.round(rgb), 0, 255).astype(np.uint8), "RGB")
            tile.putalpha(river[phase][0].getchannel("A"))
            sprites[16 + row * 8 + col] = (tile, (tile_w, tile_h))

    # One inlaid 8x8 star chart, registered to the same stone and mortar phases as its surround.
    inlay = np.asarray(Image.open(src["star_inlay"]).convert("RGBA"), dtype=np.float32)
    for y in range(8):
        for x in range(8):
            slab, pivot = sprites[56 + x % 4 + (y % 4) * 4]
            ink = sample_bilinear_wrap(inlay, (x + fx + .5) / 8, (y + fy + .5) / 8)
            plate = np.asarray(slab, dtype=np.float32).copy()
            plate[:, :, :3] += (ink[:, :, :3] - plate[:, :, :3]) * (ink[:, :, 3:] * (.60 / 255))
            sprites[72 + x + y * 8] = Image.fromarray(plate.round().astype(np.uint8)), pivot

    write_kit_zip((ROOT / spec["output_zip"]).resolve(), sprites, scale, quality)


def main() -> int:
    parser = argparse.ArgumentParser(description="Compile 2x HiDPI modular biome kit WebP Q80 archives.")
    parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
    parser.add_argument("--pack", default="all", help="Pack key to build, or 'all'")
    args = parser.parse_args()

    manifest = json.loads(args.manifest.resolve().read_text(encoding="utf-8"))
    scale = int(manifest.get("scale", 2))
    quality = int(manifest.get("webp_quality", 80))
    packs = manifest["packs"]
    targets = list(packs.keys()) if args.pack == "all" else [args.pack]

    builders = {
        "kit-palace-estate": build_palace_estate_pack,
        "kit-shared-nature": build_shared_nature_pack,
        "kit-mountain-sect": build_mountain_sect_pack,
        "kit-snow-mountain": build_snow_mountain_pack,
        "kit-mountain-cave": build_mountain_cave_pack,
        "kit-riverside": build_riverside_pack,
        "kit-chess-hubs": build_chess_hubs_pack,
    }
    for key in targets:
        if key not in packs or key not in builders:
            raise SystemExit(f"Unknown biome kit pack '{key}'. Available: {', '.join(builders)}")
        builders[key](packs[key], scale, quality)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
