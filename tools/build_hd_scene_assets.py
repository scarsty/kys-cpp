#!/usr/bin/env python3
"""Build pixel-aligned HD Classic 2D scene assets and full-canvas per-cell foreground occluders.

Workflow:
  1. Export an exact native-resolution static render + map fingerprint metadata:
       python tools/build_hd_scene_assets.py export --battlefield 23 --out-dir tmp/hd_f23
       python tools/build_hd_scene_assets.py export --submap 53 --out-dir tmp/hd_sub53
  2. Enhance the exported `*_old_static.png` via pixel-aligned image-to-image remastering
     (preserving exact wall/pillar/prop/foliage pixel coordinates).
  3. Pack the full 4608x2304 HD background (`battle-scene-hd` / `smap-scene-hd`),
     full-canvas per-cell cropped foreground occluders (`battle-occluders-<id>.zip` /
     `smap-occluders-<id>.zip`, indexed by `cell_id = y * 64 + x`), and verified map
     layer fingerprints (`fingerprint.txt`) at WebP Q80:
       python tools/build_hd_scene_assets.py pack --manifest-entry battle_23
       python tools/build_hd_scene_assets.py pack --meta tmp/hd_f23/battle_23_meta.npz --hd-image ...
"""
from __future__ import annotations

import argparse
import array
from concurrent.futures import ThreadPoolExecutor
import io
import json
import re
import tempfile
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_WORK_ROOT = ROOT / "work" / "game-dev"
DEFAULT_MANIFEST = ROOT / "tools" / "hd_scene_manifest.json"

COORD_COUNT = 64
TILE_W = 36
TILE_H = 18
CANVAS_W = COORD_COUNT * TILE_W * 2  # 4608
CANVAS_H = COORD_COUNT * TILE_H * 2  # 2304
WEBP_QUALITY = 80

FNV_OFFSET_BASIS = 14695981039346656037
FNV_PRIME = 1099511628211
FNV_MASK = 0xFFFFFFFFFFFFFFFF


def compute_fnv1a64(raw_bytes: bytes) -> int:
    h = FNV_OFFSET_BASIS
    for b in raw_bytes:
        h ^= b
        h = (h * FNV_PRIME) & FNV_MASK
    return h


def format_fingerprint(fingerprint: int) -> str:
    return f"{fingerprint:016x}"


def pos_whole(x: int, y: int) -> tuple[int, int]:
    return (-y * TILE_W + x * TILE_W + COORD_COUNT * TILE_W, y * TILE_H + x * TILE_H + 2 * TILE_H)


class SmapReader:
    def __init__(self, zip_path: Path) -> None:
        self.zf = zipfile.ZipFile(zip_path, "r")
        self.names = {Path(n).name.lower(): n for n in self.zf.namelist()}
        self.offsets: dict[int, tuple[int, int]] = {}
        raw = self.zf.read(self.names["index.txt"]).decode("utf-8", errors="replace")
        for line in raw.splitlines():
            m = re.match(r"\s*(\d+)\s*:\s*(-?\d+)\s*,\s*(-?\d+)", line)
            if m:
                self.offsets[int(m.group(1))] = (int(m.group(2)), int(m.group(3)))
        self.cache: dict[int, Image.Image | None] = {}

    def close(self) -> None:
        self.zf.close()

    def get(self, tid: int) -> Image.Image | None:
        if tid in self.cache:
            return self.cache[tid]
        for cand in (f"{tid}.webp", f"{tid}.png", f"{tid}_0.webp", f"{tid}_0.png"):
            if cand in self.names:
                im = Image.open(io.BytesIO(self.zf.read(self.names[cand]))).convert("RGBA")
                self.cache[tid] = im
                return im
        self.cache[tid] = None
        return None

    def offset(self, tid: int) -> tuple[int, int]:
        return self.offsets.get(tid, (TILE_W, TILE_H * 2 - 2))


def read_zip_or_file(path: Path) -> bytes:
    if path.is_file():
        return path.read_bytes()
    zpath = path.with_name(path.name + ".zip")
    if zpath.is_file():
        with zipfile.ZipFile(zpath, "r") as zf:
            return zf.read(path.name)
    raise FileNotFoundError(f"Missing {path} (and {zpath})")


