"""Pack self-contained chess battle VFX archives into resource/battle_vfx/.

Each martial art family is one archive (`{id}.zip`) holding cast/flight/impact/dissipate
(and optional wave) WebP frames, `index.txt` anchors, and runtime `vfx.json` metadata.
Shared non-wugong battle effects live in a single `common.zip` with named clips in `vfx.json`.
"""

import argparse
from functools import lru_cache
from io import BytesIO
import json
import math
import os
from pathlib import Path
import sqlite3
from struct import iter_unpack
import zipfile

from PIL import Image, ImageChops, ImageDraw
import yaml


ROOT = Path(__file__).resolve().parents[1]
PHASES = ('cast', 'flight', 'impact', 'dissipate')
QUALITY = 80
FAN, CHAIN, RING = 1, 2, 3  # magic.攻擊形態

DEFAULT_PHASE_STYLE = {
    'cast':      ((0.62, 0.62), 0.90),
    'flight':    ((0.54, 0.46), 1.00),
    'impact':    ((0.74, 0.74), 1.00),
    'dissipate': ((0.78, 0.78), 0.85),
    'strike':    ((0.74, 0.74), 1.00),
    'wave':      ((1.00, 1.00), 1.00),
    'link':      ((1.00, 1.00), 1.00),
    'spark':     ((1.00, 1.00), 1.00),
}

# Each pair is registered in pixels on its 1254px master. The last value is
# turns per hop, or None for a directional tip that follows the flight angle.
CHAIN_ROWS = {
    # Page, trail bounds, moving head bounds, turns
    394: ('a', (12, 14, 934, 174), (967, 10, 1186, 179), .5),
    305: ('a', (10, 191, 936, 353), (961, 182, 1186, 364), .75),
    557: ('a', (12, 372, 931, 538), (965, 366, 1196, 535), 1),
    485: ('a', (12, 546, 936, 708), (959, 537, 1202, 708), 0),
    378: ('a', (12, 710, 911, 863), (922, 714, 1241, 851), None),
    481: ('a', (9, 869, 921, 1044), (944, 852, 1210, 1044), 0),
    489: ('a', (9, 1058, 924, 1214), (924, 1045, 1242, 1234), 0),
    338: ('b', (12, 2, 936, 198), (956, 2, 1238, 194), None),
    374: ('b', (9, 200, 933, 361), (939, 195, 1242, 356), None),
    285: ('b', (9, 366, 937, 553), (969, 358, 1190, 546), -1),
    493: ('b', (24, 557, 918, 730), (939, 546, 1219, 718), -.5),
    370: ('b', (14, 733, 937, 870), (950, 721, 1214, 890), .5),
    245: ('b', (12, 877, 930, 1048), (932, 892, 1230, 1047), None),
    241: ('b', (16, 1055, 936, 1247), (956, 1047, 1214, 1248), -.5),
}
# Source, grid height, row, output dimensions and anchor for each painted phase.
STRIKE_ROWS = {
    513: {'strike': ('strike-brushes-bold.png', 4, 0, (74, 74), (47, 32)),
          'impact': ('strike-contacts.png', 3, 0, (104, 104), (45, 52))},
    585: {'strike': ('white-bone-claw.png', 2, 0, (82, 82), (51, 36)),
          'impact': ('white-bone-claw.png', 2, 1, (136, 136), (46, 72))},
    382: {'flight': ('strike-brushes-bold.png', 4, 2, (158, 128), (141, 60)),
          'impact': ('strike-contacts.png', 3, 1, (104, 104), (45, 52))},
    386: {'flight': ('strike-brushes-bold.png', 4, 3, (136, 130), (113, 65)),
          'impact': ('strike-contacts.png', 3, 2, (104, 104), (45, 52))},
}

