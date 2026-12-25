#!/usr/bin/env python3
"""Draws the Marketta icon: a lady in profile, in pen and ink, with a quill in her bun.

  icon.py                 write the files in src/icon (needs rsvg-convert and, on macOS, iconutil)
  icon.py --svg [--small] print one drawing

The small drawing has fewer, bolder lines for sizes of 64 pixels and less.
"""
import math
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path



def export():
    folder = Path(__file__).resolve().parent.parent / "src" / "icon"
    folder.mkdir(exist_ok=True)

    def render(size, target):
        small = ["--small"] if size <= 64 else []
        svg = subprocess.run([sys.executable, __file__, "--svg", *small],
                             check=True, capture_output=True).stdout
        subprocess.run(["rsvg-convert", "-w", str(size), "-h", str(size), "-o", str(target)],
                       input=svg, check=True)

    for size in (32, 64, 256):
        render(size, folder / f"marketta-{size}.png")
    with tempfile.TemporaryDirectory() as place:
        pictures = []
        for size in (16, 32, 48, 256):
            picture = Path(place) / f"{size}.png"
            render(size, picture)
            pictures.append((size % 256, picture.read_bytes()))
        # An .ico file is a table of sizes and places, followed by the pictures.
        table, start = struct.pack("<HHH", 0, 1, len(pictures)), 6 + 16 * len(pictures)
        for size, data in pictures:
            table += struct.pack("<BBBBHHII", size, size, 0, 0, 1, 32, len(data), start)
            start += len(data)
        (folder / "marketta.ico").write_bytes(table + b"".join(data for _, data in pictures))
    if sys.platform == "darwin":
        with tempfile.TemporaryDirectory() as place:
            iconset = Path(place) / "marketta.iconset"
            iconset.mkdir()
            for size in (16, 32, 128, 256, 512):
                render(size, iconset / f"icon_{size}x{size}.png")
                render(size * 2, iconset / f"icon_{size}x{size}@2x.png")
            subprocess.run(["iconutil", "-c", "icns", str(iconset), "-o",
                            str(folder / "marketta.icns")], check=True)


if "--svg" not in sys.argv:
    export()
    sys.exit()

SMALL = "--small" in sys.argv
INK = "#15151a"
PAPER = "#fbfbf9"
rng = random.Random(1887)
out = []