def load_battlefield_raw(work_root: Path, battlefield_id: int) -> tuple[np.ndarray, int]:
    idx = array.array("i")
    idx.frombytes((work_root / "resource" / "warfld.idx").read_bytes())
    grp = read_zip_or_file(work_root / "resource" / "warfld.grp")
    offsets = [0] + list(idx)
    rec = grp[offsets[battlefield_id] : offsets[battlefield_id + 1]]
    raw_layers = rec[: COORD_COUNT * COORD_COUNT * 2 * 2]
    arr = np.frombuffer(raw_layers, dtype="<i2").reshape(2, COORD_COUNT, COORD_COUNT).copy()
    return arr, compute_fnv1a64(arr.tobytes())


def load_battlefield_layers(work_root: Path, battlefield_id: int) -> tuple[np.ndarray, np.ndarray, int]:
    arr, fingerprint = load_battlefield_raw(work_root, battlefield_id)
    return arr[0] // 2, arr[1] // 2, fingerprint


def load_submap_layers(
    work_root: Path, submap_id: int
) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, int]:
    sdata = read_zip_or_file(work_root / "save" / "allsin.grp")
    s_len = COORD_COUNT * COORD_COUNT * 6 * 2
    rec = sdata[submap_id * s_len : (submap_id + 1) * s_len]
    arr = np.frombuffer(rec, dtype="<i2").reshape(6, COORD_COUNT, COORD_COUNT).copy()
    # Match C++ computeSubMapLayerFingerprint: layers 0 (Earth), 1 (Building), 2 (Decoration),
    # 4 (BuildingHeight), 5 (DecorationHeight) in exact raw int16 order.
    fp_bytes = np.ascontiguousarray(arr[[0, 1, 2, 4, 5]], dtype="<i2").tobytes()
    fingerprint = compute_fnv1a64(fp_bytes)
    earth = arr[0] // 2
    bldg = arr[1] // 2
    decor = arr[2] // 2
    bldg_h = arr[4]
    decor_h = arr[5]
    return earth, bldg, decor, bldg_h, decor_h, fingerprint


def load_existing_earth_canvas(
    work_root: Path, kind: str, scene_id: int, smap: SmapReader, earth_grid: np.ndarray
) -> Image.Image:
    if kind == "battle":
        be_path = work_root / "resource" / "battle-earth" / f"{scene_id}.webp"
        if be_path.is_file():
            return Image.open(be_path).convert("RGBA")
    else:
        se_zip = work_root / "resource" / "smap-earth.zip"
        if se_zip.is_file():
            with zipfile.ZipFile(se_zip, "r") as zf:
                for cand in (f"{scene_id}.webp", f"{scene_id}.png"):
                    if cand in zf.namelist():
                        return Image.open(io.BytesIO(zf.read(cand))).convert("RGBA")
    canvas = Image.new("RGBA", (CANVAS_W, CANVAS_H), (0, 0, 0, 255))
    for y in range(COORD_COUNT):
        for x in range(COORD_COUNT):
            e = int(earth_grid[y, x])
            if e <= 0:
                continue
            im = smap.get(e)
            if im is None:
                continue
            px, py = pos_whole(x, y)
            dx, dy = smap.offset(e)
            paste_clipped(canvas, im, px - dx, py - dy)
    return canvas


def paste_clipped(canvas: Image.Image, src: Image.Image, lx: int, ty: int) -> None:
    sl, st = max(0, -lx), max(0, -ty)
    dl, dt = max(0, lx), max(0, ty)
    cw = min(canvas.width - dl, src.width - sl)
    ch = min(canvas.height - dt, src.height - st)
    if cw > 0 and ch > 0:
        canvas.alpha_composite(src.crop((sl, st, sl + cw, st + ch)), (dl, dt))


