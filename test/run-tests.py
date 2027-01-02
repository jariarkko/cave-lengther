#!/usr/bin/env python3
"""Tests cave-lengther on small synthetic caves whose tunnel lengths are known.

Each cave is written as an STL model and measured through the real cave-outliner,
expected in ../cave-outliner/cave-outliner. The lengths are read from the CSV summary that
cave-lengther writes, and the table in the SVG has to show the same ones. Needs only Python 3. Models and maps go
to test/out/. All sizes are in meters. Names of cases can be given as arguments to run only those.
"""
import csv, math, os, re, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "cave-lengther")
OUT = os.path.join(HERE, "out")
STEP = 0.2      # cave-outliner step
CELL = 0.1      # size of the model triangles


def rect(x1, y1, x2, y2):
    return lambda x, y: x1 <= x <= x2 and y1 <= y <= y2


def cave(add, remove=()):
    return lambda x, y: any(f(x, y) for f in add) and not any(f(x, y) for f in remove)


def write_model(name, inside, size, angle):
    """Tunnels with a flat floor and a roof 2 m up, turned by angle. Returns the model's smallest x and largest y."""
    a = math.radians(angle)
    cells = set()
    reach = int(size * 1.5 / CELL)
    for i in range(-reach, reach):
        for j in range(-reach, reach):
            x, y = (i + 0.5) * CELL, (j + 0.5) * CELL
            if inside(x * math.cos(a) + y * math.sin(a), -x * math.sin(a) + y * math.cos(a)):
                cells.add((i, j))
    triangles = []

    def quad(p, q, r, s):
        triangles.append((p, q, r))
        triangles.append((p, r, s))
    for i, j in cells:
        x1, y1, x2, y2 = i * CELL, j * CELL, (i + 1) * CELL, (j + 1) * CELL
        for z in (0.0, 2.0):
            quad((x1, y1, z), (x2, y1, z), (x2, y2, z), (x1, y2, z))
        for (di, dj, p, q) in ((-1, 0, (x1, y1), (x1, y2)), (1, 0, (x2, y1), (x2, y2)),
                               (0, -1, (x1, y1), (x2, y1)), (0, 1, (x1, y2), (x2, y2))):
            if (i + di, j + dj) not in cells:
                quad((*p, 0.0), (*q, 0.0), (*q, 2.0), (*p, 2.0))
    with open(name, "wb") as f:
        f.write(b"synthetic cave".ljust(80) + struct.pack("<I", len(triangles)))
        for t in triangles:
            f.write(struct.pack("<12fH", 0, 0, 0, *t[0], *t[1], *t[2], 0))
    return min(c[0] for c in cells) * CELL, (max(c[1] for c in cells) + 1) * CELL


class Case:
    """passages: the right lengths, in the order they are reported. None if they have no right
    values and only the total is checked, to be longer than longer_than.
    segments: the same for the segments, for the passages that have them.
    tolerance: meters. By default 1 m or 5%, as rounded corners and junctions and the
    pixel size change the lengths a little.
    rock: x1, y1, x2, y2 of a pillar that the lines may not touch.
    pillars: how many pillars the program has to list.
    closed: places x, y for --no-path."""

    def __init__(self, name, shape, size, passages, segments=None, angle=0, tolerance=None, options=(),
                 longer_than=None, rock=None, pillars=None, closed=()):
        self.name, self.shape, self.size, self.angle = name, shape, size, angle
        self.passages, self.segments = passages, segments or {}
        self.tolerance, self.options, self.longer_than = tolerance, list(options), longer_than
        self.rock, self.pillars, self.closed = rock, pillars, closed

    def close(self, got, right):
        limit = self.tolerance if self.tolerance is not None else max(1.0, 0.05 * right)
        return abs(got - right) <= limit


