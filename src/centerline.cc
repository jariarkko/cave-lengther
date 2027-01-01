// cave-lengther -- finds the tunnels of a cave and their center lines
//
// See "Algorithm" in README.md for the overall idea. In short:
//   1. Clearance: distance to the nearest wall, for every cell of a fine grid. Parts
//      that can only be reached through too narrow places are left out.
//   2. Loops: peel the cave from the walls inward until only a one cell wide line
//      is left. Peeling never cuts the cave in two and never opens a ring, so the
//      line keeps every way around every pillar, and the entrance. Pillars that are
//      too small to separate passages are first taken away.
//   3. Branches: repeatedly take the spot farthest from the lines so far. If it is
//      far enough to be a tunnel, and not just the width of a room, add a line to it, along the middle of the cave.
//   4. Walk the resulting network from the entrance and split it into passages, and
//      those into segments at the branching points.

#include "centerline.hh"

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <sstream>

namespace {

const double infinity = std::numeric_limits<double>::infinity();

struct Edge {
  int a, b;                      // nodes at the ends
  std::vector<int> cells;        // cells between the nodes, from a to b
  double length;                 // in cells
  double effort;                 // length divided by average width
  bool used = false;
};

struct Step { int edge; bool forward; };

class Finder {
public:
  // Prepares the measuring of one cave.
  //   o: the cave as a pixel matrix
  //   p: the settings; both have to exist as long as the Finder does
  Finder(const Outline& o, const Parameters& p) : outline(o), parameters(p) {}
  Survey run(const Point& entranceSvg, const Point& direction);

private:
  const Outline& outline;
  const Parameters& parameters;

  int scale = 1;                 // cells per outline pixel
  double cell = 1;               // meters per cell
  int w = 0, h = 0;
  std::vector<uint8_t> cave;     // part of the cave that can be reached from the entrance
  std::vector<float> clearance;  // distance to the nearest wall, in cells
  std::vector<uint8_t> line;     // center line cells
  std::vector<uint8_t> anchor;   // center line ends, never peeled away
  std::vector<uint8_t> withPillars;  // the cave before taking away the pillars that do not separate
  std::vector<uint8_t> closed;   // cells that no path may cross, by --no-path
  std::vector<int> tips;         // the far ends of the tunnels, in the order they were found
  int start = 0;
  int d8[8];                     // neighbours in circular order, starting from the right

  std::vector<Point> nodes;
  std::vector<std::vector<int>> nodeEdges;
  std::vector<Edge> edges;

  // Gives the place of a cell.
  //   i: index of the cell
  //   Returns its column and row.
  Point position(int i) const { return { (double)(i % w), (double)(i / w) }; }

  // Gives the distance from a cell to its neighbour.
  //   d: number of the neighbour, an index to d8
  //   Returns the distance in cells.
  double stepLength(int d) const { return d % 2 ? M_SQRT2 : 1.0; }

  // Tells how far something has to reach beyond a tunnel to be a new tunnel (MINTUNNELLEN and MINNEWTUNNEL).
  //   width: average width of the tunnel, meters
  //   Returns the distance in meters.
  double threshold(double width) const {      // meters
    return std::max(parameters.minTunnelLen, parameters.minNewTunnel / 100 * width);
  }

  // Converts cell coordinates to outline pixel coordinates.
  //   c: a point in cells
  //   Returns the same point in pixels.
  Point toPixel(const Point& c) const { return { (c.x + 0.5) / scale - 0.5, (c.y + 0.5) / scale - 0.5 }; }

  // Converts outline pixel coordinates to cell coordinates.
  //   p: a point in pixels
  //   Returns the same point in cells.
  Point toCell(const Point& p) const { return { (p.x + 0.5) * scale - 0.5, (p.y + 0.5) * scale - 0.5 }; }

  void makeGrid();
  void placeEntrance(const Point& entranceSvg, const Point& direction, Survey& survey);
  std::vector<float> distanceFrom(const std::vector<uint8_t>& mask) const;
  void computeClearance();
  void removeNarrowParts(Survey& survey);
  bool removable(int i) const;

  // Tells if a cell is next to a center line.
  //   i: index of the cell
  //   Returns true if some of its eight neighbours is on a line.
  bool besideLine(int i) const {
    for (int d : d8) if (line[i + d]) return true;
    return false;
  }
  void peel();
  void findLoops();
  void applyPillarRule(Survey& survey);
  void closePlaces(Survey& survey);
  void cutClosedPaths();
  bool isRoom(std::vector<float>& away, int tip) const;
  void addBranches(Survey& survey);
  void goAroundPillars();
  std::vector<int> pathToLine(int from) const;
  void tidyEnd(std::vector<int>& path) const;
  double widthAlong(const std::vector<int>& path, double skipStart, double skipEnd) const;
  void makeNetwork();
  void splitIntoPassages(Survey& survey);
  void splitIntoSegments(Survey& survey) const;
  bool canSee(const Point& from, const Point& to) const;
  double straightShare(const std::vector<Point>& line, const Segment& s) const;
  void straighten(Survey& survey) const;
  void placeStations(Survey& survey) const;
};

// Calculates the length of a line.
//   p: the points of the line
//   Returns the sum of the distances between successive points, in the units of the points.
double lengthOf(const std::vector<Point>& p) {
  double sum = 0;
  for (size_t i = 1; i < p.size(); i++) sum += distance(p[i-1], p[i]);
  return sum;
}

// Makes the grid of cells that the other functions work on, from the pixels of the outline. Sets the size of the grid
// and of a cell, and which cells are cave. Throws UserError if the outline is too large.
void Finder::makeGrid() {
  // About 10 cm cells, but keep the grid at a manageable size
  scale = std::clamp((int)std::lround(parameters.step / 0.1), 1, 5);
  while (scale > 1 && (double)outline.width * outline.height * scale * scale > 1e8) scale--;
  cell = parameters.step / scale;
  if ((double)outline.width * outline.height * scale * scale > 2e9) throw UserError("the outline is too large");
  w = outline.width * scale;
  h = outline.height * scale;
  cave.assign((size_t)w * h, 0);
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    cave[(size_t)y * w + x] = outline.isCave(x / scale, y / scale);
  }
  int all[8] = {1, 1 + w, w, w - 1, -1, -1 - w, -w, 1 - w};
  std::copy(all, all + 8, d8);
}