def render_static_scene_and_buffers(
    work_root: Path,
    kind: str,
    scene_id: int,
    crop_box: tuple[int, int, int, int],
) -> tuple[Image.Image, Image.Image, Image.Image, np.ndarray, np.ndarray, np.ndarray, np.ndarray, int]:
    """Render ground-only canvas, full static scene, crop, building layers, alpha mask, and frontmost draw order.

    Note: Submap decorations are intentionally excluded from the baked canvas and building occluders
    because SubScene draws Decoration(x, y) after actors and events to preserve original depth order.
    """
    smap = SmapReader(work_root / "resource" / "smap.zip")
    try:
        if kind == "battle":
            earth, bldg, fingerprint = load_battlefield_layers(work_root, scene_id)
            bldg_h = np.zeros_like(bldg)
        else:
            earth, bldg, _decor, bldg_h, _decor_h, fingerprint = load_submap_layers(work_root, scene_id)

        earth_canvas = load_existing_earth_canvas(work_root, kind, scene_id, smap, earth)
        full_canvas = earth_canvas.copy()
        bldg_total_a = np.zeros((CANVAS_H, CANVAS_W), dtype=np.uint8)
        last_order = np.full((CANVAS_H, CANVAS_W), -1, dtype=np.int32)
        rate = TILE_W // 18  # 2

        order_idx = 0
        for s in range(0, COORD_COUNT * 2 - 1):
            for x in range(max(0, s - (COORD_COUNT - 1)), min(COORD_COUNT - 1, s) + 1):
                y = s - x
                tid = int(bldg[y, x])
                if tid <= 0:
                    continue
                im = smap.get(tid)
                if im is None:
                    continue
                px, py = pos_whole(x, y)
                bh = int(bldg_h[y, x]) * rate
                dx, dy = smap.offset(tid)
                world_lx = px - dx
                world_ty = py - dy - bh
                paste_clipped(full_canvas, im, world_lx, world_ty)

                sl, st = max(0, -world_lx), max(0, -world_ty)
                dl, dt = max(0, world_lx), max(0, world_ty)
                cw = min(CANVAS_W - dl, im.width - sl)
                ch = min(CANVAS_H - dt, im.height - st)
                if cw > 0 and ch > 0:
                    sub_a = np.asarray(im.crop((sl, st, sl + cw, st + ch)))[:, :, 3]
                    bldg_total_a[dt : dt + ch, dl : dl + cw] = np.maximum(
                        bldg_total_a[dt : dt + ch, dl : dl + cw], sub_a
                    )
                    last_order[dt : dt + ch, dl : dl + cw] = np.where(
                        sub_a > 0, order_idx, last_order[dt : dt + ch, dl : dl + cw]
                    )
                order_idx += 1

        left, top, crop_w, crop_h = crop_box
        crop_im = full_canvas.crop((left, top, left + crop_w, top + crop_h)).convert("RGB")
        return earth_canvas, full_canvas, crop_im, bldg, bldg_h, bldg_total_a, last_order, fingerprint
    finally:
        smap.close()


def estimate_global_shift(old_rgb: np.ndarray, new_rgb: np.ndarray) -> tuple[int, int]:
    def grad_mag(rgb: np.ndarray) -> np.ndarray:
        g = rgb.mean(axis=2)
        gx = np.diff(g, axis=1, append=g[:, -1:])
        gy = np.diff(g, axis=0, append=g[-1:, :])
        return np.hypot(gx, gy)

    a = grad_mag(old_rgb.astype(np.float32))
    b = grad_mag(new_rgb.astype(np.float32))
    cc = np.fft.rfft2(a) * np.conj(np.fft.rfft2(b))
    cc /= np.maximum(np.abs(cc), 1e-8)
    corr = np.fft.irfft2(cc, s=a.shape)
    h, w = corr.shape
    iy, ix = np.unravel_index(np.argmax(corr), corr.shape)
    if iy > h // 2:
        iy -= h
    if ix > w // 2:
        ix -= w
    return int(ix), int(iy)


def shift_rgb_and_mask(arr: np.ndarray, dx: int, dy: int) -> tuple[np.ndarray, np.ndarray]:
    h, w, _ = arr.shape
    if dx == 0 and dy == 0:
        return arr, np.ones((h, w), dtype=np.float32)
    out = np.zeros_like(arr)
    mask = np.zeros((h, w), dtype=np.float32)
    x0_dst, x1_dst = max(0, dx), min(w, w + dx)
    y0_dst, y1_dst = max(0, dy), min(h, h + dy)
    x0_src, y0_src = max(0, -dx), max(0, -dy)
    if x1_dst > x0_dst and y1_dst > y0_dst:
        out[y0_dst:y1_dst, x0_dst:x1_dst] = arr[y0_src : y0_src + (y1_dst - y0_dst), x0_src : x0_src + (x1_dst - x0_dst)]
        mask[y0_dst:y1_dst, x0_dst:x1_dst] = 1.0
    return out, mask


