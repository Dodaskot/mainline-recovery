# SPDX-License-Identifier: MIT
"""Shared theme compiler and editor format used by Recovery and Mainline Shell."""
import base64
import binascii
import contextlib
import json
import os
import re
import secrets
import struct
import zlib

MAGIC = b'A22XTHM1'
SOURCE_LIMIT = 8 * 1024 * 1024
IMAGE_WIDTH, IMAGE_HEIGHT = 540, 1204
THUMB_WIDTH, THUMB_HEIGHT = 117, 261
INSTALLED_LIMIT = 8
FLAG_UI, FLAG_TERMINAL, FLAG_BENTO, FLAG_LIGHT = 1, 2, 4, 8
# the glass of the maximum and balanced effects: the engine's liquid glass, or that of Windows 7's Aero (2026-11-28)
FLAG_AERO = 16
# a theme's own pictures for parts of the interface (2026-11-29): RGBA, after the backdrop; the Windows 7 look's
# Start button is "orb" (three states one above the other: normal, lit, pressed), and the four windows' icons on
# its taskbar, desktop and Start menu are "overview", "systems", "files" and "tools"; its notification area at the top
# "tray-network", "tray-bluetooth", "tray-volume", "tray-battery" and "tray-flag", and its sliders "trackbar-thumb" and
# "trackbar-track" (THEMES_API.md tells their frames)
FLAG_PICTURES = 32
PICTURES_MAGIC = b'A22XPIC1'
PICTURE_NAMES = ('orb', 'overview', 'systems', 'files', 'tools', 'tray-network', 'tray-bluetooth', 'tray-volume',
                 'tray-battery', 'tray-flag', 'trackbar-thumb', 'trackbar-track', 'palette',
                 'caption-min', 'caption-max', 'caption-close', 'glyph-min', 'glyph-max', 'glyph-restore', 'glyph-close',
                 'taskbar-button', 'show-desktop', 'tray-arrow', 'icons', 'icons-2')
PICTURE_SIDE = 512
PICTURES_LIMIT = 4 * 1024 * 1024
LOOKS = ('liquid', 'aero')
COLORS = ('bg', 'panel', 'panel2', 'line', 'edge', 'text', 'muted', 'accent', 'container', 'container_edge', 'on_accent',
          'icon_fill', 'knob', 'green', 'red', 'blue', 'purple', 'danger', 'toast_fill', 'toast_text', 'shadow',
          'hero_top', 'hero_bottom', 'hero_text', 'hero_sub')
REQUIRED = ('bg', 'panel', 'text', 'muted', 'accent', 'on_accent')
# The names the interface already uses for its own themes and terminal colors.
RESERVED = {'graphite', 'daylight', 'aurora', 'amoled', 'auto', 'catppuccin-mocha', 'catppuccin-latte', 'dracula', 'nord', 'tokyo-night',
            'gruvbox-dark', 'gruvbox-light', 'solarized-dark', 'solarized-light'}
# What cannot be read is refused. Tighter limits for the built-in themes are in ui/tools/check_themes.py.
READABLE = (('text', 'bg', 4.5), ('text', 'panel', 4.5), ('text', 'panel2', 4.5), ('text', 'container', 4.5), ('muted', 'panel', 3),
            ('muted', 'bg', 3), ('on_accent', 'accent', 3), ('accent', 'panel', 2), ('hero_text', 'hero_top', 3), ('hero_text', 'hero_bottom', 3),
            ('toast_text', 'toast_fill', 4.5))
HEADER = struct.Struct('<8s' + 'I' + 'I' * (len(COLORS) + 12 + 2 + 16) + 'III' + 'II' + 'IIII' + '24s48s80s')


class ThemeError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


def require(condition, code, message):
    if not condition:
        raise ThemeError(code, message)


def color(value, name):
    require(isinstance(value, str) and re.fullmatch(r'#[0-9a-fA-F]{6}', value), 'THEME_BAD_COLOR', f'{name} must look like #rrggbb')
    return int(value[1:], 16)


def mix(one, two, amount):
    return sum(round(((one >> shift) & 255) * (1 - amount) + ((two >> shift) & 255) * amount) << shift for shift in (16, 8, 0))


def luminance(value):
    channels = []
    for shift in (16, 8, 0):
        channel = ((value >> shift) & 255) / 255
        channels.append(channel / 12.92 if channel <= .04045 else ((channel + .055) / 1.055) ** 2.4)
    return .2126 * channels[0] + .7152 * channels[1] + .0722 * channels[2]


