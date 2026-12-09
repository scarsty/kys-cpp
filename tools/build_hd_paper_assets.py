#!/usr/bin/env python3
"""Pack HD Paper 2.5D ground, wall textures, and standing props at WebP Q80."""
from __future__ import annotations

import io
import shutil
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parents[1]
WORK_RES = ROOT / "work" / "game-dev" / "resource"
SRC_DIR = ROOT.parent / "asset-sources" / "hd-scenes"
WEBP_QUALITY = 80


def phase_shift(ref_gray: np.ndarray, mov_gray: np.ndarray) -> tuple[int, int]:
    f0 = np.fft.rfft2(ref_gray - ref_gray.mean())
    f1 = np.fft.rfft2(mov_gray - mov_gray.mean())
    r = f0 * np.conj(f1)
    r /= np.maximum(np.abs(r), 1e-8)
    cc = np.fft.irfft2(r, s=ref_gray.shape)
    h, w = ref_gray.shape
    py, px = np.unravel_index(np.argmax(cc), cc.shape)
    if py > h // 2:
        py -= h
    if px > w // 2:
        px -= w
    return int(px), int(py)


def pack_ground_f23(ground_src: Path, roi_box: tuple[int, int, int, int]) -> None:
    x0, y0, x1, y1 = roi_box
    roi_w, roi_h = x1 - x0, y1 - y0
    base = Image.open(WORK_RES / "battle-earth" / "23.webp").convert("RGBA")
    ref_crop = base.crop(roi_box).convert("RGB")
    hd_crop = Image.open(ground_src).convert("RGB").resize((roi_w, roi_h), Image.Resampling.LANCZOS)

    ref_g = np.asarray(ref_crop, dtype=np.float32).mean(axis=2)
    hd_g = np.asarray(hd_crop, dtype=np.float32).mean(axis=2)
    dx, dy = phase_shift(ref_g, hd_g)
    print(f"Field 23 paper ground phase shift: dx={dx}, dy={dy}")
    if dx != 0 or dy != 0:
        shifted = Image.new("RGB", (roi_w, roi_h), (0, 0, 0))
        shifted.paste(hd_crop, (dx, dy))
        hd_crop = shifted

    # Preserve exact diamond alpha/non-black coverage of battle-earth/23.webp
    base_arr = np.asarray(base).copy()
    sub_base = base_arr[y0:y1, x0:x1]
    hd_arr = np.asarray(hd_crop, dtype=np.uint8)
    # Any pixel that had non-zero alpha and non-black floor in base gets HD RGB
    valid = (sub_base[..., 3] > 8) & (sub_base[..., :3].max(axis=2) > 4)
    out_rgb = np.where(valid[..., None], hd_arr, sub_base[..., :3])
    out_rgba = np.dstack([out_rgb, sub_base[..., 3]])
    base_arr[y0:y1, x0:x1] = out_rgba

    out_im = Image.fromarray(base_arr, mode="RGBA")
    out_zip = WORK_RES / "battle-ground-hd.zip"
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_STORED) as zf:
        buf = io.BytesIO()
        out_im.save(buf, format="WEBP", quality=WEBP_QUALITY, method=6)
        zf.writestr("23.webp", buf.getvalue())
        lines = [f"{i}: 0, 0" for i in range(24)]
        zf.writestr("index.txt", "\n".join(lines) + "\n")
    print(f"Packed {out_zip} ({out_zip.stat().st_size / 1024:.1f} KiB)")


