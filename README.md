# cave-lengther

Measures the total tunnel length of a cave.

It takes a 3D model of the cave and the location of the entrance. It uses
[cave-outliner](https://github.com/jariarkko/cave-outliner) to make a 2D outline of the
model, finds the tunnels in the outline, and produces

* the total length of the cave described in the input,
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

    ./cave-lengther --step 0.07 --entrance 88 3309 up \
        Lava-Beds-Valentine-map-plain.svg Lava-Beds-Valentine-lengths.svg

Or from the 3D model, keeping also the plain outline:

    ./cave-lengther --step 0.07 --holethreshold 40 --entrance 88 3309 up \
        --outline Lava-Beds-Valentine-map-plain.svg \
        Lava-Beds-Valentine-3D-STL.stl Lava-Beds-Valentine-lengths.svg

The entrance is given in the coordinates of the outline SVG, so for a new cave, make the
outline first and look up the entrance in it. The direction says where the cave is when
looking from the entrance: `up`, `down`, `left` or `right` in the picture, or degrees
clockwise from up.

| Option | Meaning | Default |
|---|---|---|
| `--entrance x y dir` | Entrance and the direction of the cave from it. Required | |
| `--step n` | Meters per outline pixel. **Must be the same `--step` that the outline was made with**, since the SVG does not tell its scale | 0.07 |
| `--multiplier n` | The `--multiplier` the outline was made with | 1 |
| `--mintunnellen n` | MINTUNNELLEN in meters, see below | 2 |
| `--minnewtunnel n` | MINNEWTUNNEL in percent, see below | 100 |
| `--mintunnelwidth n` | MINTUNNELWIDTH in meters, see below. 0 means no limit | 0.4 |
| `--pillar-rule-min n` | PILLARRULEMIN in percent, see below. 0 turns the pillar rule off | 100 |
| `--cross-pillars` | Let the lines go over pillars that do not separate passages, instead of past them | off |
| `--no-path x y` | No path may go through this place, see below. Can be given many times | |
| `--room-rule-min n` | ROOMRULEMIN in percent, see below. 0 turns the room rule off | 100 |
| `--stations n` | STATIONDISTANCE in meters, for example 50. Measures straight legs between stations, see below. 0 turns the station mode off | 0 |
| `--straight-where-possible n` | A segment is a straight line, if that never gets closer to a wall or a pillar than n percent of the tunnel width, for example 10. At most 50, see below | off |
| `--minpillar n` | Pillars smaller than this many m² are ignored, and lines may go over them. By default all count as rock, since cave-outliner has already removed small holes (`--holethreshold`) | 0 |
| `--csv file` | Write the table also as a CSV file. A passage row has an empty segment column | |
| `--fontsize n` | Size of the length labels | 9 × multiplier |
| `--line-thickness n` | Draw the outline and the lines of the passages this thick, for example 4, in the units of the SVG. The circles at the entrance, branching points and stations grow in proportion. Does not affect the lengths | outline as in the input, passages 1.4 × multiplier |
| `--rotate n` | Turn the map clockwise by 90, 180 or 270 degrees in the output, see below | 0 |
| `--separate-summary file.svg` | Write the summary table to this SVG file, and not below the map, see below | |
| `--holethreshold n` | Passed to cave-outliner (3D input only) | 40 |
| `--outline file` | Keep the plain outline (3D input only) | |
| `--outliner program` | cave-outliner to run (3D input only) | `../cave-outliner/cave-outliner` |

3D models are assumed to be in meters. An outline must be made with
`--borderline`, without `--dimensions` where possible, and without `--smooth`.

### Rotating the map and separating the summary

With `--rotate 90` the map is turned 90 degrees clockwise, for example to fit a tall cave on a wide page. 180 and 270 also work.
The names and lengths of the passages are placed again on the turned map, so they stay horizontal, and so does the summary table.
Only the output is turned: the lengths do not change, and `--entrance`, `--no-path` and the coordinates that the program prints are
still those of the original outline. An outline kept with `--outline` is not turned either.

The summary table is normally below the map. With `--separate-summary` it goes to an SVG file of its own, and the main output has only
the map, in the size of the outline. The colors are the same in both. The two options can be used together:

    ./cave-lengther --step 0.07 --entrance 88 3309 up --rotate 90 --separate-summary Lava-Beds-Valentine-summary.svg \
        Lava-Beds-Valentine-map-plain.svg Lava-Beds-Valentine-lengths.svg

## What is measured

* Every tunnel is measured along its middle, from the point where it leaves the middle line
  of the tunnel it branches from, to the wall at its end.
* The first tunnel is the main one, from the entrance to an end of the cave. Then come the
  other tunnels that have an end, longest first, and last the loops.
* At a branching point a tunnel goes on to the branch that is long, wide and straight ahead (see
  the algorithm below). The other branches are new tunnels.
* A loop is a tunnel that leaves a known tunnel and comes back to a known tunnel. The
  passages on both sides of a large pillar are thus both counted, one of them as a part
  of the tunnel and the other as a loop. Small pillars do not divide a passage, see the pillar rule below.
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
`--step`). With a step of 0.07 m, the default limit of 0.4 m is about six pixels: a crack 0.35 m wide is
left out, and one that is 0.4 m wide is measured.

