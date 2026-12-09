#!/usr/bin/env python3
"""Pack HD Paper 2.5D ground, wall textures, and standing props at WebP Q80."""
from __future__ import annotations

import argparse
import io
import json
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageOps

from build_hd_scene_assets import (
    DEFAULT_MANIFEST,
    DEFAULT_WORK_ROOT,
    ROOT,
    WEBP_QUALITY,
    format_fingerprint,
    load_battlefield_raw,
    make_valid_feather_mask,
    merge_fingerprint_txt,
    shift_rgb_and_mask,
    update_zip_entry,
)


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


def pack_ground_f23(
    work_root: Path,
    battlefield_id: int,
    ground_src: Path,
    roi_box: tuple[int, int, int, int],
    expected_fingerprint: str,
    feather_margin: int = 40,
) -> None:
    if not expected_fingerprint:
        raise SystemExit(f"Field {battlefield_id} paper ground is missing required 'source_fingerprint'.")
    work_res = work_root / "resource"
    _raw_layers, fingerprint = load_battlefield_raw(work_root, battlefield_id)
    fp_hex = format_fingerprint(fingerprint)
    if expected_fingerprint.lower() != fp_hex:
        raise SystemExit(
            f"Field {battlefield_id} paper ground map fingerprint mismatch: manifest has {expected_fingerprint}, "
            f"current map data has {fp_hex}. Regenerate ground artwork before packing."
        )

    x0, y0, x1, y1 = roi_box
    roi_w, roi_h = x1 - x0, y1 - y0
    base = Image.open(work_res / "battle-earth" / f"{battlefield_id}.webp").convert("RGBA")
    ref_crop = base.crop(roi_box).convert("RGB")
    hd_crop = Image.open(ground_src).convert("RGB").resize((roi_w, roi_h), Image.Resampling.LANCZOS)

    ref_g = np.asarray(ref_crop, dtype=np.float32).mean(axis=2)
    hd_g = np.asarray(hd_crop, dtype=np.float32).mean(axis=2)
    dx, dy = phase_shift(ref_g, hd_g)
    print(f"Field {battlefield_id} paper ground phase shift: dx={dx}, dy={dy}, fp={fp_hex}")
    if abs(dx) > 48 or abs(dy) > 48:
        raise SystemExit(f"Paper ground alignment shift too large ({dx}, {dy}); regenerate aligned ground art.")

    hd_shifted, shift_mask = shift_rgb_and_mask(np.asarray(hd_crop, dtype=np.uint8), dx, dy)
    feather = make_valid_feather_mask(roi_w, roi_h, dx, dy, margin=feather_margin) * shift_mask

    # Preserve exact diamond alpha/non-black coverage of battle-earth and feather-blend only valid overlap pixels.
    base_arr = np.asarray(base).copy()
    sub_base = base_arr[y0:y1, x0:x1]
    valid_ground = (sub_base[..., 3] > 8) & (sub_base[..., :3].max(axis=2) > 4)
    blend = np.where(valid_ground, feather, 0.0)[..., None]
    out_rgb = np.clip(
        hd_shifted.astype(np.float32) * blend + sub_base[..., :3].astype(np.float32) * (1.0 - blend),
        0.0,
        255.0,
    ).astype(np.uint8)
    out_rgba = np.dstack([out_rgb, sub_base[..., 3]])
    base_arr[y0:y1, x0:x1] = out_rgba

    out_im = Image.fromarray(base_arr, mode="RGBA")
    out_zip = work_res / "battle-ground-hd.zip"
    buf = io.BytesIO()
    out_im.save(buf, format="WEBP", quality=WEBP_QUALITY, method=6)
    lines = [f"{i}: 0, 0" for i in range(battlefield_id + 1)]
    fp_bytes = merge_fingerprint_txt(out_zip, battlefield_id, fingerprint)
    update_zip_entry(
        out_zip,
        {
            f"{battlefield_id}.webp": buf.getvalue(),
            "index.txt": ("\n".join(lines) + "\n").encode("utf-8"),
            "fingerprint.txt": fp_bytes,
        },
    )
    print(f"Packed {out_zip} ({out_zip.stat().st_size / 1024:.1f} KiB)")