# Every cave has a main tunnel that starts at x=0, y=0 and goes to positive x.
TUNNEL = rect(0, -2, 40, 2)
BRANCH = cave([TUNNEL, rect(15, 0, 18, 15)])
# A tunnel 10 m wide with a pillar in the middle, which leaves 4 m on both sides. The pillar
# is 7 or 11 m long, and the combined width of the passages is 4 + 4 = 8 m.
SHORT_PILLAR = cave([rect(0, -5, 50, 5)], [rect(21.5, -1, 28.5, 1)])
LONG_PILLAR = cave([rect(0, -5, 50, 5)], [rect(19.5, -1, 30.5, 1)])
# A tunnel 2 m wide through the middle of a room that is 16 m long and 16 m wide
TINY_PILLAR = cave([rect(0, -3, 40, 3)], [rect(19, -0.4, 19.8, 0.4)])
ROOM = cave([rect(0, -1, 40, 1), rect(12, -8, 28, 8)])
# A winding tunnel, 8 m wide. The middle line goes 2 m to both sides, so one can still see
# straight through it.
WINDING = cave([lambda x, y: 0 <= x <= 40 and abs(y - 2 * math.sin(math.pi * x / 10)) <= 4])
NEAR_ROCK = cave([rect(0, -8, 60, 8)], [rect(24, -8, 36, -1)])
SIDE_PILLAR = cave([rect(0, -5, 50, 5)], [rect(21.5, 1, 28.5, 2)])
CRACK = cave([rect(0, -2, 18, 2), rect(18, 0, 24, 0.1), rect(24, -2, 40, 2)])
CASES = [
    # A tunnel 50 m long and 5 m wide. 10 m before its end there is a side tunnel, 2 m wide,
    # that goes 10 m beyond the wall. From the middle line that is 2.5 + 10 = 12.5 m.
    Case("straight-lines", cave([rect(0, -2.5, 50, 2.5), rect(39, 0, 41, 12.5)]), 50,
         [50, 12.5], {"P1": [40, 10]}, tolerance=0.3),
    Case("straight", cave([TUNNEL]), 40, [40]),
    Case("straight-turned", cave([TUNNEL]), 40, [40], angle=30),
    Case("bend", cave([TUNNEL, rect(36, -2, 40, 30)]), 50, [68]),
    Case("branch", BRANCH, 40, [40, 15], {"P1": [16.5, 23.5]}),
    Case("branch-turned", BRANCH, 40, [40, 15], {"P1": [16.5, 23.5]}, angle=20),
    Case("branch-of-branch", cave([TUNNEL, rect(10, 0, 13, 28), rect(10, 15, 26, 18)]), 45,
         [40, 28, 14.5], {"P1": [11.5, 28.5], "P2": [16.5, 11.5]}),
    Case("loop", cave([TUNNEL, rect(8, 0, 11, 14), rect(28, 0, 31, 14), rect(8, 11, 31, 14)]), 40,
         [40, 45], {"P1": [9.5, 20, 10.5]}),
    Case("small-widening", cave([TUNNEL, rect(15, 0, 21, 3.5)]), 40, [40]),
    Case("large-widening", cave([TUNNEL, rect(15, 0, 19, 8)]), 40, [40, 8], {"P1": [17, 23]}),
    Case("small-pillar", cave([rect(0, -3, 40, 3)], [rect(19, -0.8, 20.6, 0.8)]), 40, [40]),
    # A pillar of 0.6 m2 is too small to divide the tunnel, but without the pillar rule the line
    # still has to go around it and not over it
    Case("tiny-pillar", TINY_PILLAR, 40, [40], rock=(19, -0.4, 19.8, 0.4)),
    Case("tiny-pillar-around", TINY_PILLAR, 40, [40], rock=(19, -0.4, 19.8, 0.4),
         options=["--pillar-rule-min", "0"]),
    Case("tiny-pillar-stations", TINY_PILLAR, 40, [40], rock=(19, -0.4, 19.8, 0.4),
         options=["--pillar-rule-min", "0", "--stations", "50"]),
    # The tip of this pillar touches the rest only at a corner, but it is one pillar
    Case("pillar-with-tip", cave([rect(0, -3, 40, 3)], [rect(19, -0.4, 19.8, 0.4), rect(19.8, 0.4, 20, 0.6)]),
         40, [40], pillars=1),
    # Closed places. Closing one side of a pillar leaves the other one, also when the line would go
    # by the closed side otherwise. Closing the only way ends the path there.
    Case("no-path-loop", LONG_PILLAR, 50, [51.7], closed=[(25, 3)], rock=(19.5, 1, 30.5, 5)),
    Case("no-path-loop-other-side", LONG_PILLAR, 50, [51.7], closed=[(25, -3)], rock=(19.5, -5, 30.5, -1)),
    Case("no-path-short-pillar", SHORT_PILLAR, 50, [51.7], closed=[(25, 3)], rock=(21.5, 1, 28.5, 5)),
    Case("no-path-short-pillar-other-side", SHORT_PILLAR, 50, [51.7], closed=[(25, -3)], rock=(21.5, -5, 28.5, -1)),
    Case("no-path-short-pillar-crossed", SHORT_PILLAR, 50, [51.7], closed=[(25, 3)], rock=(21.5, -1, 28.5, 5),
         options=["--cross-pillars"]),
    Case("no-path-end", cave([TUNNEL]), 40, [30], closed=[(30, 0)], tolerance=0.3),
    Case("no-path-branch", BRANCH, 40, [40, 10], {"P1": [16.5, 23.5]}, closed=[(16.5, 10)]),
    Case("no-path-two", BRANCH, 40, [30, 10], {"P1": [16.5, 13.5]}, closed=[(16.5, 10), (30, 1)]),
    Case("squeeze", cave([rect(0, -2, 18, 2), rect(18, -0.4, 21, 0.4), rect(21, -2, 40, 2)]), 40, [40]),
    # The pillar rule. The middle line divides 5 m before the pillar, where it is as far from the
    # pillar as from the walls. On that way it turns 3 m aside, so the way around is the length of
    # the pillar and two times the hypotenuse of 5 and 3 m, which is 5.8 m.
    # If the pillar does not divide the tunnel, the line still goes around it, on one side only.
    Case("short-pillar", SHORT_PILLAR, 50, [51.7], tolerance=0.8, rock=(21.5, -1, 28.5, 1)),
    Case("short-pillar-stations", SHORT_PILLAR, 50, [51], rock=(21.5, -1, 28.5, 1), options=["--stations", "50"]),
    Case("short-pillar-crossed", SHORT_PILLAR, 50, [50], tolerance=0.3, options=["--cross-pillars"]),
    # A side tunnel leaves from beside the pillar, from the narrower side that the main line does not take
    Case("pillar-side-tunnel", cave([rect(0, -5, 50, 5), rect(23, 0, 26, 25)], [rect(21, 0, 28, 2)]), 50, None,
         longer_than=70, rock=(21, 0, 28, 2)),
    Case("long-pillar", LONG_PILLAR, 50, [51.7, 22.7], {"P1": [14.5, 22.7, 14.5]}),
    Case("long-pillar-150", LONG_PILLAR, 50, [51.7], rock=(19.5, -1, 30.5, 1), options=["--pillar-rule-min", "150"]),
    Case("short-pillar-80", SHORT_PILLAR, 50, [51.7, 18.7], {"P1": [16.5, 18.7, 16.5]},
         options=["--pillar-rule-min", "80"]),
    # The room rule. Without it, the corners of the room count as tunnels, which shows
    # that this case needs the rule. Their lengths then have no right value.
    Case("room", ROOM, 40, [40], options=["--minnewtunnel", "50"]),
    Case("room-rule-off", ROOM, 40, None, longer_than=60, options=["--minnewtunnel", "50", "--room-rule-min", "0"]),
    # Station mode. The middle line of the winding tunnel is 43.6 m long (the arc length of
    # the sine curve), but a straight leg through it is 40 m.
    Case("winding", WINDING, 40, [43.6], tolerance=1.5),
    Case("winding-stations", WINDING, 40, [40], tolerance=0.3, options=["--stations", "50"]),
    # In the bend a leg has to be divided. At the bend itself the legs cut the corner a little.
    Case("bend-stations", cave([TUNNEL, rect(36, -2, 40, 30)]), 50, [66], options=["--stations", "50"]),
    Case("straight-lines-stations", cave([rect(0, -2.5, 50, 2.5), rect(39, 0, 41, 12.5)]), 50,
         [50, 12.5], {"P1": [40, 10]}, tolerance=0.3, options=["--stations", "20"]),
    # Straight where possible. In the winding tunnel it is, around the corner of the bend not.
    Case("winding-straight", WINDING, 40, [40], tolerance=0.3, options=["--straight-where-possible", "0"]),
    Case("bend-not-straight", cave([TUNNEL, rect(36, -2, 40, 30)]), 50, [68], options=["--straight-where-possible", "0"]),
    Case("straight-lines-straight", cave([rect(0, -2.5, 50, 2.5), rect(39, 0, 41, 12.5)]), 50,
         [50, 12.5], {"P1": [40, 10]}, tolerance=0.3, options=["--straight-where-possible", "0"]),
    # Rock from one side of the tunnel comes 1 m from the middle. The tunnel is 9 m wide there, so that
    # is 11% of the width, or down to 5% if an end of the straight line is up to a meter off the middle.
    Case("near-rock-straight", NEAR_ROCK, 60, [60], tolerance=0.3, options=["--straight-where-possible", "4"]),
    Case("near-rock-not-straight", NEAR_ROCK, 60, None, longer_than=60.8, options=["--straight-where-possible", "14"]),
    # A straight line would go over the first pillar. The second one is off the middle, and a straight
    # line would fit past it only on the side where the path is closed
    Case("short-pillar-not-straight", SHORT_PILLAR, 50, [51.7], tolerance=0.8, rock=(21.5, -1, 28.5, 1),
         options=["--straight-where-possible", "0"]),
    Case("no-path-not-straight", SIDE_PILLAR, 50, None, longer_than=50.8, closed=[(25, -2)],
         rock=(21.5, -5, 28.5, 2), options=["--straight-where-possible", "0"]),
    Case("side-pillar-straight", SIDE_PILLAR, 50, [50], tolerance=0.3, closed=[(25, 4)],
         rock=(21.5, 1, 28.5, 5), options=["--straight-where-possible", "0"]),
    # A 0.1 m wide crack leads on, but it is narrower than MINTUNNELWIDTH
    Case("crack", CRACK, 40, [18]),
    Case("crack-allowed", CRACK, 40, [40], options=["--mintunnelwidth", "0"]),
]