## Passages, segments and colors

* A **passage** is one continuous length path. Passages are named P1, P2, P3 and so on,
  and P1 is the main one that starts from the indicated entrance coordinates.
* A passage is divided into **segments** at every point where another passage leaves it or
  joins it. The segments are named P1.1, P1.2 and so on, starting from the end that is nearer
  the entrance along the passage. A passage without such points has no separate segments and is just P2, for example.
  Branching points closer than half a meter to each other, or to the end of the passage, are not
  separated.
* On the map each segment has its own name and length, and small white circles mark
  the branching points. The black dot is the entrance.
* The label of a segment is placed beside it, as near its middle as possible, where it is not on top of the lines of the passages,
  the walls or other labels. A thin line connects it to the segment. If there is no such place nearby, the least bad one is used;
  a smaller `--fontsize` helps then.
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

## Pillars: Choppy's rule

A pillar is an island of rock in the outline. It separates two passages only if its largest
dimension is greater than the combined width of the two passages beside it. This is a rule by
Jacques Choppy, as described by Chabert and Watson [1]. For example, a pillar in the middle of a 10 m
wide tunnel, with 4 m wide passages on both sides, has to be more than 8 m long.

* If a pillar separates the passages, both ways around it are measured.
* If not, only one way is measured. The line goes past the pillar on one side, the one that is shorter and wider. With
  `--cross-pillars` the cave is measured as if the pillar was not there, and the line may go over it.

In both cases passages, widenings and rooms are found as if such pillars were not there. If a side tunnel begins beside such a pillar
on the side that was left out, its line goes around the pillar to the main line.

PILLARRULEMIN (`--pillar-rule-min`) adjusts the rule. With 150, for example, the pillar has to be larger than 150%
of the combined width. With 0 the rule is not used. Then a way around a pillar counts if it is
longer than the average tunnel width by at least MINTUNNELLEN and MINNEWTUNNEL, as explained above for widenings.
Even if it does not count, the line goes past the pillar on one side and not over it.

The program lists every pillar, with its size, the widths beside it, and the decision. The article does not say
how the widths are to be measured. Here each one is the average over the length of the pillar.

## Places where no path may go

Sometimes the person who knows the cave knows better than the program. `--no-path x y` says that no path goes through a
place. The coordinates are those of the outline SVG, like in `--entrance`. The option can be given many times, once for each place.

The program closes the cave at the place, from wall to wall (or pillar to pillar) in the direction where that is the shortest.
So it is enough to give some point between the two walls, and it does not have to be on a line. Then

* if the place is on one of many ways, such as between two pillars, that way is left out as a whole, from one branching
  point to the next. If the pillar rule leaves only one way past a pillar, the line takes the open side.
* if it is the only way to the parts behind it, the path ends there, and what is behind it is not measured.

