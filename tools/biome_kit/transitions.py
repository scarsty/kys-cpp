"""Eight-neighbor soil transitions and alternate straight runs, matching the runtime base-3 corner codes."""

from __future__ import annotations

from pathlib import Path

import numpy as np
from PIL import Image

from .model import PackSpec, Sprite
from .sampling import diamond_coordinates, load_pixels, make_seamless_wrap, sample_bilinear_wrap
from .terrain import grade_ground_rgb


def _corner(a: int, b: int, diagonal: int) -> int:
    # Count neighbors of the opposite material. Complementing the mask swaps earth and grass.
    return max(0, a + b + diagonal - 1)


def _reachable_corner_codes() -> list[tuple[int, tuple[int, int, int, int]]]:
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
        q = (_corner(n, w, nw), _corner(n, e, ne), _corner(s, e, se), _corner(s, w, sw))
        code = q[0] + q[1] * 3 + q[2] * 9 + q[3] * 27
        if code > 0:
            seen[code] = q
    return sorted(seen.items())


def _tile_texture(path: Path, brightness: float, contrast: float) -> np.ndarray:
    """Wrap one tile of detail and match the mean tone of the full 4x4 ground."""
    full = grade_ground_rgb(load_pixels(path).astype(np.float32), brightness, contrast)
    h, w = full.shape[:2]
    cropped = make_seamless_wrap(full[: h // 4 + 32, : w // 4 + 32])
    offset = make_seamless_wrap(full).mean(axis=(0, 1)) - cropped.mean(axis=(0, 1))
    return np.clip(cropped + offset, 0.0, 255.0)


def soil_sprites(first: int, spec: PackSpec, earth: str, *, brightness: float) -> dict[int, Sprite]:
    """Build both overlay directions. Each reserves 80 corner codes and four straight alternates."""
    tile_w, tile_h = spec.tile_size
    w_img, h_img = tile_w * 2, tile_h * 2
    fx, fy, inside = diamond_coordinates(tile_w, tile_h)
    earth_rgb = sample_bilinear_wrap(_tile_texture(spec.source(earth), brightness, 1.06), fx, fy)
    grass_rgb = sample_bilinear_wrap(_tile_texture(spec.source("ground_grass"), 1.0, 1.0), fx, fy)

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

    g_blade = (grass_rgb[:, :, 1] - 0.5 * (grass_rgb[:, :, 0] + grass_rgb[:, :, 2])) + 0.45 * grass_rgb.mean(
        axis=2
    )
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
    bubble = (
        16.0
        * np.clip(fx, 0.0, 1.0)
        * np.clip(1.0 - fx, 0.0, 1.0)
        * np.clip(fy, 0.0, 1.0)
        * np.clip(1.0 - fy, 0.0, 1.0)
    )

    # Straight-edge codes: N=(1,1,0,0)=4, E=(0,1,1,0)=12, S=(0,0,1,1)=36, W=(1,0,0,1)=28
    straight_codes = {4: 0, 12: 1, 36: 2, 28: 3}

    def render_state(
        q: tuple[int, int, int, int], straight_dir: int | None, phase_sign: float, *, overlay_is_earth: bool
    ) -> Sprite:
        # Apply center bubble ONLY on isolated 1-tile blobs / narrow tips (sum(q) >= 6) so normal curves sweep smoothly without scalloping.
        q_sum = sum(q)
        bubble_w = 0.30 if q_sum >= 7 else (0.16 if q_sum == 6 else 0.0)
        c_nw, c_ne, c_se, c_sw = ((v + 1 if overlay_is_earth else 3 - v) * 0.25 for v in q)
        b_field = (
            (1.0 - fx) * (1.0 - fy) * c_nw
            + fx * (1.0 - fy) * c_ne
            + fx * fy * c_se
            + (1.0 - fx) * fy * c_sw
            + (-bubble_w if overlay_is_earth else bubble_w) * bubble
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
        return Image.fromarray(rgba), (tile_w, tile_h)

    sprites: dict[int, Sprite] = {}
    for code, q in _reachable_corner_codes():
        direction = straight_codes.get(code)
        for base, overlay in ((first, True), (first + 84, False)):
            sprites[base + code - 1] = render_state(q, direction, +1.0, overlay_is_earth=overlay)
            if direction is not None:
                sprites[base + 80 + direction] = render_state(q, direction, -1.0, overlay_is_earth=overlay)
    return sprites
