"""Sect compounds, mountain paths, the bamboo cottage and Su Xinghe’s Go camp."""

from __future__ import annotations

import numpy as np
from PIL import Image

from ..model import Animation, PackSpec, Sprite, SpriteMap
from ..props import (
    chroma_key_magenta,
    crop_scale_shadow,
    flip_prop,
    make_waving_banner_frames,
    sheet_cell,
    split_prop,
    visible_crop,
)
from ..sampling import load_pixels, sample_bilinear_clamp
from ..terrain import ground_sprites
from ..transitions import soil_sprites
from ..walls.paper import make_paper_wall_cap, make_paper_wall_face
from ..walls.railings import build_wood_fence_tile
from ..walls.roofs import build_masonry_wall
from ..walls.timber import build_bamboo_wall_tile


def build(spec: PackSpec) -> SpriteMap:
    sprites = ground_sprites(0, spec, "ground_loam", brightness=1.22, contrast=1.06)
    sprites.update(soil_sprites(120, spec, "ground_loam", brightness=1.22))
    for first, name in (
        (288, "ground_wood_plank"),
        (304, "ground_bluestone"),
        (320, "ground_temple_stone"),
        (336, "ground_granite_ridge"),
    ):
        sprites.update(ground_sprites(first, spec, name))
    _cottage(spec, sprites)
    _go_camp(spec, sprites)
    _architecture(spec, sprites)
    return {**sprites, **_landmarks(spec)}


