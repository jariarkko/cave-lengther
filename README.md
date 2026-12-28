# cave-lengther

Measures the total tunnel length of a cave.

It takes a 3D model of the cave and the location of the entrance. It uses
[cave-outliner](https://github.com/jariarkko/cave-outliner) to make a 2D outline of the
model, finds the tunnels in the outline, and produces

* a copy of the outline SVG with a colored line along the middle of every passage, the
  lengths in meters, and a summary table below the map, and
* the same table as text, and optionally as a CSV file.

![Valentine cave](example/Lava-Beds-Valentine-lengths.svg)

## Installation

A C++17 compiler is needed, and nothing else:

    make

or, without the Makefile:

    c++ -O3 -std=c++17 -o cave-lengther src/*.cc

The program expects to find cave-outliner in `../cave-outliner/cave-outliner`, relative to
its own directory (or else to the current directory). Use `--outliner` if it is elsewhere.

## Usage

    cave-lengther [options] --entrance x y direction input output.svg

The input is either a 3D model or an outline SVG that cave-outliner has already made.
Large models are read only by cave-outliner. Making the outline takes most of the time, so
when trying different options it is best to make the outline once and use that as the input.
The input file is never changed.

For example, from an outline:

    ./cave-lengther --step 0.3 --entrance 21 774 up \
        Lava-Beds-Valentine-map-plain.svg Lava-Beds-Valentine-lengths.svg

Or from the 3D model, keeping also the plain outline:

    ./cave-lengther --step 0.3 --holethreshold 40 --entrance 21 774 up \
        --outline Lava-Beds-Valentine-map-plain.svg \
        Lava-Beds-Valentine-3D-STL.stl Lava-Beds-Valentine-lengths.svg

The entrance is given in the coordinates of the outline SVG, so for a new cave, make the
outline first and look up the entrance in it. The direction says where the cave is when
looking from the entrance: `up`, `down`, `left` or `right` in the picture, or degrees
clockwise from up.

| Option | Meaning | Default |
|---|---|---|
| `--entrance x y dir` | Entrance and the direction of the cave from it. Required | |
| `--step n` | Meters per outline pixel. **Must be the same `--step` that the outline was made with**, since the SVG does not tell its scale | 0.3 |
| `--multiplier n` | The `--multiplier` the outline was made with | 1 |
| `--mintunnellen n` | MINTUNNELLEN in meters, see below | 2 |
| `--minnewtunnel n` | MINNEWTUNNEL in percent, see below | 100 |
| `--mintunnelwidth n` | MINTUNNELWIDTH in meters, see below. 0 means no limit | 0.4 |
| `--minpillar n` | Rock islands smaller than this many m² are treated as scanning noise | 1 |
| `--csv file` | Write the table also as a CSV file. A passage row has an empty segment column | |
| `--fontsize n` | Size of the length labels | 9 × multiplier |
| `--holethreshold n` | Passed to cave-outliner (3D input only) | 40 |
| `--outline file` | Keep the plain outline (3D input only) | |
| `--outliner program` | cave-outliner to run (3D input only) | `../cave-outliner/cave-outliner` |

3D models are assumed to be in meters. An outline must be made with
`--borderline`, without `--dimensions` where possible, and without `--smooth`.

## What is measured

* Every tunnel is measured along its middle, from the point where it leaves the middle line
  of the tunnel it branches from, to the wall at its end.
* The first tunnel is the main one, from the entrance to an end of the cave. Then come the
  other tunnels that have an end, mostly longest first, and last the loops.
* At a branching point a tunnel goes on to the branch that is long, wide and straight ahead (see
  the algorithm below). The other branches are new tunnels.
* A loop is a tunnel that leaves a known tunnel and comes back to a known tunnel. The
  passages on both sides of a large pillar are thus both counted, one of them as a part
  of the tunnel and the other as a loop.
* The lengths are **horizontal**, because the outline is a plan view. Slopes and vertical
  parts make the real passage longer than this.
* Tunnels on top of each other look like one tunnel in a plan view, and passages that cross at
  different heights look like a junction.
* Only what can be reached from the entrance, in the given direction, is measured. The program
  tells the area of what was left out.

## Where a tunnel ends

A tunnel ends at a wall, or where it gets narrower than MINTUNNELWIDTH (`--mintunnelwidth`,
default 0.4 m). Nothing behind such a place is measured, even if the cave gets wider again,
unless there is another way there. The program tells the area that was left out for this reason, if it is
more than 1 m².

The width is known only as accurately as the outline shows it, which is about one pixel (one
`--step`). With a step of 0.3 m, a crack one pixel wide is left out by default, and one that is two
pixels wide is measured.

## Passages, segments and colors

* A **passage** is one continuous length path. Passages are named P1, P2, P3 and so on,
  and P1 is the main one.
* A passage is divided into **segments** at every point where another passage leaves it or
  joins it. The segments are named P1S1, P1S2 and so on, starting from the end that is nearer
  the entrance along the passage. A passage without such points has no separate segments and is just P2, for example.
  Branching points closer than half a meter to each other, or to the end of the passage, are not
  separated.
* On the map each segment has its own name and length, and small white circles mark
  the branching points. The black dot is the entrance.
* Each passage has its own color, the same on the map, in the labels and in the table. All
  segments of a passage have the same color. There are twelve colors: a dark and a light shade of red, blue,
  green, orange, purple and teal. Dark ones are used first. Passages that meet do not get two
  shades of the same color if that can be avoided. After twelve passages the colors repeat.
* The table has the total of each passage in bold, its segments below it, and the total of the
  cave at the bottom. Every number is rounded separately, so the shown numbers may
  differ from the shown total by 0.1 m or so.

## Which widenings are tunnels

Tunnel walls are uneven. A widening, a side passage or a corner is a new tunnel only if it
reaches beyond the tunnel by at least

* MINTUNNELLEN meters (`--mintunnellen`, default 2 m), **and**
* MINNEWTUNNEL percent of the average width of the tunnel (`--minnewtunnel`, default 100%).

"Beyond the tunnel" is counted from the average width of the tunnel or, where the tunnel is
wider than its average on the whole, from its actual walls. For example, in a tunnel that is on
average 4 meters wide, a side pocket has to be at least 4 meters deep. In a tunnel
that is 1 meter wide, it has to be at least 2 meters deep.

A widening that is about equal on both sides of the middle line, such as a room in
the middle of a tunnel, does not become a tunnel of its own. The middle line just passes
through it.

The same limits apply to ways around pillars: the way around has to be longer than the
average tunnel width by at least the above amounts, or else only one side is measured.

## Algorithm

1. **Outline** (`main.cc`). A 3D model is given to cave-outliner with the options `--label
   --borderline --nofill --step 0.3 --holethreshold 40`.

2. **Cave or rock** (`outline.cc`). In a `--borderline` outline the lines connect the outermost
   pixels of the cave. The lines are drawn back on a pixel matrix, which they divide into areas.
   The area around the picture is rock. An area that shares a wall with it is cave, and an area
   that shares a wall only with cave is rock, that is, a pillar. The pixels on the lines
   themselves belong to the cave, so squeezes only a pixel or two wide stay open.

3. **Entrance** (`centerline.cc` from here on). Starting from the given point, the program goes
   in the given direction until it is in the cave. If the point already is in the cave, the
   cave is closed behind it with a straight line from wall to wall.

4. **Distance to the walls.** The cave is divided into cells of about 10 cm, and the distance to
   the nearest wall is calculated for each. A point in the middle of a tunnel is equally far
   from the two borders of the tunnel, and the tunnel width there is twice the distance.

   Then the narrow parts are left out: only those places remain that a disc as wide as
   MINTUNNELWIDTH can be moved to from the entrance.

5. **Loops.** The cave is peeled from the walls inward, a cell at a time, those nearest to
   the walls first. A cell is not removed if that would cut the cave in two or join a pillar to
   the rest of the rock. What remains is a one cell wide line in the middle of the cave that
   goes around every pillar, plus the way to it from the entrance. If there are no
   pillars, only the entrance remains.

6. **Branches.** The program looks for the spot that is farthest beyond the tunnels found so
   far. If it is far enough beyond (see above), the spot is the end of a new tunnel. A line is drawn from it to
   the nearest known tunnel by a route that prefers cells far from the walls, and so
   stays in the middle. The end of the line is straightened so that it goes to the middle of
   the end wall and not to a corner. This is repeated until nothing is far enough. Branches of
   branches are found in the same way.

7. **Walking the tunnels.** The lines form a network, where the crossings are branching points.
   The network is walked from the entrance towards the farthest end. At each branching point, every
   branch gets a score: its length to its farthest end × its average width × how straight ahead
   it is (1 for straight ahead, ½ for a right angle, 0 for turning back). The passage goes on to the
   branch with the highest score. The same is then repeated for the farthest end not yet visited,
   starting from the passages already walked. What then remains are loops. Every part of the
   network is walked once, so nothing is counted twice, and the choices at the branching
   points do not affect the total much.

8. **Lengths and segments.** The lines follow the cells in small steps, which would make them too long. They
   are smoothed over about a quarter of the tunnel width before measuring and drawing. Finally each passage is cut into segments at the points where the
   other passages start from it or end at it.

## Accuracy

`make test` makes small synthetic caves with known tunnel lengths and runs them through
cave-outliner and this program. It reads the lengths from the CSV file that the program writes,
compares them with the right ones, and checks that the segments and passages add up to their
totals and that the table in the SVG shows the same numbers. It needs Python 3.
`python3 test/run-tests.py straight-lines` runs just the named case.

The case `straight-lines` is a tunnel 50 m long and 5 m wide. 10 m before its end it has a side
tunnel, 2 m wide, that goes 10 m beyond the wall. The side tunnel is measured from the middle
line of the main tunnel, so its right length is 2.5 + 10 = 12.5 m. This test accepts
a difference of 0.3 m.

| | Right | Measured |
|---|---|---|
| P1S1 | 40 m | 40.0 m |
| P1S2 | 10 m | 9.9 m |
| P1 | 50 m | 49.9 m |
| P2 | 12.5 m | 12.4 m |
| Total | 62.5 m | 62.3 m |

![Straight lines](example/straight-lines.svg)

The other cases cover bends, branches, a branch of a branch, a loop, widenings, a pillar, a squeeze,
a crack, and tunnels at an angle. They accept a difference of 5% or 1 meter, since the
rounding of sharp corners shortens a tunnel by up to about a meter per corner.

## Example: Valentine Cave, Lava Beds, California

With the default settings and entrance `21 774 up`:

| Passage | Length | Average width | Connection | Segments |
|---|---|---|---|---|
| P1 | 345.2 m | 6.3 m | main passage | 10 |
| P2 | 75.7 m | 4.5 m | from P1 | |
| P3 | 30.2 m | 4.3 m | from P1, loops back to it | |
| P4 | 27.9 m | 2.8 m | from P1, loops back to it | |
| P5 | 63.5 m | 4.7 m | from P1, loops back to it | 3 |
| P6 | 25.5 m | 2.0 m | from P5, loops to P1 | |
| P7 | 16.8 m | 8.3 m | from P1, loops to P5 | |
| **Total** | **584.8 m** | | | |

How much side pockets count depends on MINNEWTUNNEL:

| `--minnewtunnel` | Passages | Total |
|---|---|---|
| 100 or 150 | 7 | 584.8 m |
| 50 | 11 | 619.5 m |
| 0 or 25 | 14 | 632.5 m |