def read_summary(file):
    """Returns {passage: length}, {passage: [segment lengths]} and the total from the CSV file."""
    passages, segments, total = {}, {}, None
    with open(file, newline="") as f:
        for row in csv.DictReader(f):
            length = float(row["length_m"])
            if row["passage"] == "total":
                total = length
            elif row["segment"]:
                segments.setdefault(row["passage"], []).append(length)
            else:
                passages[row["passage"]] = length
    return passages, segments, total


def read_svg_table(file):
    """Returns {name: length} from the table below the map."""
    with open(file) as f:
        table = f.read().split('<g id="summary">')[1]
    texts = re.findall(r"<text[^>]*>([^<]*)</text>", table)
    return {name: float(length[:-2]) for name, length in zip(texts, texts[1:])
            if re.fullmatch(r"P\d+(\.\d+)?|Total", name) and re.fullmatch(r"[\d.]+ m", length)}


def crosses(rock, svg_file, left, top):
    """True if a passage line goes over the given part of an unturned model."""
    x1, y1, x2, y2 = rock
    with open(svg_file) as f:
        lines = re.findall(r'<polyline id="P[^"]*" points="([^"]*)"', f.read())
    for line in lines:
        points = [tuple(map(float, p.split(","))) for p in line.split()]
        points = [(left + x * STEP, top - y * STEP) for x, y in points]
        for (ax, ay), (bx, by) in zip(points, points[1:]):
            n = int(math.hypot(bx - ax, by - ay) / 0.05) + 1
            if any(x1 < ax + (bx - ax) * k / n < x2 and y1 < ay + (by - ay) * k / n < y2 for k in range(n + 1)):
                return True
    return False


