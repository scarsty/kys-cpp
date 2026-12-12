"""Palace floors, wall sections, furnishings, gates and architectural trim."""

from __future__ import annotations

import numpy as np
from PIL import Image

from ..model import PackSpec, Sprite
from ..props import chroma_key_magenta, crop_scale_shadow, flip_prop, sheet_cell, split_prop, visible_crop
from ..sampling import load_pixels
from ..terrain import (
    ground_sprites,
    make_carpet_tiles,
    make_curb_ground_overlay,
    make_stairs_sprites,
    periodic_sprites,
)
from ..walls.paper import make_paper_wall_cap, make_paper_wall_face
from ..walls.railings import build_balustrade_tile
from ..walls.roofs import build_ext_palace_wall_tile
from ..walls.timber import build_int_timber_wall_tile


def build(spec: PackSpec) -> dict[int, Sprite]:
    tile_w, tile_h = spec.tile_size

    sprites = ground_sprites(0, spec, "ground_courtyard")
    sprites.update(ground_sprites(16, spec, "ground_terrace", tex_repeat=0.5))
    # 32..47: Carpet interior, 48..62: Carpet gold-bordered edges (borderMask 1..15)
    carp_in, carp_bd = make_carpet_tiles(spec.source("ground_carpet"), tile_w, tile_h)
    sprites.update(periodic_sprites(32, carp_in))
    for bm, item in carp_bd.items():
        sprites[48 + (bm - 1)] = item
    # 64..78: Terrace curbs (mask 1..15)
    for m in range(1, 16):
        sprites[64 + (m - 1)] = make_curb_ground_overlay(tile_w, tile_h, m)
    # 80..81: Carved stone stairs
    stairs = make_stairs_sprites(spec.source("ground_terrace"), tile_w, tile_h)
    sprites[80] = stairs["stairs_e"]
    sprites[81] = stairs["stairs_s"]

    _walls(spec, sprites)
    _exterior(spec, sprites)
    _interior(spec, sprites)
    _furniture(spec, sprites)
    return sprites


def _walls(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    tile_w, tile_h = spec.tile_size
    # 96..113: Exterior pitched-roof palace walls
    ext_wall_rgba = chroma_key_magenta(load_pixels(spec.source("elev_ext_wall")), lo=28.0, hi=110.0)
    for bm in range(16):
        sprites[96 + bm] = build_ext_palace_wall_tile(
            ext_wall_rgba, tile_w, tile_h, 104 * scale, bm, bay_parity=0
        )
    sprites[112] = build_ext_palace_wall_tile(ext_wall_rgba, tile_w, tile_h, 104 * scale, 5, bay_parity=1)
    sprites[113] = build_ext_palace_wall_tile(ext_wall_rgba, tile_w, tile_h, 104 * scale, 10, bay_parity=1)

    # 128..145: Solid 3D marble balustrades
    bal_rgba = chroma_key_magenta(load_pixels(spec.source("elev_balustrade")), lo=28.0, hi=110.0)
    for bm in range(16):
        sprites[128 + bm] = build_balustrade_tile(bal_rgba, tile_w, tile_h, 56 * scale, bm, with_post=True)
    sprites[144] = build_balustrade_tile(bal_rgba, tile_w, tile_h, 56 * scale, 5, with_post=False)
    sprites[145] = build_balustrade_tile(bal_rgba, tile_w, tile_h, 56 * scale, 10, with_post=False)

    # 160..177: Interior timber hall walls + palace double doors
    int_rgba = chroma_key_magenta(load_pixels(spec.source("elev_int_wall")), lo=28.0, hi=110.0)
    for bm in range(16):
        sprites[160 + bm] = build_int_timber_wall_tile(
            int_rgba, tile_w, tile_h, 96 * scale, bm, is_door=False
        )
    sprites[176] = build_int_timber_wall_tile(int_rgba, tile_w, tile_h, 96 * scale, 10, is_door=True)
    sprites[177] = build_int_timber_wall_tile(int_rgba, tile_w, tile_h, 96 * scale, 5, is_door=True)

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
        bal_rgba[356:756, 48:474, :],
        128,
        96,
        backing_top=(96.0, 90.0, 82.0),
        backing_bot=(66.0, 61.0, 55.0),
        bottom_ao=0.14,
    )
    sprites[245] = make_paper_wall_cap(bal_rgba[360:380, 72:388, :3], size=64, tint_rgb=(228.0, 222.0, 211.0))


def _palace_cell(sheet: np.ndarray, index: int, *, foliage: bool = False) -> np.ndarray:
    cell = sheet_cell(sheet, index, side=3)
    if foliage:
        return chroma_key_magenta(cell, lo=10, hi=55, foliage_mode="green")
    return chroma_key_magenta(cell, lo=20, hi=90)