def spline(points, steps=14):
    """A smooth curve through the points (centripetal enough for our spacing)."""
    p = [points[0], *points, points[-1]]
    curve = []
    for i in range(1, len(p) - 2):
        a, b, c, d = p[i - 1 : i + 3]
        for s in range(steps):
            t = s / steps
            curve.append(tuple(
                0.5 * (2 * b[k] + (c[k] - a[k]) * t
                       + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t
                       + (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t ** 3)
                for k in (0, 1)))
    curve.append(points[-1])
    return curve


def resample(curve, count):
    lengths = [0]
    for a, b in zip(curve, curve[1:]):
        lengths.append(lengths[-1] + math.dist(a, b))
    result, j = [], 0
    for i in range(count):
        want = lengths[-1] * i / (count - 1)
        while j < len(curve) - 2 and lengths[j + 1] < want:
            j += 1
        span = lengths[j + 1] - lengths[j] or 1
        f = (want - lengths[j]) / span
        a, b = curve[j], curve[j + 1]
        result.append((a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f))
    return result


def path(points):
    return "M" + "L".join(f"{x:.1f} {y:.1f}" for x, y in points) + "Z"


def fill(points, color):
    out.append(f'<path fill="{color}" d="{path(points)}"/>')


def swell(t):
    """The pressure of a pen: thin at both ends."""
    return math.sin(math.pi * min(1, max(0, t))) ** 0.6


def stroke(curve, width, pressure=swell, color=INK, count=40):
    pts = resample(curve, count)
    left, right = [], []
    for i, (x, y) in enumerate(pts):
        a, b = pts[max(0, i - 1)], pts[min(count - 1, i + 1)]
        dx, dy = b[0] - a[0], b[1] - a[1]
        n = math.hypot(dx, dy) or 1
        w = max(0.35, width * pressure(i / (count - 1))) / 2
        left.append((x - dy / n * w, y + dx / n * w))
        right.append((x + dy / n * w, y - dx / n * w))
    fill(left + right[::-1], color)


def pen(points, width, pressure=swell, color=INK):
    stroke(spline(points), width, pressure, color)


def between(guides, u, count=40):
    """The curve at u (0 to 1) in the sheet spanned by the guide curves."""
    rows = [resample(spline(g), count) for g in guides]
    f = u * (len(rows) - 1)
    i = min(int(f), len(rows) - 2)
    f -= i
    return [(a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f)
            for a, b in zip(rows[i], rows[i + 1])]


def lock(guides, lines, width, shine, depth=0.8):
    """Strands of hair: ink lines that thin out where the light falls."""
    for i in range(lines):
        u = (i + 0.5) / lines
        middle = shine + 0.05 * math.sin(u * 9) + rng.uniform(-0.03, 0.03)
        w = width * rng.uniform(0.88, 1.12)

        def pressure(t, middle=middle):
            light = math.exp(-(((t - middle) / 0.15) ** 2))
            return (1 - depth * light) * min(1, 0.35 + 8 * t, 0.35 + 8 * (1 - t))

        stroke(between(guides, u), w, pressure, count=56)


def hatch(first, last, lines, width):
    for i in range(lines):
        u = i / max(1, lines - 1)
        a = tuple(first[0][k] + (last[0][k] - first[0][k]) * u for k in (0, 1))
        b = tuple(first[1][k] + (last[1][k] - first[1][k]) * u for k in (0, 1))
        bend = ((a[0] + b[0]) / 2 + 4, (a[1] + b[1]) / 2 + 5)
        pen([a, bend, b], width, lambda t: 1 - 0.85 * t)


BOLD = 1.9 if SMALL else 1

# Quill, behind the head. Its shaft goes through the bun.
SHAFT = [(640, 428), (706, 318), (782, 226), (896, 158)]
shaft = resample(spline(SHAFT), 60)


def vane(side, reach):
    edge = []
    for i in range(24, 60):
        t = (i - 24) / 35
        a, b = shaft[i - 1], shaft[min(59, i + 1)]
        n = math.dist(a, b)
        nx, ny = -(b[1] - a[1]) / n * side, (b[0] - a[0]) / n * side
        w = reach * math.sin(math.pi * t ** 0.8) ** 0.7 if t < 1 else 0
        edge.append((shaft[i][0] + nx * w, shaft[i][1] + ny * w))
    return edge


for side, reach, dark in ((-1, 46, False), (1, 66, True)):
    edge = vane(side, reach)
    fill(shaft[24:] + edge[::-1], PAPER)
    stroke(edge, 6 * BOLD, lambda t: 0.7)
    if SMALL and dark:
        fill(shaft[24:] + edge[::-1], INK)
    elif not SMALL:
        for i in range(0, 33):
            tip = edge[min(35, i + 3)]
            pen([shaft[24 + i], tip], 6.4 if dark else 2.6, lambda t: 1 - 0.5 * t)

# Bust: blouse with a high collar.
bust = spline([(452, 770), (420, 812), (330, 850), (262, 890), (225, 960)]) + spline(
    [(850, 960), (800, 880), (715, 835), (655, 800), (640, 745)])
fill(bust, PAPER)

# Neck and face.
PROFILE = [(420, 330), (391, 370), (378, 410), (377, 434), (383, 456), (372, 488), (353, 520),
           (350, 533), (361, 543), (376, 548), (374, 562), (363, 576), (364, 586), (373, 592),
           (367, 601), (369, 612), (381, 623), (377, 641), (381, 660), (398, 675), (424, 678)]
JAW = [(424, 678), (470, 662), (520, 632), (552, 592), (566, 555)]
fill(spline([(440, 672), (456, 720), (452, 775)]) + spline([(645, 760), (628, 690), (632, 600)]),
     PAPER)
fill(spline(PROFILE) + spline(JAW) + [(640, 540), (640, 330)], PAPER)
pen([(440, 675), (455, 712), (455, 752)], 7 * BOLD, lambda t: 1 - 0.3 * t)
if not SMALL:
    hatch(((446, 684), (540, 640)), ((462, 748), (520, 742)), 13, 4.6)
    hatch(((631, 632), (582, 630)), ((637, 738), (594, 748)), 17, 5)
stroke(spline(PROFILE), 7.5 * (1.6 if SMALL else 1), lambda t: 0.8 + 0.2 * math.sin(t * 17), count=90)
stroke(spline(JAW), 6.5 * BOLD, lambda t: 1 - 0.75 * t)

pen([(634, 600), (630, 680), (640, 745)], 7 * BOLD, lambda t: 1 - 0.3 * t)

# Eye with a lowered lid, brow, nostril, lips.
pen([(396, 420), (418, 408), (446, 410), (470, 424)], 9 * BOLD, lambda t: swell(t * 0.8 + 0.1))
pen([(395, 472), (404, 462), (424, 458), (446, 468), (458, 479)], 9.5 * BOLD,
    lambda t: swell(t * 0.7 + 0.12))
if not SMALL:
    pen([(402, 450), (424, 444), (448, 452)], 3.5)
    pen([(405, 478), (418, 484), (436, 481)], 3)
fill(spline([(400, 466), (412, 461), (426, 463), (424, 476), (412, 481), (402, 476), (400, 466)]),
     INK)
pen([(374, 540), (381, 531), (389, 537)], 6 * BOLD)
if not SMALL:
    pen([(391, 520), (401, 530), (396, 542)], 3.5)
    fill(spline([(364, 580), (376, 576), (388, 584), (402, 592), (384, 591), (366, 588)]), INK)
    fill(spline([(369, 601), (382, 595), (396, 595), (386, 605), (371, 609)]), INK)
else:
    fill(spline([(364, 581), (378, 577), (400, 592), (384, 605), (369, 607)]), INK)

# Collar with a ribbon, folds of the blouse.
COLLAR = [[(450, 748), (500, 768), (570, 766), (645, 738)],
          [(446, 800), (500, 826), (580, 824), (662, 792)]]
fill(spline(COLLAR[0]) + spline(COLLAR[1])[::-1], INK)
if not SMALL:
    for u in (0.2, 0.36):
        stroke(between(COLLAR, u), 3, lambda t: 1, PAPER)
pen([(446, 800), (400, 826), (320, 856), (262, 890), (225, 950)], 8 * BOLD, lambda t: 0.8)
pen([(660, 795), (715, 835), (800, 880), (850, 960)], 8 * BOLD, lambda t: 0.8)
if not SMALL:
    lock([[(470, 822), (420, 860), (370, 960)], [(540, 836), (535, 880), (530, 960)],
          [(655, 806), (700, 860), (740, 960)]], 17, 5, 0.6, 0.6)
if not SMALL:
    for rx, ry, color in ((27, 33, INK), (20, 26, PAPER), (11, 16, INK)):
        fill([(520 + rx * math.cos(a / 40 * math.tau), 806 + ry * math.sin(a / 40 * math.tau))
              for a in range(40)], color)

# Ear with a drop earring.
fill(spline([(548, 500), (560, 478), (590, 484), (590, 525), (568, 566), (554, 552), (548, 500)]),
     PAPER)
pen([(550, 492), (556, 530), (558, 556), (570, 562), (584, 540), (594, 505)], 6 * BOLD)
if not SMALL:
    pen([(562, 500), (576, 504), (574, 526), (565, 540)], 4.5)
fill([(566 + 9 * math.cos(a / 16 * math.tau), 588 + 14 * math.sin(a / 16 * math.tau))
      for a in range(16)], INK)

# Hair: the back, then the pompadour, then the bun.
BACK = [[(552, 508), (548, 440), (590, 375), (640, 345), (698, 332)],
        [(566, 512), (600, 470), (650, 410), (700, 332)],
        [(594, 535), (640, 500), (690, 430), (705, 335)],
        [(628, 635), (690, 575), (735, 470), (722, 335)]]
FRONT = [[(418, 342), (372, 318), (372, 252), (440, 192), (540, 175), (640, 215), (700, 300)],
         [(436, 362), (418, 310), (450, 248), (530, 222), (620, 250), (700, 310)],
         [(478, 408), (486, 348), (540, 296), (620, 290), (698, 322)],
         [(552, 508), (548, 440), (590, 375), (640, 345), (698, 332)]]
for guides, lines, width, shine in ((BACK, 27, 10.5, 0.45), (FRONT, 30, 10.5, 0.42)):
    sheet = spline(guides[0]) + spline(guides[-1])[::-1]
    fill(sheet, INK if SMALL else PAPER)
    if SMALL:
        for u in (0.3, 0.62):
            stroke(between(guides, u), 13, lambda t: swell((t - 0.12) / 0.7), PAPER)
    else:
        lock(guides, lines, width, shine)
        stroke(spline(guides[0]), 7, lambda t: 0.9)
        stroke(spline(guides[-1]), 7, lambda t: 0.9)
    stroke(spline([g[0] for g in guides]), 9 * BOLD, lambda t: 0.8)

BUN = (716, 298)


def ring(r, start, end, squash=0.86):
    return [(BUN[0] + r * math.cos(a), BUN[1] + r * squash * math.sin(a))
            for a in (start + (end - start) * i / 90 for i in range(91))]


if SMALL:
    fill(ring(92, 0, math.tau), PAPER)
fill(ring(80, 0, math.tau), INK if SMALL else PAPER)
if SMALL:
    stroke(ring(47, 2.6, 5.4), 13, swell, PAPER)
else:
    for i in range(9):
        r = 12 + i * 8.2
        begin = 0.9 + i * 0.42
        stroke(ring(r, begin, begin + 5.4), 7.6,
               lambda t: swell(t) * (1 - 0.7 * math.exp(-(((t - 0.5) / 0.16) ** 2))))
    stroke(ring(80, 0, math.tau), 7, lambda t: 0.9)
    pen([(425, 345), (408, 362), (412, 384), (402, 398)], 3.6)

# The shaft over the bun, and the nib below it.
stroke(shaft, 17 * (1.2 if SMALL else 1), lambda t: 1 - 0.6 * t)
stroke(shaft[1:], 7, lambda t: 1 - 0.6 * t, PAPER)
NIB = [(655, 414), (651, 440), (618, 476), (627, 429), (639, 404)]
fill([(637 + (x - 637) * 1.35, 435 + (y - 435) * 1.25) for x, y in NIB], INK)
fill(NIB, PAPER)
pen([(640, 432), (621, 471)], 3.5 * BOLD, lambda t: 1)

# The small drawing comes closer.
VIEW = ("translate(-180 -36) scale(1.2) " if SMALL else "") + "translate(-42 14)"
print(f'''<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 1024 1024">
<defs><clipPath id="tile"><rect x="100" y="100" width="824" height="824" rx="186"/></clipPath></defs>
<rect x="100" y="100" width="824" height="824" rx="186" fill="{PAPER}"/>
<g clip-path="url(#tile)"><g transform="{VIEW}">''')
print("\n".join(out))
print(f'''</g></g>
<rect x="103" y="103" width="818" height="818" rx="183" fill="none" stroke="{INK}" stroke-opacity=".22" stroke-width="6"/>
</svg>''')
