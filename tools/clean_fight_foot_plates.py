#!/usr/bin/env python3
"""Rebuild fight ZIPs from the original WebPs and their native pixel-art guides.

Usage: .venv/Scripts/python tools/clean_fight_foot_plates.py
Requires Pillow, NumPy and SciPy. The backup directory contains the untouched
fightNNN.zip files and a pixel-art/ subdirectory with same-named 1x PNG archives,
pose-map.json for revised frame banks and fight219-foreground.json for the solid
gray shadows. Only numbered game frames are processed. Intermediate ZIPs are
staged under the repository tmp/ directory for atomic installation.
"""

from __future__ import annotations

import argparse
import copy
import io
import json
import re
import shutil
import struct
import tempfile
from pathlib import Path
from zipfile import ZipFile

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as ndi
from scipy.spatial import ConvexHull

ROOT = Path(__file__).resolve().parents[1]
ORIGINALS = ROOT.parent / "asset-sources/fight-originals"
DESTINATION = ROOT / "work/game-dev/resource/fight"


def anchors(archive):
    if "index.txt" in archive.namelist():
        rows = re.findall(rb"(?m)^\s*(\d+)\s*:\s*(-?\d+)\s*,\s*(-?\d+)", archive.read("index.txt"))
        return {int(i): (int(x), int(y)) for i, x, y in rows}
    if "index.ka" in archive.namelist():
        return dict(enumerate(struct.iter_unpack("<hh", archive.read("index.ka"))))
    return {}


def nearby(mask, radius):
    return ndi.maximum_filter(mask, size=2 * radius + 1, mode="constant")


def hull(mask, margin):
    yy, xx = np.nonzero(mask)
    if len(xx) < 3:
        return nearby(mask, margin)
    points = np.column_stack((xx, yy))
    if np.linalg.matrix_rank(points - points[0]) < 2:
        return nearby(mask, margin)
    vertices = points[ConvexHull(points).vertices]
    canvas = Image.new("L", (mask.shape[1], mask.shape[0]))
    ImageDraw.Draw(canvas).polygon([tuple(map(int, p)) for p in vertices], fill=1)
    return nearby(np.asarray(canvas, dtype=bool), margin)


def projected_shadow(rgb, ink, x, y, outline, origin):
    # These two actors were imported with a larger projected silhouette. In
    # several facings its formerly transparent gaps are solid palette gray.
    gray = 52 if outline else 0
    same = ink & np.all(rgb == gray, axis=2)
    corridor = (x / 66) ** 2 + ((y + 5) / 36) ** 2 <= 1
    if gray == 0:
        # Only the projection is pure black below the shoes. Keep enclosed ink
        # on the fighter and the actual steel blade.
        colored = ink & ~same
        body = ndi.binary_closing(np.pad(colored, 2), np.ones((3, 3), bool))[2:-2, 2:-2]
        exposed = same & ~body
        reach = ndi.binary_propagation(exposed & corridor, mask=nearby(exposed, 3))
        return exposed & reach
    canvas = Image.new("L", (ink.shape[1], ink.shape[0]))
    ImageDraw.Draw(canvas).polygon([(u - origin[0], v - origin[1]) for u, v in outline], fill=1)
    kept = np.asarray(canvas, dtype=bool)
    # Snap the tracing to the native color transitions at its boundary.
    outer = ndi.binary_dilation(~kept, iterations=2)
    inner = ndi.binary_dilation(kept, iterations=2)
    gray_layer = ndi.binary_propagation(same & ~kept, mask=same & outer)
    chroma = np.ptp(rgb, axis=2)
    colored = ink & ((chroma > 12) | (rgb.max(axis=2) > 92))
    colored &= ~np.all(rgb == (36, 112, 164), axis=2)
    kept = (kept & ~gray_layer) | (inner & colored)
    components, count = ndi.label(kept & ink, np.ones((3, 3), bool))
    sizes = np.bincount(components.ravel(), minlength=count + 1)
    actor = sizes[1:].argmax() + 1
    # These are the five colors of the solid cast and its blue matte edge.
    # Other palette entries are authored cloth, steel and skin, including
    # isolated blade highlights that do not touch the actor on the pixel grid.
    shadow_palette = ((np.ptp(rgb, axis=2) == 0) & np.isin(rgb[:, :, 0], (36, 52, 68, 80))) | np.all(
        rgb == (36, 112, 164), axis=2
    )
    paint = ink & ~shadow_palette
    return ink & (components != actor) & shadow_palette & ~nearby(paint, 1)