def pack_walls(wall_atlas_src: Path) -> None:
    atlas = Image.open(wall_atlas_src).convert("RGBA")
    w, h = atlas.size
    hw, hh = w // 2, h // 2
    pad = 8  # trim tiny border bleed between quadrants

    # Top-left: mahogany lattice screen (crop a clean single 1-bay panel width ~50% of quadrant width -> crisp tile)
    q_tl = atlas.crop((pad, pad, hw - pad, hh - pad))
    # Take the middle two symmetrical lattice bays so each 1-tile wall quad has rich detail without squishing
    mahogany = q_tl.crop((q_tl.width // 4, 0, 3 * q_tl.width // 4, q_tl.height)).resize((128, 256), Image.Resampling.LANCZOS)

    # Top-right: mahogany + jade lower panel
    q_tr = atlas.crop((hw + pad, pad, w - pad, hh - pad))
    jade_wall = q_tr.crop((q_tr.width // 4, 0, 3 * q_tr.width // 4, q_tr.height)).resize((128, 256), Image.Resampling.LANCZOS)

    # Bottom-left: red lacquered palace pillar
    q_bl = atlas.crop((pad, hh + pad, hw - pad, h - pad))
    pillar = q_bl.crop((q_bl.width // 4, 0, 3 * q_bl.width // 4, q_bl.height)).resize((128, 256), Image.Resampling.LANCZOS)

    # Bottom-right: carved stone courtyard balustrade (trim top neutral grey sky band above rail)
    q_br = atlas.crop((hw + pad, hh + pad, w - pad, h - pad))
    # Crop from top of stone rail (y ~ 12% into quadrant) down to curb base, single clean bay width
    bal_y0 = int(q_br.height * 0.13)
    balustrade = q_br.crop((0, bal_y0, q_br.width // 2, q_br.height)).resize((128, 128), Image.Resampling.LANCZOS)

    wall_map: dict[int, Image.Image] = {}
    for tid in (902, 908, 915, 919, 921, 1134, 1137):
        wall_map[tid] = mahogany
    for tid in (905, 912):
        wall_map[tid] = jade_wall
    for tid in (976, 977, 978, 979, 982):
        wall_map[tid] = pillar
    for tid in (1412, 1413, 1414, 1415, 1416, 1417, 1418, 1420, 1421, 1424, 1425):
        wall_map[tid] = balustrade

    max_id = max(wall_map.keys())
    out_zip = WORK_RES / "paper-wall-hd.zip"
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_STORED) as zf:
        encoded_cache: dict[int, bytes] = {}
        lines = []
        for tid in range(max_id + 1):
            if tid in wall_map:
                im = wall_map[tid]
                key = id(im)
                if key not in encoded_cache:
                    buf = io.BytesIO()
                    im.save(buf, format="WEBP", quality=WEBP_QUALITY, method=6)
                    encoded_cache[key] = buf.getvalue()
                zf.writestr(f"{tid}.webp", encoded_cache[key])
                lines.append(f"{tid}: 0, 0")
            else:
                lines.append(f"{tid}: 0, 0")
        zf.writestr("index.txt", "\n".join(lines) + "\n")
    print(f"Packed {out_zip} ({len(wall_map)} wall tiles, {out_zip.stat().st_size / 1024:.1f} KiB)")


def chroma_key_magenta(cell_rgb: Image.Image) -> Image.Image:
    """Clean chroma-magenta (#FF00FF) removal with edge despill & alpha feathering."""
    arr = np.asarray(cell_rgb, dtype=np.float32)
    r, g, b = arr[..., 0], arr[..., 1], arr[..., 2]
    # Magenta excess: high R and B relative to G
    min_rb = np.minimum(r, b)
    mag_strength = min_rb - g  # ~255 on pure #FF00FF, <= 0 on greens/browns/greys
    # Distance to pure magenta (255, 0, 255)
    dist_mag = np.sqrt((255.0 - r) ** 2 + g ** 2 + (255.0 - b) ** 2)

    # Alpha ramp: pure magenta -> 0, foreground -> 1
    alpha = np.clip((dist_mag - 55.0) / 85.0, 0.0, 1.0)
    # Also suppress pale magenta halo where min(R,B) strongly exceeds G
    halo = np.clip(1.0 - (mag_strength - 45.0) / 95.0, 0.0, 1.0)
    alpha = np.minimum(alpha, np.where(mag_strength > 45.0, halo, 1.0))

    # Despill magenta tint from semi-transparent edge pixels
    spill = np.maximum(0.0, min_rb - g)
    edge_mask = (alpha < 0.98) & (spill > 8.0)
    r_clean = np.where(edge_mask, np.minimum(r, g + 10.0), r)
    b_clean = np.where(edge_mask, np.minimum(b, g + 10.0), b)
    # Even inside opaque boundary pixels, neutralize tiny purple JPEG fringes
    mild_fringe = (alpha >= 0.98) & (mag_strength > 35.0)
    r_clean = np.where(mild_fringe, np.minimum(r_clean, g + 22.0), r_clean)
    b_clean = np.where(mild_fringe, np.minimum(b_clean, g + 22.0), b_clean)

    a_u8 = np.clip(alpha * 255.0, 0, 255).astype(np.uint8)
    rgba = np.dstack([
        np.clip(r_clean, 0, 255).astype(np.uint8),
        np.clip(g, 0, 255).astype(np.uint8),
        np.clip(b_clean, 0, 255).astype(np.uint8),
        a_u8,
    ])
    ys, xs = np.where(a_u8 > 16)
    if len(xs) == 0:
        return Image.fromarray(rgba, mode="RGBA")
    bx0, bx1 = max(0, int(xs.min()) - 1), min(rgba.shape[1], int(xs.max()) + 2)
    by0, by1 = max(0, int(ys.min()) - 1), min(rgba.shape[0], int(ys.max()) + 2)
    return Image.fromarray(rgba[by0:by1, bx0:bx1], mode="RGBA")


def fit_prop(im: Image.Image, target_h: int, flip: bool = False) -> Image.Image:
    if flip:
        im = ImageOps.mirror(im)
    scale = target_h / max(1, im.height)
    tw = max(1, int(round(im.width * scale)))
    return im.resize((tw, target_h), Image.Resampling.LANCZOS)


def pack_props(prop_sheet_src: Path) -> None:
    sheet = Image.open(prop_sheet_src).convert("RGB")
    w, h = sheet.size
    cw, ch = w // 3, h // 3
    cells = []
    for r in range(3):
        for c in range(3):
            crop = sheet.crop((c * cw + 6, r * ch + 6, (c + 1) * cw - 6, (r + 1) * ch - 6))
            cells.append(chroma_key_magenta(crop))

    pine, grass, flowers, drum, chair, shelf, wardrobe, bonsai, lantern = cells

    # Map Field 23 prop tile IDs -> (image, bottom_y_lift)
    prop_map: dict[int, tuple[Image.Image, int]] = {
        1397: (fit_prop(pine, 168), 6),
        1396: (fit_prop(pine, 142, flip=True), 6),
        1143: (fit_prop(grass, 44), 4),
        1152: (fit_prop(grass, 38, flip=True), 4),
        1153: (fit_prop(grass, 40), 4),
        1160: (fit_prop(grass, 36, flip=True), 4),
        1154: (fit_prop(flowers, 44), 4),
        1155: (fit_prop(flowers, 48, flip=True), 4),
        1156: (fit_prop(flowers, 42), 4),
        1157: (fit_prop(flowers, 46), 4),
        1158: (fit_prop(flowers, 42, flip=True), 4),
        1159: (fit_prop(flowers, 44), 4),
        1302: (fit_prop(drum, 92), 6),
        1454: (fit_prop(chair, 74), 6),
        1455: (fit_prop(chair, 74, flip=True), 6),
        1339: (fit_prop(chair, 70, flip=True), 6),
        1202: (fit_prop(shelf, 118), 6),
        1203: (fit_prop(shelf, 118, flip=True), 6),
        1225: (fit_prop(wardrobe, 116), 6),
        1255: (fit_prop(wardrobe, 92, flip=True), 6),
        1295: (fit_prop(bonsai, 92), 6),
        1298: (fit_prop(lantern, 108), 6),
    }

    max_id = max(prop_map.keys())
    out_zip = WORK_RES / "paper-props-hd.zip"
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_STORED) as zf:
        lines = []
        for tid in range(max_id + 1):
            if tid in prop_map:
                im, lift = prop_map[tid]
                buf = io.BytesIO()
                im.save(buf, format="WEBP", quality=WEBP_QUALITY, method=6)
                zf.writestr(f"{tid}.webp", buf.getvalue())
                dx = im.width // 2
                dy = im.height - lift
                lines.append(f"{tid}: {dx}, {dy}")
            else:
                lines.append(f"{tid}: 0, 0")
        zf.writestr("index.txt", "\n".join(lines) + "\n")
    print(f"Packed {out_zip} ({len(prop_map)} prop tiles, {out_zip.stat().st_size / 1024:.1f} KiB)")


def main() -> None:
    SRC_DIR.mkdir(parents=True, exist_ok=True)
    ground_src = SRC_DIR / "battle_23_paper_ground_hd.jpg"
    wall_src = SRC_DIR / "palace_wall_atlas_2x2_hd.jpg"
    prop_src = SRC_DIR / "palace_props_3x3_hd.jpg"

    roi = tuple(int(v) for v in (ROOT / "tmp/f23_paper_ground_roi.txt").read_text().strip().split(","))
    pack_ground_f23(ground_src, roi)
    pack_walls(wall_src)
    pack_props(prop_src)


if __name__ == "__main__":
    main()