def check(case, csv_file, svg_file):
    """Returns the measured lengths as text, and a list of problems."""
    passages, segments, total = read_summary(csv_file)
    problems = []

    def compare(what, got, right):
        if len(got) != len(right):
            problems.append(f"{what}: expected {len(right)}, found {len(got)}")
        for i, (g, e) in enumerate(zip(got, right)):
            if not case.close(g, e):
                problems.append(f"{what} {i + 1}: expected {e} m, measured {g} m")

    if case.passages is None:
        if total <= case.longer_than:
            problems.append(f"total: expected more than {case.longer_than} m, measured {total} m")
    else:
        compare("passage", list(passages.values()), case.passages)
        if set(segments) != set(case.segments):
            problems.append(f"passages with segments: expected {sorted(case.segments)}, found {sorted(segments)}")
        for name in set(segments) & set(case.segments):
            compare(f"{name} segment", segments[name], case.segments[name])
    # The parts have to add up to the whole, apart from rounding to 0.1 m
    sums = [("total", total, list(passages.values()))]
    sums += [(name, passages[name], parts) for name, parts in segments.items()]
    for name, whole, parts in sums:
        if whole is None or abs(whole - sum(parts)) > 0.05 * (len(parts) + 1) + 1e-6:
            problems.append(f"{name} is {whole} m, but its parts add up to {sum(parts):.1f} m")
    in_csv = dict(passages, Total=total)
    in_csv.update({f"{p}.{i + 1}": v for p, parts in segments.items() for i, v in enumerate(parts)})
    if read_svg_table(svg_file) != in_csv:
        problems.append("the table in the SVG differs from the CSV file")
    text = ", ".join(f"{p} {v}" + (f" ({' + '.join(map(str, segments[p]))})" if p in segments else "")
                     for p, v in passages.items())
    return f"{text}, total {total}", problems