def contrast(one, two):
    light, dark = sorted((luminance(one), luminance(two)), reverse=True)
    return (light + .05) / (dark + .05)


def text_field(value, limit, name):
    require(isinstance(value, str) and value.strip() and value.isprintable(), 'THEME_BAD_TEXT', f'{name} must be plain text')
    encoded = value.strip().encode()
    require(len(encoded) < limit, 'THEME_BAD_TEXT', f'{name} is too long')
    return encoded


def readability(condition, message, warnings):
    if condition:
        return
    if warnings is None:
        raise ThemeError('THEME_UNREADABLE', message)
    warnings.append(message)


def interface_colors(source, dark, warnings=None):
    values = source.get('colors')
    require(isinstance(values, dict), 'THEME_BAD_FORMAT', 'colors must be an object')
    known = set(COLORS) | {'tile_fill', 'tile_ink', 'terminal_bg', 'terminal_fg'}
    unknown = sorted(set(values) - known)
    require(not unknown, 'THEME_BAD_FORMAT', f'Unknown color: {unknown[0]}' if unknown else '')
    for name in REQUIRED:
        require(name in values, 'THEME_BAD_FORMAT', f'The color {name} is required')
    c = {name: color(value, name) for name, value in values.items() if name not in ('tile_fill', 'tile_ink')}
    bg, panel, text, accent = c['bg'], c['panel'], c['text'], c['accent']
    defaults = {
        'panel2': mix(panel, text, .1), 'line': mix(panel, text, .16), 'edge': mix(panel, text, .1), 'container': mix(bg, accent, .22),
        'container_edge': mix(bg, accent, .36), 'icon_fill': mix(panel, accent, .18), 'knob': text,
        'green': 0x79d7ae if dark else 0x007948, 'red': 0xff8b8b if dark else 0xc51d28,
        'blue': 0x99c8ff if dark else 0x0060c1, 'purple': 0xc9a3ff if dark else 0x8632b6,
        'toast_fill': text, 'toast_text': bg, 'shadow': 0 if dark else mix(bg, 0, .7), 'hero_top': mix(bg, accent, .55),
        'hero_bottom': mix(bg, accent, .3), 'hero_text': 0xffffff if dark else 0x000000,
    }
    for name, value in defaults.items():
        c.setdefault(name, value)
    c.setdefault('danger', mix(bg, c['red'], .2))
    c.setdefault('hero_sub', mix(c['hero_text'], c['hero_bottom'], .2))
    c.setdefault('terminal_bg', mix(bg, 0, .3) if dark else bg)
    c.setdefault('terminal_fg', text)
    tiles = []
    for name, fallback in (('tile_fill', c['container']), ('tile_ink', accent)):
        items = values.get(name, [])
        require(isinstance(items, list) and len(items) in (0, 6), 'THEME_BAD_FORMAT', f'{name} needs six colors')
        tiles.append([color(item, name) for item in items] or [fallback] * 6)
    for one, two, least in READABLE:
        ratio = contrast(c[one], c[two])
        readability(ratio >= least, f'{one} on {two} ({ratio:.1f}:1, needs {least}:1)', warnings)
    for ink, fill in zip(tiles[1], tiles[0]):
        readability(contrast(ink, fill) >= 2, 'A tile icon is hard to see', warnings)
    return c, tiles


def terminal_colors(source, warnings=None):
    value = source.get('terminal')
    require(isinstance(value, dict), 'THEME_BAD_FORMAT', 'terminal must be an object')
    palette = value.get('palette')
    require(isinstance(palette, list) and len(palette) == 16, 'THEME_BAD_FORMAT', 'The terminal palette needs 16 colors')
    background, foreground = color(value.get('background'), 'background'), color(value.get('foreground'), 'foreground')
    readability(contrast(background, foreground) >= 4.5, 'Terminal text is hard to read', warnings)
    return background, foreground, [color(item, 'palette') for item in palette]


def picture(value):
    require(isinstance(value, dict), 'THEME_BAD_FORMAT', 'image must be an object')
    width, height, data = value.get('width'), value.get('height'), value.get('data')
    require(type(width) is int and type(height) is int and 1 <= width <= IMAGE_WIDTH and 1 <= height <= IMAGE_HEIGHT, 'THEME_BAD_IMAGE',
            f'The picture may be at most {IMAGE_WIDTH} x {IMAGE_HEIGHT}')
    require(isinstance(data, str), 'THEME_BAD_IMAGE', 'The picture data must be text')
    try:
        packed = base64.b64decode(data, validate=True)
        reader = zlib.decompressobj()
        pixels = reader.decompress(packed, width * height * 3 + 1)
    except (binascii.Error, ValueError, zlib.error):
        raise ThemeError('THEME_BAD_IMAGE', 'The picture cannot be read') from None
    require(len(pixels) == width * height * 3 and reader.eof, 'THEME_BAD_IMAGE', 'The picture has the wrong size')
    return width, height, pixels


