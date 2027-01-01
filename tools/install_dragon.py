"""Build a new, local KYS-CPP game directory from game-dragon 2x and the numbered HD kit."""
import argparse
import io
import json
import re
import shutil
import struct
from pathlib import Path
from zipfile import ZipFile

from PIL import Image

# Only the art is interchangeable. Keep KYS-CPP's own maps, events, database and UI.
GROUP = r"resource/(?:smap|mmap|battle|head|item|fight/fight\d+|eft/(?:eft\d+|unassigned))"
STANDARD = re.compile(GROUP + r"/(?:\d+(?:_\d+)?\.(?:png|webp)|(?:fightframe|index)\.(?:ka|txt))")
NUMBERED = re.compile(r"(\d+)(?:_\d+)?\.(?:png|webp)")
SIDECAR = re.compile(
    r"biomes/[\w-]+\.(?:json|webp|png|md)|resource/eft/index\.json|"
    r"resource/head/variants/\d+-[a-z0-9_-]+\.(?:png|webp)|"
    + GROUP + r"/(?:(?:index|anchors)\.json|(?:masks/\d+|variants/\d+|connected/\d+-\d+)\.(?:png|webp))"
)


def dragon_roles():
    """Shared-head choices for this edition, kept in the game's editable INI."""
    choices = {111: "you-ju", 451: "gao-sanniang", 452: "fan-yifei", 453: "lu-zhengping",
               454: "feng-liang", 458: "xie-feng", 459: "shi-huolong", 460: "wang-retainer"}
    for first, last, key in ((441, 446, "soldier"), (447, 450, "palace-guard"), (455, 457, "ding-retainer"),
                             (461, 478, "wood"), (479, 496, "bronze"), (497, 515, "ninja")):
        choices.update(dict.fromkeys(range(first, last + 1), key))
    choices.update({i: f"jinlong-{i}" for i in range(578, 589)})
    return ("\n[dragon_role_portraits]\n"
            + "".join(f"R{i} = {key}\n" for i, key in sorted(choices.items())))


def offsets(binary, text):
    result = dict(enumerate(struct.iter_unpack("<hh", binary)))
    for i, x, y in re.findall(rb"(\d+):\s*(-?\d+),\s*(-?\d+)", text):
        result[int(i)] = (int(x), int(y))
    return result


def fill_missing(archive, folder):
    """Scale only sprites exclusive to the reference game. Offsets are signed physical pixels."""
    with ZipFile(archive) as old:
        def read(name):
            return old.read(name) if name in old.NameToInfo else b""

        src = offsets(read("index.ka"), read("index.txt"))
        folder.mkdir(parents=True, exist_ok=True)
        index = folder / "index.ka"
        table = folder / "index.txt"
        dst = offsets(index.read_bytes() if index.exists() else b"",
                      table.read_bytes() if table.exists() else b"")
        existing = {int(m[1]) for f in folder.iterdir() if (m := NUMBERED.fullmatch(f.name))}
        added = set()
        for name in old.namelist():
            match = NUMBERED.fullmatch(name)
            if not match or int(match[1]) in existing:
                continue
            i = int(match[1])
            with Image.open(io.BytesIO(old.read(name))) as image:
                image = image.convert("RGBA").resize((image.width * 2, image.height * 2), Image.Resampling.LANCZOS)
                image.save(folder / (Path(name).stem + ".webp"), lossless=True, method=1)
            x, y = src.get(i, (0, 0))
            dst[i] = (2 * x, 2 * y)
            added.add(i)
        if not added:
            return 0
        index.write_bytes(b"".join(struct.pack("<hh", *dst.get(i, (0, 0))) for i in range(max(dst) + 1)))
        table.write_text("".join(f"{i}: {dst[i][0]}, {dst[i][1]}\n" for i in sorted(existing | added)), encoding="ascii")
        return len(added)