# Each entry is an attack and its contact animation. The first two flight
# pages use a 3x6 grid, the last uses 3x5. Keep mixed forms in both grids.
MELEE_CELLS = (
    (224, 'gold'), (241, 'ivory'), (261, 'jade'),
    (265, 'claw'), (281, 'venom'), (334, 'ice'),
    (449, 'gold'), (477, 'steel'), (501, 'spirit'),
    (509, 'fire'), (517, 'gold'), (521, 'spray'),
    (525, 'petals'), (561, 'steel'), (577, 'feathers'),
    (589, 'spirit'), (601, 'scarlet'), (661, 'jade'),
)
FLIGHT_CELLS = {
    'a': (
        (221, 'gold'), (226, 'jade'), (241, 'ivory'),
        (245, 'sun'), (249, 'thorns'), (253, 'scarlet'),
        (257, 'scarlet'), (261, 'jade'), (273, 'fire'),
        (277, 'ice'), (285, 'stars'), (289, 'gold'),
        (293, 'feathers'), (301, 'jade'), (309, 'scarlet'),
        (313, 'steel'), (317, 'sun'), (346, 'sun'),
    ),
    'b': (
        (354, 'petals'), (358, 'steel'), (441, 'petals'),
        (445, 'ivory'), (453, 'gold'), (457, 'gold'),
        (461, 'scarlet'), (465, 'claw'), (469, 'scarlet'),
        (473, 'spray'), (529, 'spirit'), (541, 'jade'),
        (545, 'thorns'), (549, 'feathers'), (553, 'dual'),
        (565, 'gold'), (569, 'fire'), (573, 'jade'),
    ),
    'c': (
        (581, 'gold'), (597, 'thorns'), (605, 'steel'),
        (609, 'spray'), (621, 'sun'), (625, 'ivory'),
        (629, 'spirit'), (633, 'scarlet'), (637, 'ice'),
        (641, 'scarlet'), (645, 'dual'), (649, 'feathers'),
        (653, 'fire'), (665, 'scarlet'),
    ),
}
WAVE_CELLS = (
    (269, 'gold'), (297, 'ivory'),
    (350, 'spray'), (362, 'ink'),
    (366, 'sun'), (390, 'fire'),
    (505, 'stars'), (533, 'feathers'),
    (537, 'spirit'), (593, 'venom'),
    (613, 'petals'), (617, 'claw'),
    (657, 'dual'), (342, 'steel'),
)
CONTACT_PAGES = {
    'a': ('gold', 'ivory', 'jade', 'ice', 'scarlet', 'fire'),
    'b': ('spirit', 'petals', 'venom', 'spray', 'claw', 'dual'),
    'c': ('stars', 'steel', 'thorns', 'ink', 'sun', 'feathers'),
}
CONTACT_ROWS = {motif: (page, i) for page, rows in CONTACT_PAGES.items() for i, motif in enumerate(rows)}
PRECISION_ROWS = {293: 0, 317: 1, 461: 2, 597: 3}
PROJECTILE_SHADOWS = {
    **dict.fromkeys((257, 293, 301, 317, 382, 461, 565, 569, 573, 633), 'shaft'),
    **dict.fromkeys((253, 358, 386, 445, 457, 469), 'blade'),
}
MELEE_ART = {eft: i for i, (eft, _) in enumerate(MELEE_CELLS)}
FLIGHT_ART = {eft: (page, i) for page, cells in FLIGHT_CELLS.items() for i, (eft, _) in enumerate(cells)}
WAVE_ART = {eft: i for i, (eft, _) in enumerate(WAVE_CELLS)}
CONTACT_ART = dict(MELEE_CELLS + WAVE_CELLS)
for cells in FLIGHT_CELLS.values():
    CONTACT_ART.update(cells)
PAINTED_IDS = CHAIN_ROWS.keys() | STRIKE_ROWS.keys() | CONTACT_ART.keys()

# Per-martial-art flight silhouette overrides baked directly into each package's vfx.json.
FLIGHT_STYLE_OVERRIDES = {
    249: ((0.28, 0.28), 1.00),  # Bixie Sword straight thrust
    277: ((0.28, 0.34), 1.00),  # Xueshan icy blade
    261: ((0.54, 0.35), 1.00),  # Keep whip-tip curvature with a narrower cross-section
}