// Finds the cell where the measuring starts, and leaves out of the cave what is behind the entrance or not connected
// to it. Throws UserError if there is no cave near enough in the given direction.
//   entranceSvg: the entrance given by the user, in SVG coordinates
//   direction: direction of the cave from the entrance, a vector of length 1
//   survey: gets the place of the entrance, how far it is from the given one, and the areas that were left out
void Finder::placeEntrance(const Point& entranceSvg, const Point& direction, Survey& survey) {
  Point given = outline.toPixel(entranceSvg);
  Point found = given;
  if (!lookForCave(outline, outline.cave, given, direction, found)) {
    // Not straight ahead: take the nearest cave pixel within 60 degrees of the direction
    double best = infinity;
    for (int y = 0; y < outline.height; y++) for (int x = 0; x < outline.width; x++) {
      if (!outline.isCave(x, y)) continue;
      double dx = x - given.x, dy = y - given.y, r = std::hypot(dx, dy);
      if (r < best && dx * direction.x + dy * direction.y > 0.5 * r) { best = r; found = {(double)x, (double)y}; }
    }
    if (best == infinity) throw UserError("there is no cave in the given direction from the entrance");
  }
  survey.entrance = outline.toSvg(found);
  survey.entranceMoved = distance(given, found) * parameters.step;
  if (survey.entranceMoved > 20) {
    throw UserError("the cave is " + std::to_string((int)survey.entranceMoved) + " m from the given entrance;"
                    " check that --entrance and --step are for this outline");
  }

  Point at = toCell({ (double)std::lround(found.x), (double)std::lround(found.y) });
  if (outline.isCave((int)std::lround(found.x), (int)std::lround(found.y)) ) {
    Point exact = toCell(found);
    int x = (int)std::lround(exact.x), y = (int)std::lround(exact.y);
    if (x >= 0 && y >= 0 && x < w && y < h && cave[(size_t)y * w + x]) at = exact;
  }
  int sx = (int)std::lround(at.x), sy = (int)std::lround(at.y);
  start = sy * w + sx;

  // Close the tunnel behind the entrance with a straight line from wall to wall.
  // Outline::padding keeps the cave at least 3 cells from the edge of the grid.
  Point side { -direction.y, direction.x };
  std::vector<int> closed;
  for (int sign : {-1, 1}) {
    double lastCave = 0;
    for (double t = 0; ; t += 0.4) {
      double x = sx + sign * t * side.x, y = sy + sign * t * side.y;
      int cx = (int)std::lround(x), cy = (int)std::lround(y);
      if (cx < 5 || cy < 5 || cx >= w - 5 || cy >= h - 5) break;
      if (cave[(size_t)cy * w + cx]) lastCave = t;
      else if ((t - lastCave) * cell > 2) break;       // a wall, not just a boulder on the way
      for (double back = 1.5; back <= 3.5; back += 0.5) {
        int bx = (int)std::lround(x - back * direction.x), by = (int)std::lround(y - back * direction.y);
        int i = by * w + bx;
        if (i != start) closed.push_back(i);
      }
    }
  }
  std::vector<uint8_t> whole = cave;
  for (int i : closed) cave[i] = 0;

  auto reach = [&](const std::vector<uint8_t>& area) {
    std::vector<uint8_t> reached(area.size(), 0);
    std::vector<int> stack { start };
    reached[start] = 1;
    while (!stack.empty()) {
      int c = stack.back(); stack.pop_back();
      for (int d : d8) if (area[c + d] && !reached[c + d]) { reached[c + d] = 1; stack.push_back(c + d); }
    }
    return reached;
  };
  std::vector<uint8_t> connected = reach(whole);
  std::vector<uint8_t> ahead = reach(cave);
  double cellArea = cell * cell;
  for (size_t i = 0; i < whole.size(); i++) {
    if (whole[i] && !connected[i]) survey.unreachedArea += cellArea;
    if (connected[i] && !ahead[i]) survey.behindArea += cellArea;
  }
  cave = ahead;
}

// Calculates how far every cell is from the nearest cell that is set in a mask.
//   mask: one element per cell, not 0 for the cells to measure from
//   Returns the distances in cells, one for each cell.
std::vector<float> Finder::distanceFrom(const std::vector<uint8_t>& mask) const {
  // This is the exact Euclidean distance transform (Felzenszwalb & Huttenlocher), rows then columns.
  std::vector<float> result(mask.size(), 0);
  const double big = 1e12;
  int longest = std::max(w, h);
  std::vector<double> f(longest), g(longest), z(longest + 1);
  std::vector<int> v(longest);
  auto transform = [&](int n) {
    int k = 0;
    v[0] = 0; z[0] = -infinity; z[1] = infinity;
    for (int q = 1; q < n; q++) {
      double s;
      while (true) {
        s = ((f[q] + (double)q * q) - (f[v[k]] + (double)v[k] * v[k])) / (2.0 * (q - v[k]));
        if (s > z[k]) break;
        k--;
      }
      k++;
      v[k] = q; z[k] = s; z[k+1] = infinity;
    }
    k = 0;
    for (int q = 0; q < n; q++) {
      while (z[k+1] < q) k++;
      g[q] = (double)(q - v[k]) * (q - v[k]) + f[v[k]];
    }
  };
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) f[x] = mask[(size_t)y * w + x] ? 0 : big;
    transform(w);
    for (int x = 0; x < w; x++) result[(size_t)y * w + x] = (float)std::min(g[x], big);
  }
  for (int x = 0; x < w; x++) {
    for (int y = 0; y < h; y++) f[y] = result[(size_t)y * w + x];
    transform(h);
    for (int y = 0; y < h; y++) result[(size_t)y * w + x] = (float)std::sqrt(g[y]);
  }
  return result;
}

// Updates the distance to the nearest wall for every cell. Has to be called after every change in the cave.
void Finder::computeClearance() {
  std::vector<uint8_t> rock(cave.size());
  for (size_t i = 0; i < cave.size(); i++) rock[i] = !cave[i];
  clearance = distanceFrom(rock);
  for (float& c : clearance) c = std::max(0.0f, c - 0.5f);    // to the edge of the rock cell, not its middle
}

// Leaves out of the cave the cracks that are narrower than MINTUNNELWIDTH, and everything that can be reached only through
// them. Throws UserError if nothing is left.
//   survey: gets the area that was left out
void Finder::removeNarrowParts(Survey& survey) {
  // Only the places that a disc of that width can be moved to from the entrance remain.
  if (parameters.minTunnelWidth <= 0) return;
  double radius = parameters.minTunnelWidth / 2 / cell - 1e-3;      // cells
  std::vector<uint8_t> fits(cave.size(), 0);         // the middle of the disc can be here
  for (int y = 0; y + 1 < h; y++) for (int x = 0; x + 1 < w; x++) {
    int i = y * w + x;
    if (!cave[i]) continue;
    if (clearance[i] >= radius) fits[i] = 1;
    // In a tunnel an even number of cells wide, the middle is on the border of two cells
    int block[4] = {i, i + 1, i + w, i + w + 1};
    float least = clearance[i];
    bool open = true;
    for (int c : block) { open &= cave[c] != 0; least = std::min(least, clearance[c]); }
    if (open && least + 0.5 >= radius) for (int c : block) fits[c] = 1;
  }

  // The given entrance may be at a wall. Go from it to the nearest place where the disc fits.
  std::map<int, int> cameFrom { {start, start} };
  std::queue<int> queue;
  queue.push(start);
  int first = -1;
  while (!queue.empty() && first < 0) {
    int c = queue.front();
    queue.pop();
    if (fits[c]) { first = c; break; }
    for (int d : d8) if (cave[c + d] && !cameFrom.count(c + d)) { cameFrom[c + d] = c; queue.push(c + d); }
  }
  if (first < 0) throw UserError("the cave is narrower than --mintunnelwidth everywhere");

  auto flood = [&](const std::vector<uint8_t>& area, int seed) {
    std::vector<uint8_t> reached(area.size(), 0);
    std::vector<int> stack { seed };
    reached[seed] = 1;
    while (!stack.empty()) {
      int c = stack.back(); stack.pop_back();
      for (int d : d8) if (area[c + d] && !reached[c + d]) { reached[c + d] = 1; stack.push_back(c + d); }
    }
    return reached;
  };
  std::vector<float> away = distanceFrom(flood(fits, first));
  std::vector<uint8_t> kept(cave.size(), 0);
  for (size_t i = 0; i < cave.size(); i++) kept[i] = cave[i] && away[i] <= radius + 0.5;
  for (int c = first; ; c = cameFrom[c]) { kept[c] = 1; if (c == start) break; }
  kept = flood(kept, start);
  for (size_t i = 0; i < cave.size(); i++) if (cave[i] && !kept[i]) survey.narrowArea += cell * cell;
  cave = kept;
  computeClearance();
}

// Tells if a cell can be taken away from the center line without changing how the rest of the line is connected.
//   i: index of the cell
//   Returns true if it can.
bool Finder::removable(int i) const {
  int crossings = 0;
  for (int k = 0; k < 8; k += 2) {
    bool a = !line[i + d8[k]], b = !line[i + d8[k + 1]], c = !line[i + d8[(k + 2) % 8]];
    crossings += a && !(b && c);
  }
  return crossings == 1;
}