Everything else is found and measured as without the option. The program prints the width of the cave at each closed place, which
shows if the wrong place was closed. A place that is not in the cave is an error. With `--cross-pillars`, the lines still do not go
over the pillars beside a closed place.

For example, this removes the short path between the two small pillars of Valentine cave, in an outline made with `--step 0.07`:

    ./cave-lengther --step 0.07 --entrance 88 3309 up --pillar-rule-min 5 --no-path 922 1410 \
        Lava-Beds-Valentine-map-plain.svg Lava-Beds-Valentine-lengths.svg

The total is then 595.8 m, and 607.3 m without `--no-path`. Closing also the way on the left of them with `--no-path 814 1387`
leaves one way past the two pillars, and 575.2 m.

## Rooms: Chabert and Watson's model

Chabert and Watson [1] define the length of a cave as "continuous linear development". Every passage is
measured along its axis until the axis ends or meets the axis of another passage. Length has only one
dimension, so the width of a room is never added to it, no matter how large the room is, when the room is
a part of the passage that leads to it. This program follows the model as follows:

* A side passage is measured from the middle line of the passage it leaves, not from its wall.
* A passage through a room is measured once, along the middle.
* A pocket, corner or widening beside a passage is taken as the width of a room, and not measured, unless it is deeper than it is
  wide. This is the room rule. The depth is counted from the wall of the passage, and
  the width is measured halfway to the end of the pocket.

ROOMRULEMIN (`--room-rule-min`) adjusts the last one: the depth has to be at least this many percent of the
width. With 0 the rule is not used. The limits MINTUNNELLEN and MINNEWTUNNEL apply in any case.

In the article, whether a room belongs to a passage depends on how the cave was formed. An outline does
not tell that, so comparing depth with width is this program's own approximation. The article uses a similar
comparison for deciding if an open space at an entrance is a part of the cave.

## Straight segments

By default a segment follows the middle of the tunnel. With `--straight-where-possible n` it is a straight line from its
starting point to its ending point, if such a line never gets closer to a wall or a pillar than n percent of the tunnel width.
This changes both the drawing and the length. For example, with 10 the line has to stay at least 0.6 m from the rock where the
tunnel is 6 m wide.

* The middle line is at 50 percent, so a larger number than that is an error. With 0 it is enough that the line does not touch
  the rock.
* The tunnel width is the one at that place, measured at the nearest point of the middle line.
* The segment is either straight as a whole or not changed at all. The ends stay where they are.
* The line has to go past the pillars on the same side as the middle line does. Otherwise it could end up on top of
  another passage, or go through a place closed with `--no-path`.
* With `--cross-pillars` the line may cross pillars that do not separate passages, and go near them.

The program lists the segments that became straight, and those that would fit but get too close to the rock. For each it tells
how close the straight line gets, which helps in choosing the number. In Valentine cave with the scanner's options below, the straight line of
P5 passes the small pillar in the breakdown area at 2.5 percent of the width, so P5 is straight with 0 but not with 10.

The option can be used together with `--stations`, which then divides the other segments into legs.

## Station mode

By default the length is measured along the middle line, which follows every bend. A survey made in a cave
consists of straight legs between stations. With `--stations 50` the program does the same, both for
the drawing and for the lengths:

* There is a station at both ends of every segment, that is, also at every branching point, and at most every
  50 meters between them, measured along the middle line.
* The line between two stations is straight. If it hits a wall or a pillar, a new station is
  placed halfway between the two, along the middle line. This is repeated for both halves until all legs fit in the cave.
* With `--cross-pillars` a leg may cross pillars that do not separate passages.

The stations are shown as small dots. The passages, pillars and rooms are decided in the same way as
without the station mode, only the lines are different. The total gets a little shorter, since straight legs cut corners. The
smaller the distance, the closer the result is to the middle line. The legs are horizontal here, while real survey legs
usually follow the slope of the floor.

![Valentine cave with stations](example/Lava-Beds-Valentine-stations.svg)

## How surveying programs count the length