def _cottage(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    tile_w, tile_h = spec.tile_size
    # 352..371: 3D 4-bit autotiled bamboo cottage walls + octagonal window bays + bamboo double doors (SubMap 53)
    bamboo_rgba = chroma_key_magenta(load_pixels(spec.source("elev_bamboo_wall")), lo=28.0, hi=110.0)
    for bm in range(16):
        sprites[352 + bm] = build_bamboo_wall_tile(
            bamboo_rgba, tile_w, tile_h, 92 * scale, bm, variant="plain"
        )
    sprites[368] = build_bamboo_wall_tile(bamboo_rgba, tile_w, tile_h, 92 * scale, 10, variant="window")
    sprites[369] = build_bamboo_wall_tile(bamboo_rgba, tile_w, tile_h, 92 * scale, 5, variant="window")
    sprites[370] = build_bamboo_wall_tile(bamboo_rgba, tile_w, tile_h, 92 * scale, 10, variant="door")
    sprites[371] = build_bamboo_wall_tile(bamboo_rgba, tile_w, tile_h, 92 * scale, 5, variant="door")

    # 372..381: SubMap 53 bamboo cottage furniture & Su Xinghe Go hermitage sprites
    raw_cot = load_pixels(spec.source("props_cottage_2x2"))
    cot_std = chroma_key_magenta(raw_cot, lo=18.0, hi=88.0, foliage_mode="none")
    cot_bed = crop_scale_shadow(sheet_cell(cot_std, 0), 92 * scale, 0.72, 44 * scale, 22 * scale, scale)
    # Anchor uncut 2x2 cottage bed at frontmost footprint cell (x0+1, y0+1): shift anchor_y by +tile_h.
    sprites[372] = (cot_bed[0], (cot_bed[1][0], cot_bed[1][1] + tile_h))
    cot_stove = crop_scale_shadow(sheet_cell(cot_std, 1), 76 * scale, 0.78, 36 * scale, 18 * scale, scale)
    sprites[373], sprites[374] = split_prop(cot_stove, tile_w, tile_h, axis="x")
    sprites[375] = crop_scale_shadow(sheet_cell(cot_std, 2), 58 * scale, 0.80, 22 * scale, 11 * scale, scale)
    cab_closed_src = sheet_cell(cot_std, 3)
    sprites[376] = crop_scale_shadow(cab_closed_src, 68 * scale, 0.82, 22 * scale, 11 * scale, scale)

    sprites[377] = crop_scale_shadow(
        _open_cabinet(cab_closed_src), 68 * scale, 0.82, 22 * scale, 11 * scale, scale
    )


def _open_cabinet(cab_closed_src: np.ndarray) -> np.ndarray:
    # Synthesize a true open-door cabinet facing the exact same SW orientation as 376:
    # reveal the shadowed interior shelving cavity and swing both slatted wooden doors outward along the front jambs.
    cab_open_src = cab_closed_src.copy()
    ys_c, xs_c = np.where(cab_closed_src[:, :, 3] > 20)
    cy0, cy1 = int(ys_c.min()), int(ys_c.max())
    cx0, cx1 = int(xs_c.min()), int(xs_c.max())
    cw_c, ch_c = cx1 - cx0 + 1, cy1 - cy0 + 1
    # Front SW door bay spans normalized u in [0.09..0.64], sloped parallel to the cabinet top/bottom rails (+0.18*ch_c).
    yy_c, xx_c = np.mgrid[0 : cab_open_src.shape[0], 0 : cab_open_src.shape[1]].astype(np.float32)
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
            src_x = np.clip(
                np.round(cx0 + (0.14 + src_u * 0.22) * cw_c).astype(int), 0, cab_open_src.shape[1] - 1
            )
            src_top = cy0 + 0.21 * ch_c + (0.09 + (0.05 + src_u * 0.22)) * (0.19 * ch_c)
            src_y = np.clip(
                np.round(src_top + nv[ys_l, xs_l] * (0.46 * ch_c)).astype(int), 0, cab_open_src.shape[0] - 1
            )
            valid_l = cab_closed_src[src_y, src_x, 3] > 80
            ys_l, xs_l, src_y, src_x = ys_l[valid_l], xs_l[valid_l], src_y[valid_l], src_x[valid_l]
            cab_f[ys_l, xs_l, :3] = np.clip(
                cab_closed_src[src_y, src_x, :3].astype(np.float32) * shade_mul, 0.0, 255.0
            )
            cab_f[ys_l, xs_l, 3] = 255.0
    cab_open_u8 = np.clip(np.round(cab_f), 0, 255).astype(np.uint8)
    return cab_open_u8


def _go_camp(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    raw_su = load_pixels(spec.source("props_suxinghe_go_2x2"))
    su_std = chroma_key_magenta(raw_su, lo=18.0, hi=88.0, foliage_mode="none")
    su_grn = chroma_key_magenta(raw_su, lo=10.0, hi=55.0, foliage_mode="green")
    go_tbl = crop_scale_shadow(sheet_cell(su_std, 0), 74 * scale, 0.70, 36 * scale, 18 * scale, scale)
    # The table tile is 72 logical pixels left of Su Xinghe. Put its rim under
    # his fingertips, clear of the robe over his knees and the front stool.
    sprites[378] = (go_tbl[0], (go_tbl[1][0] - 4 * scale, go_tbl[1][1] + 8 * scale))
    sprites[379] = crop_scale_shadow(sheet_cell(su_std, 1), 36 * scale, 0.80, 14 * scale, 7 * scale, scale)

    sprites[380] = _su_xinghe(sheet_cell(su_std, 2), scale)
    sprites[381] = crop_scale_shadow(sheet_cell(su_grn, 3), 46 * scale, 0.90, 10 * scale, 5 * scale, scale)


def _su_xinghe(cell: np.ndarray, scale: int) -> Sprite:
    # Boost Su Xinghe's value contrast, saturation, and silhouette crispness so he reads cleanly against
    # the biome ground alongside the main character, and keep him centered on his own tile (hx, hy)
    # so the player standing on adjacent (hx+1, hy) never overlaps him.
    su_cell = cell.astype(np.float32)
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
    su_img, su_anchor = crop_scale_shadow(su_u8, 104 * scale, 0.86, 22 * scale, 11 * scale, scale)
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
    return (Image.fromarray(su_arr), (su_anchor[0] + 4 * scale, su_anchor[1] + 4 * scale))


def _landmarks(spec: PackSpec) -> SpriteMap:
    sprites: dict[int, Sprite | Animation] = {}
    scale = spec.scale
    # 384..389: Arena landmark props (Shaolin bronze cauldron, golden autumn ginkgo, PvP war banner, martial training dummy)
    raw_lm = load_pixels(spec.source("props_landmarks_2x2"))
    lm_std = chroma_key_magenta(raw_lm, lo=18.0, hi=88.0, foliage_mode="none")
    sprites[384] = crop_scale_shadow(sheet_cell(lm_std, 0), 88 * scale, 0.84, 28 * scale, 14 * scale, scale)
    # Tight chroma key + magenta-blue despill for golden ginkgo foliage so outer leaf tips never carry pink fringe.
    ginkgo_cell = chroma_key_magenta(sheet_cell(raw_lm, 1), lo=8.0, hi=54.0, foliage_mode="none").astype(
        np.float32
    )
    a_g = ginkgo_cell[:, :, 3]
    # Suppress residual magenta spill (excess B over G/R on golden-yellow leaves) on translucent/edge pixels.
    edge_g = (a_g > 0) & (a_g < 252)
    if np.any(edge_g):
        r_e, g_e, b_e = ginkgo_cell[edge_g, 0], ginkgo_cell[edge_g, 1], ginkgo_cell[edge_g, 2]
        ginkgo_cell[edge_g, 2] = np.minimum(b_e, g_e * 0.42)
        ginkgo_cell[edge_g, 0] = np.where(r_e > g_e + 45.0, g_e + 35.0, r_e)
    ginkgo_cell = np.clip(np.round(ginkgo_cell), 0, 255).astype(np.uint8)
    ginkgo = crop_scale_shadow(ginkgo_cell, 244 * scale, 0.92, 48 * scale, 24 * scale, scale)
    sprites[385] = ginkgo
    sprites[386] = flip_prop(ginkgo)
    banner_base = crop_scale_shadow(sheet_cell(lm_std, 2), 132 * scale, 0.92, 18 * scale, 9 * scale, scale)
    banner_frames, banner_anchor = make_waving_banner_frames(banner_base, scale, frame_count=6)
    sprites[387] = (banner_frames, banner_anchor)
    bw_f = banner_frames[0].width
    sprites[388] = (
        [f.transpose(Image.Transpose.FLIP_LEFT_RIGHT) for f in banner_frames],
        (bw_f - banner_anchor[0], banner_anchor[1]),
    )
    sprites[389] = crop_scale_shadow(sheet_cell(lm_std, 3), 92 * scale, 0.88, 20 * scale, 10 * scale, scale)

    return sprites


def _architecture(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    tile_w, tile_h = spec.tile_size
    # 4 sect walls from 2x2 elevation atlas (1024x1024)
    walls_rgb = load_pixels(spec.source("sect_walls_2x2")).astype(np.float32)
    # 32..47: Whitewash green-tile wall (TL: 0..512, 0..512)
    for bm in range(16):
        sprites[32 + bm] = build_masonry_wall(
            walls_rgb[46:124, 8:504],
            walls_rgb[132:418, 8:504],
            walls_rgb[424:504, 8:504],
            tile_w,
            tile_h,
            96 * scale,
            bm,
            ridge_rgb=(96.0, 134.0, 108.0),
        )
    # 48..63: Vermilion Shaolin temple wall (TR: 0..512, 512..1024)
    for bm in range(16):
        sprites[48 + bm] = build_masonry_wall(
            walls_rgb[40:124, 520:1016],
            walls_rgb[132:418, 520:1016],
            walls_rgb[424:504, 520:1016],
            tile_w,
            tile_h,
            104 * scale,
            bm,
            ridge_rgb=(112.0, 114.0, 118.0),
        )
    # 64..79: Terracotta grilled sect wall (BL: 512..1024, 0..512)
    for bm in range(16):
        sprites[64 + bm] = build_masonry_wall(
            walls_rgb[554:626, 8:504],
            walls_rgb[632:928, 8:504],
            walls_rgb[934:1014, 8:504],
            tile_w,
            tile_h,
            100 * scale,
            bm,
            ridge_rgb=(110.0, 112.0, 116.0),
        )
    # 80..95: Ashlar limestone temple hall wall matching InteriorWall height (96px) & mahogany cornice flush at every joint
    for bm in range(16):
        sprites[80 + bm] = build_masonry_wall(
            walls_rgb[522:610, 520:1016],
            walls_rgb[616:928, 520:1016],
            walls_rgb[934:1014, 520:1016],
            tile_w,
            tile_h,
            96 * scale,
            bm,
            flat_cap_rgb=(108.0, 74.0, 52.0),
        )

    # 96..115: Rustic wooden rail fence + broadleaf elm/oak tree + meditation cushion + Shaolin plaque
    raw_pf = load_pixels(spec.source("sect_props_fence_2x2"))
    pf_std = chroma_key_magenta(raw_pf, lo=18.0, hi=85.0, foliage_mode="none")
    pf_grn = chroma_key_magenta(raw_pf, lo=10.0, hi=55.0, foliage_mode="green")
    for bm in range(16):
        sprites[96 + bm] = build_wood_fence_tile(sheet_cell(pf_std, 0), tile_w, tile_h, 52 * scale, bm)
    sprites[112] = crop_scale_shadow(sheet_cell(pf_grn, 1), 252 * scale, 0.94, 48 * scale, 24 * scale, scale)
    sprites[113] = flip_prop(sprites[112])
    sprites[114] = crop_scale_shadow(sheet_cell(pf_std, 2), 40 * scale, 0.56, 24 * scale, 12 * scale, scale)
    sprites[115], sprites[410] = _shaolin_plaque(sheet_cell(pf_std, 3), scale)
    _paper_walls(walls_rgb, pf_std, sprites)


def _paper_walls(walls_rgb: np.ndarray, pf_std: np.ndarray, sprites: dict[int, Sprite]) -> None:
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
        pf_std[200:358, 42:468, :],
        128,
        96,
        backing_top=(62.0, 44.0, 29.0),
        backing_bot=(40.0, 28.0, 18.0),
        bottom_ao=0.14,
    )
    # Sample strictly inside the opaque horizontal wood top rail (no transparent magenta border rows).
    rail_band = pf_std[206:222, 90:420, :]
    opaque_rows = np.where(rail_band[:, :, 3].min(axis=1) > 240)[0]
    rail_rgb = rail_band[opaque_rows, :, :3] if len(opaque_rows) > 0 else pf_std[210:220, 90:420, :3]
    sprites[409] = make_paper_wall_cap(rail_rgb, size=64, tint_rgb=(112.0, 78.0, 48.0))


def _shaolin_plaque(cell: np.ndarray, scale: int) -> tuple[Sprite, Sprite]:
    # Shaolin plaque warped from \ angle to / SE wall face (sloping up-right at dy/dx = -0.5) and tucked under eaves.
    plq_crop = visible_crop(cell).astype(np.float32)
    ph_s = plq_crop.shape[0]
    # Un-shear source \ (+0.48 slope) and re-shear to / (-0.50 slope) so characters stay upright & readable!
    out_w = 96 * scale
    out_h = 92 * scale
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
    plq_im_out = Image.fromarray(plq_out)
    # Attached to wall cell (37,41) [tile 2186] so it draws after both (37,40) and (37,41),
    # while anchoring up-right across the center of (37,40) cleanly below the curved eaves.
    classic = (plq_im_out, (out_w // 2 - 40 * scale, out_h + 33 * scale))

    # 410: Flat un-sheared Shaolin Temple plaque for Paper 2.5D wall-face attachment (no isometric skew).
    flat_w, flat_h = 192, 72
    yy_f, xx_f = np.mgrid[0:flat_h, 0:flat_w].astype(np.float32)
    su_f = (xx_f + 0.5) / float(flat_w)
    ny_f = (yy_f + 0.5) / float(flat_h)
    sv_f = (su_f * (0.455 * ph_s) + ny_f * (0.545 * ph_s)) / float(ph_s)
    flat_plq = sample_bilinear_clamp(plq_crop, su_f, sv_f, wrap_u=False)
    paper = (Image.fromarray(np.clip(np.round(flat_plq), 0, 255).astype(np.uint8)), (0, 0))
    return classic, paper
