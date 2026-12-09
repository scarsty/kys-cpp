#!/usr/bin/env python3
"""Build pixel-aligned HD Classic 2D scene assets and per-cell foreground occluders.

Workflow:
  1. Export an exact native-resolution static render + per-pixel cell depth buffer:
       python tools/build_hd_scene_assets.py export --battlefield 23 --out-dir tmp/hd_f23
       python tools/build_hd_scene_assets.py export --submap 53 --out-dir tmp/hd_sub53
  2. Enhance the exported `*_old_static.png` via pixel-aligned image-to-image remastering
     (preserving exact wall/pillar/prop/foliage pixel coordinates).
  3. Pack the full 4608x2304 HD background (`battle-scene-hd` / `smap-scene-hd`) and
     per-cell cropped foreground occluders (`battle-occluders-<id>.zip` /
     `smap-occluders-<id>.zip`, indexed by `cell_id = y * 64 + x`) at WebP Q80:
       python tools/build_hd_scene_assets.py pack --meta tmp/hd_f23/meta.npz --hd-image ...
"""
from __future__ import annotations

import argparse
import array
import io
import re
import tempfile
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_WORK_ROOT = ROOT / "work" / "game-dev"

COORD_COUNT = 64
TILE_W = 36
TILE_H = 18
CANVAS_W = COORD_COUNT * TILE_W * 2  # 4608
CANVAS_H = COORD_COUNT * TILE_H * 2  # 2304
WEBP_QUALITY = 80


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


def load_battlefield_layers(work_root: Path, battlefield_id: int) -> tuple[np.ndarray, np.ndarray]:
    idx = array.array("i")
    idx.frombytes((work_root / "resource" / "warfld.idx").read_bytes())
    grp = read_zip_or_file(work_root / "resource" / "warfld.grp")
    offsets = [0] + list(idx)
    rec = grp[offsets[battlefield_id] : offsets[battlefield_id + 1]]
    vals = array.array("h")
    vals.frombytes(rec[: COORD_COUNT * COORD_COUNT * 2 * 2])
    arr = np.array(vals, dtype=np.int16).reshape(2, COORD_COUNT, COORD_COUNT)
    return arr[0] // 2, arr[1] // 2


def load_submap_layers(work_root: Path, submap_id: int) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    sdata = read_zip_or_file(work_root / "save" / "allsin.grp")
    s_len = COORD_COUNT * COORD_COUNT * 6 * 2
    vals = array.array("h")
    vals.frombytes(sdata[submap_id * s_len : (submap_id + 1) * s_len])
    arr = np.array(vals, dtype=np.int16).reshape(6, COORD_COUNT, COORD_COUNT)
    earth = arr[0] // 2
    bldg = arr[1] // 2
    decor = arr[2] // 2
    bldg_h = arr[4]
    decor_h = arr[5]
    return earth, bldg, decor, bldg_h, decor_h


