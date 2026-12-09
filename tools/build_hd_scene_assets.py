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
import io
import json
import re
import tempfile
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image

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
) -> tuple[Image.Image, Image.Image, np.ndarray, np.ndarray, np.ndarray, np.ndarray, int]:
    """Render full 4608x2304 base static scene plus crop and full-canvas building ownership/alpha buffers.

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

        full_canvas = load_existing_earth_canvas(work_root, kind, scene_id, smap, earth)
        cell_x_buf = np.full((CANVAS_H, CANVAS_W), -1, dtype=np.int16)
        cell_y_buf = np.full((CANVAS_H, CANVAS_W), -1, dtype=np.int16)
        cell_a_buf = np.zeros((CANVAS_H, CANVAS_W), dtype=np.uint8)
        rate = TILE_W // 18  # 2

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

                # Record full-canvas per-pixel cell ownership and Porter-Duff coverage so soft edges stay occluded.
                sl, st = max(0, -world_lx), max(0, -world_ty)
                dl, dt = max(0, world_lx), max(0, world_ty)
                cw = min(CANVAS_W - dl, im.width - sl)
                ch = min(CANVAS_H - dt, im.height - st)
                if cw <= 0 or ch <= 0:
                    continue
                sub_a = np.asarray(im.crop((sl, st, sl + cw, st + ch)))[:, :, 3]
                vis = sub_a > 0
                if not np.any(vis):
                    continue
                dst_a = cell_a_buf[dt : dt + ch, dl : dl + cw]
                dst_x = cell_x_buf[dt : dt + ch, dl : dl + cw]
                dst_y = cell_y_buf[dt : dt + ch, dl : dl + cw]
                take_owner = vis & ((dst_a == 0) | (sub_a >= 128) | (sub_a >= dst_a))
                dst_x[take_owner] = x
                dst_y[take_owner] = y
                comb_a = 255 - ((255 - sub_a.astype(np.uint16)) * (255 - dst_a.astype(np.uint16)) // 255)
                dst_a[vis] = np.maximum(comb_a[vis], np.maximum(sub_a[vis], dst_a[vis])).astype(np.uint8)

        left, top, crop_w, crop_h = crop_box
        crop_im = full_canvas.crop((left, top, left + crop_w, top + crop_h)).convert("RGB")
        return full_canvas, crop_im, cell_x_buf, cell_y_buf, cell_a_buf, bldg, fingerprint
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
    im.save(buf, format="WEBP", quality=quality, method=6)
    return buf.getvalue()


def cmd_export(args: argparse.Namespace) -> int:
    work_root = args.work_root.resolve()
    out_dir = args.out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    kind = "battle" if args.battlefield is not None else "submap"
    scene_id = args.battlefield if args.battlefield is not None else args.submap
    crop_box = (args.left, args.top, args.width, args.height)

    _full_canvas, crop_im, _cell_x_buf, _cell_y_buf, _cell_a_buf, bldg, fingerprint = render_static_scene_and_buffers(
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

    # Always render fresh full-canvas static art and building ownership/alpha buffers from current map data.
    full_canvas, old_crop, cell_x_buf, cell_y_buf, cell_a_buf, _bldg, fingerprint = render_static_scene_and_buffers(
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

    # 1. Composite feathered HD patch onto full 4608x2304 scene canvas strictly inside valid shifted overlap.
    full_arr = np.asarray(full_canvas.convert("RGB"), dtype=np.float32).copy()
    feather = make_valid_feather_mask(crop_w, crop_h, dx_shift, dy_shift, margin=feather_margin)[:, :, None]
    dst_region = full_arr[top : top + crop_h, left : left + crop_w]
    full_arr[top : top + crop_h, left : left + crop_w] = hd_shifted.astype(np.float32) * feather + dst_region * (1.0 - feather)
    full_hd_u8 = np.clip(full_arr, 0, 255).astype(np.uint8)
    full_hd_canvas = Image.fromarray(full_hd_u8, "RGB")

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

    # 2. Extract full-canvas per-cell cropped foreground occluder sprites into *-occluders-<id>.zip
    occ_group = f"battle-occluders-{scene_id}" if kind == "battle" else f"smap-occluders-{scene_id}"
    occ_zip = work_root / "resource" / f"{occ_group}.zip"

    valid_mask = cell_x_buf >= 0
    cell_ids = np.where(valid_mask, cell_y_buf.astype(np.int32) * COORD_COUNT + cell_x_buf.astype(np.int32), -1)

    # Collect per-cell bounding boxes in a single vectorized pass over all occupied pixels.
    occ_ys, occ_xs = np.where(valid_mask)
    occ_cids = cell_ids[occ_ys, occ_xs]
    order = np.argsort(occ_cids, kind="mergesort")
    occ_cids = occ_cids[order]
    occ_ys = occ_ys[order]
    occ_xs = occ_xs[order]
    unique_ids, starts, counts = np.unique(occ_cids, return_index=True, return_counts=True)

    occ_entries: dict[str, bytes] = {}
    occ_index_lines: list[str] = []
    for cid, start, count in zip(unique_ids, starts, counts):
        cid_int = int(cid)
        gy, gx = divmod(cid_int, COORD_COUNT)
        ys_slice = occ_ys[start : start + count]
        xs_slice = occ_xs[start : start + count]
        y0, y1 = int(ys_slice.min()), int(ys_slice.max()) + 1
        x0, x1 = int(xs_slice.min()), int(xs_slice.max()) + 1

        sub_rgb = full_hd_u8[y0:y1, x0:x1]
        sub_alpha = np.where(cell_ids[y0:y1, x0:x1] == cid_int, cell_a_buf[y0:y1, x0:x1], 0).astype(np.uint8)
        sub_im = Image.fromarray(np.dstack([sub_rgb, sub_alpha]), "RGBA")

        anchor_x, anchor_y = pos_whole(gx, gy)
        dx = anchor_x - x0
        dy = anchor_y - y0
        occ_entries[f"{cid_int}.webp"] = encode_webp(sub_im, WEBP_QUALITY)
        occ_index_lines.append(f"{cid_int}: {dx}, {dy}")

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