// Makes the center line one cell wide, and takes away its loose ends. The cells that are marked as anchors stay, and
// so do the ways between them and around the pillars.
void Finder::peel() {
  typedef std::pair<float, int> Item;
  std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
  for (size_t i = 0; i < line.size(); i++) {
    if (line[i] && !anchor[i] && removable((int)i)) queue.push({clearance[i], (int)i});
  }
  while (!queue.empty()) {
    int i = queue.top().second;
    queue.pop();
    if (!line[i] || anchor[i] || !removable(i)) continue;
    line[i] = 0;
    for (int d : d8) {
      int j = i + d;
      if (line[j] && !anchor[j] && removable(j)) queue.push({clearance[j], j});
    }
  }
}

// Makes the first center line of the cave: a line around every pillar, and from the entrance to them. If there are
// no pillars, only the entrance is left.
void Finder::findLoops() {
  line = cave;
  anchor.assign(cave.size(), 0);
  anchor[start] = 1;
  peel();
}

// Decides which pillars separate passages (Choppy's rule), and takes the others away from the cave. Makes also the
// center line around those that remain. The cave with all its pillars is kept in withPillars.
//   survey: gets the list of pillars, with their sizes and the decisions
void Finder::applyPillarRule(Survey& survey) {
  // A pillar separates two passages only if its largest dimension is greater than the combined width of the passages.
  // Taking others away makes the passages around them wider, so the rest are then judged again.
  withPillars = cave;
  while (true) {
    findLoops();
    if (parameters.pillarRule <= 0) return;

    // The lines divide the picture into areas. Each has one pillar, except the outside.
    std::vector<int> area(line.size(), -1);
    std::vector<std::vector<int>> rock;
    std::vector<int> stack;
    for (size_t i = 0; i < line.size(); i++) {
      if (line[i] || area[i] >= 0) continue;
      int id = (int)rock.size();
      rock.emplace_back();
      area[i] = id;
      stack.push_back((int)i);
      while (!stack.empty()) {
        int c = stack.back();
        stack.pop_back();
        if (!cave[c] && id > 0) rock[id].push_back(c);       // area 0 is the outside
        int x = c % w, y = c / w;
        for (int d = 0; d < 4; d++) {
          if ((d == 0 && x == w - 1) || (d == 1 && x == 0) || (d == 2 && y == h - 1) || (d == 3 && y == 0)) continue;
          int j = c + (d == 0 ? 1 : d == 1 ? -1 : d == 2 ? w : -w);
          if (!line[j] && area[j] < 0) { area[j] = id; stack.push_back(j); }
        }
      }
    }
    std::vector<std::vector<int>> ring(rock.size());         // line cells around each area
    std::vector<std::vector<int>> beside(rock.size());       // areas on the other side of them
    for (size_t i = 0; i < line.size(); i++) {
      if (!line[i]) continue;
      std::vector<int> near;
      for (int d : d8) if (area[i + d] > 0) near.push_back(area[i + d]);
      std::sort(near.begin(), near.end());
      near.erase(std::unique(near.begin(), near.end()), near.end());
      for (int a : near) {
        ring[a].push_back((int)i);
        for (int b : near) if (a != b) beside[a].push_back(b);
      }
    }

    std::vector<Pillar> pillars(rock.size());
    std::vector<int> ignored;
    for (size_t a = 1; a < rock.size(); a++) {
      if (rock[a].empty()) continue;
      Pillar& p = pillars[a];
      Point middle;
      for (int c : rock[a]) { middle.x += position(c).x; middle.y += position(c).y; }
      middle.x /= rock[a].size();
      middle.y /= rock[a].size();
      p.at = outline.toSvg(toPixel(middle));
      // Largest dimension, trying every five degrees
      Point axis;
      double low = 0, high = 0;
      for (int k = 0; k < 36; k++) {
        Point u { std::cos(k * M_PI / 36), std::sin(k * M_PI / 36) };
        double least = infinity, most = -infinity;
        for (int c : rock[a]) {
          double t = (position(c).x - middle.x) * u.x + (position(c).y - middle.y) * u.y;
          least = std::min(least, t);
          most = std::max(most, t);
        }
        if (most - least + 1 > high - low + (k ? 1 : 0)) { axis = u; low = least; high = most; }
      }
      p.size = (high - low + 1) * cell;
      // Average width of the passage on each side, along the length of the pillar
      double sum[2] = {0, 0}, all = 0;
      int count[2] = {0, 0};
      for (int c : ring[a]) {
        double dx = position(c).x - middle.x, dy = position(c).y - middle.y;
        double along = dx * axis.x + dy * axis.y;
        double width = 2 * clearance[c] * cell;
        all += width;
        if (along < low || along > high) continue;
        int side = dx * axis.y - dy * axis.x > 0;
        sum[side] += width;
        count[side]++;
      }
      double average = all / std::max<size_t>(ring[a].size(), 1);
      p.width1 = count[0] ? sum[0] / count[0] : average;
      p.width2 = count[1] ? sum[1] / count[1] : average;
      p.separates = p.size > parameters.pillarRule / 100 * (p.width1 + p.width2);
      if (!p.separates) ignored.push_back((int)a);
    }

    if (ignored.empty()) {
      for (size_t a = 1; a < rock.size(); a++) if (!rock[a].empty()) survey.pillars.push_back(pillars[a]);
      return;
    }
    // Take away the least separating ones first, but not two next to each other at once
    std::sort(ignored.begin(), ignored.end(), [&](int a, int b) { return pillars[a].ratio() < pillars[b].ratio(); });
    std::vector<bool> blocked(rock.size(), false);
    for (int a : ignored) {
      if (blocked[a]) continue;
      for (int c : rock[a]) cave[c] = 1;
      for (int b : beside[a]) blocked[b] = true;
      survey.pillars.push_back(pillars[a]);
    }
    computeClearance();
  }
}

const double closedCost = 1e9;   // of going over a closed cell; more than any other way costs

// Marks the places given with --no-path as closed, from wall to wall. Throws UserError if a place is not in the cave.
//   survey: gets the list of the closed places, with the width of the cave at each
void Finder::closePlaces(Survey& survey) {
  // The place is closed in the direction where that is shortest. The closed cells are not made rock, as that
  // would make dead ends that look like tunnels.
  closed.assign(cave.size(), 0);
  for (const Point& place : parameters.noPath) {
    Point at = toCell(outline.toPixel(place));
    auto open = [&](const Point& p) {
      int x = (int)std::lround(p.x), y = (int)std::lround(p.y);
      return x >= 0 && y >= 0 && x < w && y < h && withPillars[(size_t)y * w + x];
    };
    if (!open(at)) {
      std::ostringstream text;
      text << "--no-path " << place.x << " " << place.y << " is not in the part of the cave that is measured";
      throw UserError(text.str());
    }
    const double step = 0.25;
    double low = 0, high = infinity;
    Point across;
    for (int k = 0; k < 90; k++) {
      Point u { std::cos(k * M_PI / 90), std::sin(k * M_PI / 90) };
      double a = 0, b = 0;
      while (open({ at.x + (a - step) * u.x, at.y + (a - step) * u.y })) a -= step;
      while (open({ at.x + (b + step) * u.x, at.y + (b + step) * u.y })) b += step;
      if (b - a < high - low) { low = a; high = b; across = u; }
    }
    // Two cells thick, so that a line cannot slip through diagonally
    for (double t = low - 1; t <= high + 1; t += step) {
      int c = (int)std::lround(at.y + t * across.y) * w + (int)std::lround(at.x + t * across.x);
      closed[c] = closed[c + 1] = 1;
    }
    survey.closed.push_back({ place, (high - low + 1) * cell });
  }
  if (parameters.crossPillars) {
    // Lines may go over pillars, but not over those beside a closed place, as that would be
    // another way past it
    std::vector<uint8_t> solid(cave.size(), 0);
    std::vector<int> stack;
    auto add = [&](int i) { if (cave[i] && !withPillars[i] && !solid[i]) { solid[i] = 1; stack.push_back(i); } };
    for (size_t i = 0; i < closed.size(); i++) if (closed[i]) add((int)i);
    while (!stack.empty()) {
      int c = stack.back();
      stack.pop_back();
      for (int d : d8) add(c + d);
    }
    for (size_t i = 0; i < cave.size(); i++) withPillars[i] = cave[i] && !solid[i];
  }
  closed[start] = 0;
}

