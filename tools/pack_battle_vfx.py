"""將原創四階段分鏡切格、固定錨點，先以 WebP Q80 編碼才交付遊戲。"""

import argparse
from io import BytesIO
import json
import math
from pathlib import Path
import shutil
import zipfile

from PIL import Image, ImageChops


FAMILIES = ('palm', 'finger', 'sword', 'blade', 'staff', 'whip', 'claw',
            'sound', 'fire', 'frost', 'poison', 'taiji', 'dragon', 'healing', 'protection',
            'sword-slash', 'sword-arc', 'blood-blade', 'dugu-nine-swords', 'seven-star',
            'cold-palm-wave', 'thunder-sword-chain', 'qin-sound-ring', 'six-yang-wave',
            'empty-fist-ring', 'fallen-petal-wave', 'void-blade-wave', 'taiji-ring', 'vajra-ring',
            'seven-star-chain', 'phantom-yin-chain', 'jade-flute-chain')
WAVE_FAMILIES = ('palm', 'sound', 'frost', 'dragon', 'cold-palm-wave', 'qin-sound-ring',
                 'six-yang-wave', 'empty-fist-ring', 'fallen-petal-wave', 'void-blade-wave', 'taiji-ring', 'vajra-ring')
RING_FAMILIES = ('sound', 'qin-sound-ring', 'empty-fist-ring', 'taiji-ring', 'vajra-ring')
PHASES = ('cast', 'flight', 'impact', 'cancel')
SLASH_FAMILIES = ('sword-slash', 'sword-arc', 'blood-blade', 'dugu-nine-swords',
                  'thunder-sword-chain', 'void-blade-wave')
QUALITY = 80


def cell(image, column, row, columns=4, rows=4):
    w, h = image.size
    sprite = image.crop((round(column * w / columns), round(row * h / rows),
                         round((column + 1) * w / columns), round((row + 1) * h / rows)))
    # 固定格位與內部座標；格邊柔化只清除鄰格低透明暈光。
    mask = Image.new('L', sprite.size)
    pixels = mask.load()
    for y in range(sprite.height):
        for x in range(sprite.width):
            edge = min(x, y, sprite.width - 1 - x, sprite.height - 1 - y)
            pixels[x, y] = round(255 * min(1, edge / 14))
    alpha = sprite.getchannel('A').point(lambda a: max(0, round((a - 5) * 255 / 250)))
    sprite.putalpha(ImageChops.multiply(alpha, mask))
    return sprite


def encode(image):
    output = BytesIO()
    image.save(output, 'WEBP', lossless=False, quality=QUALITY, method=6, exact=True)
    return output.getvalue()


def pack(destination, eft_id, frames, anchor, provenance):
    # 完整編碼後才寫入正式資源；建置流程不做壓縮。
    images = [encode(frame) for frame in frames]
    target = destination / f'eft{eft_id:03}.zip'
    with zipfile.ZipFile(target, 'w', zipfile.ZIP_STORED) as archive:
        archive.writestr('index.txt', ''.join(f'{i}: {anchor[0]}, {anchor[1]}\n' for i in range(len(frames))))
        archive.writestr('art.json', json.dumps(dict(source=provenance, format='WebP', quality=QUALITY,
                                                    lossless=False, frames=len(frames)), ensure_ascii=False))
        for i, data in enumerate(images):
            archive.writestr(f'{i}.webp', data)
    return dict(id=eft_id, frames=len(frames), bytes=target.stat().st_size, source=provenance)


def sequence(keys, duration, loop=False):
    result = []
    for i in range(duration):
        t = i * (4 / duration if loop else 3 / max(1, duration - 1))
        a = int(t)
        result.append(Image.blend(keys[a % 4], keys[(a + 1) % 4 if loop else min(a + 1, 3)], t - a))
    return result


