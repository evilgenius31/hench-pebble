"""Draws the app's icons: an original design (a chat bubble with a >_ prompt), not T3 Code's logo.

    python -I tools/make_icon.py                  # watch menu icon -> watch/resources/icon/menu_icon.png
    python -I tools/make_icon.py --store OUT_DIR  # store icons, 48 and 144 px

The menu icon is 25x25 in the Pebble palette and is drawn at 16x, then
reduced and snapped to two colours so it stays crisp on the watch.
"""
import os
import sys

from PIL import Image, ImageDraw

BLUE = (0, 85, 170)      # Pebble GColorCobaltBlue
BLUE_LIGHT = (0, 170, 255)
WHITE = (255, 255, 255)


def draw(size, scale=8, flat=False):
    s = size * scale
    img = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    u = s / 24.0  # design grid: 24 units across

    # Bubble with a tail at the bottom left.
    d.rounded_rectangle([1 * u, 2 * u, 23 * u, 18 * u], radius=4 * u, fill=BLUE)
    d.polygon([(4 * u, 16 * u), (4 * u, 22.5 * u), (10 * u, 17 * u)], fill=BLUE)
    if not flat:
        d.rounded_rectangle([1 * u, 2 * u, 23 * u, 7 * u], radius=4 * u, fill=BLUE_LIGHT)
        d.rectangle([1 * u, 5 * u, 23 * u, 7.5 * u], fill=BLUE)

    # ">" chevron and "_" cursor.
    w = 2.2 * u
    d.line([(5.5 * u, 6.5 * u), (10 * u, 10 * u), (5.5 * u, 13.5 * u)], fill=WHITE, width=int(w), joint='curve')
    d.rectangle([12 * u, 12.4 * u, 18.5 * u, 12.4 * u + w], fill=WHITE)

    return img.resize((size, size), Image.LANCZOS)


def snap_to_palette(img):
    """Two colours plus transparency, so the 25 px icon has no muddy edges."""
    out = Image.new('RGBA', img.size, (0, 0, 0, 0))
    src, dst = img.load(), out.load()
    for y in range(img.size[1]):
        for x in range(img.size[0]):
            r, g, b, a = src[x, y]
            if a < 110:
                continue
            dst[x, y] = WHITE + (255,) if (r + g + b) / 3 > 150 else BLUE + (255,)
    return out


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    if len(sys.argv) >= 3 and sys.argv[1] == '--store':
        out = sys.argv[2]
        os.makedirs(out, exist_ok=True)
        for size in (80, 144):
            draw(size, scale=8).save(os.path.join(out, 'icon_%d.png' % size))
        print('wrote', out)
    else:
        path = os.path.join(root, 'watch', 'resources', 'icon', 'menu_icon.png')
        os.makedirs(os.path.dirname(path), exist_ok=True)
        snap_to_palette(draw(25, scale=16, flat=True)).save(path)
        print('wrote', path)


if __name__ == '__main__':
    main()
