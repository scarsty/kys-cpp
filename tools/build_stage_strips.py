"""Pack wuxia stage strip banners into work/game-dev/resource/chess-stage-strips.zip (WebP Q80)."""

from __future__ import annotations

import io
import os
import pathlib
import zipfile
from PIL import Image, ImageDraw

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE_DIR = REPO_ROOT.parent / "asset-sources" / "stage-strips"
TMP_ZIP = REPO_ROOT / "tmp" / "chess-stage-strips.zip.tmp"
OUTPUT_ZIP = REPO_ROOT / "work" / "game-dev" / "resource" / "chess-stage-strips.zip"

STRIPS = [
    (0, "strip_0_leigu_spring.jpg"),
    (1, "strip_1_jiangnan_riverside.jpg"),
    (2, "strip_2_songshan_autumn.jpg"),
    (3, "strip_3_snow_peak.jpg"),
    (4, "strip_4_palace_finale.jpg"),
    (5, "strip_5_sanctum_gauntlet.jpg"),
    (6, "strip_6_peach_valley.png"),
    (7, "strip_7_star_terrace.png"),
]

TARGET_W = 960
TARGET_H = 144


def crop_and_grade(src: Image.Image, focus: float = 0.42) -> Image.Image:
    rgb = src.convert("RGBA")
    w, h = rgb.size
    target_ratio = TARGET_W / TARGET_H
    crop_h = max(1, min(h, int(round(w / target_ratio))))
    # Bias slightly above center so horizon, rooflines, and canopies stay framed cleanly.
    top = max(0, min(h - crop_h, int(round((h - crop_h) * focus))))
    cropped = rgb.crop((0, top, w, top + crop_h)).resize((TARGET_W, TARGET_H), Image.Resampling.LANCZOS)

    # Apply a subtle warm-charcoal readability gradient (stronger on the left for Act title text).
    overlay = Image.new("RGBA", (TARGET_W, TARGET_H), (0, 0, 0, 0))
    draw = ImageDraw.Draw(overlay)
    for x in range(TARGET_W):
        t = x / float(TARGET_W - 1)
        if t < 0.25:
            alpha = int(175 - (t / 0.25) * 65)
        elif t < 0.80:
            alpha = 110
        else:
            alpha = int(110 + ((t - 0.80) / 0.20) * 55)
        draw.line([(x, 0), (x, TARGET_H)], fill=(18, 16, 15, alpha))
    return Image.alpha_composite(cropped, overlay).convert("RGB")


def main() -> None:
    for _, filename in STRIPS:
        src_path = SOURCE_DIR / filename
        if not src_path.exists():
            raise FileNotFoundError(f"Missing stage strip source: {src_path}")

    TMP_ZIP.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT_ZIP.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(TMP_ZIP, "w", compression=zipfile.ZIP_STORED) as zf:
        for idx, filename in STRIPS:
            src_path = SOURCE_DIR / filename
            with Image.open(src_path) as img:
                # The full moon sits higher than the rooflines in the other paintings.
                graded = crop_and_grade(img, 0.24 if idx == 7 else 0.42)
                buf = io.BytesIO()
                graded.save(buf, format="WEBP", quality=80, method=6)
                zf.writestr(f"{idx}.webp", buf.getvalue())
    os.replace(TMP_ZIP, OUTPUT_ZIP)
    print(f"Packed {len(STRIPS)} stage strips -> {OUTPUT_ZIP}")


if __name__ == "__main__":
    main()