def stage_art(kit, game, extras=True):
    count = 0
    with ZipFile(kit) as source:
        for name in ("resource/smap/0.webp", "resource/mmap/0.webp", "resource/battle/0.webp"):
            with Image.open(io.BytesIO(source.read(name))) as tile:
                if tile.size != (144, 72):
                    raise ValueError(f"{name} is not a 4x tile")
        for entry in source.infolist():
            if STANDARD.fullmatch(entry.filename) or entry.filename == "resource/fight/MISSING.md":
                source.extract(entry, game)
                count += entry.filename.endswith((".webp", ".png"))
            elif extras and SIDECAR.fullmatch(entry.filename):
                source.extract(entry, game)
        if extras and "resource/pack.json" in source.NameToInfo:
            pack = json.loads(source.read("resource/pack.json"))
            index_path = game / "resource/battle/index.json"
            if index_path.exists():
                # Only the numbered terrain is used in KYS-CPP.
                index = json.loads(index_path.read_bytes())
                tiles = [row for row in index["sprites"] if row.get("category") != "fighters"]
                index["sprites"] = tiles
                pack["banks"]["battle"] = len(tiles)
                index_path.write_text(json.dumps(index, separators=(",", ":")), encoding="utf-8")
            (game / "resource/pack.json").write_text(json.dumps(pack, separators=(",", ":")), encoding="utf-8")
    return count


def stage_extras(base, game):
    added = 0
    for group in ("item", "head"):
        (game / group).mkdir(parents=True, exist_ok=True)
        for image in (base / group).glob("*.webp"):
            if image.stem.isdigit() and not (game / group / image.name).exists():
                shutil.copyfile(image, game / group / image.name)
                added += 1
    for group in ("mmap", "smap"):
        added += fill_missing(base / (group + ".zip"), game / group)
    for archive in (base / "eft").glob("*.zip"):
        folder = game / "eft" / archive.stem
        if not folder.exists() and re.fullmatch(r"(?:eft|bld)\d+", archive.stem):
            added += fill_missing(archive, folder)
    return added


def install(base, kit, output, binaries, extras=True):
    if output.exists() or any(path.resolve().is_relative_to(output.resolve()) or
                              output.resolve().is_relative_to(path.resolve()) for path in (base, binaries)):
        raise ValueError("Choose a new directory outside the source game and binaries")
    config = (base / "config/kysmod.ini").read_text(encoding="utf-8-sig")
    config, changed = re.subn(r"(?im)^tile_scale\s*=\s*2[ \t]*$", "tile_scale = 4", config)
    if changed != 1:
        raise ValueError("Expected tile_scale = 2 in the reference game")
    for key, value in (("render_width", 1920), ("render_height", 1080)):
        if not re.search(rf"(?im)^{key}\s*=", config):
            config = config.replace("tile_scale = 4", f"tile_scale = 4\n{key} = {value}")
    if extras:
        config = config.replace("tile_scale = 4", "tile_scale = 4\ndragon_art = 1")
        config += dragon_roles()
    if not (binaries / "kys.exe").is_file():
        raise FileNotFoundError(binaries / "kys.exe")

    game = output / "game-dragon"
    output.mkdir(parents=True)
    images = stage_art(kit, game, extras)
    extra = stage_extras(base / "resource", game / "resource")
    for folder in ("cc", "font", "list", "music", "script", "sound", "voice", "resource/cloud", "resource/title"):
        if (base / folder).is_dir():
            shutil.copytree(base / folder, game / folder)
    for pattern in ("*.002", "*.grp", "*.idx", "*.sta"):
        for path in (base / "resource").glob(pattern):
            shutil.copyfile(path, game / "resource" / path.name)
    (game / "save").mkdir()
    shutil.copyfile(base / "save/0.zip", game / "save/0.zip")
    (game / "config").mkdir()
    (game / "config/kysmod.ini").write_text(config, encoding="utf-8")
    (output / "bin").mkdir()
    for file in [binaries / "kys.exe", *binaries.glob("*.dll")]:
        shutil.copyfile(file, output / "bin" / file.name)
    (output / "play-dragon.bat").write_text(
        '@echo off\ncd /d "%~dp0bin"\nkys.exe "../game-dragon" %*\n', encoding="ascii")
    if extras and (game / "biomes/biome.json").is_file():
        (output / "demo-effects.bat").write_text(
            '@echo off\ncall "%~dp0play-dragon.bat" --showcase\n', encoding="ascii")
    print(f"{images} numbered HD images and {extra} reference-only sprites in {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="existing 2x game-dragon folder")
    parser.add_argument("kit", type=Path, help="KYS-Dragon-HD.zip")
    parser.add_argument("output", type=Path, help="new installation folder")
    parser.add_argument("--bin", type=Path, default=Path(__file__).resolve().parents[1] / "x64/Release")
    parser.add_argument("--numbered-only", action="store_true", help="omit Dragon metadata and biomes")
    args = parser.parse_args()
    install(args.base, args.kit, args.output, args.bin, not args.numbered_only)