def make_feather_mask(w: int, h: int, margin: int = 48) -> np.ndarray:
    if margin <= 0:
        return np.ones((h, w), dtype=np.float32)
    ys = np.arange(h, dtype=np.float32)
    xs = np.arange(w, dtype=np.float32)
    wy = np.minimum(np.minimum(ys / margin, (h - 1 - ys) / margin), 1.0)
    wx = np.minimum(np.minimum(xs / margin, (w - 1 - xs) / margin), 1.0)
    return np.clip(wy[:, None] * wx[None, :], 0.0, 1.0)


def make_valid_feather_mask(w: int, h: int, dx: int, dy: int, margin: int = 40) -> np.ndarray:
    """Compute a smooth feather mask strictly inside the valid shifted overlap rectangle."""
    mask = np.zeros((h, w), dtype=np.float32)
    x0, x1 = max(0, dx), min(w, w + dx)
    y0, y1 = max(0, dy), min(h, h + dy)
    if x1 > x0 and y1 > y0:
        mask[y0:y1, x0:x1] = make_feather_mask(x1 - x0, y1 - y0, margin=margin)
    return mask


def parse_kv_manifest(raw: str) -> dict[int, str]:
    result: dict[int, str] = {}
    for line in raw.splitlines():
        m = re.match(r"\s*(\d+)\s*:\s*([0-9a-fA-F]+)\s*$", line)
        if m:
            result[int(m.group(1))] = m.group(2).lower()
    return result


def merge_fingerprint_txt(zip_path: Path, scene_id: int, fingerprint: int) -> bytes:
    existing: dict[int, str] = {}
    if zip_path.is_file():
        with zipfile.ZipFile(zip_path, "r") as zin:
            if "fingerprint.txt" in zin.namelist():
                existing = parse_kv_manifest(zin.read("fingerprint.txt").decode("utf-8", errors="replace"))
    existing[scene_id] = format_fingerprint(fingerprint)
    return ("\n".join(f"{k}: {v}" for k, v in sorted(existing.items())) + "\n").encode("utf-8")


def update_zip_entry(zip_path: Path, entries: dict[str, bytes]) -> None:
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    existing: dict[str, bytes] = {}
    if zip_path.is_file():
        with zipfile.ZipFile(zip_path, "r") as zin:
            for info in zin.infolist():
                if not info.is_dir():
                    existing[info.filename] = zin.read(info.filename)
    existing.update(entries)
    with tempfile.NamedTemporaryFile(delete=False, dir=zip_path.parent, suffix=".tmp") as tmp:
        tmp_path = Path(tmp.name)
    try:
        with zipfile.ZipFile(tmp_path, "w", compression=zipfile.ZIP_STORED) as zout:
            for name in sorted(existing.keys()):
                zout.writestr(name, existing[name])
        tmp_path.replace(zip_path)
    except Exception:
        tmp_path.unlink(missing_ok=True)
        raise


def encode_webp(im: Image.Image, quality: int = WEBP_QUALITY) -> bytes:
    buf = io.BytesIO()
    im.save(buf, format="WEBP", quality=quality, alpha_quality=100, method=6)
    return buf.getvalue()


def cmd_export(args: argparse.Namespace) -> int:
    work_root = args.work_root.resolve()
    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    kind = "battle" if args.battlefield is not None else "submap"
    scene_id = args.battlefield if args.battlefield is not None else args.submap
    crop_box = (args.left, args.top, args.width, args.height)

    _earth_canvas, _full_canvas, crop_im, bldg, _bldg_h, _bldg_total_a, _last_order, fingerprint = render_static_scene_and_buffers(
        work_root, kind, scene_id, crop_box
    )
    crop_path = out_dir / f"{kind}_{scene_id}_old_static.png"
    crop_im.save(crop_path)

    meta_path = out_dir / f"{kind}_{scene_id}_meta.npz"
    np.savez_compressed(
        meta_path,
        kind=np.array(kind),
        scene_id=np.array(scene_id, dtype=np.int32),
        crop_box=np.array(crop_box, dtype=np.int32),
        fingerprint=np.array(format_fingerprint(fingerprint)),
        bldg_grid=bldg,
    )
    print(f"Exported {crop_path} ({crop_im.size}), fingerprint={format_fingerprint(fingerprint)}, meta={meta_path}")
    return 0