A survey made with a DistoX or a similar instrument consists of shots from one station to the next. The programs for
such surveys add up the measured distances of these legs. They do not look at the shape of the passage, or calculate any middle line.

* The distances are measured along the slope, so they are longer than the horizontal lengths here.
* Splay shots, from a station to a wall, only describe the shape of the passage and do not count.
* Legs marked as duplicate (a passage already surveyed) or surface do not count either, in the programs that have such marks.

| Program | What it adds up |
|---|---|
| TopoDroid [9] | Legs between stations. Duplicate and surface legs are shown as separate sums. It also shows the horizontal ("plan") length of the legs |
| SexyTopo [10] | All legs between stations |
| PocketTopo [11] | Shows the length below the map. Shots without a "to" station are cross section measurements, not legs |
| Survex [4] | All legs, except those marked as surface, duplicate or splay |
| Therion [12, 13] | Legs of the cave, except those marked as surface, duplicate or splay |

The result thus depends on the choices of the surveyor: whether both ways around a pillar were measured, whether there is a
station in a side pocket, and what was marked as duplicate. In this program, the pillar rule, the room rule and the other limits make these choices. The
station mode is the closest to such a survey, but its legs are horizontal, and it places the stations by a rule and not by what is
practical in the cave.

## Algorithm

1. **Outline** (`main.cc`). If a 3D model is given to cave-outliner with the options `--label
   --borderline --nofill --step 0.07 --holethreshold 40`.

2. **Cave or rock** (`outline.cc`). In a `--borderline` outline the lines connect the outermost
   pixels of the cave. The lines are drawn back on a pixel matrix, which they divide into areas.
   The area around the picture is rock. An area that shares a wall with it is cave, and an area
   that shares a wall only with cave is rock, that is, a pillar. The pixels on the lines
   themselves belong to the cave, so squeezes only a pixel or two wide stay open.
   Rock areas that meet at a corner are the same piece of rock, as they are for cave-outliner, so the tip of a pillar
   is not taken as another pillar.

3. **Entrance** (`centerline.cc` from here on). Starting from the given point, the program goes
   in the given direction until it is in the cave. If the point already is in the cave, the
   cave is closed behind it with a straight line from wall to wall.

4. **Distance to the walls.** The cave is divided into cells of about 10 cm, and the distance to
   the nearest wall is calculated for each. A point in the middle of a tunnel is equally far
   from the two borders of the tunnel, and the tunnel width there is twice the distance.

   Then the narrow parts are left out: only those places remain that a disc as wide as
   MINTUNNELWIDTH can be moved to from the entrance.

5. **Pillars.** The lines of the next step are first made with all pillars in place. The width of the passage on each side of
   a pillar is the average of twice the distance to the walls, along the line on that side. The largest dimension of the pillar is
   searched in steps of five degrees. Pillars that do not separate passages by Choppy's rule are
   removed, those with the smallest size compared to the widths first. This makes the passages around them wider, so
   the lines are made again and the rest of the pillars are judged again, until nothing changes.

6. **Loops.** The cave is peeled from the walls inward, a cell at a time, those nearest to
   the walls first. A cell is not removed if that would cut the cave in two or join a pillar to
   the rest of the rock. What remains is a one cell wide line in the middle of the cave that
   goes around every pillar, plus the way to it from the entrance. If there are no
   pillars, only the entrance remains.

7. **Branches.** The program looks for the spot that is farthest beyond the tunnels found so
   far. If it is far enough beyond (see above), the spot is the end of a new tunnel. A line is drawn from it to
   the nearest known tunnel by a route that prefers cells far from the walls, and so
   stays in the middle. The end of the line is straightened so that it goes to the middle of
   the end wall and not to a corner. Before that, the room rule is applied: the part
   of the pocket that is more than halfway to the spot is looked at, and the spot is skipped if the pocket is wider there than it is deep. This is repeated until nothing is far enough. Branches of
   branches are found in the same way.

