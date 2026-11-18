"""將原創四階段分鏡切格、固定錨點，先以 WebP Q80 編碼才交付遊戲。"""

import argparse
from io import BytesIO
import json
import math
import re
from pathlib import Path
import shutil
import zipfile

import yaml
from PIL import Image, ImageChops


ROOT = Path(__file__).resolve().parents[1]
CATALOG = ROOT / 'config/chess_wugong_vfx.yaml'
RUNTIME_TABLE = ROOT / 'src/BattleWugongFamilies.inc'
PHASES = ('cast', 'flight', 'impact', 'cancel')
QUALITY = 80

# 分鏡尺寸依序為起手、飛行、命中、消散，最後一欄為飛行朝右時的水平錨點。
LAYOUTS = {
    'standard': ((112, 112), (208, 104), (152, 152), (112, 112), .88),
    'broad': ((112, 112), (168, 136), (152, 152), (112, 112), .88),
    'dragon': ((112, 112), (240, 144), (152, 152), (112, 112), .88),
    'slash': ((112, 112), (184, 168), (152, 152), (112, 112), .55),
    'long-slash': ((112, 112), (208, 144), (152, 152), (112, 112), .55),
    'star': ((96, 96), (156, 104), (120, 120), (96, 96), .88),
    'chain': ((96, 96), (104, 64), (112, 112), (80, 80), .5),
}


def sprite_shape(values):
    x, y, alpha = values
    if x <= 0 or y <= 0 or not 0 <= alpha <= 1:
        raise ValueError(f'無效的分鏡比例或透明度: {values}')
    return '{' + ', '.join(f'{float(n)}f' for n in values) + '}'


def runtime_table(catalog):
    lines = ['// 由 tools/pack_battle_vfx.py 依 config/chess_wugong_vfx.yaml 產生。',
             '// 名稱、起手與波前 EFT、光色、尺寸、彈身長度、線型、劍弧、飛行、命中、消散']
    claimed = {}
    for name, spec in catalog['families'].items():
        unknown = spec.keys() - {'first', 'light', 'layout', 'appearance', 'wave', 'length', 'size', 'link', 'opacity'}
        if unknown or spec.get('layout', 'standard') not in LAYOUTS:
            raise ValueError(f'{name}: 請檢查欄位 {sorted(unknown)} 與 layout')
        if 'opacity' in spec and (len(spec['opacity']) != len(PHASES) or
                                  not all(0 <= a <= 1 for a in spec['opacity'])):
            raise ValueError(f'{name}: opacity 需要四個介於 0 與 1 之間的值')
        first = spec['first']
        wave = spec.get('wave')
        ids = list(range(first, first + 4))
        if wave:
            if len(wave) != 2 or wave[1] not in ('ring', 'fan'):
                raise ValueError(f'{name}: wave 需要 EFT 編號與 ring 或 fan')
            ids.append(wave[0])
        for eft in ids:
            if eft < 240 or 320 <= eft <= 332 or eft in claimed:
                raise ValueError(f'{name}: EFT {eft} 已屬於 {claimed.get(eft, "遊戲保留素材")}')
            claimed[eft] = name
        if not re.fullmatch(r'[a-z][a-z0-9]*(?:-[a-z0-9]+)*', name):
            raise ValueError(f'武功素材名稱無效: {name}')
        if not re.fullmatch('[0-9a-fA-F]{6}', spec['light']):
            raise ValueError(f'{name}: light 需要六位 RGB 色碼')
        style = catalog['appearances'][spec.get('appearance', 'Standard')]
        flight = style['flight']
        impact = style.get('impact', [.74, .74, 1])
        cancel = style.get('cancel', 'flight' if style.get('slash') else [.78, .78, 1])
        link = spec.get('link', 'Jagged')
        if link not in ('Jagged', 'Straight', 'Ripple', 'Fine', 'Star'):
            raise ValueError(f'{name}: 未知的傳導線型 {link}')
        family = ''.join(word.capitalize() for word in name.split('-'))
        lines.append(f"WUGONG_FAMILY({family}, {first}, {wave[0] if wave else -1}, lightColor(0x{spec['light']}), "
                     f"{float(spec.get('size', 1))}f, {spec.get('length', 184)}, Link::{link}, "
                     f"{str(style.get('slash', False)).lower()}, {sprite_shape(flight)}, {sprite_shape(impact)}, "
                     f"{sprite_shape(flight if cancel == 'flight' else cancel)})")
    return '\n'.join(lines) + '\n'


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