// Takes away the center lines that go through closed places. A way around a pillar goes away as a whole. If there is
// no other way to what is behind the place, the line ends there.
void Finder::cutClosedPaths() {
  std::vector<int> cut;
  for (size_t i = 0; i < line.size(); i++) if (line[i] && closed[i]) cut.push_back((int)i);
  if (cut.empty()) return;
  for (int i : cut) line[i] = anchor[i] = 0;
  std::vector<uint8_t> reached(line.size(), 0);
  std::vector<int> stack { start };
  reached[start] = 1;
  while (!stack.empty()) {
    int c = stack.back();
    stack.pop_back();
    for (int d : d8) if (line[c + d] && !reached[c + d]) { reached[c + d] = 1; stack.push_back(c + d); }
  }
  std::map<int, bool> seen;
  for (int first : cut) {
    if (seen.count(first)) continue;
    seen[first] = true;
    std::vector<int> group { first }, ends;
    bool behind = false;                           // something is behind this place only
    for (size_t k = 0; k < group.size(); k++) for (int d : d8) {
      int j = group[k] + d;
      if (line[j]) {
        if (!reached[j]) behind = true;
        else if (std::find(ends.begin(), ends.end(), j) == ends.end()) ends.push_back(j);
      } else if (!seen.count(j) && std::binary_search(cut.begin(), cut.end(), j)) {
        seen[j] = true;
        group.push_back(j);
      }
    }
    if (behind || ends.size() == 1) for (int j : ends) anchor[j] = 1;
  }
  for (size_t i = 0; i < line.size(); i++) if (!reached[i]) line[i] = 0;
  peel();
}

// Tells if a pocket beside a passage is only a part of the width of a room, and not a passage of its own (Chabert & Watson).
//   away: how far each cell is beyond the passages found so far, in cells; if the pocket is a room, it is marked here
//     so that it is not tried again
//   tip: index of the cell at the far end of the pocket
//   Returns true if the pocket is a part of a room.
bool Finder::isRoom(std::vector<float>& away, int tip) const {
  // A passage has to be deeper than it is wide, measured halfway to its end.
  if (parameters.roomRule <= 0) return false;
  float depth = away[tip], half = depth / 2;
  std::map<int, bool> seen { {tip, true} };
  std::vector<int> pocket { tip };
  size_t width = 0;                             // cells in a one cell thick strip across it
  for (size_t k = 0; k < pocket.size(); k++) {
    if (away[pocket[k]] <= half + 1) width++;
    for (int d : d8) {
      int j = pocket[k] + d;
      if (cave[j] && away[j] > half && !seen.count(j)) { seen[j] = true; pocket.push_back(j); }
    }
  }
  if (depth >= parameters.roomRule / 100 * width) return false;
  for (int c : pocket) away[c] = half;
  return true;
}

// Finds the way from a cell to the nearest center line, staying in the middle of the cave.
//   from: index of the cell
//   Returns the cells of the way, from the given cell to the first cell of the center line, or nothing if there is no way.
std::vector<int> Finder::pathToLine(int from) const {
  typedef std::pair<double, int> Item;
  std::map<int, std::pair<double, int>> seen;   // cell -> cost, previous cell
  std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
  seen[from] = {0, -1};
  queue.push({0, from});
  while (!queue.empty()) {
    auto [cost, i] = queue.top();
    queue.pop();
    if (cost > seen[i].first) continue;
    if (line[i]) {
      std::vector<int> path;
      for (int c = i; c != -1; c = seen[c].second) path.push_back(c);
      std::reverse(path.begin(), path.end());
      // Join at the first touch. Running along the line first would look like a loop.
      for (size_t k = 0; k + 1 < path.size(); k++) {
        if (!besideLine(path[k])) continue;
        path.resize(k + 1);
        for (int d : d8) if (line[path[k] + d]) { path.push_back(path[k] + d); break; }
        break;
      }
      return path;
    }
    for (int d = 0; d < 8; d++) {
      int j = i + d8[d];
      if (!cave[j]) continue;
      double r = std::max(0.5f, clearance[j]);
      double c = cost + stepLength(d) / (r * r) + (closed[j] ? closedCost : 0);
      auto it = seen.find(j);
      if (it == seen.end() || c < it->second.first) { seen[j] = {c, i}; queue.push({c, j}); }
    }
  }
  return {};
}

// Straightens the end of a tunnel, so that its line goes to the middle of the end wall and not to a corner.
//   path: cells of the line, starting from the end of the tunnel; the line is changed if needed
void Finder::tidyEnd(std::vector<int>& path) const {
  // Goes back to where the line is in the middle, and continues straight to the end wall from there.
  size_t n = path.size();
  std::vector<double> along(n, 0);
  for (size_t i = 1; i < n; i++) along[i] = along[i-1] + distance(position(path[i-1]), position(path[i]));
  size_t middle = 0;
  for (size_t i = 0; i < n; i++) {
    double r = clearance[path[i]], ahead = std::max(r, 4.0), best = 0;
    for (size_t j = i; j < n && along[j] - along[i] <= ahead; j++) best = std::max(best, (double)clearance[path[j]]);
    if (best <= 1.05 * r) { middle = i; break; }
  }
  double r = clearance[path[middle]];
  if (middle == 0 || along[middle] > 2 * r + 2) return;    // a narrowing end, already in the middle
  size_t back = middle;
  while (back + 1 < n && along[back] - along[middle] < std::max(r, 4.0)) back++;
  if (back == middle) return;
  Point from = position(path[middle]), behind = position(path[back]);
  double len = distance(from, behind);
  Point direction { (from.x - behind.x) / len, (from.y - behind.y) / len };
  std::vector<int> extension;
  int last = path[middle];
  for (double t = 0.5; t <= 2 * r + 2; t += 0.5) {
    int c = (int)std::lround(from.y + t * direction.y) * w + (int)std::lround(from.x + t * direction.x);
    if (!cave[c] || besideLine(c)) break;
    if (c != last) extension.push_back(c);
    last = c;
  }
  std::reverse(extension.begin(), extension.end());
  extension.insert(extension.end(), path.begin() + middle, path.end());
  path = extension;
}

// Calculates the average width of a tunnel.
//   path: cells of the center line of the tunnel
//   skipStart, skipEnd: how much to leave out at the ends of the line, in cells
//   Returns the width in meters. If nothing would be left, it is the average of the whole line, and 0 for an empty line.
double Finder::widthAlong(const std::vector<int>& path, double skipStart, double skipEnd) const {
  std::vector<double> along(path.size(), 0);
  for (size_t i = 1; i < path.size(); i++) along[i] = along[i-1] + distance(position(path[i-1]), position(path[i]));
  double sum = 0, count = 0, sumAll = 0;
  for (size_t i = 0; i < path.size(); i++) {
    double width = 2 * clearance[path[i]] * cell;
    sumAll += width;
    if (along[i] < skipStart || along.back() - along[i] < skipEnd) continue;
    sum += width; count++;
  }
  if (count > 0) return sum / count;
  return path.empty() ? 0 : sumAll / path.size();
}