def dilate_pure_rgb(rgb: np.ndarray, valid: np.ndarray, target: np.ndarray, max_iters: int = 16) -> tuple[np.ndarray, np.ndarray]:
    """Bleed pure unoccluded foreground HD RGB outward into soft/overlapped pixels of the same sprite."""
    out = rgb.copy()
    filled = valid.copy()
    h, w = filled.shape
    for _ in range(max_iters):
        need = target & ~filled
        if not np.any(need):
            break
        acc = np.zeros_like(out)
        cnt = np.zeros((h, w), dtype=np.float32)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                if dx == 0 and dy == 0:
                    continue
                y0_dst, y1_dst = max(0, dy), min(h, h + dy)
                x0_dst, x1_dst = max(0, dx), min(w, w + dx)
                y0_src, x0_src = max(0, -dy), max(0, -dx)
                y1_src = y0_src + (y1_dst - y0_dst)
                x1_src = x0_src + (x1_dst - x0_dst)
                f_slice = filled[y0_src:y1_src, x0_src:x1_src]
                acc[y0_dst:y1_dst, x0_dst:x1_dst] += np.where(
                    f_slice[..., None], out[y0_src:y1_src, x0_src:x1_src], 0.0
                )
                cnt[y0_dst:y1_dst, x0_dst:x1_dst] += f_slice.astype(np.float32)
        upd = need & (cnt > 0.0)
        if not np.any(upd):
            break
        out[upd] = acc[upd] / cnt[upd, None]
        filled[upd] = True
    return out, filled


