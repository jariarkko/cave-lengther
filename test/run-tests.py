#!/usr/bin/env python3
"""Tests cave-lengther on small synthetic caves whose tunnel lengths are known.

Each cave is written as an STL model and measured through the real cave-outliner,
expected in ../cave-outliner/cave-outliner. The lengths are read from the CSV summary that
cave-lengther writes, and the table in the SVG has to show the same ones. Needs only Python 3. Models and maps go
to test/out/. All sizes are in meters.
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
    """passages: the right lengths, in the order they are reported.
    segments: the same for the segments, for the passages that have them.
    tolerance: meters. By default 1 m or 5%, as rounded corners and junctions and the
    pixel size change the lengths a little."""

    def __init__(self, name, shape, size, passages, segments=None, angle=0, tolerance=None, options=()):
        self.name, self.shape, self.size, self.angle = name, shape, size, angle
        self.passages, self.segments = passages, segments or {}
        self.tolerance, self.options = tolerance, list(options)

    def close(self, got, right):
        limit = self.tolerance if self.tolerance is not None else max(1.0, 0.05 * right)
        return abs(got - right) <= limit


# Every cave has a main tunnel that starts at x=0, y=0 and goes to positive x.
TUNNEL = rect(0, -2, 40, 2)
BRANCH = cave([TUNNEL, rect(15, 0, 18, 15)])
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
    Case("squeeze", cave([rect(0, -2, 18, 2), rect(18, -0.4, 21, 0.4), rect(21, -2, 40, 2)]), 40, [40]),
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
            if re.fullmatch(r"P\d+(S\d+)?|Total", name) and re.fullmatch(r"[\d.]+ m", length)}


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
    in_csv.update({f"{p}S{i + 1}": v for p, parts in segments.items() for i, v in enumerate(parts)})
    if read_svg_table(svg_file) != in_csv:
        problems.append("the table in the SVG differs from the CSV file")
    text = ", ".join(f"{p} {v}" + (f" ({' + '.join(map(str, segments[p]))})" if p in segments else "")
                     for p, v in passages.items())
    return f"{text}, total {total}", problems


def main():
    os.makedirs(OUT, exist_ok=True)
    only = sys.argv[1:]
    cases = [c for c in CASES if not only or c.name in only]
    failures = 0
    for case in cases:
        model, svg, summary = (os.path.join(OUT, case.name + e) for e in (".stl", ".svg", ".csv"))
        for old in (svg, summary):
            if os.path.exists(old):
                os.remove(old)
        left, top = write_model(model, case.shape, case.size, case.angle)
        a = math.radians(case.angle)
        # Start half a meter outside the end of the tunnel. The y axis points down in the SVG.
        x, y = -0.5 * math.cos(a), -0.5 * math.sin(a)
        r = subprocess.run([TOOL, "--step", str(STEP), "--csv", summary, *case.options,
                            "--entrance", str((x - left) / STEP), str((top - y) / STEP), str(90 - case.angle),
                            model, svg], capture_output=True, text=True)
        if r.returncode:
            text, problems = "", ["cave-lengther failed: " + r.stderr[-500:]]
        else:
            text, problems = check(case, summary, svg)
        failures += bool(problems)
        print(f"{'FAIL' if problems else 'ok  '} {case.name}: {text}")
        for p in problems:
            print("       " + p)
    print(f"All {len(cases)} passed" if cases and not failures else f"{failures} of {len(cases)} failed")
    return failures != 0 or not cases


if __name__ == "__main__":
    sys.exit(main())