def pictures(value):
    """The theme's own pictures: {name: {width, height, data}}, data being zlib-packed RGBA in base64."""
    require(isinstance(value, dict) and 1 <= len(value) <= len(PICTURE_NAMES), 'THEME_BAD_FORMAT', 'pictures must name what they are for')
    out, total = [], 0
    for name in sorted(value):
        item = value[name]
        require(name in PICTURE_NAMES, 'THEME_BAD_FORMAT', f'Unknown picture: {name}')
        require(isinstance(item, dict), 'THEME_BAD_FORMAT', 'a picture must be an object')
        width, height, data = item.get('width'), item.get('height'), item.get('data')
        require(type(width) is int and type(height) is int and 1 <= width <= PICTURE_SIDE and 1 <= height <= PICTURE_SIDE,
                'THEME_BAD_IMAGE', f'A picture may be at most {PICTURE_SIDE} x {PICTURE_SIDE}')
        require(isinstance(data, str), 'THEME_BAD_IMAGE', 'The picture data must be text')
        try:
            reader = zlib.decompressobj()
            rgba = reader.decompress(base64.b64decode(data, validate=True), width * height * 4 + 1)
        except (binascii.Error, ValueError, zlib.error):
            raise ThemeError('THEME_BAD_IMAGE', 'The picture cannot be read') from None
        require(len(rgba) == width * height * 4 and reader.eof, 'THEME_BAD_IMAGE', 'The picture has the wrong size')
        total += len(rgba)
        out.append((name, width, height, rgba))
    require(total <= PICTURES_LIMIT, 'THEME_TOO_LARGE', 'The pictures are too large')
    return out


def pictures_block(items):
    """The compiled form: a magic, a count, then each picture's name, size and RGBA."""
    block = PICTURES_MAGIC + struct.pack('<I', len(items))
    for name, width, height, rgba in items:
        block += struct.pack('<16sII', name.encode(), width, height) + rgba
    return block


def read_pictures(source):
    """The pictures block of a compiled theme or an editor draft, back as the source's form."""
    head = source.read(12)
    require(len(head) == 12 and head[:8] == PICTURES_MAGIC, 'THEME_BAD_FORMAT', 'Invalid pictures')
    count, = struct.unpack('<I', head[8:])
    require(1 <= count <= len(PICTURE_NAMES), 'THEME_BAD_FORMAT', 'Invalid pictures')
    out = {}
    for _ in range(count):
        entry = source.read(24)
        require(len(entry) == 24, 'THEME_BAD_FORMAT', 'Invalid pictures')
        raw, width, height = struct.unpack('<16sII', entry)
        name = raw.split(b'\0', 1)[0].decode('ascii', 'replace')
        require(name in PICTURE_NAMES and 1 <= width <= PICTURE_SIDE and 1 <= height <= PICTURE_SIDE, 'THEME_BAD_FORMAT', 'Invalid pictures')
        rgba = source.read(width * height * 4)
        require(len(rgba) == width * height * 4, 'THEME_BAD_FORMAT', 'Invalid pictures')
        out[name] = dict(width=width, height=height, data=base64.b64encode(zlib.compress(rgba, 6)).decode('ascii'))
    return out


