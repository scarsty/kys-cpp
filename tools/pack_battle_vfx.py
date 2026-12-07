"""Pack self-contained chess battle VFX archives into resource/battle_vfx/.

Each martial art family is one archive (`{id}.zip`) holding cast/flight/impact/dissipate
(and optional wave) WebP frames, `index.txt` anchors, and runtime `vfx.json` metadata.
Shared non-wugong battle effects live in a single `common.zip` with named clips in `vfx.json`.
"""

import argparse
from io import BytesIO
import json
import math
import os
from pathlib import Path
import sqlite3
from struct import iter_unpack
import zipfile

from PIL import Image, ImageChops
import yaml


ROOT = Path(__file__).resolve().parents[1]
PHASES = ('cast', 'flight', 'impact', 'dissipate')
LEGACY_PHASE_LABELS = {'cast': 'cast', 'flight': 'flight', 'impact': 'impact', 'cancel': 'dissipate'}
QUALITY = 80
FAN, CHAIN, RING = 1, 2, 3  # magic.攻擊形態

DEFAULT_PHASE_STYLE = {
    'cast':      ((0.62, 0.62), 0.90),
    'flight':    ((0.54, 0.46), 1.00),
    'impact':    ((0.74, 0.74), 1.00),
    'dissipate': ((0.78, 0.78), 0.85),
    'strike':    ((0.74, 0.74), 1.00),
    'wave':      ((1.00, 1.00), 1.00),
}

# Per-martial-art flight silhouette overrides baked directly into each package's vfx.json.
FLIGHT_STYLE_OVERRIDES = {
    249: ((0.28, 0.28), 1.00),  # Bixie Sword straight thrust
    277: ((0.28, 0.34), 1.00),  # Xueshan icy blade
    261: ((0.54, 0.35), 1.00),  # Keep whip-tip curvature with a narrower cross-section
}

# Legacy 3-phase signature martial arts migrated into normal self-contained packages.
SIGNATURE_MIGRATION = {
    221: {
        'phases': {'cast': 223, 'flight': 221, 'impact': 222, 'dissipate': 247, 'strike': 246},
        'bodyLength': 150,
        'styles': {
            'cast':      ((0.80, 0.80), 0.90),
            'flight':    ((0.65, 1.50), 1.00),
            'impact':    ((0.82, 0.82), 1.00),
            'dissipate': ((0.78, 0.78), 0.85),
            'strike':    ((0.74, 0.74), 1.00),
        },
    },
    224: {
        'phases': {'cast': 225, 'flight': 224, 'impact': 229, 'dissipate': 243, 'strike': 242},
        'bodyLength': 148,
        'styles': {
            'cast':      ((0.55, 0.55), 0.80),
            'flight':    ((0.62, 0.46), 1.00),
            'impact':    ((0.82, 0.82), 1.00),
            'dissipate': ((0.78, 0.78), 0.85),
            'strike':    ((0.74, 0.74), 1.00),
        },
    },
    226: {
        'phases': {'cast': 228, 'flight': 226, 'impact': 227, 'dissipate': 247, 'strike': 246},
        'bodyLength': 180,
        'styles': {
            'cast':      ((0.68, 0.68), 0.85),
            'flight':    ((0.54, 0.48), 1.00),
            'impact':    ((0.72, 0.72), 1.00),
            'dissipate': ((0.78, 0.78), 0.85),
            'strike':    ((0.74, 0.74), 1.00),
        },
    },
}

# Named clips bundled into battle_vfx/common.zip (order is stable; maps from legacy eft IDs for migration).
COMMON_CLIPS = (
    ('block',          211),
    ('evade',          212),
    ('death_blast',    54),
    ('rescue_counter', 11),
    ('five_wheel',     48),
    ('poison_spread',  53),
    ('area_fire',      213),
    ('area_sand',      214),
    ('area_ward',      215),
    ('melee_contact',  329),
    ('ground_slam',    330),
    ('status_applied', 321),
    ('status_tick',    322),
    ('status_removed', 323),
    ('status_break',   324),
    ('status_mana',    326),
    ('status_guard',   328),
    ('cue_heal',       0),
    ('cue_positive',   216),
    ('cue_cleanse',    217),
    ('cue_sword',      218),
    ('cue_guardian',   219),
    ('cue_fire',       220),
    ('default_wave',   400),
)