8. **Going around pillars**, unless `--cross-pillars` is given. The lines so far may go over the pillars that were removed in step 5.
   They are drawn again with all pillars in place. First there is a line around every pillar. Then, for every pillar that does not
   separate passages, one part of the line around it is cut, starting from the parts that are hardest to go through (the sum of
   1 / distance to the wall² along it, the same measure that keeps the lines in the middle in step 7). Then the ends
   found in step 7 are connected again to the nearest line.

   Places given with `--no-path` are taken into account here and in step 7 by making it very expensive to go over them. Lines that still
   do so are then cut there, and their loose ends are removed up to the next branching point, unless something was only behind that place.

9. **Walking the tunnels.** The lines form a network, where the crossings are branching points.
   The network is walked from the entrance towards the farthest end, by ways that are short and wide. At each branching point, every
   branch gets a score: its length to its farthest end × its average width × how straight ahead
   it is (1 for straight ahead, ½ for a right angle, 0 for turning back). The passage goes on to the
   branch with the highest score. The same is then repeated for the farthest end not yet visited,
   starting from the passages already walked. What then remains are loops. Every part of the
   network is walked once, so nothing is counted twice, and the choices at the branching
   points do not affect the total much.

10. **Lengths and segments.** The lines follow the cells in small steps, which would make them too long. They
   are smoothed over about a quarter of the tunnel width before measuring and drawing, less where the line would otherwise touch a wall. Finally each passage is cut into segments at the points where the
   other passages start from it or end at it.

11. **Straight segments**, only with `--straight-where-possible`. The straight line between the ends of each segment is checked in steps of
    half a cell. It has to stay in the cave, with at least one cell between it and the rock, except right at its ends. Its distance to the
    rock is compared with the tunnel width at the nearest point of the middle line, which is twice the distance to the rock there. There also may not be
    any rock in the area between it and the middle line, because that would be a pillar that they pass on different sides.

12. **Stations**, only with `--stations`. Each segment is replaced by straight legs between points of its line, as explained
    above. A leg is checked by going along it in steps of half a cell, and it has to stay in the cave all the way.

## Accuracy

`make test` makes small synthetic caves with known tunnel lengths and runs them through
cave-outliner and this program. It reads the lengths from the CSV file that the program writes,
compares them with the right ones, and checks that the segments and passages add up to their
totals and that the table in the SVG shows the same numbers. It needs Python 3.
`python3 test/run-tests.py straight-lines` runs just the named case. `make wc` counts the lines of code.

The case `straight-lines` is a tunnel 50 m long and 5 m wide. 10 m before its end it has a side
tunnel, 2 m wide, that goes 10 m beyond the wall. The side tunnel is measured from the middle
line of the main tunnel, so its right length is 2.5 + 10 = 12.5 m. This test accepts
a difference of 0.3 m.

| | Right | Measured |
|---|---|---|
| P1.1 | 40 m | 40.0 m |
| P1.2 | 10 m | 9.9 m |
| P1 | 50 m | 49.9 m |
| P2 | 12.5 m | 12.4 m |
| Total | 62.5 m | 62.3 m |

![Straight lines](example/straight-lines.svg)

The other cases cover bends, branches, a branch of a branch, a loop, widenings, pillars, rooms, closed places, a squeeze,
a crack, tunnels at an angle, straight segments, and the station mode. They accept a difference of 5% or 1 meter, since the
rounding of sharp corners shortens a tunnel by up to about a meter per corner.

## Example: Valentine Cave, Lava Beds, California

With the default settings, an outline made with `--step 0.07`, and entrance `88 3309 up`:

| Passage | Length | Average width | Connection | Segments |
|---|---|---|---|---|
| P1 | 350.3 m | 6.1 m | main passage | 9 |
| P2 | 76.0 m | 4.4 m | from P1 | |
| P3 | 30.4 m | 4.3 m | from P1, loops back to it | |
| P4 | 27.8 m | 2.7 m | from P1, loops back to it | |
| P5 | 53.8 m | 3.4 m | from P1, loops back to it | 2 |
| P6 | 25.6 m | 1.8 m | from P5, loops to P1 | |
| **Total** | **563.8 m** | | | |