def pack_walls(work_root: Path, wall_atlas_src: Path) -> None:
    work_res = work_root / "resource"
    atlas = Image.open(wall_atlas_src).convert("RGBA")
    w, h = atlas.size
    hw, hh = w // 2, h // 2
    pad = 8  # trim tiny border bleed between quadrants

    # Top-left: mahogany lattice screen (crop a clean single 1-bay panel width ~50% of quadrant width -> crisp tile)
    q_tl = atlas.crop((pad, pad, hw - pad, hh - pad))
    mahogany = q_tl.crop((q_tl.width // 4, 0, 3 * q_tl.width // 4, q_tl.height)).resize((128, 256), Image.Resampling.LANCZOS)

    # Top-right: mahogany + jade lower panel
    q_tr = atlas.crop((hw + pad, pad, w - pad, hh - pad))
    jade_wall = q_tr.crop((q_tr.width // 4, 0, 3 * q_tr.width // 4, q_tr.height)).resize((128, 256), Image.Resampling.LANCZOS)

    # Bottom-left: red lacquered palace pillar
    q_bl = atlas.crop((pad, hh + pad, hw - pad, h - pad))
    pillar = q_bl.crop((q_bl.width // 4, 0, 3 * q_bl.width // 4, q_bl.height)).resize((128, 256), Image.Resampling.LANCZOS)

    # Bottom-right: carved stone courtyard balustrade (trim top neutral grey sky band above rail)
    q_br = atlas.crop((hw + pad, hh + pad, w - pad, h - pad))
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
    out_zip = work_res / "paper-wall-hd.zip"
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
        zf.writestr("index.txt", "\n".join(lines) + "\n")
    print(f"Packed {out_zip} ({len(wall_map)} wall tiles, {out_zip.stat().st_size / 1024:.1f} KiB)")


def chroma_key_magenta(cell_rgb: Image.Image) -> Image.Image:
    """Clean chroma-magenta (#FF00FF) removal with edge despill & alpha feathering."""
    arr = np.asarray(cell_rgb, dtype=np.float32)
    r, g, b = arr[..., 0], arr[..., 1], arr[..., 2]
    min_rb = np.minimum(r, b)
    mag_strength = min_rb - g
    dist_mag = np.sqrt((255.0 - r) ** 2 + g ** 2 + (255.0 - b) ** 2)

    alpha = np.clip((dist_mag - 55.0) / 85.0, 0.0, 1.0)
    halo = np.clip(1.0 - (mag_strength - 45.0) / 95.0, 0.0, 1.0)
    alpha = np.minimum(alpha, np.where(mag_strength > 45.0, halo, 1.0))

    spill = np.maximum(0.0, min_rb - g)
    edge_mask = (alpha < 0.98) & (spill > 8.0)
    r_clean = np.where(edge_mask, np.minimum(r, g + 10.0), r)
    b_clean = np.where(edge_mask, np.minimum(b, g + 10.0), b)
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


def pack_props(work_root: Path, prop_sheet_src: Path) -> None:
    work_res = work_root / "resource"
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
    out_zip = work_res / "paper-props-hd.zip"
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


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Pack HD Paper 2.5D ground, walls, and props at WebP Q80")
    parser.add_argument("--work-root", type=Path, default=DEFAULT_WORK_ROOT)
    parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
    parser.add_argument("--entry", default="battle_23")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    work_root = args.work_root.resolve()
    manifest = json.loads(args.manifest.resolve().read_text(encoding="utf-8"))
    spec = manifest["paper_scenes"][args.entry]

    if "source_fingerprint" not in spec:
        raise SystemExit(f"Manifest paper_scenes entry '{args.entry}' is missing required 'source_fingerprint'.")
    battlefield_id = int(spec["battlefield_id"])
    expected_fp = str(spec["source_fingerprint"])
    roi = tuple(int(v) for v in spec["ground_roi"])
    feather_margin = int(spec.get("feather_margin", 40))
    ground_src = (ROOT / spec["ground_source"]).resolve()
    wall_src = (ROOT / spec["wall_atlas_source"]).resolve()
    prop_src = (ROOT / spec["prop_sheet_source"]).resolve()

    pack_ground_f23(work_root, battlefield_id, ground_src, roi, expected_fingerprint=expected_fp, feather_margin=feather_margin)
    pack_walls(work_root, wall_src)
    pack_props(work_root, prop_src)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