// Finds the tunnels that have an end, and adds their center lines. They are the places that reach far enough beyond the
// tunnels already known. The ends are collected in tips.
//   survey: gets the number of pockets that were left out as parts of rooms
void Finder::addBranches(Survey& survey) {
  typedef std::pair<float, int> Item;
  // How far each cell is beyond the tunnels so far, in cells, and which tunnel is nearest.
  // A tunnel reaches from its center line to its average width, or to the actual walls
  // where it is wider than that. Inside a tunnel the value is negative.
  std::vector<float> away(cave.size(), std::numeric_limits<float>::infinity());
  std::vector<uint16_t> owner(cave.size(), 0);
  std::vector<double> widths;
  std::vector<int> cells;
  for (size_t i = 0; i < line.size(); i++) if (line[i]) cells.push_back((int)i);
  {
    double sum = 0;
    for (int i : cells) sum += 2 * clearance[i] * cell;
    widths.push_back(cells.size() > 1 ? sum / cells.size() : 0);
  }
  bool first = cells.size() == 1;
  std::vector<int> interior;
  for (size_t i = 0; i < cave.size(); i++) if (cave[i]) interior.push_back((int)i);

  while (widths.size() < 60000) {
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
    for (int i : cells) {
      float reach = first ? 0 : std::max((float)(widths.back() / 2 / cell), clearance[i]);
      if (-reach >= away[i]) continue;
      away[i] = -reach;
      owner[i] = (uint16_t)(widths.size() - 1);
      queue.push({away[i], i});
    }
    while (!queue.empty()) {
      auto [distanceHere, i] = queue.top();
      queue.pop();
      if (distanceHere > away[i]) continue;
      for (int d = 0; d < 8; d++) {
        int j = i + d8[d];
        float there = distanceHere + (float)stepLength(d);
        if (cave[j] && there < away[j]) { away[j] = there; owner[j] = owner[i]; queue.push({there, j}); }
      }
    }
    int best;
    double bestMargin;
    while (true) {
      best = -1;
      bestMargin = -infinity;
      for (int i : interior) {
        double margin = away[i] * cell - (first ? 0 : threshold(widths[owner[i]]));
        if (margin > bestMargin) { bestMargin = margin; best = i; }
      }
      if (best < 0 || first || bestMargin < 0 || !isRoom(away, best)) break;
      survey.ignoredRooms++;
    }
    if (best < 0 || (first ? away[best] <= 0 : bestMargin < 0)) break;
    tips.push_back(best);
    std::vector<int> path = pathToLine(best);
    double skip = first ? 0 : clearance[path.back()];
    tidyEnd(path);
    anchor[path.front()] = 1;
    for (int i : path) line[i] = 1;
    widths.push_back(widthAlong(path, 0, skip));
    cells = path;
    if (first) widths[0] = widths[1];
    first = false;
  }
}

// Draws the center lines again so that they do not go over any pillar. Puts back the pillars that do not separate passages;
// the line goes past each of them on one side only, the one that is shorter and wider.
void Finder::goAroundPillars() {
  std::vector<uint8_t> ignored(cave.size());
  bool any = false;
  for (size_t i = 0; i < cave.size(); i++) any |= ignored[i] = cave[i] && !withPillars[i];
  if (!any) return;
  cave = withPillars;
  computeClearance();
  findLoops();

  // The lines divide the picture into areas, each with one pillar, except the outside
  std::vector<int> area(line.size(), -1);
  std::vector<bool> open;                          // the pillar in the area does not separate
  std::vector<int> stack;
  for (size_t i = 0; i < line.size(); i++) {
    if (line[i] || area[i] >= 0) continue;
    int id = (int)open.size();
    open.push_back(false);
    area[i] = id;
    stack.push_back((int)i);
    while (!stack.empty()) {
      int c = stack.back();
      stack.pop_back();
      if (ignored[c]) open[id] = true;
      int x = c % w, y = c / w;
      int beside[4] = { x + 1 < w ? c + 1 : c, x > 0 ? c - 1 : c, y + 1 < h ? c + w : c, y > 0 ? c - w : c };
      for (int j : beside) if (!line[j] && area[j] < 0) { area[j] = id; stack.push_back(j); }
    }
  }

  // The parts of the lines between two areas and two crossings, and how hard it is to go through each. The
  // measure is the same as when looking for a way in pathToLine.
  struct Part { int a, b; std::vector<int> cells; double cost; };
  std::vector<Part> parts;
  std::map<int, std::pair<int, int>> between;
  for (size_t i = 0; i < line.size(); i++) {
    if (!line[i] || anchor[i]) continue;
    int low = -1, high = -1, others = 0, neighbours = 0;
    for (int d : d8) {
      int a = area[i + d];
      neighbours += line[i + d];
      if (a < 0 || a == low || a == high) continue;
      if (low < 0) low = a;
      else if (high < 0) high = a;
      else others++;
    }
    if (high >= 0 && !others && neighbours == 2) between[(int)i] = { std::min(low, high), std::max(low, high) };
  }
  std::map<int, bool> seen;
  for (const auto& [cellNumber, sides] : between) {
    if (seen.count(cellNumber)) continue;
    Part part { sides.first, sides.second, {cellNumber}, 0 };
    seen[cellNumber] = true;
    for (size_t k = 0; k < part.cells.size(); k++) {
      int c = part.cells[k];
      double r = std::max(0.5f, clearance[c]);
      part.cost += 1 / (r * r) + (closed[c] ? closedCost : 0);
      for (int d : d8) {
        auto it = between.find(c + d);
        if (it != between.end() && it->second == sides && !seen.count(c + d)) {
          seen[c + d] = true;
          part.cells.push_back(c + d);
        }
      }
    }
    parts.push_back(part);
  }

  // Cutting a line joins the areas on its two sides. Continue until every pillar that does not
  // separate is joined to a separating one or to the outside, but never join two of those.
  std::sort(parts.begin(), parts.end(), [](const Part& p, const Part& q) { return p.cost > q.cost; });
  std::vector<int> joined(open.size());
  for (size_t a = 0; a < joined.size(); a++) joined[a] = (int)a;
  auto root = [&](int a) {
    while (joined[a] != a) a = joined[a];
    return a;
  };
  for (const Part& p : parts) {
    int a = root(p.a), b = root(p.b);
    if (a == b || (!open[a] && !open[b])) continue;
    if (open[a]) joined[a] = b;
    else joined[b] = a;
    for (int c : p.cells) line[c] = 0;
  }
  peel();                                          // the loose ends of what was cut

  for (int tip : tips) {
    // If the end was on a pillar, take the nearest place in the cave
    std::vector<int> near { tip };
    std::map<int, bool> tried { {tip, true} };
    for (size_t k = 0; !cave[tip] && k < near.size(); k++) {
      tip = near[k];
      for (int d : d8) if (!tried.count(tip + d)) { tried[tip + d] = true; near.push_back(tip + d); }
    }
    if (line[tip] || besideLine(tip)) continue;
    std::vector<int> path = pathToLine(tip);
    tidyEnd(path);
    anchor[path.front()] = 1;
    for (int i : path) line[i] = 1;
  }
}