def ground_effects(source, destination):
    atlas = Image.open(source / 'melee-qi-ground.png').convert('RGBA')
    assert atlas.getchannel('A').getextrema()[0] == 0
    entries = []
    for row, duration in ((0, 12), (1, 20), (3, 14)):
        keys = [cell(atlas, column, row).resize((192, 128), Image.Resampling.LANCZOS) for column in range(4)]
        frames = sequence(keys, duration)
        for i, frame in enumerate(frames):
            fade = min(1, (i + 1) / 2, (duration - 1 - i) / 4)
            frame.putalpha(frame.getchannel('A').point(lambda a: round(a * fade)))
        entries.append(pack(destination, 329 + row, frames, (96, 100), f'melee-qi-ground.png/{row}'))
    return entries


def martial(source, destination, name, family):
    source_name = 'palm-hollow.png' if name == 'palm' else 'dugu-nine-swords-jian.png' if name == 'dugu-nine-swords' else f'{name}.png'
    atlas = Image.open(source / source_name).convert('RGBA')
    assert atlas.getchannel('A').getextrema()[0] == 0, name
    entries = []
    for phase, label in enumerate(PHASES):
        size = (112, 112) if phase != 1 else (208, 104)
        if name in ('palm', 'sound', 'taiji', 'protection') and phase == 1:
            size = (168, 136)
        if name == 'dragon' and phase == 1:
            size = (240, 144)
        if name in SLASH_FAMILIES and phase == 1:
            size = (208, 144) if name in ('blood-blade', 'dugu-nine-swords') else (184, 168)
        if phase == 2:
            size = (152, 152)
        if name == 'seven-star':
            size = ((96, 96), (156, 104), (120, 120), (96, 96))[phase]
        if name in ('seven-star-chain', 'phantom-yin-chain', 'jade-flute-chain'):
            size = ((96, 96), (104, 64), (112, 112), (80, 80))[phase]
        anchor = (round(size[0] * (.55 if name in SLASH_FAMILIES else .88)), size[1] // 2) if phase == 1 else (size[0] // 2, size[1] // 2)
        if name in ('seven-star-chain', 'phantom-yin-chain', 'jade-flute-chain') and phase == 1:
            anchor = (size[0] // 2, size[1] // 2)
        keys = [cell(atlas, column, phase).resize(size, Image.Resampling.LANCZOS) for column in range(4)]
        duration = (10, 16, 16, 10)[phase]
        frames = sequence(keys, duration, phase == 1)
        if phase in (2, 3):
            # 結尾透明，避免最後一張原稿仍殘留亮芯時突然切斷。
            for i, frame in enumerate(frames):
                fade = min(1, (duration - 1 - i) / 3)
                frame.putalpha(frame.getchannel('A').point(lambda a: round(a * fade)))
        first = 240 + family * 4 if family < 20 else 333 + (family - 20) * 4
        entries.append(pack(destination, first + phase, frames, anchor, f'{source_name}/{label}'))
    if name in WAVE_FAMILIES:
        keys = [wave_strip(cell(atlas, column, 1), name in RING_FAMILIES) for column in range(4)]
        entries.append(pack(destination, 400 + family, sequence(keys, 16, True), (32, 128),
            f'{source_name}/wave-front; ridge u=0.5, curved in world geometry'))
    return entries


def wave_strip(sprite, ring):
    """只重投影生成原圖：亮脊對齊窄帶中央，圓弧與作用範圍由共用世界幾何決定。"""
    width, height = sprite.size
    pixels = sprite.load()
    def sample(x, y):
        return pixels[min(width - 1, max(0, round(x))), min(height - 1, max(0, round(y)))]
    def brightness(p):
        return p[3] * sum(p[:3])
    result = Image.new('RGBA', (64, 256))
    for row in range(256):
        if ring:
            angle = row / 255 * math.tau
            dx, dy = math.cos(angle), math.sin(angle) * .43
            cx, cy = width * .5, height * .5
            ridge = max(range(round(width * .23), round(width * .47)),
                        key=lambda r: brightness(sample(cx + dx * r, cy + dy * r)))
        else:
            cx, cy, dx, dy = 0, height * (.28 + .44 * row / 255), 1, 0
            ridge = max(range(round(width * .4), round(width * .94)),
                        key=lambda r: brightness(sample(r, cy)))
        for column in range(64):
            offset = (column - 31.5) * .8
            color = sample(cx + dx * (ridge + offset), cy + dy * (ridge + offset))
            fade = min(1, column / 8, (63 - column) / 8)
            result.putpixel((column, row), (*color[:3], round(color[3] * fade * .75)))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path('../asset-sources/battle-vfx-inventory'))
    parser.add_argument('--destination', type=Path, default=Path('work/game-dev/resource/eft'))
    parser.add_argument('--allow-partial', action='store_true')
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument('--ground-only', action='store_true')
    selection.add_argument('--family', choices=FAMILIES)
    args = parser.parse_args()
    args.destination.mkdir(parents=True, exist_ok=True)
    entries = []
    if args.family:
        entries = martial(args.source, args.destination, args.family, FAMILIES.index(args.family))
        print(json.dumps(entries, indent=2))
        return
    if args.ground_only:
        entries = ground_effects(args.source, args.destination)
        print(json.dumps(entries, indent=2))
        return
    # 火場保留改版前的20幀正式素材，不再由共用場地圖集覆寫。
    original_fire = args.source / 'area-fire-original.zip'
    if original_fire.exists():
        target = args.destination / 'eft213.zip'
        shutil.copyfile(original_fire, target)
        with zipfile.ZipFile(target) as archive:
            frames = sum(name.endswith('.webp') for name in archive.namelist())
        entries.append(dict(id=213, frames=frames, bytes=target.stat().st_size,
                            source=original_fire.name))
    else:
        assert args.allow_partial, original_fire
    field_path = args.source / 'fields.png'
    if field_path.exists():
        atlas = Image.open(field_path).convert('RGBA')
        for row in (1, 2):
            keys = [cell(atlas, col, row, 4, 3).resize((192, 192), Image.Resampling.LANCZOS) for col in range(4)]
            entries.append(pack(args.destination, 213 + row, sequence(keys, 16, True), (96, 96), f'fields.png/{row}'))
    else:
        assert args.allow_partial, field_path
    for family, name in enumerate(FAMILIES):
        if args.allow_partial and not (args.source / f'{name}.png').exists():
            continue
        entries.extend(martial(args.source, args.destination, name, family))
    marks = args.source / 'status-marks.png'
    assert marks.exists() or args.allow_partial, marks
    if marks.exists():
        atlas = Image.open(marks).convert('RGBA')
        frames = [cell(atlas, i % 5, i // 5, 5, 4).resize((48, 48), Image.Resampling.LANCZOS) for i in range(20)]
        entries.append(pack(args.destination, 320, frames, (24, 24), marks.name))
    for sheet, first in (('status-negative', 321), ('status-positive', 325)):
        path = args.source / f'{sheet}.png'
        if not path.exists():
            assert args.allow_partial, path
            continue
        atlas = Image.open(path).convert('RGBA')
        for row in range(4):
            keys = [cell(atlas, col, row).resize((96, 96), Image.Resampling.LANCZOS) for col in range(4)]
            frames = sequence(keys, 24)
            for i, frame in enumerate(frames):
                frame.putalpha(frame.getchannel('A').point(lambda a: round(a * min(1, (23 - i) / 5))))
            entries.append(pack(args.destination, first + row, frames, (48, 48), f'{sheet}.png/{row}'))
    if (args.source / 'melee-qi-ground.png').exists():
        entries.extend(ground_effects(args.source, args.destination))
    (args.source / 'packed-manifest.json').write_text(json.dumps(entries, indent=2), encoding='utf-8')
    print(f'Packed {len(entries)} EFT groups, {sum(e["bytes"] for e in entries):,} bytes; all WebP Q{QUALITY}.')


if __name__ == '__main__':
    main()
