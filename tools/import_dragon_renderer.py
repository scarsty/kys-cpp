"""Refresh only Dragon's map compositor. No game data or art is imported."""
import argparse
from pathlib import Path
import subprocess


HEADERS = """artwork_options assets bands biome environment ground hd_pack interiors
map_geometry map_overlap palette pixels raster_job render_stats resource_handle sprite world"""
SOURCES = "biome environment hd_pack interiors palette sprite world"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path, help="local KYS Dragon checkout")
    parser.add_argument("--check", action="store_true", help="fail on any difference")
    args = parser.parse_args()
    destination = Path(__file__).resolve().parents[1] / "src" / "dragon"
    files = {f"kys_{name}.{ext}": f"src/kys_{name}.{ext}"
             for ext, names in (("h", HEADERS), ("cpp", SOURCES)) for name in names.split()}
    files["android/kys_worker_bands.cpp"] = "src/kys_worker_bands.cpp"
    files["LICENSE"] = "LICENSE"
    for name, relative in files.items():
        # Import committed files for reproducible updates regardless of autocrlf.
        data = subprocess.check_output(["git", "-C", args.checkout, "show", "HEAD:" + relative])
        path = destination / name
        if args.check:
            if path.read_bytes().replace(b"\r\n", b"\n") != data.replace(b"\r\n", b"\n"):
                raise SystemExit(f"Different from Dragon: {relative}")
        else:
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(data)
    print("Dragon map renderer", subprocess.check_output(
        ["git", "-C", args.checkout, "rev-parse", "HEAD"], text=True).strip())


if __name__ == "__main__":
    main()