def thumbnail(width, height, pixels):
    """A small copy for the theme list. Four samples per point keep thin lines from vanishing."""
    out = bytearray()
    for y in range(THUMB_HEIGHT):
        rows = [min(height - 1, (2 * y + k) * height // (2 * THUMB_HEIGHT)) for k in (0, 1)]
        for x in range(THUMB_WIDTH):
            columns = [min(width - 1, (2 * x + k) * width // (2 * THUMB_WIDTH)) for k in (0, 1)]
            spots = [(row * width + column) * 3 for row in rows for column in columns]
            out += bytes(sum(pixels[spot + channel] for spot in spots) // 4 for channel in range(3))
    return bytes(out)


def pixel(pixels, width, x, y):
    spot = (y * width + x) * 3
    return pixels[spot] << 16 | pixels[spot + 1] << 8 | pixels[spot + 2]


def compile_theme(data, fallback_code='', *, warnings=None):
    """Return (code, name, flags, compiled bytes) for the contents of a theme file."""
    require(len(data) <= SOURCE_LIMIT, 'THEME_TOO_LARGE', 'The theme file is too large')
    try:
        source = json.loads(data)
    except (ValueError, RecursionError):
        raise ThemeError('THEME_NOT_JSON', 'This is not a theme file') from None
    require(isinstance(source, dict) and source.get('format') == 1, 'THEME_NOT_JSON', 'This is not a theme file')
    code = source.get('code', fallback_code)
    require(isinstance(code, str) and re.fullmatch(r'[a-z0-9-]{3,23}', code), 'THEME_BAD_CODE', 'code must use 3 to 23 letters, digits or hyphens')
    require(code not in RESERVED, 'THEME_BAD_CODE', 'This name belongs to a built-in theme')
    name = text_field(source.get('name'), 48, 'name')
    note = text_field(source['note'], 80, 'note') if 'note' in source else b''
    has_colors, has_terminal = 'colors' in source, 'terminal' in source
    require(has_colors or has_terminal, 'THEME_BAD_FORMAT', 'The file has neither interface nor terminal colors')
    flags = 0
    colors, tiles, alphas = dict.fromkeys(COLORS, 0), [[0] * 6, [0] * 6], [255, 255, 0]
    colors.update(terminal_bg=0, terminal_fg=0)
    width = height = 0
    pixels = thumb = extra = b''
    if has_colors:
        flags |= FLAG_UI
        raw = source['colors'].get('bg') if isinstance(source['colors'], dict) else None
        dark = source.get('dark', luminance(color(raw, 'bg')) < .25 if raw is not None else True)
        require(isinstance(dark, bool), 'THEME_BAD_FORMAT', 'dark must be true or false')
        flags |= 0 if dark else FLAG_LIGHT
        colors, tiles = interface_colors(source, dark, warnings)
        if 'image' in source:
            width, height, pixels = picture(source['image'])
            thumb = thumbnail(width, height, pixels)
        if 'pictures' in source:
            extra = pictures_block(pictures(source['pictures']))
            flags |= FLAG_PICTURES
        glass = source.get('glass', {})
        require(isinstance(glass, dict), 'THEME_BAD_FORMAT', 'glass must be an object')
        # Glass needs something behind it, so a theme without a picture stays solid unless it asks.
        alphas = [glass.get('surface_alpha', 176 if pixels else 255), glass.get('edge_alpha', 110 if pixels else 255), glass.get('shadow_strength', 70 if pixels else 0)]
        require(all(type(item) is int and 0 <= item <= 255 for item in alphas) and alphas[0] >= 96, 'THEME_BAD_FORMAT', 'glass values must be 0 to 255, surface_alpha at least 96')
        blur = glass.get('blur', 0)
        require(type(blur) is int and 0 <= blur <= 100, 'THEME_BAD_FORMAT', 'glass.blur must be 0 to 100')
        flags |= blur << 8
        layout = source.get('layout', 'tiles')
        require(layout in ('tiles', 'list'), 'THEME_BAD_FORMAT', 'layout must be tiles or list')
        flags |= FLAG_BENTO if layout == 'tiles' else 0
        look = source.get('look', 'liquid')
        require(look in LOOKS, 'THEME_BAD_FORMAT', 'look must be liquid or aero')
        flags |= FLAG_AERO if look == 'aero' else 0
        geometry = source.get('tile_style', {})
        require(isinstance(geometry, dict), 'THEME_BAD_FORMAT', 'tile_style must be an object')
        for field, maximum, shift in (('radius', 90, 16), ('icon_radius', 42, 23), ('border', 6, 29)):
            if field in geometry:
                value = geometry[field]
                require(type(value) is int and 0 <= value <= maximum, 'THEME_BAD_FORMAT',
                        f'tile_style.{field} must be 0 to {maximum}')
                flags |= (value + 1) << shift

    palette = [0] * 16
    if has_terminal:
        flags |= FLAG_TERMINAL
        colors['terminal_bg'], colors['terminal_fg'], palette = terminal_colors(source, warnings)
    top, bottom = colors['bg'], colors['bg']
    if pixels:
        top, bottom = pixel(pixels, width, width // 2, height // 10), pixel(pixels, width, width // 2, height * 9 // 10)
    header = HEADER.pack(MAGIC, flags, *(colors[name] for name in COLORS), *tiles[0], *tiles[1], colors['terminal_bg'], colors['terminal_fg'], *palette,
                         *alphas, top, bottom, width, height, THUMB_WIDTH if thumb else 0, THUMB_HEIGHT if thumb else 0, code.encode(), name, note)
    return code, name.decode(), flags, header + thumb + pixels + extra


def code_from_name(stem):
    """A theme's code from its file name, when the theme gives none; tools/pack_theme.py uses it too."""
    return re.sub(r'[^a-z0-9-]+', '-', stem.lower()).strip('-')[:23]


def write_file(folder, name, data):
    folder.mkdir(mode=0o700, parents=True, exist_ok=True)
    # A name of its own for each write: two imports of one theme no longer share NAME.new (2026-11-14 review).
    temporary = folder / ('.%s.%d.%s.new' % (name, os.getpid(), secrets.token_hex(4)))
    fd = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW | os.O_CLOEXEC, 0o600)
    try:
        try:
            view = memoryview(data)
            while view:
                view = view[os.write(fd, view):]
            os.fsync(fd)
        finally:
            os.close(fd)
        temporary.replace(folder / name)
    except BaseException:
        # A write that failed leaves nothing (2026-11-14 review: each failed import left its own
        # temporary file on a full cache).
        with contextlib.suppress(OSError):
            temporary.unlink()
        raise


def compile_editor(path, installed, bundled, *, warnings):
    """Convert the native editor draft to the same source model validated for PC themes."""
    with path.open('rb') as source:
        header = source.read(HEADER.size)
        require(len(header) == HEADER.size, 'THEME_BAD_FORMAT', 'Incomplete editor draft')
        magic, flags, *fields = HEADER.unpack(header)
        require(magic == MAGIC and flags & FLAG_UI, 'THEME_BAD_FORMAT', 'Invalid editor draft')
        ink = ['#%06x' % value for value in fields[:55]]
        surface, edge, shadow, _, _, width, height = fields[55:62]
        code, name, note = (field.split(b'\0', 1)[0].decode('utf-8') for field in fields[-3:])
        require(width <= IMAGE_WIDTH and height <= IMAGE_HEIGHT and bool(width) == bool(height),
                'THEME_BAD_IMAGE', 'Invalid backdrop dimensions')
        pixels = source.read(width * height * 3)
        require(len(pixels) == width * height * 3, 'THEME_BAD_IMAGE', 'Incomplete editor backdrop')
        kept = read_pictures(source) if flags & FLAG_PICTURES else None
        require(not source.read(1), 'THEME_BAD_FORMAT', 'Invalid editor draft')
    colors = dict(zip(COLORS, ink[:25]))
    colors.update(tile_fill=ink[25:31], tile_ink=ink[31:37], terminal_bg=ink[37], terminal_fg=ink[38])
    if code:
        require(re.fullmatch(r'[a-z0-9-]{3,23}', code) and code not in RESERVED,
                'THEME_BAD_CODE', 'Invalid custom theme identifier')
        saved = installed / (code + '.theme')
        require(saved.is_file() and not saved.is_symlink(), 'THEME_MISSING', 'The theme was removed')
    else:
        number = next((i for i in range(1, INSTALLED_LIMIT + 1)
                       if not any((folder / f'custom-{i}.theme').exists() for folder in (installed, bundled))), None)
        require(number is not None, 'THEME_LIMIT', 'Remove a custom theme first')
        code = f'custom-{number}'
    draft = dict(format=1, code=code, name=name, colors=colors,
                 dark=not bool(flags & FLAG_LIGHT), layout='tiles' if flags & FLAG_BENTO else 'list',
                 look='aero' if flags & FLAG_AERO else 'liquid',
                 glass=dict(surface_alpha=surface, edge_alpha=edge, shadow_strength=shadow, blur=(flags >> 8) & 127),
                 tile_style={field: encoded - 1 for field, encoded in
                             (('radius', (flags >> 16) & 127), ('icon_radius', (flags >> 23) & 63),
                              ('border', (flags >> 29) & 7)) if encoded})
    if note:
        draft['note'] = note
    if flags & FLAG_TERMINAL:
        draft['terminal'] = dict(background=ink[37], foreground=ink[38], palette=ink[39:55])
    if pixels:
        draft['image'] = dict(width=width, height=height, data=base64.b64encode(zlib.compress(pixels, 1)).decode('ascii'))
    if kept:
        draft['pictures'] = kept
    return compile_theme(json.dumps(draft).encode(), warnings=warnings)