def sprite_light(frames):
    """Sample visible colored edges while down-weighting bright white cores and faint mist."""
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
        raise ValueError('Flight sprite is completely transparent')
    return [round(value / total) for value in channels]


def sample_light_from_webp_bytes(webp_frames):
    indices = [i * len(webp_frames) // 4 for i in range(min(4, len(webp_frames)))]
    frames = [Image.open(BytesIO(webp_frames[i])) for i in indices]
    return sprite_light(frames)


def parse_index_txt(text, count):
    anchors = [(0, 0)] * count
    for line in text.splitlines():
        if ':' not in line:
            continue
        idx_str, coords = line.split(':', 1)
        idx = int(idx_str.strip())
        dx_str, dy_str = coords.split(',', 1)
        if 0 <= idx < count:
            anchors[idx] = (int(dx_str.strip()), int(dy_str.strip()))
    return anchors


def parse_index_ka(payload, count):
    anchors = [(0, 0)] * count
    for i, (dx, dy) in enumerate(iter_unpack('<hh', payload[:len(payload) // 4 * 4])):
        if i >= count:
            break
        anchors[i] = (dx, dy)
    return anchors


def read_legacy_eft_zip(zip_path):
    """Read WebP frame bytes and per-frame anchors paired by original slot index from a legacy eftXXX.zip archive."""
    with zipfile.ZipFile(zip_path) as archive:
        names = archive.namelist()
        numbered = []
        for name in names:
            if name.endswith('.webp') and '/' not in name:
                stem = name[:-5]
                if stem.isdigit():
                    numbered.append((int(stem), name))
        numbered.sort()
        slot_count = (numbered[-1][0] + 1) if numbered else 0
        if 'index.txt' in names:
            slot_anchors = parse_index_txt(archive.read('index.txt').decode('utf-8'), slot_count)
        elif 'index.ka' in names:
            slot_anchors = parse_index_ka(archive.read('index.ka'), slot_count)
        else:
            slot_anchors = [(0, 0)] * slot_count
        frames = [archive.read(name) for _, name in numbered]
        anchors = [slot_anchors[slot] for slot, _ in numbered]
        return frames, anchors


def read_packaged_clips(zip_path):
    """Read existing clips (raw WebP bytes + anchors) and vfx.json from a battle_vfx zip."""
    with zipfile.ZipFile(zip_path) as archive:
        meta = json.loads(archive.read('vfx.json').decode('utf-8'))
        names = archive.namelist()
        frame_count = sum(1 for n in names if n.endswith('.webp') and '/' not in n and n[:-5].isdigit())
        anchors = parse_index_txt(archive.read('index.txt').decode('utf-8'), frame_count) if 'index.txt' in names else [(0, 0)] * frame_count
        section = meta.get('phases') or meta.get('clips') or {}
        clips = {}
        for clip_name, info in section.items():
            start, count = info['start'], info['count']
            clip_frames = [archive.read(f'{start + i}.webp') for i in range(count)]
            clip_anchors = anchors[start:start + count]
            clips[clip_name] = (clip_frames, clip_anchors)
        return meta, clips


def write_vfx_zip(target, clip_data, metadata):
    """Write a self-contained VFX zip with contiguous 0..N.webp, index.txt, and vfx.json."""
    index_lines = []
    frame_blobs = []
    cursor = 0
    for clip_name, (frames, anchors) in clip_data:
        assert len(frames) == len(anchors)
        for i, (blob, (dx, dy)) in enumerate(zip(frames, anchors)):
            index_lines.append(f'{cursor + i}: {dx}, {dy}\n')
            frame_blobs.append(blob)
        cursor += len(frames)
    target.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = target.with_name(f'.{target.name}.{os.getpid()}.tmp')
    try:
        with zipfile.ZipFile(tmp_path, 'w', zipfile.ZIP_STORED) as archive:
            archive.writestr('vfx.json', json.dumps(metadata, ensure_ascii=False, indent=2) + '\n')
            archive.writestr('index.txt', ''.join(index_lines))
            for i, blob in enumerate(frame_blobs):
                archive.writestr(f'{i}.webp', blob)
        os.replace(tmp_path, target)
    except BaseException:
        if tmp_path.exists():
            tmp_path.unlink()
        raise
    return dict(path=str(target.name), frames=len(frame_blobs), bytes=target.stat().st_size)


def build_wugong_package(target, flight_id, phase_clips, *, signature=False, body_length=None, styles=None, light=None):
    """Assemble and write one self-contained martial-art package `{flight_id}.zip`."""
    ordered = []
    phases_meta = {}
    cursor = 0
    for phase in (*PHASES, 'strike', 'wave'):
        if phase not in phase_clips:
            if phase in ('strike', 'wave'):
                continue
            raise ValueError(f'VFX {flight_id}: missing required phase {phase}')
        frames, anchors = phase_clips[phase]
        if styles and phase in styles:
            scale, alpha = styles[phase]
        elif phase == 'flight' and flight_id in FLIGHT_STYLE_OVERRIDES:
            scale, alpha = FLIGHT_STYLE_OVERRIDES[flight_id]
        else:
            scale, alpha = DEFAULT_PHASE_STYLE[phase]
        phases_meta[phase] = {
            'start': cursor,
            'count': len(frames),
            'scale': [scale[0], scale[1]],
            'alpha': alpha,
        }
        ordered.append((phase, (frames, anchors)))
        cursor += len(frames)

    flight_frames, flight_anchors = phase_clips['flight']
    if light is None:
        light = sample_light_from_webp_bytes(flight_frames)
    if body_length is None:
        body_length = flight_anchors[0][0] if flight_anchors else 0

    metadata = {
        'version': 1,
        'signature': signature,
        'light': light,
        'bodyLength': body_length,
        'phases': phases_meta,
    }
    return write_vfx_zip(target, ordered, metadata)


def build_common_package(target, clips_by_name):
    """Assemble and write `common.zip` with all shared non-wugong battle VFX clips."""
    ordered = []
    clips_meta = {}
    cursor = 0
    for clip_name, _ in COMMON_CLIPS:
        if clip_name not in clips_by_name:
            raise ValueError(f'common.zip missing required clip: {clip_name}')
        frames, anchors = clips_by_name[clip_name]
        clips_meta[clip_name] = {'start': cursor, 'count': len(frames)}
        ordered.append((clip_name, (frames, anchors)))
        cursor += len(frames)
    metadata = {'version': 1, 'clips': clips_meta}
    return write_vfx_zip(target, ordered, metadata)


def discover_legacy_families(legacy_dir):
    """Discover legacy 4-phase wugong families (+ optional wave) from eft*.zip archives."""
    families = {}
    for path in sorted(legacy_dir.glob('eft*.zip')):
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
            else:
                phase = LEGACY_PHASE_LABELS.get(phase)
            if not phase:
                continue
            family = families.setdefault(name, {})
            if phase in family:
                raise ValueError(f'{name}: duplicate phase {phase}')
            family[phase] = eft
    result = {}
    for name, phases in families.items():
        flight = phases['flight']
        expected = {'cast': flight - 1, 'flight': flight, 'impact': flight + 1, 'dissipate': flight + 2}
        if any(phases[p] != expected[p] for p in PHASES):
            raise ValueError(f'{name}: non-contiguous EFT phase IDs')
        result[flight] = phases
    return result


def migrate_from_legacy_eft(legacy_dir, destination):
    """Losslessly repack existing legacy eft*.zip archives into self-contained battle_vfx packages."""
    entries = []
    # 1. Shared non-wugong common.zip
    common_clips = {}
    for clip_name, legacy_id in COMMON_CLIPS:
        common_clips[clip_name] = read_legacy_eft_zip(legacy_dir / f'eft{legacy_id:03}.zip')
    entries.append(build_common_package(destination / 'common.zip', common_clips))

    # 2. Legacy 3-phase signature martial arts -> normal self-contained packages
    for flight_id, spec in sorted(SIGNATURE_MIGRATION.items()):
        phase_clips = {
            phase: read_legacy_eft_zip(legacy_dir / f'eft{eft_id:03}.zip')
            for phase, eft_id in spec['phases'].items()
        }
        entries.append(build_wugong_package(
            destination / f'{flight_id}.zip',
            flight_id,
            phase_clips,
            signature=True,
            body_length=spec['bodyLength'],
            styles=spec['styles'],
        ))

    # 3. All 4-phase wugong families
    for flight_id, phases in sorted(discover_legacy_families(legacy_dir).items()):
        phase_clips = {
            phase: read_legacy_eft_zip(legacy_dir / f'eft{eft_id:03}.zip')
            for phase, eft_id in phases.items()
        }
        entries.append(build_wugong_package(
            destination / f'{flight_id}.zip',
            flight_id,
            phase_clips,
        ))
    return entries


def database_forms(database):
    with sqlite3.connect(database.resolve().as_uri() + '?mode=ro', uri=True) as db:
        return {skill: (eft, form) for skill, eft, form in db.execute(
            'SELECT 编号, 特效, 攻擊形態 FROM magic')}


def configured_independent_vfx_ids(config_dir):
    """Collect martial-art-style VFX package IDs (>= 240) referenced in YAML configs (e.g. synergies)."""
    ids = set()

    def walk(node):
        if isinstance(node, dict):
            for key, value in node.items():
                if key == '特效編號' and not isinstance(value, bool):
                    vfx_id = None
                    if isinstance(value, int):
                        vfx_id = value
                    elif isinstance(value, str) and value.strip().isdigit():
                        vfx_id = int(value.strip())
                    if vfx_id is not None and vfx_id >= 240:
                        ids.add(vfx_id)
                else:
                    walk(value)
        elif isinstance(node, list):
            for item in node:
                walk(item)

    for filename in ('chess_combos.yaml', 'chess_magic_effects.yaml'):
        path = config_dir / filename
        if not path.exists():
            raise FileNotFoundError(f'Required config file not found: {path}')
        walk(yaml.safe_load(path.read_text(encoding='utf-8')))
    return ids


def cell(image, column, row, columns=4, rows=4):
    w, h = image.size
    sprite = image.crop((round(column * w / columns), round(row * h / rows),
                         round((column + 1) * w / columns), round((row + 1) * h / rows)))
    # Soften only outer cell edges to clear faint bleed from adjacent atlas cells.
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


def encode_clip(frames, anchor):
    return [encode(frame) for frame in frames], [anchor] * len(frames)


def sequence(keys, duration, loop=False):
    result = []
    for i in range(duration):
        t = i * (len(keys) / duration if loop else (len(keys) - 1) / max(1, duration - 1))
        a = int(t)
        following = (a + 1) % len(keys) if loop else min(a + 1, len(keys) - 1)
        result.append(Image.blend(keys[a], keys[following], t - a))
    return result


def _write_strip_row(result, row, sample, x, y, dx, dy, opacity):
    """Sample one horizontal ribbon cross-section around `(x, y)` along `(dx, dy)`."""
    for column in range(64):
        offset = (column - 31.5) * .8
        color = sample(x + dx * offset, y + dy * offset)
        fade = min(1, column / 8, (63 - column) / 8)
        result.putpixel((column, row), (*color[:3], round(color[3] * fade * opacity)))


def _ring_ellipse_stats(pixels, width, height):
    """Return weighted centroid, aspect ratio, and covered-sector count for a flight frame."""
    alpha_sum = wx = wy = 0.0
    for y in range(height):
        for x in range(width):
            w = pixels[x, y][3] * (sum(pixels[x, y][:3]) + 1)
            if w > 0:
                alpha_sum += w
                wx += x * w
                wy += y * w
    cx = wx / alpha_sum if alpha_sum else width * .5
    cy = wy / alpha_sum if alpha_sum else height * .5

    var_x = var_y = 0.0
    sector_hits = [False] * 16
    for y in range(height):
        for x in range(width):
            a = pixels[x, y][3]
            if a > 32:
                dx_p, dy_p = x - cx, y - cy
                var_x += a * dx_p * dx_p
                var_y += a * dy_p * dy_p
                sector_hits[int((math.atan2(dy_p, dx_p) % math.tau) / math.tau * 16) % 16] = True
    r_core = max(2, round(width * .07))
    x0, x1 = max(0, round(cx - r_core)), min(width, round(cx + r_core) + 1)
    y0, y1 = max(0, round(cy - r_core)), min(height, round(cy + r_core) + 1)
    inner_hits = sum(1 for yy in range(y0, y1) for xx in range(x0, x1) if pixels[xx, yy][3] > 64)
    aspect = min(1.0, max(.22, math.sqrt((var_y + 1.0) / (var_x + 1.0))))
    return cx, cy, aspect, sum(sector_hits) >= 13 and inner_hits <= width * height * .002


def _closed_ring_wave(result, sample, width, cx, cy, aspect, brightness):
    """Sample a closed elliptical halo using a periodically smoothed radial ridge."""
    r_min, r_max = max(4, round(width * .16)), round(width * .48)
    raw_r, weights = [], []
    for row in range(256):
        angle = row / 255 * math.tau
        dx, dy = math.cos(angle), math.sin(angle) * aspect
        num = den = best_b = 0.0
        for r in range(r_min, r_max):
            b = float(brightness(sample(cx + dx * r, cy + dy * r)))
            if b > 0:
                b2 = b * b
                num += r * b2
                den += b2
                best_b = max(best_b, b)
        raw_r.append(num / den if den > 0 else width * .35)
        weights.append(best_b if den > 0 else 0.0)
    ker = [(k, math.exp(-.5 * (k / 14.0) ** 2)) for k in range(-36, 37)]
    for row in range(256):
        angle = row / 255 * math.tau
        dx, dy = math.cos(angle), math.sin(angle) * aspect
        num = den = 0.0
        for k, gk in ker:
            j = (row + k) % 256
            wj = gk * (weights[j] + 1.0)
            num += raw_r[j] * wj
            den += wj
        ridge = num / den
        _write_strip_row(result, row, sample, cx + dx * ridge, cy + dy * ridge, dx, dy, .78)


def _directional_ring_wave(result, sample, pixels, width, height, brightness):
    """Map a non-ring directional wave onto a ring strip by ping-ponging across its bright core."""
    row_best = []
    for y in range(height):
        xp = max(range(width), key=lambda x: brightness(pixels[x, y]))
        bp = brightness(pixels[xp, y])
        num = den = 0.0
        for x in range(max(0, xp - 8), min(width, xp + 9)):
            b = float(brightness(pixels[x, y]))
            if b > 0:
                b2 = b * b
                num += x * b2
                den += b2
        row_best.append((num / den if den > 0 else float(xp), bp))
    thresh = max(b for _, b in row_best) * .25
    best_run = (0, 0)
    cur_start = None
    for y, (_, b) in enumerate(row_best):
        if b >= thresh:
            if cur_start is None:
                cur_start = y
        elif cur_start is not None:
            if (y - 1 - cur_start) > (best_run[1] - best_run[0]):
                best_run = (cur_start, y - 1)
            cur_start = None
    if cur_start is not None and (height - 1 - cur_start) > (best_run[1] - best_run[0]):
        best_run = (cur_start, height - 1)
    y_lo, y_hi = best_run
    margin = max(1, (y_hi - y_lo) // 8)
    y_lo, y_hi = y_lo + margin, max(y_lo + 1, y_hi - margin)
    xs = [row_best[y][0] for y in range(y_lo, y_hi + 1)]
    smooth_xs = [sum(xs[max(0, i - 6):min(len(xs), i + 7)]) / (min(len(xs), i + 7) - max(0, i - 6))
                 for i in range(len(xs))]
    span = max(1, y_hi - y_lo)
    for row in range(256):
        yf = y_lo + (.5 - .5 * math.cos(row / 255 * math.tau)) * span
        ridge = smooth_xs[min(len(smooth_xs) - 1, max(0, round(yf - y_lo)))]
        _write_strip_row(result, row, sample, ridge, yf, 1, 0, .78)


def wave_strip(sprite, ring):
    """Reproject a flight frame into a narrow ribbon centered at u=0.5 for world-space wave geometry."""
    width, height = sprite.size
    pixels = sprite.load()
    def sample(x, y):
        return pixels[min(width - 1, max(0, round(x))), min(height - 1, max(0, round(y)))]
    def brightness(p):
        return p[3] * sum(p[:3])
    result = Image.new('RGBA', (64, 256))
    if not ring:
        for row in range(256):
            cy = height * (.28 + .44 * row / 255)
            ridge = max(range(round(width * .4), round(width * .94)),
                        key=lambda r: brightness(sample(r, cy)))
            _write_strip_row(result, row, sample, ridge, cy, 1, 0, .75)
        return result

    cx, cy, aspect, is_closed_ring = _ring_ellipse_stats(pixels, width, height)
    if is_closed_ring:
        _closed_ring_wave(result, sample, width, cx, cy, aspect, brightness)
    else:
        _directional_ring_wave(result, sample, pixels, width, height, brightness)
    return result


def martial(source, destination, flight, forms, impact_only=False):
    """Pack or update one martial-art package `{flight}.zip` from source spritesheets."""
    target = destination / f'{flight}.zip'
    existing_meta = None
    existing_clips = {}
    if target.exists():
        existing_meta, existing_clips = read_packaged_clips(target)
    elif impact_only or flight in SIGNATURE_MIGRATION:
        raise FileNotFoundError(
            f'{target} must exist before repacking (run --migrate-from first to seed legacy/signature packages)'
        )

    atlas = None
    source_name = f'eft{flight:03}.png'

    def load_base_atlas():
        nonlocal atlas
        if atlas is None:
            loaded = Image.open(source / source_name).convert('RGBA')
            if loaded.getchannel('A').getextrema()[0] != 0:
                raise ValueError(f'{source_name}: transparent background required')
            atlas = loaded
        return atlas

    wave = bool(forms & {FAN, RING}) or 'wave' in existing_clips
    phase_clips = dict(existing_clips) if impact_only else {}
    if not impact_only and 'strike' in existing_clips:
        phase_clips['strike'] = existing_clips['strike']
    for phase_idx, phase in enumerate(PHASES):
        if impact_only and phase != 'impact':
            continue
        sheet = source / f'eft{flight:03}-{phase}.png'
        extended_contact = phase == 'impact' and sheet.exists()
        full_flight = phase == 'flight' and sheet.exists()
        if extended_contact or full_flight:
            rows = 4 if full_flight else 2
            with Image.open(sheet) as image:
                phase_atlas = image.convert('RGBA')
            sprites = [cell(phase_atlas, x, y, 4, rows) for y in range(rows) for x in range(4)]
        else:
            sprites = [cell(load_base_atlas(), column, phase_idx) for column in range(4)]
        opacity = (.86, .90, .70, .60)[phase_idx]
        if extended_contact:
            opacity = .94
        lut = [round(255 * opacity * (a / 255) ** 1.6) for a in range(256)]
        for sprite in sprites:
            sprite.putalpha(sprite.getchannel('A').point(lut))
        size = ((112, 112), (208, 104), (152, 152), (112, 112))[phase_idx]
        if forms == {CHAIN}:
            size = ((96, 96), (104, 64), (112, 112), (80, 80))[phase_idx]
        anchor = (round(size[0] * .88) if phase_idx == 1 and forms != {CHAIN} else size[0] // 2, size[1] // 2)
        keys = [sprite.resize(size, Image.Resampling.LANCZOS) for sprite in sprites]
        duration = (10, 16, 16, 10)[phase_idx]
        if full_flight:
            frames = keys
        elif extended_contact:
            frames = [frame.convert('RGBA') for frame in sequence([key.convert('RGBa') for key in keys], duration)]
        else:
            frames = sequence(keys, duration, phase_idx == 1)
        if phase_idx in (2, 3):
            for i, frame in enumerate(frames):
                fade = min(1, (duration - 1 - i) / 3)
                frame.putalpha(frame.getchannel('A').point(lambda a: round(a * fade)))
        phase_clips[phase] = encode_clip(frames, anchor)
        if phase == 'flight' and wave:
            strips = [wave_strip(sprite, RING in forms) for sprite in sprites]
            phase_clips['wave'] = encode_clip(sequence(strips, 16, True), (32, 128))

    preserved_styles = None
    signature = False
    light = None
    body_length = None
    if existing_meta:
        signature = bool(existing_meta.get('signature', False))
        existing_phases = existing_meta.get('phases', {})
        preserved_styles = {}
        for p, info in existing_phases.items():
            if p not in DEFAULT_PHASE_STYLE:
                continue
            default_scale, default_alpha = (
                FLIGHT_STYLE_OVERRIDES[flight] if p == 'flight' and flight in FLIGHT_STYLE_OVERRIDES
                else DEFAULT_PHASE_STYLE[p]
            )
            scale = tuple(info['scale']) if 'scale' in info else default_scale
            alpha = info['alpha'] if 'alpha' in info else default_alpha
            preserved_styles[p] = (scale, alpha)
        if impact_only:
            light = existing_meta.get('light')
            body_length = existing_meta.get('bodyLength')

    return build_wugong_package(
        target,
        flight,
        phase_clips,
        signature=signature,
        body_length=body_length,
        styles=preserved_styles,
        light=light,
    )


def update_common_from_sources(source, destination, *, area_fire_only=False):
    """Update the sourced ground, field, and status clips in `common.zip`."""
    target = destination / 'common.zip'
    if not target.exists():
        raise FileNotFoundError(f'{target} must exist (run --migrate-from first to seed legacy clips)')
    _, clips = read_packaged_clips(target)

    fire_source = source / 'area-fire-lossless.zip'
    if not fire_source.exists():
        fire_source = source / 'area-fire-original.zip'
    if area_fire_only or fire_source.exists():
        frames, anchors = read_legacy_eft_zip(fire_source)
        fire = []
        for frame in frames:
            with Image.open(BytesIO(frame)) as image:
                fire.append(encode(image.convert('RGBA')))
        clips['area_fire'] = fire, anchors
    if area_fire_only:
        return build_common_package(target, clips)

    field_path = source / 'fields.png'
    if field_path.exists():
        atlas = Image.open(field_path).convert('RGBA')
        for row, clip_name in ((1, 'area_sand'), (2, 'area_ward')):
            keys = [cell(atlas, col, row, 4, 3).resize((192, 192), Image.Resampling.LANCZOS) for col in range(4)]
            clips[clip_name] = encode_clip(sequence(keys, 16, True), (96, 96))

    status_map = (
        ('status-negative', (
            (0, 'status_applied', 24, (48, 48)),
            (1, 'status_tick', 24, (48, 48)),
            (2, 'status_removed', 24, (48, 48)),
            (3, 'status_break', 24, (48, 48)),
        )),
        ('status-positive', (
            (1, 'status_mana', 24, (48, 48)),
            (3, 'status_guard', 24, (48, 48)),
        )),
    )
    for sheet, rows in status_map:
        path = source / f'{sheet}.png'
        if not path.exists():
            continue
        atlas = Image.open(path).convert('RGBA')
        for row, clip_name, duration, anchor in rows:
            keys = [cell(atlas, col, row).resize((96, 96), Image.Resampling.LANCZOS) for col in range(4)]
            frames = sequence(keys, duration)
            fade_tail = 3 if duration <= 12 else 5
            for i, frame in enumerate(frames):
                frame.putalpha(frame.getchannel('A').point(lambda a: round(a * min(1, (duration - 1 - i) / fade_tail))))
            clips[clip_name] = encode_clip(frames, anchor)

    heal_path = source / 'cue-heal.png'
    if heal_path.exists():
        atlas = Image.open(heal_path).convert('RGBA')
        frames = [cell(atlas, col, row).resize((128, 128), Image.Resampling.LANCZOS)
                  for row in range(4) for col in range(4)]
        for i, frame in enumerate(frames):
            fade = min(1, (15 - i) / 3)
            frame.putalpha(frame.getchannel('A').point(lambda a: round(a * fade)))
        clips['cue_heal'] = encode_clip(frames, (64, 90))

    poison_path = source / 'poison-spread.png'
    if poison_path.exists():
        atlas = Image.open(poison_path).convert('RGBA')
        frames = [cell(atlas, col, row).resize((128, 128), Image.Resampling.LANCZOS)
                  for row in range(4) for col in range(4)]
        for i, frame in enumerate(frames):
            fade = min(1, (15 - i) / 3)
            frame.putalpha(frame.getchannel('A').point(lambda a: round(a * fade)))
        clips['poison_spread'] = encode_clip(frames, (64, 80))

    ground_path = source / 'melee-qi-ground.png'
    if ground_path.exists():
        atlas = Image.open(ground_path).convert('RGBA')
        for row, duration, opacity, clip_name in (
            (0, 12, .55, 'melee_contact'),
            (1, 20, .68, 'ground_slam'),
        ):
            keys = [cell(atlas, col, row).resize((192, 128), Image.Resampling.LANCZOS) for col in range(4)]
            frames = sequence(keys, duration)
            for i, frame in enumerate(frames):
                fade = opacity * min(1, (i + 1) / 2, (duration - 1 - i) / 4)
                frame.putalpha(frame.getchannel('A').point(lambda a: round(a * fade)))
            clips[clip_name] = encode_clip(frames, (96, 100))

    return build_common_package(target, clips)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT.parent / 'asset-sources/battle-vfx-inventory')
    parser.add_argument('--destination', type=Path, default=ROOT / 'work/game-dev/resource/battle_vfx')
    parser.add_argument('--database', type=Path, default=ROOT / 'work/game-dev/save/game.db')
    parser.add_argument('--config-dir', type=Path, default=ROOT / 'config')
    parser.add_argument('--allow-partial', action='store_true')
    parser.add_argument('--impact-only', action='store_true', help='Repack only the impact phase of the selected VFX')
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument('--migrate-from', type=Path, help='Losslessly migrate legacy resource/eft/ zips into battle_vfx/')
    selection.add_argument('--common-only', action='store_true', help='Update generated clips in common.zip')
    selection.add_argument('--area-fire-only', action='store_true', help='Encode the area_fire source clip at WebP Q80')
    selection.add_argument('--skill', type=int, help='Magic ID to repack')
    selection.add_argument('--eft', type=int, help='Battle VFX package ID to repack')
    args = parser.parse_args()

    if args.impact_only and args.skill is None and args.eft is None:
        parser.error('--impact-only requires --skill or --eft')

    args.destination.mkdir(parents=True, exist_ok=True)

    if args.migrate_from is not None:
        entries = migrate_from_legacy_eft(args.migrate_from, args.destination)
        print(f'Migrated {len(entries)} packages, {sum(e["bytes"] for e in entries):,} bytes into {args.destination}.')
        return

    if args.common_only or args.area_fire_only:
        entry = update_common_from_sources(args.source, args.destination, area_fire_only=args.area_fire_only)
        print(json.dumps(entry, indent=2))
        return

    skills = database_forms(args.database)
    forms_by_flight = {}
    for eft, form in skills.values():
        if eft >= 240 or eft in SIGNATURE_MIGRATION:
            forms_by_flight.setdefault(eft, set()).add(form)

    if args.skill is not None or args.eft is not None:
        flight = args.eft
        if args.skill is not None:
            if args.skill not in skills:
                parser.error(f'Unknown magic ID {args.skill}')
            flight, _ = skills[args.skill]
            if flight < 240 and flight not in SIGNATURE_MIGRATION:
                parser.error(f'Magic {args.skill} uses non-martial VFX {flight}')
        entry = martial(args.source, args.destination, flight, forms_by_flight.get(flight, set()), args.impact_only)
        print(json.dumps(entry, indent=2))
        return

    entries = []
    required_seeded = ['common.zip', *(f'{fid}.zip' for fid in sorted(SIGNATURE_MIGRATION))]
    missing_seeded = [name for name in required_seeded if not (args.destination / name).exists()]
    if missing_seeded and not args.allow_partial:
        parser.error(
            f'Missing required legacy-seeded packages in {args.destination}: {", ".join(missing_seeded)}. '
            f'Run --migrate-from <legacy-eft-dir> first.'
        )
    if (args.destination / 'common.zip').exists():
        entries.append(update_common_from_sources(args.source, args.destination))
    configured_ids = configured_independent_vfx_ids(args.config_dir)
    for vfx_id in configured_ids:
        forms_by_flight.setdefault(vfx_id, set())
    for sheet in args.source.glob('eft*.png'):
        if sheet.stem[3:].isdigit():
            forms_by_flight.setdefault(int(sheet.stem[3:]), set())
    for flight, forms in sorted(forms_by_flight.items()):
        if not (args.source / f'eft{flight:03}.png').exists():
            if args.allow_partial:
                continue
            if (args.destination / f'{flight}.zip').exists():
                continue
            parser.error(
                f'Missing source sheet eft{flight:03}.png and packaged {flight}.zip in {args.destination}.'
            )
        entries.append(martial(args.source, args.destination, flight, forms))
    print(f'Packed {len(entries)} VFX packages, {sum(e["bytes"] for e in entries):,} bytes.')


if __name__ == '__main__':
    main()
