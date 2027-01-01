"""Compare deterministic KYS Dragon CLI maps with KYS-CPP's real 4x renderer."""
import argparse
import json
from pathlib import Path
import subprocess

from PIL import Image, ImageChops

# Dragon uses (row, column). Match its actual arrival and player frame, not
# the path request, since the avatar can stop at an entrance along the route.
ROUTE = [(267, 220), (333, 225), (60, 58), (330, 83), (375, 365), (435, 256)]
ROOT = Path(__file__).resolve().parents[1]


def capture_reference(args, folder):
    intro = (args.dragon / "examples/qingcheng.jsonl").read_text("utf-8").splitlines()[:6]
    route = [json.dumps({"tool": "navigate", "arguments": {"x": x, "y": y}}) for x, y in ROUTE]
    steps = [3, *range(6, len(intro) + len(route) + 1)]
    select = ["--scene-views", "--battle-views"] if args.all else [
        "--scene-views=0,16,54,65,70", "--scene-at", "31,9", "--battle-views=0,28"]
    command = [args.cli, "--mod", args.mod, "--save-dir", folder.parent / "slots",
               "--capture", folder, "--steps", ",".join(map(str, steps)), "--size", args.size,
               "--at-ms", str(args.at_ms), "--light", args.light, "--weather", args.weather, *select]
    if args.no_details:
        command.append("--no-details")
    if args.no_reflections:
        command.append("--no-reflections")
    with (folder.parent / "dragon.log").open("wb") as log:
        subprocess.run(command, input=("\n".join(intro + route) + "\n").encode("utf-8"),
                       stdout=log, check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))


def camera(row):
    for key in ("sceneView", "world", "battleView"):
        if key not in row:
            continue
        view = row[key]
        result = [key.removesuffix("View")]
        if "id" in view:
            result.append(str(view["id"]))
        result.extend((str(view["y"]), str(view["x"])))
        if "player" in view:
            result.extend(("--actor", str(view["player"])))
        return result
    return None


def compare(reference, actual):
    with Image.open(reference) as a, Image.open(actual) as b:
        if a.size != b.size:
            raise ValueError(f"Unequal frame sizes in {reference.name}")
        diff = ImageChops.difference(a.convert("RGB"), b.convert("RGB"))
    r, g, b = diff.split()
    high = ImageChops.lighter(ImageChops.lighter(r, g), b)
    large = high.point(lambda n: 255 if n > 8 else 0)
    total = sum((i % 256) * count for i, count in enumerate(diff.histogram()))
    return dict(maxChannel=high.getextrema()[1], meanChannel=round(total / (3 * diff.width * diff.height), 6),
                pixelsOver8=large.histogram()[255], bounds=large.getbbox())


def write_report(folder, rows, conditions):
    # Keep the original PNGs beside the HTML. Inline the measurements so that
    # the report also opens directly from disk without a server or fetch().
    template = Path(__file__).with_suffix(".html").read_text("utf-8")
    data = json.dumps(dict(rows=rows, conditions=conditions)).replace("<", "\\u003c")
    (folder / "comparison.html").write_text(template.replace("/* RESULTS */", data), "utf-8")


def run(args):
    reference, output = args.out / "dragon", args.out / "kys-cpp"
    args.out.mkdir(parents=True, exist_ok=False)
    capture_reference(args, reference)
    output.mkdir()
    results = []
    with (args.out / "kys-cpp.log").open("wb") as log:
        for line in (reference / "frames.jsonl").read_text("utf-8").splitlines():
            row = json.loads(line)
            coords = camera(row)
            if coords is None:
                continue
            sky = row["environment"]
            dst = output / row["file"]
            command = [args.exe, args.game, "--capture-map", dst, *coords, "--light", sky["light"],
                       "--weather", sky["weather"], "--at-ms", str(sky["timeMs"]),
                       "--size", f"{row['width']}x{row['height']}"]
            if not sky["reflections"]:
                command.append("--no-reflections")
            if not sky["details"]:
                command.append("--no-details")
            subprocess.run(command, stdout=log, stderr=log, check=True,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            result = dict(file=dst.name, camera=coords, **compare(reference / dst.name, dst))
            results.append(result)
            if result["pixelsOver8"]:
                print(dst.name, "pixels over 8:", result["pixelsOver8"], "bounds:", result["bounds"])
    if not results:
        raise RuntimeError("No matching map frames")
    (args.out / "comparison.json").write_text(json.dumps(results, indent=2) + "\n", "utf-8")
    conditions = [args.size, args.light, args.weather, f"{args.at_ms} ms"]
    if args.no_details:
        conditions.append("details off")
    if args.no_reflections:
        conditions.append("reflections off")
    write_report(args.out, results, " · ".join(conditions))
    print(args.out / "comparison.html")
    print(f"{len(results)} frames, {sum(r['maxChannel'] == 0 for r in results)} exact, "
          f"{sum(r['maxChannel'] <= 2 for r in results)} within 2/255 per channel.")
    print("Scene previews in Dragon follow the opening script. KYS-CPP reads the unmodified initial events.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dragon", type=Path, help="KYS Dragon checkout")
    parser.add_argument("game", type=Path, help="installed KYS-CPP 4x game-dragon directory")
    parser.add_argument("out", type=Path, help="new, empty output path")
    parser.add_argument("--cli", type=Path, help="override Dragon build/Release/kys_cli.exe")
    parser.add_argument("--mod", type=Path, help="override Dragon output/game-dragon")
    parser.add_argument("--exe", type=Path, default=ROOT / "x64/Release/kys.exe")
    parser.add_argument("--light", default="night")
    parser.add_argument("--weather", default="rain")
    parser.add_argument("--at-ms", type=int, default=3456)
    parser.add_argument("--size", default="1280x720")
    parser.add_argument("--no-details", action="store_true")
    parser.add_argument("--no-reflections", action="store_true")
    parser.add_argument("--all", action="store_true", help="all scenes and battlefields at Dragon's default cameras")
    args = parser.parse_args()
    args.cli = args.cli or args.dragon / "build/Release/kys_cli.exe"
    args.mod = args.mod or args.dragon / "output/game-dragon"
    run(args)


if __name__ == "__main__":
    main()