def load_existing_earth_canvas(work_root: Path, kind: str, scene_id: int, smap: SmapReader, earth_grid: np.ndarray) -> Image.Image:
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
) -> tuple[Image.Image, Image.Image, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Render full 4608x2304 base static scene plus crop + per-pixel cell/depth buffers."""
    smap = SmapReader(work_root / "resource" / "smap.zip")
    try:
        if kind == "battle":
            earth, bldg = load_battlefield_layers(work_root, scene_id)
            decor = np.zeros_like(bldg)
            bldg_h = np.zeros_like(bldg)
            decor_h = np.zeros_like(bldg)
        else:
            earth, bldg, decor, bldg_h, decor_h = load_submap_layers(work_root, scene_id)

        full_canvas = load_existing_earth_canvas(work_root, kind, scene_id, smap, earth)
        left, top, crop_w, crop_h = crop_box
        depth_buf = np.zeros((crop_h, crop_w), dtype=np.int16)
        cell_x_buf = np.full((crop_h, crop_w), -1, dtype=np.int16)
        cell_y_buf = np.full((crop_h, crop_w), -1, dtype=np.int16)
        rate = TILE_W // 18  # 2

        for s in range(0, COORD_COUNT * 2 - 1):
            for x in range(max(0, s - (COORD_COUNT - 1)), min(COORD_COUNT - 1, s) + 1):
                y = s - x
                px, py = pos_whole(x, y)
                bh = int(bldg_h[y, x]) * rate
                dh = int(decor_h[y, x]) * rate
                items = [(int(bldg[y, x]), bh)]
                if kind == "submap":
                    items.append((int(decor[y, x]), dh))
                for tid, h_off in items:
                    if tid <= 0:
                        continue
                    im = smap.get(tid)
                    if im is None:
                        continue
                    dx, dy = smap.offset(tid)
                    world_lx = px - dx
                    world_ty = py - dy - h_off
                    paste_clipped(full_canvas, im, world_lx, world_ty)

                    # Record per-pixel cell ownership inside the crop region
                    lx = world_lx - left
                    ty = world_ty - top
                    sl, st = max(0, -lx), max(0, -ty)
                    dl, dt = max(0, lx), max(0, ty)
                    cw = min(crop_w - dl, im.width - sl)
                    ch = min(crop_h - dt, im.height - st)
                    if cw <= 0 or ch <= 0:
                        continue
                    sub_a = np.array(im.crop((sl, st, sl + cw, st + ch)))[:, :, 3]
                    opaque = sub_a > 64
                    depth_buf[dt : dt + ch, dl : dl + cw][opaque] = s
                    cell_x_buf[dt : dt + ch, dl : dl + cw][opaque] = x
                    cell_y_buf[dt : dt + ch, dl : dl + cw][opaque] = y

        crop_im = full_canvas.crop((left, top, left + crop_w, top + crop_h)).convert("RGB")
        return full_canvas, crop_im, depth_buf, cell_x_buf, cell_y_buf, bldg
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


def shift_rgb(arr: np.ndarray, dx: int, dy: int) -> np.ndarray:
    if dx == 0 and dy == 0:
        return arr
    h, w, _ = arr.shape
    out = arr.copy()
    x0_dst, x1_dst = max(0, dx), min(w, w + dx)
    y0_dst, y1_dst = max(0, dy), min(h, h + dy)
    x0_src, y0_src = max(0, -dx), max(0, -dy)
    out[y0_dst:y1_dst, x0_dst:x1_dst] = arr[y0_src : y0_src + (y1_dst - y0_dst), x0_src : x0_src + (x1_dst - x0_dst)]
    return out


def make_feather_mask(w: int, h: int, margin: int = 48) -> np.ndarray:
    ys = np.arange(h, dtype=np.float32)
    xs = np.arange(w, dtype=np.float32)
    wy = np.minimum(np.minimum(ys / margin, (h - 1 - ys) / margin), 1.0)
    wx = np.minimum(np.minimum(xs / margin, (w - 1 - xs) / margin), 1.0)
    return np.clip(wy[:, None] * wx[None, :], 0.0, 1.0)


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

    full_canvas, crop_im, depth_buf, cell_x_buf, cell_y_buf, bldg = render_static_scene_and_buffers(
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
        depth_buf=depth_buf,
        cell_x_buf=cell_x_buf,
        cell_y_buf=cell_y_buf,
        bldg_grid=bldg,
    )
    print(f"Exported {crop_path} ({crop_im.size}) and {meta_path}")
    return 0


def cmd_pack(args: argparse.Namespace) -> int:
    work_root = args.work_root.resolve()
    meta = np.load(args.meta)
    kind = str(meta["kind"].item())
    scene_id = int(meta["scene_id"].item())
    left, top, crop_w, crop_h = [int(v) for v in meta["crop_box"]]
    cell_x_buf = meta["cell_x_buf"]
    cell_y_buf = meta["cell_y_buf"]

    # Re-render full 4608x2304 original static canvas so margins outside crop blend smoothly
    full_canvas, old_crop, _, _, _, _ = render_static_scene_and_buffers(
        work_root, kind, scene_id, (left, top, crop_w, crop_h)
    )
    hd_im = Image.open(args.hd_image).convert("RGB").resize((crop_w, crop_h), Image.LANCZOS)
    old_arr = np.array(old_crop)
    hd_arr = np.array(hd_im)

    dx_shift, dy_shift = estimate_global_shift(old_arr, hd_arr)
    print(f"[{kind} {scene_id}] Global alignment shift: dx={dx_shift} px, dy={dy_shift} px")
    if abs(dx_shift) > 24 or abs(dy_shift) > 24:
        raise SystemExit(f"Alignment shift too large ({dx_shift}, {dy_shift}); regenerate pixel-aligned HD image.")
    hd_arr = shift_rgb(hd_arr, dx_shift, dy_shift)

    # 1. Composite feathered HD patch onto full 4608x2304 scene canvas
    full_arr = np.array(full_canvas.convert("RGB"), dtype=np.float32)
    feather = make_feather_mask(crop_w, crop_h, margin=args.feather_margin)[:, :, None]
    dst_region = full_arr[top : top + crop_h, left : left + crop_w]
    full_arr[top : top + crop_h, left : left + crop_w] = hd_arr.astype(np.float32) * feather + dst_region * (1.0 - feather)
    full_hd_u8 = np.clip(full_arr, 0, 255).astype(np.uint8)
    full_hd_canvas = Image.fromarray(full_hd_u8, "RGB")

    scene_group = "battle-scene-hd" if kind == "battle" else "smap-scene-hd"
    scene_zip = work_root / "resource" / f"{scene_group}.zip"

    # Build/merge index.txt for *-scene-hd.zip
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

    scene_bytes = encode_webp(full_hd_canvas, WEBP_QUALITY)
    update_zip_entry(scene_zip, {f"{scene_id}.webp": scene_bytes, "index.txt": index_txt.encode("utf-8")})
    print(f"Wrote {scene_zip} entry {scene_id}.webp ({len(scene_bytes) / 1024:.1f} KiB)")

    # 2. Extract per-cell cropped HD foreground occluder sprites into *-occluders-<id>.zip
    occ_group = f"battle-occluders-{scene_id}" if kind == "battle" else f"smap-occluders-{scene_id}"
    occ_zip = work_root / "resource" / f"{occ_group}.zip"

    # Find all unique occupied (x, y) cells inside the HD crop
    valid_mask = cell_x_buf >= 0
    cell_ids = np.where(valid_mask, cell_y_buf.astype(np.int32) * COORD_COUNT + cell_x_buf.astype(np.int32), -1)
    unique_ids = np.unique(cell_ids[valid_mask])

    occ_entries: dict[str, bytes] = {}
    occ_index_lines: list[str] = []
    for cid in unique_ids:
        cid_int = int(cid)
        gy, gx = divmod(cid_int, COORD_COUNT)
        cmask = cell_ids == cid_int
        ys, xs = np.where(cmask)
        if ys.size < 4:
            continue
        y0, y1 = int(ys.min()), int(ys.max()) + 1
        x0, x1 = int(xs.min()), int(xs.max()) + 1

        world_x0 = left + x0
        world_y0 = top + y0
        # Sample from the exact post-feathered full_hd_u8 canvas so every occluder pixel matches background 100%
        sub_rgb = full_hd_u8[world_y0 : world_y0 + (y1 - y0), world_x0 : world_x0 + (x1 - x0)]
        sub_alpha = np.where(cmask[y0:y1, x0:x1], 255, 0).astype(np.uint8)
        sub_im = Image.fromarray(np.dstack([sub_rgb, sub_alpha]), "RGBA")

        anchor_x, anchor_y = pos_whole(gx, gy)
        dx = anchor_x - world_x0
        dy = anchor_y - world_y0
        occ_entries[f"{cid_int}.webp"] = encode_webp(sub_im, WEBP_QUALITY)
        occ_index_lines.append(f"{cid_int}: {dx}, {dy}")

    occ_entries["index.txt"] = ("\n".join(occ_index_lines) + "\n").encode("utf-8")
    if occ_zip.is_file():
        occ_zip.unlink()
    update_zip_entry(occ_zip, occ_entries)
    print(f"Wrote {occ_zip} with {len(occ_index_lines)} per-cell HD occluders ({occ_zip.stat().st_size / 1024:.1f} KiB)")
    return 0


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Export and pack pixel-aligned HD 2D scenes + per-cell occluders")
    parser.add_argument("--work-root", type=Path, default=DEFAULT_WORK_ROOT)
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
    p_pack.add_argument("--meta", type=Path, required=True)
    p_pack.add_argument("--hd-image", type=Path, required=True)
    p_pack.add_argument("--feather-margin", type=int, default=40)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.cmd == "export":
        return cmd_export(args)
    return cmd_pack(args)


if __name__ == "__main__":
    raise SystemExit(main())