def turned(x, y, degrees, width, height):
    """Where a point of a map of the given size goes when the map is turned clockwise."""
    return {0: (x, y), 90: (height - y, x), 180: (width - x, height - y), 270: (y, width - x)}[degrees]


def read_svg(file):
    """Returns the size of an SVG, and the points of its passage lines."""
    with open(file) as f:
        text = f.read()
    size = tuple(float(re.search(rf'<svg[^>]* {a}="([\d.]+)"', text).group(1)) for a in ("width", "height"))
    lines = [[tuple(map(float, p.split(","))) for p in line.split()]
             for line in re.findall(r'<polyline id="P[^"]*" points="([^"]*)"', text)]
    return text, size, lines


def covered_labels(file):
    """Returns the names of the labels on the map that are on top of a passage line, the outline or another label."""
    with open(file) as f:
        outline, rest = f.read().split('<g id="cave-lengther"')
    turn = re.search(r"translate\(([-\d.]+) ([-\d.]+)\) rotate\((\d+)\)", outline)
    dx, dy, a = (float(turn[1]), float(turn[2]), math.radians(int(turn[3]))) if turn else (0, 0, 0)

    def points(text):
        return [tuple(map(float, p.split(","))) for p in text.split()]

    lines = [points(p) for p in re.findall(r'<polyline[^>]* points="([^"]*)"', rest)]
    walls = [points(p) for p in re.findall(r'<polyline points="([^"]*)"', outline)]
    walls += [[(float(x1), float(y1)), (float(x2), float(y2))] for x1, y1, x2, y2 in
              re.findall(r'<line x1="([\d.]+)" y1="([\d.]+)" x2="([\d.]+)" y2="([\d.]+)"', outline)]
    lines += [[(dx + x * math.cos(a) - y * math.sin(a), dy + x * math.sin(a) + y * math.cos(a)) for x, y in w] for w in walls]
    dots = []       # places on the lines, half a unit apart
    for line in lines:
        for (ax, ay), (bx, by) in zip(line, line[1:]):
            n = int(math.hypot(bx - ax, by - ay) / 0.5) + 1
            dots += [(ax + (bx - ax) * k / n, ay + (by - ay) * k / n) for k in range(n + 1)]
    boxes = {}
    for x, y, size, text in re.findall(r'<text x="([-\d.]+)" y="([-\d.]+)" font-size="([\d.]+)px"[^>]*>(P[\d.]+: [^<]*)<', rest):
        x, y, size = float(x), float(y), float(size)
        boxes[text.split(":")[0]] = (x, y - 0.75 * size, x + 0.54 * size * len(text), y)
    bad = [name for name, (x1, y1, x2, y2) in boxes.items() if any(x1 < x < x2 and y1 < y < y2 for x, y in dots)]
    bad += [n for n, b in boxes.items() for o, c in boxes.items()
            if n != o and b[0] < c[2] and b[2] > c[0] and b[1] < c[3] and b[3] > c[1]]
    return sorted(set(bad)) if boxes else ["no labels found"]


