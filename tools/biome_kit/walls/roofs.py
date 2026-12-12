"""Shared masonry projection for the palace, three pitched sect roofs and flat temple cornices."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from ..model import Sprite
from ..sampling import sample_bilinear_clamp
from .geometry import WallRaster, arm_boxes, connections


@dataclass(frozen=True)
class PalaceTrim:
    ridge: np.ndarray
    corner_post: np.ndarray
    eave: np.ndarray
    bay_parity: int


def build_ext_palace_wall_tile(
    wall_rgba: np.ndarray, tile_w: int, tile_h: int, wall_px_h: int, bitmask: int, bay_parity: int = 0
) -> Sprite:
    source = wall_rgba[:, :, :3].astype(np.float32)
    trim = PalaceTrim(source[114:148], source[276:626, 646:698], source[252:274], bay_parity)
    return build_masonry_wall(
        source[152:274], source[276:626], source[626:756], tile_w, tile_h, wall_px_h, bitmask, trim=trim
    )


def build_masonry_wall(
    roof_band: np.ndarray,
    body_band: np.ndarray,
    plinth_band: np.ndarray,
    tile_w: int,
    tile_h: int,
    wall_px_h: int,
    bitmask: int,
    *,
    ridge_rgb: tuple[float, float, float] | None = None,
    flat_cap_rgb: tuple[float, float, float] | None = None,
    trim: PalaceTrim | None = None,
) -> Sprite:
    north, east, south, west = connections(bitmask)
    if trim:
        plinth_t, wall_t, roof_t = 0.39, 0.33, 0.48
        z_plinth, z_eave = 0.21, 0.68
        plinth_top = np.array([196, 189, 177], dtype=np.float32)
        soffit = np.array([42, 34, 30], dtype=np.float32)
    else:
        plinth_t, wall_t, roof_t = (0.28, 0.24, 0.34) if flat_cap_rgb is None else (0.22, 0.22, 0.255)
        z_plinth, z_eave = 0.16, (0.80 if flat_cap_rgb is None else 0.94)
        plinth_top = np.clip(plinth_band[:12].mean(axis=(0, 1)) * 1.10, 0.0, 255.0)
        soffit = np.array([38, 32, 28], dtype=np.float32)

    raster = WallRaster(tile_w, tile_h, wall_px_h, (16 if trim else 18, 18, 12))
    plinth_boxes = arm_boxes(bitmask, plinth_t)
    roof_boxes = arm_boxes(bitmask, roof_t)
    raster.contact(
        plinth_boxes,
        offset=(0.12, 0.07) if trim else (0.11, 0.06),
        radius=0.28 if trim else 0.26,
        opacity=0.44 if trim else 0.42,
        color=(20, 17, 15),
        clip=True,
    )
    sw_shade = np.array([1.09, 1.05, 0.96], dtype=np.float32)
    se_shade = np.array([0.63, 0.66, 0.76], dtype=np.float32)

    def face(
        sw: bool,
        start: float,
        end: float,
        fixed: float,
        z0: float,
        z1: float,
        tex: np.ndarray,
        shade: np.ndarray,
        body: bool = False,
    ) -> None:
        p, z, depth, win = raster.side(sw, start, end, fixed, z0, z1)
        if not win.any():
            return
        along, zw = p[win], z[win]
        v = 1.0 - np.clip((zw - z0) / (z1 - z0), 0.0, 1.0)
        u = (along + float(trim.bay_parity)) * 0.25 if trim else along * 0.5
        col = sample_bilinear_clamp(tex, u, v) * shade
        if body:
            if trim and bitmask not in (5, 10):
                left, right = (west, east) if sw else (north, south)
                post = (
                    (np.abs(along - 0.5) < 0.09)
                    | ((not left) & (along - start < 0.14))
                    | ((not right) & (end - along < 0.14))
                )
                if post.any():
                    col_u = np.clip(((along[post] - start) % 0.14) / 0.14, 0.0, 1.0)
                    col[post] = sample_bilinear_clamp(trim.corner_post, col_u, v[post], wrap_u=False) * shade
            width, strength, base = (0.16, 0.36, 0.18) if trim else (0.14, 0.30, 0.16)
            eave = 1.0 - np.clip((zw - (z1 - width)) / width, 0.0, 1.0) * strength
            contact = 1.0 - np.clip((z0 + 0.06 - zw) / 0.06, 0.0, 1.0) * base
            col *= (eave * contact)[..., None]
        raster.paint(win, depth, col)

    for u0, u1, v0, v1 in plinth_boxes:
        face(True, u0, u1, v1, 0.0, z_plinth, plinth_band, sw_shade)
        face(False, v0, v1, u1, 0.0, z_plinth, plinth_band, se_shade)
        raster.top((u0, u1, v0, v1), z_plinth, plinth_top, bias=-0.002)
    for u0, u1, v0, v1 in arm_boxes(bitmask, wall_t):
        face(True, u0, u1, v1, z_plinth, z_eave, body_band, sw_shade, body=True)
        face(False, v0, v1, u1, z_plinth, z_eave, body_band, se_shade, body=True)

    if flat_cap_rgb is not None:
        top = np.array(flat_cap_rgb, dtype=np.float32)
        for u0, u1, v0, v1 in roof_boxes:
            face(True, u0, u1, v1, z_eave, 1.0, roof_band, sw_shade)
            face(False, v0, v1, u1, z_eave, 1.0, roof_band, se_shade)
            raster.top((u0, u1, v0, v1), 1.0, top, bias=0.02)
    else:
        for u0, u1, v0, v1 in roof_boxes:
            raster.top((u0, u1, v0, v1), z_eave - 0.015, soffit, bias=-0.005)
        _pitch(raster, bitmask, roof_t, z_eave, roof_band, ridge_rgb, trim)
        if trim:
            for u0, u1, v0, v1 in roof_boxes:
                face(
                    True,
                    u0,
                    u1,
                    v1,
                    z_eave - 0.04,
                    z_eave,
                    trim.eave,
                    np.array([0.96, 0.92, 0.84], dtype=np.float32),
                )
                face(
                    False,
                    v0,
                    v1,
                    u1,
                    z_eave - 0.04,
                    z_eave,
                    trim.eave,
                    np.array([0.74, 0.72, 0.68], dtype=np.float32),
                )
    return raster.sprite()


def _pitch(
    raster: WallRaster,
    bitmask: int,
    roof_t: float,
    z_eave: float,
    roof_band: np.ndarray,
    ridge_rgb: tuple[float, float, float] | None,
    trim: PalaceTrim | None,
) -> None:
    """Intersect the four roof planes with the connected ridge, then texture exposed slopes."""
    conn_n, conn_e, conn_s, conn_w = connections(bitmask)
    is_straight = bitmask in (5, 10)
    zbuf = raster.depth
    px, py = raster.px, raster.py
    tile_w, tile_h, wall_px_h = raster.tile_w, raster.tile_h, raster.height
    z_ridge = 1.0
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

    def raster_roof_slope(a_u: float, b_v: float, c_const: float, dir_axis: str, shade: np.ndarray) -> None:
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
        along = uw if dir_axis == "u" else vw
        s_along = (along + float(trim.bay_parity)) * 0.25 if trim else along * 0.5
        du_c, dv_c = np.abs(uw - 0.5), np.abs(vw - 0.5)
        if trim:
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
                col[is_ridge] = sample_bilinear_clamp(trim.ridge, r_u, r_v, wrap_u=True) * (shade * 1.12)
            if np.any(~is_ridge):
                col[~is_ridge] = (
                    sample_bilinear_clamp(
                        roof_band,
                        s_along[~is_ridge],
                        np.clip((t_slope[~is_ridge] - 0.14) / 0.86, 0.0, 1.0),
                        wrap_u=True,
                    )
                    * shade
                )
            at_drip = t_slope > 0.93
            if np.any(at_drip):
                col[at_drip] *= 0.80
        else:
            assert ridge_rgb is not None
            on_ridge = (t_slope < 0.14) | ((not is_straight) & (np.abs(du_c - dv_c) < 0.055) & (dw > 0.04))
            col = sample_bilinear_clamp(roof_band, s_along, np.clip((t_slope - 0.1) / 0.9, 0.0, 1.0)) * shade
            col[on_ridge] = np.array(ridge_rgb, dtype=np.float32) * shade
        raster.paint(win, depth, col)

    # Draw order breaks ties along the ridge; the palace has a raised, textured ridge.
    direction = slope if trim else -slope
    if trim:
        shades = ((1.08, 1.04, 0.95), (0.92, 0.90, 0.87), (0.83, 0.81, 0.79), (1.10, 1.06, 0.99))
    else:
        shades = ((1.14, 1.12, 1.08), (0.84, 0.85, 0.90), (1.18, 1.15, 1.10), (0.74, 0.77, 0.84))
    for (a, b, axis), shade in zip(
        ((0.0, direction, "u"), (0.0, -direction, "u"), (direction, 0.0, "v"), (-direction, 0.0, "v")),
        shades,
        strict=True,
    ):
        raster_roof_slope(a, b, z_ridge + (a + b) * 0.5, axis, np.array(shade, dtype=np.float32))