def pack_classic_scene(
    work_root: Path,
    kind: str,
    scene_id: int,
    crop_box: tuple[int, int, int, int],
    hd_image_path: Path,
    expected_fingerprint: str,
    feather_margin: int = 40,
) -> int:
    if not expected_fingerprint:
        raise SystemExit(f"[{kind} {scene_id}] Missing expected map fingerprint; refusing to pack unverified art.")
    left, top, crop_w, crop_h = crop_box

    # Always render fresh ground-only canvas, full static alignment reference, and building layers from current map data.
    earth_canvas, _full_canvas, old_crop, bldg, bldg_h, bldg_total_a, last_order, fingerprint = render_static_scene_and_buffers(
        work_root, kind, scene_id, crop_box
    )
    fp_hex = format_fingerprint(fingerprint)
    if expected_fingerprint.lower() != fp_hex:
        raise SystemExit(
            f"[{kind} {scene_id}] Map fingerprint mismatch: expected {expected_fingerprint}, "
            f"current map data has {fp_hex}. Re-export and update artwork before packing."
        )

    hd_im = Image.open(hd_image_path).convert("RGB").resize((crop_w, crop_h), Image.Resampling.LANCZOS)
    old_arr = np.asarray(old_crop)
    hd_arr = np.asarray(hd_im)

    dx_shift, dy_shift = estimate_global_shift(old_arr, hd_arr)
    print(f"[{kind} {scene_id}] Global alignment shift: dx={dx_shift} px, dy={dy_shift} px, fp={fp_hex}")
    if abs(dx_shift) > 24 or abs(dy_shift) > 24:
        raise SystemExit(f"Alignment shift too large ({dx_shift}, {dy_shift}); regenerate pixel-aligned HD image.")
    hd_shifted, _shift_mask = shift_rgb_and_mask(hd_arr, dx_shift, dy_shift)
    hd_shifted_f = hd_shifted.astype(np.float32)

    # 1. Build pure ground-only HD backdrop so every building is composited exactly once (in the depth-ordered occluder pass).
    # Erode open-ground seeds by a 7 px safety margin around building silhouettes so remastered building edges
    # that expand slightly past the classic mask (e.g. bed/doorway slivers) never leak into the ground backdrop.
    earth_arr = np.asarray(earth_canvas.convert("RGB"), dtype=np.float32).copy()
    feather_2d = make_valid_feather_mask(crop_w, crop_h, dx_shift, dy_shift, margin=feather_margin)
    bldg_a_crop = bldg_total_a[top : top + crop_h, left : left + crop_w]
    bldg_margin_crop = (
        np.asarray(Image.fromarray((bldg_a_crop > 0).astype(np.uint8) * 255, "L").filter(ImageFilter.MaxFilter(15))) > 0
    )
    ground_valid = (~bldg_margin_crop) & (feather_2d > 0.0)
    earth_crop = earth_arr[top : top + crop_h, left : left + crop_w]
    hd_ground_clean, ground_filled = dilate_pure_rgb(
        hd_shifted_f, ground_valid, bldg_margin_crop, max_iters=max(crop_w, crop_h)
    )
    hd_ground_crop = np.where(ground_filled[..., None], hd_ground_clean, earth_crop)

    backdrop_arr = earth_arr.copy()
    backdrop_arr[top : top + crop_h, left : left + crop_w] = (
        hd_ground_crop * feather_2d[..., None] + earth_crop * (1.0 - feather_2d[..., None])
    )
    backdrop_u8 = np.clip(backdrop_arr, 0, 255).astype(np.uint8)
    full_hd_canvas = Image.fromarray(backdrop_u8, "RGB")

    # Keep unfeathered aligned HD pixels and unfeathered HD ground for single-feather occluder extraction.
    hd_aligned_full = earth_arr.copy()
    hd_aligned_full[top : top + crop_h, left : left + crop_w] = hd_shifted_f
    hd_ground_full = earth_arr.copy()
    hd_ground_full[top : top + crop_h, left : left + crop_w] = hd_ground_crop
    feather_full = np.zeros((CANVAS_H, CANVAS_W), dtype=np.float32)
    feather_full[top : top + crop_h, left : left + crop_w] = feather_2d

    scene_group = "battle-scene-hd" if kind == "battle" else "smap-scene-hd"
    scene_zip = work_root / "resource" / f"{scene_group}.zip"

    # Build/merge index.txt and fingerprint.txt for *-scene-hd.zip
    existing_index: dict[int, tuple[int, int]] = {}
    if scene_zip.is_file():
        with zipfile.ZipFile(scene_zip, "r") as zin:
            if "index.txt" in zin.namelist():
                for line in zin.read("index.txt").decode("utf-8", errors="replace").splitlines():
                    m = re.match(r"\s*(\d+)\s*:\s*(-?\d+)\s*,\s*(-?\d+)", line)
                    if m:
                        existing_index[int(m.group(1))] = (int(m.group(2)), int(m.group(3)))
    existing_index[scene_id] = (0, 0)
    index_txt = "\n".join(f"{k}: {v[0]}, {v[1]}" for k, v in sorted(existing_index.items())) + "\n"
    fp_bytes = merge_fingerprint_txt(scene_zip, scene_id, fingerprint)

    scene_bytes = encode_webp(full_hd_canvas, WEBP_QUALITY)
    update_zip_entry(
        scene_zip,
        {
            f"{scene_id}.webp": scene_bytes,
            "index.txt": index_txt.encode("utf-8"),
            "fingerprint.txt": fp_bytes,
        },
    )
    print(f"Wrote {scene_zip} entry {scene_id}.webp ({len(scene_bytes) / 1024:.1f} KiB)")

    # 2. Extract full-canvas per-cell cropped foreground occluder sprites into *-occluders-<id>.zip.
    # Walk in exact back-to-front painter's order while maintaining running_bg (exact composite of the
    # ground backdrop plus all strictly deeper occluders) so high-alpha edges un-blend against the real
    # underlying layers rather than subtracting bare ground when a deeper building sits behind them.
    occ_group = f"battle-occluders-{scene_id}" if kind == "battle" else f"smap-occluders-{scene_id}"
    occ_zip = work_root / "resource" / f"{occ_group}.zip"

    rate = TILE_W // 18  # 2
    running_bg = hd_ground_full.copy()
    occ_entries: dict[str, bytes] = {}
    occ_futures: dict[int, object] = {}
    occ_index_by_cid: dict[int, tuple[int, int]] = {}
    smap = SmapReader(work_root / "resource" / "smap.zip")
    try:
        with ThreadPoolExecutor() as pool:
            order_idx = 0
            for s in range(0, COORD_COUNT * 2 - 1):
                for gx in range(max(0, s - (COORD_COUNT - 1)), min(COORD_COUNT - 1, s) + 1):
                    gy = s - gx
                    tid = int(bldg[gy, gx])
                    if tid <= 0:
                        continue
                    im = smap.get(tid)
                    if im is None:
                        continue
                    this_order = order_idx
                    order_idx += 1

                    anchor_x, anchor_y = pos_whole(gx, gy)
                    bh = int(bldg_h[gy, gx]) * rate
                    sdx, sdy = smap.offset(tid)
                    world_lx = anchor_x - sdx
                    world_ty = anchor_y - sdy - bh

                    sl, st = max(0, -world_lx), max(0, -world_ty)
                    dl, dt = max(0, world_lx), max(0, world_ty)
                    cw = min(CANVAS_W - dl, im.width - sl)
                    ch = min(CANVAS_H - dt, im.height - st)
                    if cw <= 0 or ch <= 0:
                        continue
                    sub_rgba_full = np.asarray(im.crop((sl, st, sl + cw, st + ch)))
                    sub_a_full = sub_rgba_full[:, :, 3]
                    ys, xs = np.where(sub_a_full > 0)
                    if ys.size == 0:
                        continue
                    ry0, ry1 = int(ys.min()), int(ys.max()) + 1
                    rx0, rx1 = int(xs.min()), int(xs.max()) + 1

                    wx0, wy0 = dl + rx0, dt + ry0
                    wx1, wy1 = dl + rx1, dt + ry1
                    src_rgb = sub_rgba_full[ry0:ry1, rx0:rx1, :3].astype(np.float32)
                    sub_alpha = sub_a_full[ry0:ry1, rx0:rx1]
                    f_patch = feather_full[wy0:wy1, wx0:wx1]
                    last_order_patch = last_order[wy0:wy1, wx0:wx1]

                    if np.any(f_patch > 0.0):
                        # Seed from unfeathered aligned HD pixels so the crop feather is applied exactly once.
                        hd_patch = hd_aligned_full[wy0:wy1, wx0:wx1]
                        bg_patch = running_bg[wy0:wy1, wx0:wx1]
                        visible = sub_alpha > 0
                        # Frontmost high-alpha pixels (>= 192) retain exact foreground detail; un-blend any small
                        # (1 - a) contribution against running_bg (ground + deeper occluders) so single-pass
                        # runtime compositing reproduces hd_patch accurately.
                        seed_mask = (sub_alpha >= 192) & (last_order_patch == this_order) & (f_patch > 0.0)
                        if np.any(seed_mask):
                            a_f = np.maximum(sub_alpha.astype(np.float32) / 255.0, 192.0 / 255.0)[..., None]
                            unblended = np.clip((hd_patch - (1.0 - a_f) * bg_patch) / a_f, 0.0, 255.0)
                            seed_rgb = np.where((sub_alpha == 255)[..., None], hd_patch, unblended)
                            hd_clean, filled = dilate_pure_rgb(seed_rgb, seed_mask, visible & (f_patch > 0.0))
                            hd_fg = np.where(filled[..., None], hd_clean, src_rgb)
                        else:
                            hd_fg = src_rgb
                        clean_rgb = np.clip(
                            hd_fg * f_patch[..., None] + src_rgb * (1.0 - f_patch[..., None]), 0.0, 255.0
                        ).astype(np.uint8)
                    else:
                        hd_fg = src_rgb
                        clean_rgb = sub_rgba_full[ry0:ry1, rx0:rx1, :3]

                    a_norm = (sub_alpha.astype(np.float32) / 255.0)[..., None]
                    running_bg[wy0:wy1, wx0:wx1] = hd_fg * a_norm + running_bg[wy0:wy1, wx0:wx1] * (1.0 - a_norm)

                    sub_im = Image.fromarray(np.dstack([clean_rgb, sub_alpha]), "RGBA")
                    cid_int = gy * COORD_COUNT + gx
                    occ_futures[cid_int] = pool.submit(encode_webp, sub_im, WEBP_QUALITY)
                    occ_index_by_cid[cid_int] = (anchor_x - wx0, anchor_y - wy0)
            for cid_int in sorted(occ_futures):
                occ_entries[f"{cid_int}.webp"] = occ_futures[cid_int].result()
    finally:
        smap.close()

    occ_index_lines = [f"{cid}: {dx}, {dy}" for cid, (dx, dy) in sorted(occ_index_by_cid.items())]

    occ_entries["index.txt"] = ("\n".join(occ_index_lines) + "\n").encode("utf-8")
    occ_entries["fingerprint.txt"] = f"{scene_id}: {fp_hex}\n".encode("utf-8")
    if occ_zip.is_file():
        occ_zip.unlink()
    update_zip_entry(occ_zip, occ_entries)
    print(
        f"Wrote {occ_zip} with {len(occ_index_lines)} full-canvas per-cell occluders "
        f"({occ_zip.stat().st_size / 1024:.1f} KiB)"
    )
    return 0