def check_output_options():
    """Tests --rotate, --separate-summary and --line-thickness with the branch cave. Returns a list of problems."""
    problems = []

    def file(name):
        return os.path.join(OUT, "output-options" + name)

    left, top = write_model(file(".stl"), BRANCH, 40, 0)
    entrance = ["--step", str(STEP), "--entrance", str((-0.5 - left) / STEP), str(top / STEP), "right"]

    def run(*arguments):
        return subprocess.run([TOOL, *entrance, *arguments], capture_output=True, text=True)

    r = run("--holethreshold", "1", "--outline", file("-outline.svg"), file(".stl"), file(".svg"))
    if r.returncode:
        return ["cave-lengther failed: " + r.stderr[-500:]]
    _, (width, height), _ = read_svg(file("-outline.svg"))
    _, _, right_lines = read_svg(file(".svg"))
    right_table = read_svg_table(file(".svg"))
    for degrees in (0, 90, 180, 270):
        for separate in (False, True):
            what = f"--rotate {degrees}" + (" --separate-summary" if separate else "")
            out, summary = file(f"-{degrees}{'-map' if separate else ''}.svg"), file(f"-{degrees}-summary.svg")
            for old in [out] + [summary] * separate:
                if os.path.exists(old):
                    os.remove(old)
            r = run("--rotate", str(degrees), *(["--separate-summary", summary] if separate else []), file("-outline.svg"), out)
            if r.returncode:
                problems.append(f"{what}: cave-lengther failed: {r.stderr[-500:]}")
                continue
            text, size, lines = read_svg(out)
            # The lines are where the same lines go when the map is turned. Simplifying them may choose other points, so
            # only the ends are compared.
            for line, right in zip(lines, right_lines):
                for got, p in ((line[0], right[0]), (line[-1], right[-1])):
                    if math.dist(got, turned(*p, degrees, width, height)) > 0.2:
                        problems.append(f"{what}: a line ends at {got}")
            if len(lines) != len(right_lines):
                problems.append(f"{what}: expected {len(right_lines)} lines, found {len(lines)}")
            # The outline is turned in the same way
            turn = re.search(r'<g transform="translate\(([-\d.]+) ([-\d.]+)\) rotate\((\d+)\)">', text)
            if (turn is None) != (degrees == 0):
                problems.append(f"{what}: the outline is {'not ' if turn is None else ''}turned")
            elif turn:
                dx, dy, a = float(turn.group(1)), float(turn.group(2)), math.radians(float(turn.group(3)))
                for x, y in ((0, 0), (10, 20)):
                    got = (dx + x * math.cos(a) - y * math.sin(a), dy + x * math.sin(a) + y * math.cos(a))
                    if math.dist(got, turned(x, y, degrees, width, height)) > 1e-6:
                        problems.append(f"{what}: point {x},{y} of the outline goes to {got}")
            map_size = (height, width) if degrees in (90, 270) else (width, height)
            if separate:
                if 'id="summary"' in text:
                    problems.append(f"{what}: the table is also in the map")
                if size != map_size:
                    problems.append(f"{what}: the size is {size}, expected {map_size}")
            elif size[0] < map_size[0] or size[1] <= map_size[1]:
                problems.append(f"{what}: the size {size} has no room for the table")
            if covered_labels(out):
                problems.append(f"{what}: labels on top of something: {covered_labels(out)}")
            if read_svg_table(summary if separate else out) != right_table:
                problems.append(f"{what}: the table is different")
    # Thicker lines: the outline and the passages have them, and nothing else in the map moves
    thick = file("-thick.svg")
    if os.path.exists(thick):
        os.remove(thick)
    r = run("--line-thickness", "4", file("-outline.svg"), thick)
    if r.returncode:
        problems.append(f"--line-thickness: cave-lengther failed: {r.stderr[-500:]}")
    else:
        text, _, lines = read_svg(thick)
        outline_part, passage_part = text.split('<g id="cave-lengther"')
        for what, part in (("outline", outline_part), ("passages", "".join(re.findall(r"<polyline[^>]*>", passage_part)))):
            widths = set(re.findall(r'stroke-width="([^"]*)"', part))
            if widths != {"4"}:
                problems.append(f"--line-thickness 4: the {what} has lines of {sorted(widths)}")
        if covered_labels(thick):
            problems.append(f"--line-thickness 4: labels on top of something: {covered_labels(thick)}")
        if lines != right_lines or read_svg_table(thick) != right_table:
            problems.append("--line-thickness 4: the lines or the lengths are different")
    for bad in (["--line-thickness", "0"], ["--rotate", "45"], ["--rotate", "360"], ["--separate-summary", file("-bad.svg")],
                ["--separate-summary", file("-outline.svg")]):
        if run(*bad, file("-outline.svg"), file("-bad.svg")).returncode == 0:
            problems.append(f"{' '.join(bad)} should be an error")
    return problems