// Makes a network of the center lines: nodes at the ends and crossings, and edges between them. The entrance is node 0.
void Finder::makeNetwork() {
  std::vector<int> cells;
  for (size_t i = 0; i < line.size(); i++) if (line[i]) cells.push_back((int)i);
  std::map<int, int> nodeOf;
  auto isNode = [&](int i) {
    int n = 0;
    for (int d : d8) n += line[i + d];
    return n != 2 || anchor[i];
  };
  std::vector<std::vector<int>> members;
  auto collect = [&](int seed) {
    int id = (int)members.size();
    members.push_back({seed});
    nodeOf[seed] = id;
    for (size_t k = 0; k < members[id].size(); k++) {
      int c = members[id][k];
      for (int d : d8) {
        int j = c + d;
        if (line[j] && !nodeOf.count(j) && isNode(j)) { nodeOf[j] = id; members[id].push_back(j); }
      }
    }
  };
  collect(start);                                 // the entrance is always node 0
  for (int i : cells) if (!nodeOf.count(i) && isNode(i)) collect(i);
  for (const std::vector<int>& m : members) {
    Point sum;
    for (int i : m) { sum.x += position(i).x; sum.y += position(i).y; }
    nodes.push_back({ sum.x / m.size(), sum.y / m.size() });
  }
  nodes[0] = position(start);
  nodeEdges.resize(nodes.size());

  std::vector<uint8_t> visited(line.size(), 0);
  for (size_t id = 0; id < members.size(); id++) {
    for (int from : members[id]) for (int d : d8) {
      int c = from + d;
      if (!line[c] || nodeOf.count(c) || visited[c]) continue;
      Edge e;
      e.a = (int)id;
      e.b = -1;
      int previous = from;
      while (true) {
        visited[c] = 1;
        e.cells.push_back(c);
        int next = -1;
        for (int k : d8) if (line[c + k] && c + k != previous) next = c + k;
        if (next < 0) break;
        previous = c;
        c = next;
        auto it = nodeOf.find(c);
        if (it != nodeOf.end()) { e.b = it->second; break; }
      }
      if (e.b < 0) continue;
      e.length = distance(nodes[e.a], position(e.cells.front())) + distance(nodes[e.b], position(e.cells.back()));
      for (size_t k = 1; k < e.cells.size(); k++) e.length += distance(position(e.cells[k-1]), position(e.cells[k]));
      e.effort = e.length * cell / std::max(widthAlong(e.cells, 0, 0), cell);
      int number = (int)edges.size();
      nodeEdges[e.a].push_back(number);
      if (e.b != e.a) nodeEdges[e.b].push_back(number);
      edges.push_back(e);
    }
  }
}

// Makes a line smooth, keeping its ends in place.
//   in: the points of the line, at least one
//   sigma: how much to smooth; the standard deviation of a Gaussian filter, in the units of the points
//   inside: tells if a point is in the cave; the line is smoothed less where it would otherwise leave the cave
//   Returns the new line, with about one unit between the points.
std::vector<Point> smooth(const std::vector<Point>& in, double sigma, const std::function<bool(const Point&)>& inside) {
  std::vector<Point> even { in.front() };
  double carry = 0;
  for (size_t i = 1; i < in.size(); i++) {
    double len = distance(in[i-1], in[i]);
    double t = 1 - carry;
    for (; t <= len; t += 1) {
      even.push_back({ in[i-1].x + (in[i].x - in[i-1].x) * t / len, in[i-1].y + (in[i].y - in[i-1].y) * t / len });
    }
    carry = len - (t - 1);
  }
  if (carry > 1e-6 || even.size() == 1) even.push_back(in.back());
  else even.back() = in.back();
  int n = (int)even.size();
  std::vector<double> sigmas(n, sigma);
  std::vector<Point> out(n);
  auto smoothAt = [&](int i) {
    double sum = 0;
    double sigma = sigmas[i];
    int reach = std::min((int)std::ceil(3 * sigma), n - 1);
    out[i] = {};
    for (int k = -reach; k <= reach; k++) {
      int j = i + k;
      Point p;
      if (j < 0) p = { 2 * even[0].x - even[-j].x, 2 * even[0].y - even[-j].y };
      else if (j >= n) p = { 2 * even[n-1].x - even[2*(n-1)-j].x, 2 * even[n-1].y - even[2*(n-1)-j].y };
      else p = even[j];
      double weight = std::exp(-0.5 * k * k / (sigma * sigma));
      out[i].x += weight * p.x; out[i].y += weight * p.y; sum += weight;
    }
    out[i].x /= sum; out[i].y /= sum;
  };
  for (int i = 0; i < n; i++) smoothAt(i);
  for (int round = 0; round < 8; round++) {
    std::vector<double> less = sigmas;
    for (int i = 1; i + 1 < n; i++) if (!inside(out[i]) && inside(even[i])) less[i] = std::max(sigmas[i] / 2, 0.3);
    if (less == sigmas) break;
    // Change the amount of smoothing gradually along the line
    for (int i = 1; i < n; i++) less[i] = std::min(less[i], less[i-1] + 0.3);
    for (int i = n - 2; i >= 0; i--) less[i] = std::min(less[i], less[i+1] + 0.3);
    for (int i = 0; i < n; i++) if (less[i] != sigmas[i]) { sigmas[i] = less[i]; smoothAt(i); }
  }
  return out;
}