def _exterior(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    tile_w, tile_h = spec.tile_size
    # 192..222: Palace props & hero multi-tile prefabs
    sheet = load_pixels(spec.source("props_ext_3x3"))
    for sid, index, height, pivot, rx, ry in (
        (192, 0, 68, 0.85, 22, 11),  # brazier
        (193, 1, 94, 0.90, 18, 9),  # lantern
        (194, 2, 145, 0.90, 34, 17),  # pine_dwarf
        (195, 4, 82, 0.86, 26, 12),  # weapon_rack_se
        (197, 6, 42, 0.84, 15, 8),  # stool
        (198, 7, 52, 0.80, 22, 11),  # chest
        (199, 8, 124, 0.92, 16, 8),  # standalone pillar (Field 23 east gate columns)
    ):
        cell = _palace_cell(sheet, index, foliage=sid == 194)
        sprites[sid] = crop_scale_shadow(cell, height * scale, pivot, rx * scale, ry * scale, scale)
    # 227: Wall-crowned crimson pier + teal dougong finial seated directly atop the 96px wall cornice (y = -76..-122).
    # Keeping the base strictly above neighboring walls' -60px rooflines eliminates all column/wall occlusion conflicts.
    pil_crop = visible_crop(_palace_cell(sheet, 8))
    cap_cut = int(round(pil_crop.shape[0] * 0.44))
    pil_cap = pil_crop[:cap_cut, :, :].copy()
    collar_rows = max(2, int(round(pil_cap.shape[0] * 0.08)))
    for rr in range(collar_rows):
        t_c = float(rr) / float(collar_rows)
        row_i = pil_cap.shape[0] - collar_rows + rr
        pil_cap[row_i, :, :3] = np.clip(
            pil_cap[row_i, :, :3].astype(np.float32) * (0.72 - 0.18 * t_c), 0, 255
        ).astype(np.uint8)
    cap_h = 46 * scale
    cap_w = max(4, int(round(pil_cap.shape[1] * (cap_h / pil_cap.shape[0]))))
    pil_im = Image.fromarray(pil_cap).resize((cap_w, cap_h), Image.Resampling.LANCZOS)
    sprites[227] = (pil_im, (cap_w // 2, cap_h + 94 * scale))

    sprites[196] = flip_prop(sprites[195])  # weapon_rack_sw
    tea_table = crop_scale_shadow(
        _palace_cell(sheet, 5),
        74 * scale,
        0.72,
        38 * scale,
        19 * scale,
        scale,
    )
    sprites[213], sprites[214] = split_prop(tea_table, tile_w, tile_h, axis="y")
    sprites[223], sprites[224] = split_prop(flip_prop(tea_table), tile_w, tile_h, axis="x")
    # 246: Upright pillar finial anchored at its base for Paper 2.5D pillar cap attachment (dy = cap_h/scale - 2).
    sprites[246] = (pil_im, (cap_w // 2, cap_h - 18 * scale))


def _interior(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    sheet = load_pixels(spec.source("props_int_3x3"))
    for sid, index, height, pivot, rx, ry in (
        (200, 0, 86, 0.85, 24, 12),  # war_drum
        (201, 1, 72, 0.82, 20, 10),  # armchair_se
        (203, 2, 98, 0.82, 22, 11),  # bookshelf_se
        (205, 3, 104, 0.84, 24, 12),  # wardrobe_se
        (207, 4, 70, 0.82, 24, 12),  # desk_se
        (209, 5, 104, 0.88, 24, 11),  # screen_se
        (210, 6, 92, 0.90, 16, 8),  # bonsai_stand
        (211, 7, 108, 0.92, 14, 7),  # floor_lamp
        (212, 8, 96, 0.85, 26, 13),  # stone_lion_se
    ):
        cell = _palace_cell(sheet, index, foliage=sid == 210)
        sprites[sid] = crop_scale_shadow(cell, height * scale, pivot, rx * scale, ry * scale, scale)
    sprites[202] = flip_prop(sprites[201])  # armchair_sw
    sprites[204] = flip_prop(sprites[203])  # bookshelf_sw
    sprites[206] = flip_prop(sprites[205])  # wardrobe_sw
    sprites[208] = flip_prop(sprites[207])  # desk_sw
    sprites[228] = flip_prop(sprites[212])  # stone_lion_sw


def _furniture(spec: PackSpec, sprites: dict[int, Sprite]) -> None:
    scale = spec.scale
    tile_w, tile_h = spec.tile_size
    raw_hero = load_pixels(spec.source("props_hero_2x2"))
    rh = chroma_key_magenta(raw_hero, lo=18.0, hi=85.0, foliage_mode="none")
    throne = crop_scale_shadow(sheet_cell(rh, 0), 112 * scale, 0.72, 46 * scale, 23 * scale, scale)
    throne_x = crop_scale_shadow(sheet_cell(rh, 0), 92 * scale, 0.74, 38 * scale, 19 * scale, scale)
    sprites[215], sprites[216] = split_prop(throne, tile_w, tile_h, axis="y")
    sprites[225], sprites[226] = split_prop(flip_prop(throne_x), tile_w, tile_h, axis="x")
    paifang_x = crop_scale_shadow(sheet_cell(rh, 3), 188 * scale, 0.84, 52 * scale, 24 * scale, scale)
    sprites[217], sprites[218] = split_prop(flip_prop(paifang_x), tile_w, tile_h, axis="y")

    bed = crop_scale_shadow(sheet_cell(rh, 2), 148 * scale, 0.72, 58 * scale, 29 * scale, scale)
    bed_flip = flip_prop(bed)
    # Anchor uncut 2x2 hero sprites at frontmost footprint cell (x0+1, y0+1): shift anchor_y by +tile_h.
    sprites[221] = (bed[0], (bed[1][0], bed[1][1] + tile_h))
    sprites[222] = (bed_flip[0], (bed_flip[1][0], bed_flip[1][1] + tile_h))

    raw_tbl = load_pixels(spec.source("props_round_tables_2x1"))
    rt = chroma_key_magenta(raw_tbl, lo=18.0, hi=85.0, foliage_mode="none")
    wtb = rt.shape[1]
    banq = crop_scale_shadow(rt[:, : wtb // 2], 104 * scale, 0.64, 56 * scale, 28 * scale, scale)
    marb = crop_scale_shadow(rt[:, wtb // 2 :], 104 * scale, 0.64, 56 * scale, 28 * scale, scale)
    sprites[219] = (banq[0], (banq[1][0], banq[1][1] + tile_h))
    sprites[220] = (marb[0], (marb[1][0], marb[1][1] + tile_h))