def stencil(reference, anchor, character, frame, outline=None):
    """Separate exposed dither samples from the actor on the original pixel grid."""
    height, width = reference.shape[:2]
    dx, dy = anchor
    ys = slice(max(0, dy - 65), max(0, min(height, dy + 45)))
    xs = slice(max(0, dx - 100), max(0, min(width, dx + 101)))
    pixels = reference[ys, xs]
    ink = pixels[:, :, 3] > 64
    rgb = pixels[:, :, :3].astype(np.int16)
    yy, xx = np.indices(ink.shape)
    x = xx + xs.start - dx
    y = yy + ys.start - dy
    if character in (218, 219):
        return (ys, xs), ink, projected_shadow(rgb, ink, x, y, outline, (xs.start, ys.start))
    dark = ink & (rgb.max(axis=2) <= 88) & (np.ptp(rgb, axis=2) <= 45)
    # The foot anchor is the world pivot. A lunging stance can place both
    # feet to one side. Use the exposed lattice to locate the actual footprint.
    corridor = (x / 84) ** 2 + ((y + 6) / 37) ** 2 <= 1
    if character in (16, 158, 201, 230, 310, 609):
        corridor &= (abs(x) < 33) & (y >= -22) & (y <= 13)
    if character == 607 and frame % 20 < 3:
        # The staff's narrow flourish touches the ground in these idle poses.
        right = frame < 20 or frame >= 60
        corridor &= (x <= (12 if frame < 20 else 13)) if right else (x >= -14)
        corridor &= y >= -8
    # The 4-connected neighbours of exposed plate samples are transparent.
    # Dark line work can run diagonally but does not fill a two-dimensional
    # checker. Use fully exposed dots to set the envelope for partly covered ones.
    axial = ndi.convolve(ink.astype(np.uint8), [[0, 1, 0], [1, 0, 1], [0, 1, 0]], mode="constant")
    isolated = dark & (axial == 0) & corridor
    density = ndi.uniform_filter(isolated.astype(float), 7, mode="constant") * 49
    seeds = isolated & (density >= 3.9)
    hatch = np.zeros_like(ink)
    if not seeds.any():
        return (ys, xs), ink, hatch
    # Join gaps under the boots, while keeping detached strokes out of the
    # inferred footprint. Color is sampled locally because several banks use
    # different shadows, including compressed, tinted and gray palettes.
    groups, _ = ndi.label(nearby(seeds, 12))
    for label in range(1, groups.max() + 1):
        selected = (groups == label) & seeds
        if np.count_nonzero(selected) < 2:
            continue
        envelope = hull(selected, 6) & corridor
        colors, counts = np.unique(rgb[selected], axis=0, return_counts=True)
        dominant = colors[np.argmax(counts)]
        tolerance = 22 if character == 141 else 4
        same = dark & (np.max(np.abs(rgb - dominant), axis=2) <= tolerance)
        for phase in (0, 1):
            parity = (xx + yy) % 2 == phase
            examples = selected & same & parity
            if not examples.any():
                continue
            local = hull(examples, 6) & envelope
            dots = same & parity & local
            hatch |= dots & (axial <= 2)
    # Trace exposed edge samples to the end of their native checker, including
    # a change of shade where adjacent shoes used different palette entries.
    lattice = np.array(
        [[0, 0, 1, 0, 0], [0, 1, 0, 1, 0], [1, 0, 1, 0, 1], [0, 1, 0, 1, 0], [0, 0, 1, 0, 0]], bool
    )
    edge = dark & (axial <= 1) & corridor & nearby(hatch, 6)
    hatch = ndi.binary_propagation(hatch, structure=lattice, mask=hatch | edge)
    # A continuous black outline may share the checker palette and parity.
    # Keep the middle of a connected stroke at the contour of the boot.
    padded = np.pad(ink, 1)
    through = (padded[1:-1, :-2] & padded[1:-1, 2:]) | (padded[:-2, 1:-1] & padded[2:, 1:-1])
    hatch &= ~through
    if character == 116:
        # The flat gray rim at the underside of this boot sits directly
        # against the lattice. Keep the filled boot interior as foreground.
        below = np.zeros_like(ink)
        below[:-1] = ink[1:]
        rim = np.all(rgb == 188, axis=2) & ink & ~below & nearby(hatch, 1)
        hatch |= rim
    if character in (158, 201):
        lower = ink & (y > -23)
        labels, count = ndi.label(lower, np.ones((3, 3), bool))
        if count:
            sizes = np.bincount(labels[lower], minlength=count + 1)
            hatch &= labels == np.argmax(sizes)
        exposed = hatch & isolated
        # At full reach the boot outline and the loose whip end share ink
        # with the shadow. Require an uninterrupted chain to exposed lattice.
        confirmed = exposed & (ndi.uniform_filter(exposed.astype(float), 5, mode="constant") * 25 >= 3.9)
        if confirmed.any():
            hatch = ndi.binary_propagation(confirmed, structure=lattice, mask=hatch)
            hatch &= ndi.distance_transform_edt(~exposed) <= 2.5
    return (ys, xs), ink, hatch