// Divides the network into passages: first the main one from the entrance, then the others that have an end, and last the loops.
//   survey: gets the passages with their lines, lengths and widths, the total length, and the number of loops that
//     were too small to count
void Finder::splitIntoPassages(Survey& survey) {
  std::vector<int> ownerOf(nodes.size(), 0);       // tunnel that first passed each node
  std::vector<std::vector<Point>> lines;           // smoothed lines in cell coordinates
  std::vector<bool> walked(nodes.size(), false);
  walked[0] = true;
  ownerOf[0] = 1;

  // Best ways over unused edges from the given nodes, short and wide. Gives their lengths.
  auto explore = [&](const std::vector<int>& from, std::vector<double>& reach, std::vector<Step>& via) {
    reach.assign(nodes.size(), infinity);
    std::vector<double> effort(nodes.size(), infinity);
    via.assign(nodes.size(), {-1, true});
    std::priority_queue<std::pair<double, int>, std::vector<std::pair<double, int>>, std::greater<>> queue;
    for (int n : from) { reach[n] = effort[n] = 0; queue.push({0, n}); }
    while (!queue.empty()) {
      auto [r, n] = queue.top();
      queue.pop();
      if (r > effort[n]) continue;
      for (int k : nodeEdges[n]) {
        const Edge& e = edges[k];
        if (e.used) continue;
        int other = e.a == n ? e.b : e.a;
        if (r + e.effort < effort[other]) {
          effort[other] = r + e.effort;
          reach[other] = reach[n] + e.length;
          via[other] = {k, e.a == n};
          queue.push({effort[other], other});
        }
      }
    }
  };
  auto trace = [&](int node, const std::vector<Step>& via) {
    std::vector<Step> route;
    while (via[node].edge >= 0) {
      route.push_back(via[node]);
      node = via[node].forward ? edges[via[node].edge].a : edges[via[node].edge].b;
    }
    std::reverse(route.begin(), route.end());
    return route;
  };
  auto cellsOf = [&](const std::vector<Step>& route) {
    std::vector<int> cells;
    for (const Step& s : route) {
      const std::vector<int>& c = edges[s.edge].cells;
      if (s.forward) cells.insert(cells.end(), c.begin(), c.end());
      else cells.insert(cells.end(), c.rbegin(), c.rend());
    }
    return cells;
  };
  auto nearest = [&](int tunnel, const Point& p) {
    if (tunnel < 1 || tunnel > (int)lines.size()) return p;
    Point best = p;
    double bestDistance = infinity;
    for (const Point& q : lines[tunnel - 1]) if (distance(p, q) < bestDistance) { bestDistance = distance(p, q); best = q; }
    return best;
  };
  auto addPassage = [&](const std::vector<Step>& route, bool loop) {
    Passage t;
    t.number = (int)survey.passages.size() + 1;
    const Step& s0 = route.front();
    const Step& s1 = route.back();
    int from = s0.forward ? edges[s0.edge].a : edges[s0.edge].b;
    int to = s1.forward ? edges[s1.edge].b : edges[s1.edge].a;
    t.parent = t.number == 1 ? 0 : ownerOf[from];
    t.joins = loop ? ownerOf[to] : 0;
    std::vector<int> cells = cellsOf(route);
    int nodeCell = (int)std::lround(nodes[from].y) * w + (int)std::lround(nodes[from].x);
    int endCell = (int)std::lround(nodes[to].y) * w + (int)std::lround(nodes[to].x);
    t.width = widthAlong(cells, t.parent ? clearance[nodeCell] : 0, loop ? clearance[endCell] : 0);
    std::vector<Point> points { nearest(t.parent, nodes[from]) };
    for (int c : cells) points.push_back(position(c));
    points.push_back(loop ? nearest(t.joins, nodes[to]) : nodes[to]);
    points = smooth(points, std::max(0.25 * t.width / cell, 2.0), [&](const Point& p) {
      return cave[(size_t)std::lround(p.y) * w + std::lround(p.x)] != 0;
    });
    t.length = lengthOf(points) * cell;
    lines.push_back(points);
    for (const Point& p : points) t.line.push_back(outline.toSvg(toPixel(p)));
    for (const Step& s : route) {
      edges[s.edge].used = true;
      for (int n : {edges[s.edge].a, edges[s.edge].b}) if (!walked[n]) { walked[n] = true; ownerOf[n] = t.number; }
    }
    survey.total += t.length;
    survey.passages.push_back(t);
  };
  auto walkedNodes = [&]() {
    std::vector<int> result;
    for (size_t i = 0; i < nodes.size(); i++) if (walked[i]) result.push_back((int)i);
    return result;
  };

  std::vector<double> reach;
  std::vector<Step> via;

  auto direction = [&](const Point& from, const Point& to) {
    double d = distance(from, to);
    return d > 0 ? Point { (to.x - from.x) / d, (to.y - from.y) / d } : Point {};
  };
  // The point that is the given distance along a route, or its end
  auto pointAlong = [&](const Point& from, const std::vector<int>& cells, double far) {
    Point at = from;
    double sum = 0;
    for (int c : cells) {
      sum += distance(at, position(c));
      at = position(c);
      if (sum >= far) break;
    }
    return at;
  };

  // Tunnels with an end, starting from the one that leads farthest. At a branching point
  // the passage goes on to the branch that is long, wide and straight ahead.
  while (true) {
    explore(walkedNodes(), reach, via);
    std::vector<int> farthest(nodes.size(), -1);           // farthest end behind each node
    std::vector<std::vector<int>> next(nodes.size());      // nodes that lead to some end
    int best = -1;
    for (size_t i = 1; i < nodes.size(); i++) {
      if (walked[i] || nodeEdges[i].size() != 1 || reach[i] == infinity) continue;
      const Edge& e = edges[nodeEdges[i][0]];
      if (e.a == e.b) continue;
      if (best < 0 || reach[i] > reach[best]) best = (int)i;
      for (int n = (int)i; ; ) {
        bool seen = farthest[n] >= 0;
        if (!seen || reach[i] > reach[farthest[n]]) farthest[n] = (int)i;
        if (via[n].edge < 0) break;
        int previous = via[n].forward ? edges[via[n].edge].a : edges[via[n].edge].b;
        if (!seen) next[previous].push_back(n);
        n = previous;
      }
    }
    if (best < 0) break;
    std::vector<Step> route = trace(best, via);
    int root = route.front().forward ? edges[route.front().edge].a : edges[route.front().edge].b;
    int node = root == 0 && !survey.passages.size() ? root
      : (route.front().forward ? edges[route.front().edge].b : edges[route.front().edge].a);
    while (!next[node].empty()) {
      int chosen = next[node][0];
      double bestScore = -1;
      double around = 2 * clearance[(int)std::lround(nodes[node].y) * w + (int)std::lround(nodes[node].x)] + 2;
      Point ahead {};
      if (node != root) {
        std::vector<int> behind = cellsOf(trace(node, via));
        std::reverse(behind.begin(), behind.end());
        ahead = direction(pointAlong(nodes[node], behind, around), nodes[node]);
      }
      for (int n : next[node]) {
        std::vector<Step> toEnd = trace(farthest[n], via);
        toEnd.erase(toEnd.begin(), toEnd.begin() + trace(node, via).size());
        std::vector<int> cells = cellsOf(toEnd);
        Point turn = direction(nodes[node], pointAlong(nodes[node], cells, around));
        double straight = (1 + ahead.x * turn.x + ahead.y * turn.y) / 2;       // 1 ahead, 0 back
        double score = (reach[farthest[n]] - reach[node]) * widthAlong(cells, around / 2, 0) * straight;
        if (score > bestScore) { bestScore = score; chosen = n; }
      }
      node = chosen;
    }
    addPassage(trace(node, via), false);
  }

  // What is left are loops: ways that leave a known tunnel and come back to one
  while (true) {
    int best = -1;
    bool bestCloses = false;
    for (size_t k = 0; k < edges.size(); k++) {
      const Edge& e = edges[k];
      if (e.used || (!walked[e.a] && !walked[e.b])) continue;
      bool closes = walked[e.a] && walked[e.b];
      if (best < 0 || closes > bestCloses || (closes == bestCloses && e.length > edges[best].length)) {
        best = (int)k; bestCloses = closes;
      }
    }
    if (best < 0) break;
    std::vector<Step> route { {best, walked[edges[best].a]} };
    int from = route[0].forward ? edges[best].a : edges[best].b;
    int to = route[0].forward ? edges[best].b : edges[best].a;
    double length = edges[best].length;
    bool loop = bestCloses;
    if (!loop) {
      edges[best].used = true;
      explore({to}, reach, via);
      edges[best].used = false;
      int end = -1;
      for (int n : walkedNodes()) if (reach[n] < infinity && (end < 0 || reach[n] < reach[end])) end = n;
      if (end >= 0) {
        for (const Step& s : trace(end, via)) route.push_back(s);
        length += reach[end];
        loop = true;
      } else {                 // a side tunnel that ends in a loop; count it if the whole is long enough
        double beyond = 0;
        for (size_t k = 0; k < edges.size(); k++) {
          if (!edges[k].used && (int)k != best && reach[edges[k].a] < infinity) beyond += edges[k].length;
        }
        length += beyond / 2;
      }
    }
    double width = survey.passages.empty() ? 0 : survey.passages[ownerOf[from] - 1].width;
    double beyond = length * cell - (loop ? width : width / 2);
    // Without the pillar rule, a way around a pillar has to be long enough to count
    if (parameters.pillarRule <= 0 && !survey.passages.empty() && beyond < threshold(width)) {
      for (const Step& s : route) edges[s.edge].used = true;
      survey.ignoredLoops++;
      continue;
    }
    addPassage(route, loop);
  }
}

// Divides every passage into segments at the points where other passages leave it or join it.
//   survey: the passages, which get their segments
void Finder::splitIntoSegments(Survey& survey) const {
  double unit = parameters.step / outline.multiplier;       // meters per SVG unit
  for (Passage& p : survey.passages) {
    std::vector<double> along(p.line.size(), 0);            // meters from the start
    for (size_t i = 1; i < p.line.size(); i++) along[i] = along[i-1] + distance(p.line[i-1], p.line[i]) * unit;
    std::vector<size_t> cuts;
    auto cutAt = [&](const Point& at) {
      size_t best = 0;
      for (size_t i = 1; i < p.line.size(); i++) if (distance(p.line[i], at) < distance(p.line[best], at)) best = i;
      cuts.push_back(best);
    };
    for (const Passage& other : survey.passages) {
      if (other.number == p.number) continue;
      if (other.parent == p.number) cutAt(other.line.front());
      if (other.joins == p.number) cutAt(other.line.back());
    }
    std::sort(cuts.begin(), cuts.end());
    const double same = 0.5;     // meters; branching points closer than this are one
    size_t first = 0;
    for (size_t cut : cuts) {
      if (along[cut] - along[first] < same || along.back() - along[cut] < same) continue;
      p.segments.push_back({ first, cut, along[cut] - along[first] });
      first = cut;
    }
    p.segments.push_back({ first, p.line.size() - 1, along.back() - along[first] });
  }
}

// Tells if a straight line between two points stays in the cave. The ends themselves may be at a wall.
//   from, to: the points, in SVG coordinates
//   Returns true if it does.
bool Finder::canSee(const Point& from, const Point& to) const {
  Point a = toCell(outline.toPixel(from)), b = toCell(outline.toPixel(to));
  double length = distance(a, b);
  // The ends may be at a wall
  for (double t = 1.5; t < length - 1.5; t += 0.5) {
    int x = (int)std::lround(a.x + (b.x - a.x) * t / length);
    int y = (int)std::lround(a.y + (b.y - a.y) * t / length);
    if (!cave[(size_t)y * w + x]) return false;
  }
  return true;
}