def martial(source, destination, name, spec):
    source_name = f'{name}.png'
    layout = LAYOUTS[spec.get('layout', 'standard')]
    atlas = Image.open(source / source_name).convert('RGBA')
    assert atlas.getchannel('A').getextrema()[0] == 0, name
    entries = []
    for phase, label in enumerate(PHASES):
        sprites = [cell(atlas, column, phase) for column in range(4)]
        if 'opacity' in spec:
            opacity = spec['opacity'][phase]
            lut = [round(255 * opacity * (a / 255) ** 2) for a in range(256)]
            for sprite in sprites:
                sprite.putalpha(sprite.getchannel('A').point(lut))
        size = layout[phase]
        anchor = (round(size[0] * layout[4]) if phase == 1 else size[0] // 2, size[1] // 2)
        keys = [sprite.resize(size, Image.Resampling.LANCZOS) for sprite in sprites]
        duration = (10, 16, 16, 10)[phase]
        frames = sequence(keys, duration, phase == 1)
        if phase in (2, 3):
            # 結尾透明，避免最後一張原稿仍殘留亮芯時突然切斷。
            for i, frame in enumerate(frames):
                fade = min(1, (duration - 1 - i) / 3)
                frame.putalpha(frame.getchannel('A').point(lambda a: round(a * fade)))
        entries.append(pack(destination, spec['first'] + phase, frames, anchor, f'{source_name}/{label}'))
        if phase == 1 and 'wave' in spec:
            wave_id, shape = spec['wave']
            strips = [wave_strip(sprite, shape == 'ring') for sprite in sprites]
            entries.append(pack(destination, wave_id, sequence(strips, 16, True), (32, 128),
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
    catalog = yaml.safe_load(CATALOG.read_text(encoding='utf-8'))
    families = catalog['families']
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path('../asset-sources/battle-vfx-inventory'))
    parser.add_argument('--destination', type=Path, default=Path('work/game-dev/resource/eft'))
    parser.add_argument('--allow-partial', action='store_true')
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument('--ground-only', action='store_true')
    selection.add_argument('--family', choices=families)
    selection.add_argument('--catalog-only', action='store_true')
    selection.add_argument('--check-catalog', action='store_true')
    args = parser.parse_args()
    table = runtime_table(catalog)
    current = RUNTIME_TABLE.read_text('utf-8') if RUNTIME_TABLE.exists() else ''
    if args.check_catalog:
        if table != current:
            parser.exit(1, '武功目錄已變更，請執行 --catalog-only。\n')
        return
    def update_table():
        if table != current:
            RUNTIME_TABLE.write_text(table, encoding='utf-8', newline='\n')

    if args.catalog_only:
        update_table()
        return
    args.destination.mkdir(parents=True, exist_ok=True)
    entries = []
    if args.family:
        entries = martial(args.source, args.destination, args.family, families[args.family])
        update_table()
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
    for name, spec in families.items():
        if args.allow_partial and not (args.source / f'{name}.png').exists():
            continue
        entries.extend(martial(args.source, args.destination, name, spec))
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
    update_table()
    print(f'Packed {len(entries)} EFT groups, {sum(e["bytes"] for e in entries):,} bytes; all WebP Q{QUALITY}.')


if __name__ == '__main__':
    main()