def main():
    os.makedirs(OUT, exist_ok=True)
    only = sys.argv[1:]
    cases = [c for c in CASES if not only or c.name in only]
    failures = 0
    count = len(cases)
    for case in cases:
        model, svg, summary = (os.path.join(OUT, case.name + e) for e in (".stl", ".svg", ".csv"))
        for old in (svg, summary):
            if os.path.exists(old):
                os.remove(old)
        left, top = write_model(model, case.shape, case.size, case.angle)
        a = math.radians(case.angle)
        # Start half a meter outside the end of the tunnel. The y axis points down in the SVG.
        x, y = -0.5 * math.cos(a), -0.5 * math.sin(a)
        no_path = [v for px, py in case.closed for v in ("--no-path", str((px - left) / STEP), str((top - py) / STEP))]
        r = subprocess.run([TOOL, "--step", str(STEP), "--csv", summary, "--holethreshold", "1", *case.options, *no_path,
                            "--entrance", str((x - left) / STEP), str((top - y) / STEP), str(90 - case.angle),
                            model, svg], capture_output=True, text=True)
        if r.returncode:
            text, problems = "", ["cave-lengther failed: " + r.stderr[-500:]]
        else:
            text, problems = check(case, summary, svg)
            if case.rock and crosses(case.rock, svg, left, top):
                problems.append("a line goes over the pillar")
            found = len(re.findall(r"^x=.* separate$", r.stdout, re.M))
            if case.pillars is not None and found != case.pillars:
                problems.append(f"expected {case.pillars} pillars, found {found}")
        failures += bool(problems)
        print(f"{'FAIL' if problems else 'ok  '} {case.name}: {text}")
        for p in problems:
            print("       " + p)
    if not only or "output-options" in only:
        count += 1
        problems = check_output_options()
        failures += bool(problems)
        print(f"{'FAIL' if problems else 'ok  '} output-options")
        for p in problems:
            print("       " + p)
    print(f"All {count} passed" if count and not failures else f"{failures} of {count} failed")
    return failures != 0 or not count


if __name__ == "__main__":
    sys.exit(main())