// Tells how close to the walls and pillars a straight line between the ends of a segment gets.
//   line: the line of the passage, in SVG coordinates
//   s: the segment, a part of that line
//   Returns the smallest distance as percent of the tunnel width at that place, at most 50. Negative if the straight line does
//   not fit, because it touches rock or goes past a pillar on the other side than the segment.
double Finder::straightShare(const std::vector<Point>& line, const Segment& s) const {
  if (!canSee(line[s.first], line[s.last])) return -1;
  std::vector<Point> area;                       // the area between the two, in cells
  for (size_t i = s.first; i <= s.last; i++) area.push_back(toCell(outline.toPixel(line[i])));
  const Point a = area.front(), b = area.back();
  double length = distance(a, b);
  double least = 50;                             // the middle line is half the width from the walls
  // The ends may be at a wall, elsewhere there has to be a cell between the line and the rock
  for (double t = 3; t < length - 3; t += 0.5) {
    int x = (int)std::lround(a.x + (b.x - a.x) * t / length);
    int y = (int)std::lround(a.y + (b.y - a.y) * t / length);
    size_t c = (size_t)y * w + x;
    for (int d : d8) if (!cave[c + d]) return -1;
    // The tunnel width here is the one at the nearest point of the middle line
    const Point at { (double)x, (double)y };
    const Point* middle = &area.front();
    for (const Point& p : area) if (distance(p, at) < distance(*middle, at)) middle = &p;
    double width = 2 * clearance[(size_t)std::lround(middle->y) * w + (size_t)std::lround(middle->x)];
    if (width > 0) least = std::min(least, 100 * clearance[c] / width);
  }
  double top = a.y, bottom = a.y;
  for (const Point& p : area) { top = std::min(top, p.y); bottom = std::max(bottom, p.y); }
  for (int y = (int)std::ceil(top); y <= (int)std::floor(bottom); y++) {
    std::vector<double> borders;
    for (size_t i = 0; i < area.size(); i++) {
      const Point& p = area[i];
      const Point& q = area[(i + 1) % area.size()];
      if ((p.y <= y) != (q.y <= y)) borders.push_back(p.x + (q.x - p.x) * (y - p.y) / (q.y - p.y));
    }
    std::sort(borders.begin(), borders.end());
    for (size_t i = 0; i + 1 < borders.size(); i += 2) {
      for (int x = (int)std::ceil(borders[i]); x <= (int)std::floor(borders[i + 1]); x++) {
        Point c { (double)x, (double)y };
        if (!cave[(size_t)y * w + x] && distance(c, a) > 3 && distance(c, b) > 3) return -1;
      }
    }
  }
  return least;
}

// Replaces segments by straight lines where --straight-where-possible allows it. The ends of the segments stay in place.
//   survey: the passages; their lines, segments and lengths, and the total length, are updated
void Finder::straighten(Survey& survey) const {
  double unit = parameters.step / outline.multiplier;       // meters per SVG unit
  survey.total = 0;
  for (Passage& p : survey.passages) {
    std::vector<Point> line { p.line.front() };
    p.length = 0;
    for (Segment& s : p.segments) {
      size_t firstPoint = line.size() - 1;
      const Point a = p.line[s.first], b = p.line[s.last];
      s.straightShare = straightShare(p.line, s);
      s.straight = s.straightShare >= parameters.straightClearance;
      if (s.straight) {
        s.length = distance(a, b) * unit;
        int points = std::max(1, (int)(s.length / cell));   // a point in every cell
        for (int k = 1; k <= points; k++) {
          double share = (double)k / points;
          line.push_back({ a.x + (b.x - a.x) * share, a.y + (b.y - a.y) * share });
        }
      } else {
        line.insert(line.end(), p.line.begin() + s.first + 1, p.line.begin() + s.last + 1);
      }
      s.first = firstPoint;
      s.last = line.size() - 1;
      p.length += s.length;
    }
    p.line = line;
    survey.total += p.length;
  }
}

// Station mode: replaces the lines of the passages by straight legs between stations, as in a survey.
//   survey: the passages, which get their stations; their lines, segments and lengths, and the total length, are updated
void Finder::placeStations(Survey& survey) const {
  // There is a station at both ends of every segment, and at the given distances along the middle line between
  // them. A leg that hits a wall is divided by a new station halfway.
  double unit = parameters.step / outline.multiplier;       // meters per SVG unit
  survey.total = 0;
  for (Passage& p : survey.passages) {
    std::vector<double> along(p.line.size(), 0);            // meters from the start
    for (size_t i = 1; i < p.line.size(); i++) along[i] = along[i-1] + distance(p.line[i-1], p.line[i]) * unit;
    auto pointAt = [&](double meters) {
      size_t i = std::lower_bound(along.begin(), along.end(), meters) - along.begin();
      return std::min(i, p.line.size() - 1);
    };
    std::vector<Point> legs { p.line.front() };             // the new line, with a point in every cell
    p.stations = legs;
    p.length = 0;
    std::function<double(size_t, size_t)> addLeg = [&](size_t from, size_t to) -> double {
      const Point& a = p.line[from];
      const Point& b = p.line[to];
      if (!canSee(a, b)) {
        size_t half = pointAt((along[from] + along[to]) / 2);
        if (half > from && half < to) {
          double first = addLeg(from, half);
          return first + addLeg(half, to);
        }
      }
      double length = distance(a, b) * unit;
      int points = std::max(1, (int)(length / cell));
      for (int k = 1; k <= points; k++) {
        double share = (double)k / points;
        legs.push_back({ a.x + (b.x - a.x) * share, a.y + (b.y - a.y) * share });
      }
      p.stations.push_back(b);
      return length;
    };
    for (Segment& s : p.segments) {
      size_t firstPoint = legs.size() - 1;
      size_t from = s.first;
      s.length = 0;
      while (from < s.last) {
        // The last leg of a segment is what is left
        size_t to = along[s.last] - along[from] <= parameters.stationDistance
          ? s.last : std::clamp(pointAt(along[from] + parameters.stationDistance), from + 1, s.last);
        s.length += addLeg(from, to);
        from = to;
      }
      s.first = firstPoint;
      s.last = legs.size() - 1;
      p.length += s.length;
    }
    p.line = legs;
    survey.total += p.length;
  }
}

// Does the whole measuring, one step after another.
//   entranceSvg: the entrance, in SVG coordinates
//   direction: direction of the cave from the entrance, a vector of length 1
//   Returns the results. Throws UserError if the cave cannot be measured.
Survey Finder::run(const Point& entranceSvg, const Point& direction) {
  Survey survey;
  makeGrid();
  placeEntrance(entranceSvg, direction, survey);
  computeClearance();
  removeNarrowParts(survey);
  applyPillarRule(survey);
  closePlaces(survey);
  addBranches(survey);
  if (!parameters.crossPillars || !parameters.noPath.empty()) goAroundPillars();
  peel();
  cutClosedPaths();
  makeNetwork();
  splitIntoPassages(survey);
  if (survey.passages.empty()) throw UserError("found no tunnel at the entrance");
  splitIntoSegments(survey);
  if (parameters.straightClearance >= 0) straighten(survey);
  if (parameters.stationDistance > 0) placeStations(survey);
  return survey;
}

} // namespace

// Finds the passages of a cave and measures them.
//   outline: the cave as a pixel matrix
//   entranceSvg: the entrance, in SVG coordinates
//   direction: direction of the cave from the entrance, a vector of length 1
//   parameters: the settings
//   Returns the passages, their lengths, and what was left out. Throws UserError if the cave cannot be measured.
Survey findPassages(const Outline& outline, const Point& entranceSvg, const Point& direction,
                   const Parameters& parameters) {
  return Finder(outline, parameters).run(entranceSvg, direction);
}