def cmd_pack(args: argparse.Namespace) -> int:
    work_root = args.work_root.resolve()
    if args.manifest_entry:
        manifest = json.loads(args.manifest.resolve().read_text(encoding="utf-8"))
        scenes = manifest["classic_scenes"]
        entries = list(scenes.keys()) if args.manifest_entry == "all" else [args.manifest_entry]
        for key in entries:
            spec = scenes[key]
            if "source_fingerprint" not in spec:
                raise SystemExit(f"Manifest entry '{key}' is missing required 'source_fingerprint'.")
            hd_path = args.hd_image.resolve() if args.hd_image else (ROOT / spec["source_image"]).resolve()
            pack_classic_scene(
                work_root=work_root,
                kind=spec["kind"],
                scene_id=int(spec["scene_id"]),
                crop_box=tuple(int(v) for v in spec["crop_box"]),
                hd_image_path=hd_path,
                expected_fingerprint=str(spec["source_fingerprint"]),
                feather_margin=int(spec.get("feather_margin", args.feather_margin)),
            )
        return 0

    if not args.meta or not args.hd_image:
        raise SystemExit("Provide either --manifest-entry or both --meta and --hd-image.")

    meta = np.load(args.meta)
    if "fingerprint" not in meta.files:
        raise SystemExit(f"Metadata file {args.meta} is missing required 'fingerprint'; re-export before packing.")
    kind = str(meta["kind"].item())
    scene_id = int(meta["scene_id"].item())
    crop_box = tuple(int(v) for v in meta["crop_box"])
    expected_fp = str(meta["fingerprint"].item())
    return pack_classic_scene(
        work_root=work_root,
        kind=kind,
        scene_id=scene_id,
        crop_box=crop_box,
        hd_image_path=args.hd_image.resolve(),
        expected_fingerprint=expected_fp,
        feather_margin=args.feather_margin,
    )


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Export and pack pixel-aligned HD 2D scenes + per-cell occluders")
    parser.add_argument("--work-root", type=Path, default=DEFAULT_WORK_ROOT)
    parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_exp = sub.add_parser("export")
    g = p_exp.add_mutually_exclusive_group(required=True)
    g.add_argument("--battlefield", type=int)
    g.add_argument("--submap", type=int)
    p_exp.add_argument("--left", type=int, required=True)
    p_exp.add_argument("--top", type=int, required=True)
    p_exp.add_argument("--width", type=int, default=1600)
    p_exp.add_argument("--height", type=int, default=900)
    p_exp.add_argument("--out-dir", type=Path, required=True)

    p_pack = sub.add_parser("pack")
    p_pack.add_argument("--manifest-entry", help="Key in tools/hd_scene_manifest.json classic_scenes, or 'all'")
    p_pack.add_argument("--meta", type=Path)
    p_pack.add_argument("--hd-image", type=Path)
    p_pack.add_argument("--feather-margin", type=int, default=40)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.cmd == "export":
        return cmd_export(args)
    return cmd_pack(args)


if __name__ == "__main__":
    raise SystemExit(main())