Of the seven pillars, the three small ones do not separate passages:

| Pillar | Size | Passages beside it | Separates |
|---|---|---|---|
| x=1060 y=985 | 1.3 m | 7.1 + 6.4 = 13.5 m | no |
| x=959 y=1391 | 3.8 m | 4.8 + 8.0 = 12.8 m | no |
| x=886 y=1422 | 4.0 m | 6.4 + 8.1 = 14.5 m | no |
| x=841 y=1681 | 22.0 m | 7.0 + 3.2 = 10.1 m | yes |
| x=827 y=1855 | 28.0 m | 3.5 + 2.7 = 6.2 m | yes |
| x=512 y=2409 | 14.6 m | 6.1 + 2.6 = 8.7 m | yes |
| x=166 y=3110 | 14.1 m | 3.3 + 4.0 = 7.3 m | yes |

The pictures in this file were made with these settings and `--fontsize 30`, since the default text is small in
an outline this large.

### How the settings change the result

These are measured from the same outline. The first three lines are the
published length, the shortest of these results, and the opinion of the person who scanned the cave:

| | Options | Passages | Total |
|---|---|---|---|
| Published [2] | | | 498 m |
| Minimal | `--pillar-rule-min 200` | 4 | 505.6 m |
| **Scanner's opinion** | `--pillar-rule-min 5 --no-path 922 1410 --no-path 814 1387` | 7 | **575.2 m** |
| Defaults | | 6 | 563.8 m |
| All pillars separate, but no path between the two small ones | `--pillar-rule-min 5 --no-path 922 1410` | 8 | 595.8 m |
| All pillars separate | `--pillar-rule-min 5` | 9 | 607.3 m |
| No pillar rule | `--pillar-rule-min 0` | 8 | 595.8 m |
| Lines may go over pillars | `--cross-pillars` | 6 | 562.9 m |
| No room rule | `--room-rule-min 0` | 6 | 563.8 m |
| Smaller side tunnels | `--minnewtunnel 50` | 9 | 586.3 m |
| Even smaller ones | `--minnewtunnel 0` | 11 | 592.0 m |
| The same without the room rule | `--minnewtunnel 0 --room-rule-min 0` | 12 | 597.3 m |
| Straight segments where possible | `--straight-where-possible 10` | 6 | 561.2 m |
| | `--straight-where-possible 20` | 6 | 562.6 m |
| Scanner's opinion with straight segments | `--pillar-rule-min 5 --no-path 922 1410 --no-path 814 1387 --straight-where-possible 10` | 7 | 572.6 m |
| | the same with `--straight-where-possible 0` | 7 | 571.1 m |
| Straight legs between stations | `--stations 50` | 6 | 548.8 m |
| | `--stations 10` | 6 | 549.7 m |
| | `--stations 1` | 6 | 563.4 m |

* The published length is the total of the accessible passages, 1,635 ft (498 m), according to the USGS [2]. How side passages
  and pillars were counted there is not known.
* The minimal one counts the side tunnels and both ways around the two large pillars in the middle of the cave, but only one way
  past the other pillars, also the two near the entrance. There's a
  7.6m (1.5%) difference to the published length. This difference
  could be either due to the 3D model scan drift/inaccuracy, the
  differences in counting the length through the geometric middle of
  passages vs. actually measured station-to-station distances. Or even
  just how far each scanner/surveyer took the measurements in the far
  ends of the cave, such as in passage P2 which becomes increasingly
  low in the end.
* The scanner's opinion is based on how the cave feels when one is
  there, i.e., what the scanner felt where the naturally separate
  paths. The pillar at the beginning is big enough to
  count, and so are the side tunnels. The two small pillars in the
  middle of the cave could be counted as dividing the passage but the
  scanner believed it would be more reasonable to consider the whole
  area around passage segments P1.7, P1.8 and P6.2 as a room.
  
  The --no-path option was used to remove paths from one side of the
  two pillars as well as from between the pillars. 
  
  In the breakdown area where passage P2 meets P5 and P1.9, the scanner believed
  that the rock in the middle of the room was big enough to consider
  both paths around it. Note that the 3D model may not be entirely
  accurate in this area, in reality there's a larger area in the
  middle that one can't pass. The passable paths are on the sides of
  the room.
  
