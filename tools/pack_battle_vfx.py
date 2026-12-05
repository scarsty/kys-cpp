"""將原創四階段分鏡切格、固定錨點，先以 WebP Q80 編碼才交付遊戲。"""

import argparse
from io import BytesIO
import json
import math
from pathlib import Path
import shutil
import sqlite3
from struct import iter_unpack
import zipfile

from PIL import Image, ImageChops


ROOT = Path(__file__).resolve().parents[1]
RUNTIME_TABLE = ROOT / 'src/BattleWugongFamilies.inc'
PHASES = ('cast', 'flight', 'impact', 'cancel')
QUALITY = 80
FAN, CHAIN, RING = 1, 2, 3  # magic.棋戰投遞


def sprite_light(frames):
    """取樣可見彩邊；灰白亮芯與低透明霧光的權重較低。"""
    total = 0
    channels = [0, 0, 0]
    for frame in frames:
        sample = frame.convert('RGBA').resize((32, 32), Image.Resampling.BOX)
        for r, g, b, alpha in iter_unpack('4B', sample.tobytes()):
            chroma = max(r, g, b) - min(r, g, b)
            weight = alpha ** 2 * (24 + chroma) ** 2
            total += weight
            for i, value in enumerate((r, g, b)):
                channels[i] += value * weight
    if not total:
        raise ValueError('飛行素材全透明')
    return tuple(round(value / total) for value in channels)


def packed_families(destination):
    """從封包辨認分鏡與波前。同一張原畫的四階段共用飛行 EFT。"""
    families = {}
    for path in sorted(destination.glob('eft*.zip')):
        eft = int(path.stem[3:])
        if eft < 240 or 320 <= eft <= 332:
            continue
        with zipfile.ZipFile(path) as archive:
            if 'art.json' not in archive.namelist():
                continue
            source = json.loads(archive.read('art.json'))['source']
            name, _, phase = source.partition('/')
            if phase.startswith('wave-front;'):
                phase = 'wave'
            if phase not in (*PHASES, 'wave'):
                continue
            family = families.setdefault(name, {})
            if phase in family:
                raise ValueError(f'{name}: {phase} 分鏡重複')
            family[phase] = eft
    result = {}
    for name, phases in families.items():
        flight = phases['flight']
        if any(phases[phase] != flight - 1 + i for i, phase in enumerate(PHASES)):
            raise ValueError(f'{name}: 分鏡編號不連續')
        result[flight] = phases
    return result