# Signature source archives already contain their cast and dissipate clips.
SIGNATURE_IDS = {221, 224, 226}
# These also support fan conversions independently of the default skill form.
FAN_STRIPS = {241, 277, 281, 289, 334, 346, 354, 358, 382, 386}
COMMON_CLIPS = (
    'block', 'evade', 'death_blast', 'rescue_counter', 'five_wheel',
    'poison_spread', 'area_fire', 'area_sand', 'area_ward', 'melee_contact', 'ground_slam',
    'status_applied', 'status_tick', 'status_removed', 'status_break', 'status_mana', 'status_guard',
    'cue_heal', 'cue_positive', 'cue_cleanse', 'cue_sword', 'cue_guardian', 'cue_fire', 'default_wave',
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


def read_clip_source(path):
    """Named WebP masters are already encoded. Keep exact pixels and registration."""
    with zipfile.ZipFile(path) as archive:
        count = sum(name.endswith('.webp') for name in archive.namelist())
        frames = [archive.read(f'{i}.webp') for i in range(count)]
        index = archive.read('index.txt').decode('utf-8') if 'index.txt' in archive.namelist() else ''
        return frames, parse_index_txt(index, count)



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


def build_wugong_package(target, flight_id, phase_clips, *, signature=False, body_length=None, styles=None, light=None,
                         shadow=None):
    """Assemble and write one self-contained martial-art package `{flight_id}.zip`."""
    ordered = []
    phases_meta = {}
    cursor = 0
    for phase in DEFAULT_PHASE_STYLE:
        if phase not in phase_clips:
            if phase not in PHASES:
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
    if shadow:
        metadata['shadow'] = shadow
    if 'spark' in phase_clips and flight_id in CHAIN_ROWS:
        turns = CHAIN_ROWS[flight_id][-1]
        if turns is not None:
            metadata['sparkTurns'] = turns
    return write_vfx_zip(target, ordered, metadata)


def build_common_package(target, clips_by_name):
    """Assemble and write `common.zip` with all shared non-wugong battle VFX clips."""
    ordered = []
    clips_meta = {}
    cursor = 0
    for clip_name in COMMON_CLIPS:
        if clip_name not in clips_by_name:
            raise ValueError(f'common.zip missing required clip: {clip_name}')
        frames, anchors = clips_by_name[clip_name]
        clips_meta[clip_name] = {'start': cursor, 'count': len(frames)}
        ordered.append((clip_name, (frames, anchors)))
        cursor += len(frames)
    metadata = {'version': 1, 'clips': clips_meta}
    return write_vfx_zip(target, ordered, metadata)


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


def cell(image, column, row, columns=4, rows=4, inset=0):
    w, h = image.size
    sprite = image.crop((round(column * w / columns) + inset, round(row * h / rows) + inset,
                         round((column + 1) * w / columns) - inset, round((row + 1) * h / rows) - inset))
    # Soften only outer cell edges to clear faint bleed from adjacent atlas cells.
    mask = Image.new('L', sprite.size, 255)
    draw = ImageDraw.Draw(mask)
    for edge in range(min(14, (min(sprite.size) + 1) // 2)):
        draw.rectangle((edge, edge, sprite.width - 1 - edge, sprite.height - 1 - edge),
                       outline=round(255 * edge / 14))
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


def load_paint(path):
    with Image.open(path) as image:
        sheet = image.convert('RGBA')
    if sheet.getchannel('A').getextrema()[0] != 0:
        raise ValueError(f'{path.name}: transparent background required')
    return sheet


def chain_clips(sheet, trail, head):
    def cut(box, size):
        bounds = tuple(round(v * sheet.size[i % 2] / 1254) for i, v in enumerate(box))
        return sheet.crop(bounds).resize(size, Image.Resampling.LANCZOS)

    # The moving tip stays round even when a short hop compresses the trail.
    bolt = cut(trail, (256, 48))
    height = 36
    width = min(60, round(height * (head[2] - head[0]) / (head[3] - head[1])))
    spark = cut(head, (width, height))
    return {'link': encode_clip([bolt], (255, 24)),
            'spark': encode_clip([spark], (width // 2, height // 2))}


def painted_key(sprite, size):
    # Suppress low-alpha haze before downsampling. Pillow resamples RGBA
    # in premultiplied space to keep the fine ink outlines clean on snow.
    sprite.putalpha(sprite.getchannel('A').point([round(255 * (a / 255) ** 1.6) for a in range(256)]))
    return sprite.resize(size, Image.Resampling.LANCZOS)


def mask_columns(sprite, opacity):
    mask = Image.new('L', (sprite.width, 1))
    mask.putdata([round(255 * opacity(x / (sprite.width - 1))) for x in range(sprite.width)])
    result = sprite.copy()
    result.putalpha(ImageChops.multiply(sprite.getchannel('A'), mask.resize(sprite.size)))
    return result


def melee_clip(sheet, index):
    row, col = divmod(index, 3)
    key = painted_key(cell(sheet, col, row, 3, 6), (76, 76))
    # Lead with the knuckles even on an immediate hit. Reveal towards the
    # wrist, hold the silhouette, then shed the wake as the renderer fades it.
    frames = []
    for i in range(10):
        trailing = max(.61 - i * .23, (i - 5) * .22)
        frames.append(mask_columns(key, lambda x: max(0, min(1, 1 + (x - trailing) * 4))))
    return encode_clip(frames, (48, 36))


def flight_clip(sheet, page, index, flight):
    row, col = divmod(index, 3)
    rows = math.ceil(len(FLIGHT_CELLS[page]) / 3)
    # Register the painted star at the projectile head. Some rows in the
    # masters sit above the grid center, particularly the final staff row.
    tip_y = {'a': (.56, .54, .48, .47, .43, .41),
             'b': (.52, .49, .44, .44, .39, .33),
             'c': (.52, .44, .45, .41, .41)}[page][row]
    tip_x = {'a': (.87, .87, .89), 'b': (.89, .90, .89), 'c': (.90, .90, .91)}[page][col]
    if flight == 569:
        tip_y = .24
    width = 172 if flight == 221 else 174
    key = painted_key(cell(sheet, col, row, 3, rows), (width, 96))
    anchor = (round(width * tip_x), round(key.height * tip_y))
    # A traveling pulse through the ink tail. Keep the leading third solid
    # so frame skipping never makes the collision point wink out.
    frames = []
    for frame in range(8):
        def opacity(x):
            wave = .5 + .5 * math.cos(math.tau * (x * 1.5 - frame / 8))
            return 1 - .54 * max(0, 1 - 1.5 * x) * wave
        frames.append(mask_columns(key, opacity))
    return encode_clip(frames, anchor)


def meridian_clip(sheet):
    # Each ray is its own projectile. A common glint registration keeps the
    # main shot and the five flanks aligned through the entire cycle.
    keys = []
    for center in (198, 508, 816, 1100):
        y = round(center * sheet.height / 1254)
        half = round(96 * sheet.height / 1254)
        brush = sheet.crop((0, y - half, sheet.width, y + half))
        keys.append(painted_key(brush, (189, 88)).convert('RGBa'))
    return encode_clip([f.convert('RGBA') for f in sequence(keys, 8, True)], (180, 44))


def wave_clip(sheet, index):
    row, col = divmod(index, 2)
    # Horizontal artwork, top edge facing out. Align the crest, not the
    # margins, with the center of the collision strip. Leave the floor open.
    center = (126, 300, 466, 646, 815, 985, 1167)[row]
    if index == 5:  # The solar flare rises well above its baseline.
        center = 479
    x = round(sheet.width * col / 2)
    y = round(sheet.height * center / 1312)
    half = round(sheet.height * 62 / 1312)
    brush = sheet.crop((x, y - half, round(sheet.width * (col + 1) / 2), y + half))
    # Overlap tapered ends across the seam, including the last/first pair.
    tile = painted_key(brush, (148, 64)).transpose(Image.Transpose.ROTATE_270)
    strip = Image.new('RGBA', (64, 512))
    for i in range(5):
        strip.alpha_composite(tile, (0, i * 128 - 74))
    return encode_clip([strip], (32, 256))


@lru_cache(maxsize=40)
def contact_clip(path, row, size, immediate, _modified_ns):
    # Many families use the same material on contact. Only encode it once
    # per batch, keeping the archives self-contained at runtime.
    sheet = load_paint(path)
    keys = []
    for column in range(4):
        sprite = cell(sheet, column, row, 4, 6)
        if path.name == 'contact-forms-b.png' and row == 2 and column == 2:
            # An isolated petal in the spray cell belongs to the row above.
            sprite.paste((0, 0, 0, 0), tuple(round(v * sprite.width / 256) for v in (69, 23, 136, 94)))
        keys.append(painted_key(sprite, (size, size)).convert('RGBa'))
    # A piercing head moves on after the contact tick. Its brightest frame
    # must coincide with the tip, even if the first display sample is odd.
    frames = ([keys[1]] + sequence(keys[1:], 11) if immediate
              else sequence(keys[:2], 3)[:-1] + sequence(keys[1:], 10))
    return encode_clip([frame.convert('RGBA') for frame in frames], (size // 2, size // 2))


def painted_clips(source, flight, *, impact_only=False, required=False):
    """Pack all authored forms of this skill, including shared family IDs."""
    clips = {}

    def available(name):
        return required or (source / name).exists()

    if not impact_only:
        if flight in CHAIN_ROWS:
            page, trail, head, _ = CHAIN_ROWS[flight]
            name = f'chain-forms-{page}.png'
            if available(name):
                clips.update(chain_clips(load_paint(source / name), trail, head))
        if flight in MELEE_ART and available('melee-forms.png'):
            clips['strike'] = melee_clip(load_paint(source / 'melee-forms.png'), MELEE_ART[flight])
        if flight == 226:
            if available('meridian.png'):
                clips['flight'] = meridian_clip(load_paint(source / 'meridian.png'))
        elif flight in PRECISION_ROWS and available('precision-forms.png'):
            row = PRECISION_ROWS[flight]
            clips['flight'] = painted_sequence(load_paint(source / 'precision-forms.png'), 4, row,
                                               'flight', (164, 84), (160, 45 if row == 0 else 40), inset=6)
        elif flight in FLIGHT_ART:
            page, index = FLIGHT_ART[flight]
            name = f'flight-forms-{page}.png'
            if available(name):
                clips['flight'] = flight_clip(load_paint(source / name), page, index, flight)
        if flight in WAVE_ART and available('wave-forms.png'):
            clips['wave'] = wave_clip(load_paint(source / 'wave-forms.png'), WAVE_ART[flight])

    if flight in CONTACT_ART:
        page, row = CONTACT_ROWS[CONTACT_ART[flight]]
        path = source / f'contact-forms-{page}.png'
        if required or path.exists():
            # Signature impacts skip ordinary piercing-shot attenuation.
            # In particular, six simultaneous meridians share one screen.
            size = {221: 66, 224: 76, 226: 58}.get(flight, 100)
            clips['impact'] = contact_clip(path, row, size, flight in FLIGHT_ART, path.stat().st_mtime_ns)
    for phase, (name, rows, row, size, anchor) in STRIKE_ROWS.get(flight, {}).items():
        if (not impact_only or phase == 'impact') and available(name):
            clips[phase] = painted_sequence(load_paint(source / name), rows, row, phase, size, anchor)
    return clips


def painted_sequence(sheet, rows, row, phase, size, anchor, *, inset=0):
    keys = []
    for column in range(4):
        sprite = cell(sheet, column, row, 4, rows, inset)
        keys.append(painted_key(sprite, size).convert('RGBa'))
    frames = sequence(keys, 10 if phase == 'strike' else 16, phase == 'flight')
    return encode_clip([frame.convert('RGBA') for frame in frames], anchor)


def martial(source, destination, flight, forms, impact_only=False, *, brushes_only=False):
    """Pack or update one martial-art package `{flight}.zip` from source spritesheets."""
    target = destination / f'{flight}.zip'
    existing_meta = None
    existing_clips = {}
    signature_source = source / 'signature' / target.name
    if flight in SIGNATURE_IDS and not (impact_only or brushes_only) and signature_source.exists():
        existing_meta, existing_clips = read_packaged_clips(signature_source)
    elif target.exists():
        existing_meta, existing_clips = read_packaged_clips(target)
    elif impact_only or brushes_only:
        raise FileNotFoundError(f'{target} must exist for a partial update')
    elif flight in SIGNATURE_IDS:
        raise FileNotFoundError(f'Missing signature source {signature_source}')

    atlas = None
    source_name = f'eft{flight:03}.png'
    if flight in SIGNATURE_IDS and not impact_only:
        brushes_only = True

    def load_base_atlas():
        nonlocal atlas
        if atlas is None:
            atlas = load_paint(source / source_name)
        return atlas

    wave = bool(forms & {FAN, RING}) or flight in FAN_STRIPS or 'wave' in existing_clips
    # Two Forces uses a full-size directional canvas for its non-link phases.
    compact_chain = forms == {CHAIN} and flight != 305
    phase_clips = dict(existing_clips)
    painted = painted_clips(source, flight, impact_only=impact_only, required=brushes_only)
    for phase_idx, phase in enumerate(PHASES):
        # Fan conversions may still need a strip from the old base sheet.
        build_strip = phase == 'flight' and wave and 'wave' not in painted
        if brushes_only or (impact_only and phase != 'impact') or (phase in painted and not build_strip):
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
        if build_strip:
            strips = [wave_strip(sprite, RING in forms) for sprite in sprites]
            phase_clips['wave'] = encode_clip(sequence(strips, 16, True), (32, 128))
            if phase in painted:
                continue
        size = ((112, 112), (208, 104), (152, 152), (112, 112))[phase_idx]
        if compact_chain:
            size = ((96, 96), (104, 64), (112, 112), (80, 80))[phase_idx]
        anchor = (round(size[0] * .88) if phase_idx == 1 and not compact_chain else size[0] // 2, size[1] // 2)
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

    preserved_styles = {}
    signature = False
    light = None
    body_length = None
    if existing_meta:
        signature = bool(existing_meta.get('signature', False))
        existing_phases = existing_meta.get('phases', {})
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
        if impact_only or brushes_only:
            light = existing_meta.get('light')
            body_length = existing_meta.get('bodyLength')

    phase_clips.update(painted)
    shadow = existing_meta.get('shadow') if existing_meta else None
    if 'flight' in painted:
        shadow = PROJECTILE_SHADOWS.get(flight)
        if flight in FLIGHT_ART:
            # The old needle-thin flight overrides are specific to the legacy
            # canvases. Signature rays keep their horizontal reach.
            preserved_styles['flight'] = {221: ((.65, .46), 1.0), 226: ((.54, .48), 1.0)}.get(
                flight, DEFAULT_PHASE_STYLE['flight'])
        body_length = None  # Infer the new hand plane from the packed anchor.
        light = None
    elif 'wave' in painted:
        light = sample_light_from_webp_bytes(painted['wave'][0])
    elif 'strike' in painted:
        light = sample_light_from_webp_bytes(painted['strike'][0])
    elif 'link' in painted and forms == {CHAIN}:
        light = sample_light_from_webp_bytes(painted['link'][0])

    return build_wugong_package(
        target,
        flight,
        phase_clips,
        signature=signature,
        body_length=body_length,
        styles=preserved_styles,
        light=light,
        shadow=shadow,
    )


def update_common_from_sources(source, destination, *, area_fire_only=False):
    """Assemble common.zip from named clip masters, fields and status sheets."""
    target = destination / 'common.zip'
    clips = {}
    if target.exists() or area_fire_only:
        _, clips = read_packaged_clips(target)
    if not area_fire_only:
        for name in COMMON_CLIPS:
            master = source / 'common' / f'{name}.zip'
            if master.exists():
                clips[name] = read_clip_source(master)

    fire_source = source / 'area-fire-lossless.zip'
    if not fire_source.exists():
        fire_source = source / 'area-fire-original.zip'
    if area_fire_only or fire_source.exists():
        frames, anchors = read_clip_source(fire_source)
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
    selection.add_argument('--common-only', action='store_true', help='Update generated clips in common.zip')
    selection.add_argument('--brushes-only', action='store_true', help='Update only painted attacks and matching contacts')
    selection.add_argument('--area-fire-only', action='store_true', help='Encode the area_fire source clip at WebP Q80')
    selection.add_argument('--skill', type=int, help='Magic ID to repack')
    selection.add_argument('--eft', type=int, help='Battle VFX package ID to repack')
    args = parser.parse_args()

    if args.impact_only and args.skill is None and args.eft is None:
        parser.error('--impact-only requires --skill or --eft')

    args.destination.mkdir(parents=True, exist_ok=True)

    if args.common_only or args.area_fire_only:
        entry = update_common_from_sources(args.source, args.destination, area_fire_only=args.area_fire_only)
        print(json.dumps(entry, indent=2))
        return

    skills = database_forms(args.database)
    forms_by_flight = {}
    for eft, form in skills.values():
        if eft >= 240 or eft in SIGNATURE_IDS:
            forms_by_flight.setdefault(eft, set()).add(form)

    if args.brushes_only:
        for flight in sorted(PAINTED_IDS):
            martial(args.source, args.destination, flight, forms_by_flight.get(flight, set()), brushes_only=True)
        print(f'Updated {len(PAINTED_IDS)} painted packages in {args.destination}.')
        return

    if args.skill is not None or args.eft is not None:
        flight = args.eft
        if args.skill is not None:
            if args.skill not in skills:
                parser.error(f'Unknown magic ID {args.skill}')
            flight, _ = skills[args.skill]
            if flight < 240 and flight not in SIGNATURE_IDS:
                parser.error(f'Magic {args.skill} uses non-martial VFX {flight}')
        entry = martial(args.source, args.destination, flight, forms_by_flight.get(flight, set()), args.impact_only)
        print(json.dumps(entry, indent=2))
        return

    entries = []
    if not args.allow_partial or (args.source / 'common').exists() or (args.destination / 'common.zip').exists():
        entries.append(update_common_from_sources(args.source, args.destination))

    configured_ids = configured_independent_vfx_ids(args.config_dir)
    for vfx_id in configured_ids:
        forms_by_flight.setdefault(vfx_id, set())
    for sheet in args.source.glob('eft*.png'):
        if sheet.stem[3:].isdigit():
            forms_by_flight.setdefault(int(sheet.stem[3:]), set())
    for flight, forms in sorted(forms_by_flight.items()):
        master = (args.source / 'signature' / f'{flight}.zip' if flight in SIGNATURE_IDS
                  else args.source / f'eft{flight:03}.png')
        if not master.exists():
            if args.allow_partial:
                continue
            parser.error(f'Missing VFX source {master}.')

        entries.append(martial(args.source, args.destination, flight, forms))
    print(f'Packed {len(entries)} VFX packages, {sum(e["bytes"] for e in entries):,} bytes.')


if __name__ == '__main__':
    main()
