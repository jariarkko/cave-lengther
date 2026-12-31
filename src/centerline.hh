// cave-lengther -- finds the tunnels of a cave and their center lines
#ifndef CENTERLINE_HH
#define CENTERLINE_HH

#include <algorithm>

#include "common.hh"
#include "outline.hh"

// A part of a passage between two branching points
struct Segment {
  size_t first = 0;              // indexes to the line of the passage
  size_t last = 0;
  double length = 0;             // meters
  // With --straight-where-possible:
  bool straight = false;         // replaced by a straight line
  double straightShare = -1;     // how close to rock the straight line gets, percent of the
                                 // tunnel width; negative if it does not fit at all
};

// One continuous length path
struct Passage {
  int number = 0;                // 1, 2, 3, ... in the order they were found
  int parent = 0;                // number of the passage this one branches from, 0 for the first
  int joins = 0;                 // for loops: number of the passage where the far end joins, else 0
  double length = 0;             // meters
  double width = 0;              // average width, meters
  std::vector<Point> line;       // center line, in SVG coordinates
  std::vector<Point> stations;   // in station mode, in SVG coordinates, from start to end
  std::vector<Segment> segments; // at least one; they cover the whole line

  std::string name() const { return "P" + std::to_string(number); }
  std::string segmentName(size_t i) const {
    return segments.size() == 1 ? name() : name() + "." + std::to_string(i + 1);
  }
};

// A rock island in the cave, and the passages on its two sides
struct Pillar {
  Point at;                      // the middle, in SVG coordinates
  double size = 0;               // largest dimension, meters
  double width1 = 0;             // average widths of the passages, meters
  double width2 = 0;
  bool separates = false;        // by the pillar rule

  double ratio() const { return size / std::max(width1 + width2, 1e-9); }
};

// A place where no path may go (--no-path)
struct ClosedPlace {
  Point at;                      // in SVG coordinates
  double width = 0;              // of the passage there, meters
};

struct Survey {
  std::vector<Passage> passages;
  double total = 0;              // meters
  Point entrance;                // where the measuring started, SVG coordinates
  double entranceMoved = 0;      // distance from the given entrance, meters
  std::vector<Pillar> pillars;   // when the pillar rule is used
  std::vector<ClosedPlace> closed;
  int ignoredRooms = 0;          // pockets left out by the room rule
  int ignoredLoops = 0;          // ways around pillars that were too small to count
  double unreachedArea = 0;      // m2 of cave in the outline not connected to the entrance
  double narrowArea = 0;         // m2 of cave left out because the way there is too narrow
  double behindArea = 0;         // m2 of cave left out because it is behind the entrance
};

Survey findPassages(const Outline& outline, const Point& entranceSvg, const Point& direction,
                   const Parameters& parameters);

#endif