def runtime_table(destination):
    lines = ['// Generated from packed EFT archives. Each entry gives startup, wave, sampled flight light color, and anchor length.']
    for flight, phases in sorted(packed_families(destination).items()):
        with zipfile.ZipFile(destination / f'eft{flight:03}.zip') as archive:
            anchors = archive.read('index.txt').decode().splitlines()
            indices = [i * len(anchors) // 4 for i in range(4)]
            frames = [Image.open(BytesIO(archive.read(f'{i}.webp'))) for i in indices]
            r, g, b = sprite_light(frames)
            length = int(anchors[0].split(':')[1].split(',')[0])
        lines.append(f"WUGONG_FAMILY(Eft{flight}, {flight-1}, {phases.get('wave', -1)}, "
                     f"lightColor(0x{r:02x}{g:02x}{b:02x}), {length})")
    lines.append('#ifdef WUGONG_SIGNATURE_LIGHT')
    for eft in (221, 224, 226):
        path = destination / f'eft{eft}.zip'
        if not path.exists():
            continue
        with zipfile.ZipFile(path) as archive:
            paths = sorted(n for n in archive.namelist() if n.endswith('.webp'))
            frames = [Image.open(BytesIO(archive.read(paths[i * len(paths) // 4]))) for i in range(4)]
            r, g, b = sprite_light(frames)
        lines.append(f'WUGONG_SIGNATURE_LIGHT({eft}, 0x{r:02x}{g:02x}{b:02x})')
    lines.append('#endif')
    return '\n'.join(lines) + '\n'


def database_forms(database):
    with sqlite3.connect(database.resolve().as_uri() + '?mode=ro', uri=True) as db:
        return {skill: (eft, form) for skill, eft, form in db.execute(
            'SELECT 编号, 棋戰特效, 棋戰投遞 FROM magic')}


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
        t = i * (len(keys) / duration if loop else (len(keys) - 1) / max(1, duration - 1))
        a = int(t)
        following = (a + 1) % len(keys) if loop else min(a + 1, len(keys) - 1)
        result.append(Image.blend(keys[a], keys[following], t - a))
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


def martial(source, destination, flight, forms, existing, impact_only=False):
    source_name = f'eft{flight:03}.png'
    atlas = Image.open(source / source_name).convert('RGBA')
    if atlas.getchannel('A').getextrema()[0] != 0:
        raise ValueError(f'{source_name}: 需要透明背景')
    first = flight - 1
    if first < 240 or any(320 <= eft <= 332 for eft in range(first, first + 4)):
        raise ValueError(f'EFT {flight} 與共用特效編號重疊')
    phases = existing.get(flight, {})
    family_name = source_name
    if impact_only:
        # 單獨更新命中時沿用飛行封包的家族名稱，舊原畫可能使用武功名命名。
        with zipfile.ZipFile(destination / f'eft{flight:03}.zip') as archive:
            family_name = json.loads(archive.read('art.json'))['source'].split('/')[0]
    for i, phase in enumerate(PHASES):
        if phase not in phases and (destination / f'eft{first+i:03}.zip').exists():
            raise ValueError(f'EFT {first+i} 已屬於其他素材')
    wave_id = phases.get('wave', 10000 + flight)
    wave = bool(forms & {FAN, RING})
    if wave and 'wave' not in phases and (destination / f'eft{wave_id:03}.zip').exists():
        raise ValueError(f'波前 EFT {wave_id} 已屬於其他素材')
    entries = []
    for phase, label in enumerate(PHASES):
        if impact_only and label != 'impact':
            continue
        sheet = source / f'eft{flight:03}-{label}.png'
        extended_contact = label == 'impact' and sheet.exists()
        full_flight = label == 'flight' and sheet.exists()
        if extended_contact or full_flight:
            rows = 4 if full_flight else 2
            with Image.open(sheet) as image:
                phase_atlas = image.convert('RGBA')
            sprites = [cell(phase_atlas, x, y, 4, rows) for y in range(rows) for x in range(4)]
        else:
            sprites = [cell(atlas, column, phase) for column in range(4)]
        # 共用曲線烘焙透明度，保留實線，壓低多名目標同時命中時的霧光。
        opacity = (.86, .90, .70, .60)[phase]
        if extended_contact:
            opacity = .94
        lut = [round(255 * opacity * (a / 255) ** 1.6) for a in range(256)]
        for sprite in sprites:
            sprite.putalpha(sprite.getchannel('A').point(lut))
        size = ((112, 112), (208, 104), (152, 152), (112, 112))[phase]
        if forms == {CHAIN}:
            size = ((96, 96), (104, 64), (112, 112), (80, 80))[phase]
        anchor = (round(size[0] * .88) if phase == 1 and forms != {CHAIN} else size[0] // 2, size[1] // 2)
        keys = [sprite.resize(size, Image.Resampling.LANCZOS) for sprite in sprites]
        duration = (10, 16, 16, 10)[phase]
        if full_flight:
            # 使用逐幀飛行原畫，移動的細線在每一幀仍只有一條。
            frames = keys
        elif extended_contact:
            # 預乘透明度後補間，避免刀鋒分離時產生暗邊。
            frames = [frame.convert('RGBA') for frame in sequence([key.convert('RGBa') for key in keys], duration)]
        else:
            frames = sequence(keys, duration, phase == 1)
        if phase in (2, 3):
            # 結尾透明，避免最後一張原稿仍殘留亮芯時突然切斷。
            for i, frame in enumerate(frames):
                fade = min(1, (duration - 1 - i) / 3)
                frame.putalpha(frame.getchannel('A').point(lambda a: round(a * fade)))
        entries.append(pack(destination, first + phase, frames, anchor, f'{family_name}/{label}'))
        if phase == 1 and (wave or 'wave' in phases):
            strips = [wave_strip(sprite, RING in forms) for sprite in sprites]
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
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT.parent / 'asset-sources/battle-vfx-inventory')
    parser.add_argument('--destination', type=Path, default=ROOT / 'work/game-dev/resource/eft')
    parser.add_argument('--database', type=Path, default=ROOT / 'work/game-dev/save/game.db')
    parser.add_argument('--allow-partial', action='store_true')
    parser.add_argument('--impact-only', action='store_true', help='只重包指定武功或 EFT 的命中動畫')
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument('--ground-only', action='store_true')
    selection.add_argument('--skill', type=int, help='武功編號；共用同一 EFT 的武功共用原圖')
    selection.add_argument('--eft', type=int, help='飛行 EFT 編號，可用於羈絆專屬素材')
    selection.add_argument('--index-only', action='store_true')
    selection.add_argument('--check-index', action='store_true')
    parser.add_argument('--index', type=Path, help='指定產生的 C++ 索引路徑')
    args = parser.parse_args()
    if args.impact_only and args.skill is None and args.eft is None:
        parser.error('--impact-only 需要 --skill 或 --eft')
    index = args.index or (RUNTIME_TABLE if args.destination.resolve() == ROOT / 'work/game-dev/resource/eft'
                           else args.destination / RUNTIME_TABLE.name)

    def update_index():
        table = runtime_table(args.destination)
        if not index.exists() or index.read_text('utf-8') != table:
            if args.check_index:
                parser.exit(1, 'EFT 索引已變更，請執行 --index-only。\n')
            index.write_text(table, encoding='utf-8', newline='\n')

    if args.index_only or args.check_index:
        update_index()
        return
    args.destination.mkdir(parents=True, exist_ok=True)
    if args.ground_only:
        entries = ground_effects(args.source, args.destination)
        print(json.dumps(entries, indent=2))
        return
    skills = database_forms(args.database)
    forms_by_flight = {}
    for eft, form in skills.values():
        # 掌氣的獨立彈體共用一般掌法的波前。
        flight = 241 if eft == 224 else eft
        if flight >= 240:
            forms_by_flight.setdefault(flight, set()).add(form)
    existing = packed_families(args.destination)
    if args.skill is not None or args.eft is not None:
        flight = args.eft
        if args.skill is not None:
            if args.skill not in skills:
                parser.error(f'找不到武功 {args.skill}')
            eft, _ = skills[args.skill]
            flight = 241 if eft == 224 else eft
            if flight not in forms_by_flight:
                parser.error(f'武功 {args.skill} 使用獨立內建 EFT {eft}')
        entries = martial(args.source, args.destination, flight, forms_by_flight.get(flight, set()), existing, args.impact_only)
        update_index()
        print(json.dumps(entries, indent=2))
        return
    entries = []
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
    # 純羈絆用的分鏡也從同一批原稿打包。
    for sheet in args.source.glob('eft*.png'):
        if sheet.stem[3:].isdigit():
            forms_by_flight.setdefault(int(sheet.stem[3:]), set())
    for flight, forms in sorted(forms_by_flight.items()):
        if args.allow_partial and not (args.source / f'eft{flight:03}.png').exists():
            continue
        entries.extend(martial(args.source, args.destination, flight, forms, existing))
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
    update_index()
    print(f'Packed {len(entries)} EFT groups, {sum(e["bytes"] for e in entries):,} bytes; all WebP Q{QUALITY}.')


if __name__ == '__main__':
    main()