### The effect of the outline

The size of the outline pixels matters little, when `--step` and `--entrance` are right for the outline. The
same cave from a coarser outline, made with `--step 0.3`, is 563.9 m, with the same passages.
A coarser outline does miss the smallest pillars, though. The pillar of 1.3 m is not in that one, and with
`--pillar-rule-min 0` there is nothing to measure around at that place, so the results differ more: 595.8 m and 584.7 m.
With a wrong `--step` not only the lengths but also the passages change, because all limits are
in meters. The program prints the size of the outline in meters, which shows such a mistake.

## References

The rules of this program are based on:

1. Claude Chabert and Richard A. Watson: *Mapping and Measuring Caves: A Conceptual Analysis*. NSS
   Bulletin 43 (1), 1981, pp. 3-11.
   [PDF](https://caves.org/wp-content/uploads/Publications/Bulletin/Vol%2043%20num%201.pdf).
   The model of continuous linear development, and Choppy's pillar rule.

About the example cave:

2. *Selected Caves and Lava Tube Systems in and near Lava Beds National Monument, California*. U.S. Geological Survey
   Bulletin 1673. [Section with Valentine Cave](https://npshistory.com/publications/geology/bul/1673/sec3.htm).

Other ways to look at cave length:

3. Lukas Plan: *Basisdaten einer Höhle*. Speläo-Merkblätter B6, Verband Österreichischer Höhlenforscher, 2012.
   [PDF, in German](https://hoehle.org/downloads/merkblaetter/einzeln/B06%20Basisdaten%20von%20Hoehlen.pdf). Length is
   the sum of the survey legs that represent passage, regardless of slope.
4. *Survex manual*. [PDF](https://survex.com/docs/manual.pdf). The total length leaves out legs marked as
   surface, duplicate or splay.
5. T. Racine, C. Trunz, J. Straubhaar, S. Jaillet and P. Renard: *KarstConduitCatalogue: a dataset of LiDAR derived point
   clouds for the analysis of karstic conduit geometry and morphology*. Earth System Science Data 17, 2025, pp. 4671-4690.
   [Article](https://essd.copernicus.org/articles/17/4671/2025/). Lengths as sums of automatic center lines.
6. John Mylroie: *Cave Surveys, Cave Size, and Flank Margin Caves*. Compass & Tape 17 (4), issue 60, pp. 1-9.
   [PDF](https://sacs.caves.org/resources/cavelength.pdf). Length suits stream caves and lava tubes, area suits
   caves made of chambers.
7. R. L. Curl: *Fractal Dimensions and Geometries of Caves*. Mathematical Geology 18, 1986, pp. 765-783.
   [Article](https://link.springer.com/doi/10.1007/BF00899743).
8. *Canada's Longest Caves*, [notes on the list](https://cancaver.ca/longdeep/readme.htm). The length also depends on
   how thoroughly side passages are surveyed.

How surveying programs count the length:

9. *TopoDroid*, [features](https://sites.google.com/site/speleoapps/home/topodroid/topodroid-features). What is added up is from its
   [source code](https://github.com/marcocorvi/topodroid) (`DataHelper.java`), read in December 2026.
10. *SexyTopo*, [manual](https://richsmith.github.io/sexytopo/manual/). What is added up is from its
    [source code](https://github.com/richsmith/sexytopo) (`SurveyStats.java`), read in December 2026.
11. *PocketTopo manual*. [PDF](https://expo.survex.com/expofiles/documents/DistoX/PocketTopoManual.pdf).
12. *Therion wiki*, [Cave lengths](https://therion.speleo.sk/wiki/cavelengths). Legs that are not on the surface count.
13. *Therion mailing list*, [August 2020](https://mailman.speleo.sk/pipermail/therion/2020-August/008367.html). Duplicate and
    splay legs do not add to the length.