def plate_mask(image, anchor, reference, character, frame, resting=None, outline=None):
    # The index is authored at 2x even for fight053/58, whose raster is 4x.
    native_anchor = tuple(v // 2 for v in anchor)
    region, ink, hatch = stencil(reference, native_anchor, character, frame, outline)
    if resting is not None:
        # Water passes in front of this stationary robe. Match individual
        # uncovered dots to the same-facing resting pose, even when only
        # one dot survives between two painted splashes.
        _, _, resting_hatch = stencil(resting, native_anchor, character, frame)
        hatch |= resting_hatch & np.all(reference[region] == resting[region], axis=2)
    mask = np.zeros(image.shape[:2], bool)
    if not hatch.any():
        return mask
    ys, xs = region
    if image.shape[0] % reference.shape[0] or image.shape[1] % reference.shape[1]:
        raise ValueError("Reference and sprite grids do not match")
    scale = image.shape[0] // reference.shape[0]
    if scale != image.shape[1] // reference.shape[1]:
        raise ValueError("Reference has a different aspect ratio")
    ys = slice(ys.start * scale, ys.stop * scale)
    xs = slice(xs.start * scale, xs.stop * scale)
    paint = np.repeat(np.repeat(ink & ~hatch, scale, axis=0), scale, axis=1)
    ground = np.repeat(np.repeat(hatch, scale, axis=0), scale, axis=1)
    area = ndi.distance_transform_edt(~ground)
    if paint.any() and character in (201, 226, 229):
        distance, indices = ndi.distance_transform_edt(~paint, return_indices=True)
        level_or_below = np.arange(len(paint))[:, None] >= indices[0]
    else:
        distance = ndi.distance_transform_edt(~paint) if paint.any() else np.full(paint.shape, np.inf)
        level_or_below = False
    pixels = image[ys, xs]
    # The palette dots blur into diagonal bands or a smooth oval in the HD
    # artwork. Clear the fringe while preserving nearer foreground contours.
    alpha = pixels[:, :, 3]
    # Translucent checker tips can be equidistant from ground and paint
    # along or below a boot. Keep dense strokes on the foreground side.
    nearer = (distance > area) | ((distance == area) & (alpha <= 176) & level_or_below)
    clear = ((area <= 3 * scale) | ((alpha <= 12) & (area <= 12 * scale))) & nearer & (alpha != 0)
    # Preserve new colored details painted over the pixel-art silhouettes.
    rgb = pixels[:, :, :3].astype(int)
    if character != 219:
        dark = (rgb.max(axis=2) < 116) & (np.ptp(rgb, axis=2) < 50)
        clear &= dark | (alpha < 32)
    if character == 116:
        # The HD sole crosses the gray guide cells. Its solid coverage and
        # bright edge distinguish the painted sole from the shadow fringe.
        gray = np.all(reference[region][:, :, :3] == 188, axis=2) & ink
        rim = np.repeat(np.repeat(gray & hatch, scale, axis=0), scale, axis=1)
        clear &= ~(rim & (alpha > 238))
    mask[ys, xs] = clear
    return mask


def chunks(data):
    pos = 12
    while pos < len(data):
        kind, size = struct.unpack_from("<4sI", data, pos)
        yield kind, data[pos + 8 : pos + 8 + size]
        pos += 8 + size + (size & 1)


def encode(data, rgba):
    out = io.BytesIO()
    image = Image.fromarray(rgba)
    parts = list(chunks(data))
    if any(kind == b"VP8L" for kind, _ in parts):
        image.save(out, "WEBP", lossless=True, exact=True)
        return out.getvalue()
    # Keep the original quantized VP8 color bitstream. Ask libwebp to
    # compress just the new alpha plane via a temporary lossy container.
    image.save(out, "WEBP", quality=80, method=0)
    alpha = dict(chunks(out.getvalue()))[b"ALPH"]
    if not any(kind == b"ALPH" for kind, _ in parts):
        raise ValueError("Expected a lossy sprite with an alpha plane")
    result = bytearray(b"WEBP")
    for kind, part in parts:
        if kind == b"ALPH":
            part = alpha
        result.extend(struct.pack("<4sI", kind, len(part)) + part)
        if len(part) % 2:
            result.append(0)
    return b"RIFF" + struct.pack("<I", len(result)) + result


def read_rgba(data):
    with Image.open(io.BytesIO(data)) as image:
        return np.array(image.convert("RGBA"))


def changed_frames(archive, source, frame_ids):
    guide_dir = source.parent / "pixel-art"
    poses = json.loads((guide_dir / "pose-map.json").read_text()).get(source.stem, {})
    character = int(source.stem[5:])
    outlines = {}
    if character == 219:
        outlines = json.loads((guide_dir / "fight219-foreground.json").read_text())
    offsets = anchors(archive)
    changes = {}
    with ZipFile(guide_dir / source.name) as guides:
        for frame in frame_ids:
            name = f"{frame}.webp"
            raw = archive.read(name)
            rgba = read_rgba(raw)
            pose = poses.get(str(frame), frame)
            reference = read_rgba(guides.read(f"{pose}.png"))
            resting = None
            if character == 20:
                resting = read_rgba(guides.read(f"{frame // 13 * 13}.png"))
            mask = plate_mask(
                rgba, offsets[frame], reference, character, frame, resting, outlines.get(str(frame))
            )
            if mask.any():
                rgba[:, :, 3][mask] = 0
                changes[name] = encode(raw, rgba)
    return changes


def clean_archive(source, destination):
    with ZipFile(source) as archive:
        frame_ids = [int(Path(n).stem) for n in archive.namelist() if re.fullmatch(r"\d+\.webp", n)]
        changes = changed_frames(archive, source, frame_ids) if frame_ids else {}
        with tempfile.TemporaryDirectory(dir=ROOT / "tmp") as staging:
            temporary = Path(staging) / source.name
            if changes:
                with ZipFile(temporary, "w") as output:
                    output.comment = archive.comment
                    for entry in archive.infolist():
                        payload = changes.get(entry.filename)
                        if payload is None:
                            payload = archive.read(entry)
                        output.writestr(copy.copy(entry), payload)
            else:
                shutil.copyfile(source, temporary)
            temporary.replace(destination)
    return len(changes), len(frame_ids)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ORIGINALS)
    parser.add_argument("--destination", type=Path, default=DESTINATION)
    args = parser.parse_args()
    if args.destination.resolve().is_relative_to(args.source.resolve()):
        parser.error("The output must be outside the backup directory")
    paths = sorted(args.source.glob("fight[0-9][0-9][0-9].zip"))
    if not paths:
        parser.error("No fight archives in the backup directory")
    (ROOT / "tmp").mkdir(exist_ok=True)
    args.destination.mkdir(parents=True, exist_ok=True)
    frames = changed = archives = 0
    for path in paths:
        n, total = clean_archive(path, args.destination / path.name)
        frames += total
        changed += n
        archives += bool(n)
        print(f"{path.name}: {n}/{total}", flush=True)
    print(f"Changed {archives}/{len(paths)} archives and {changed}/{frames} frames")


if __name__ == "__main__":
    main()
