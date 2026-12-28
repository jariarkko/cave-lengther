// cave-lengther -- finds the tunnels of a cave and their center lines
//
// See "Algorithm" in README.md for the overall idea. In short:
//   1. Clearance: distance to the nearest wall, for every cell of a fine grid. Parts
//      that can only be reached through too narrow places are left out.
//   2. Loops: peel the cave from the walls inward until only a one cell wide line
//      is left. Peeling never cuts the cave in two and never opens a ring, so the
//      line keeps every way around every pillar, and the entrance.
//   3. Branches: repeatedly take the spot farthest from the lines so far. If it is
//      far enough to be a tunnel, add a line to it, along the middle of the cave.
//   4. Walk the resulting network from the entrance and split it into passages, and
//      those into segments at the branching points.

#include "centerline.hh"

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <queue>

namespace {

const double infinity = std::numeric_limits<double>::infinity();

struct Edge {
  int a, b;                      // nodes at the ends
  std::vector<int> cells;        // cells between the nodes, from a to b
  double length;                 // in cells
  bool used = false;
};

struct Step { int edge; bool forward; };

class Finder {
public:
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
  int start = 0;
  int d8[8];                     // neighbours in circular order, starting from the right

  std::vector<Point> nodes;
  std::vector<std::vector<int>> nodeEdges;
  std::vector<Edge> edges;

  Point position(int i) const { return { (double)(i % w), (double)(i / w) }; }
  double stepLength(int d) const { return d % 2 ? M_SQRT2 : 1.0; }
  double threshold(double width) const {      // meters
    return std::max(parameters.minTunnelLen, parameters.minNewTunnel / 100 * width);
  }
  Point toPixel(const Point& c) const { return { (c.x + 0.5) / scale - 0.5, (c.y + 0.5) / scale - 0.5 }; }
  Point toCell(const Point& p) const { return { (p.x + 0.5) * scale - 0.5, (p.y + 0.5) * scale - 0.5 }; }

  void makeGrid();
  void placeEntrance(const Point& entranceSvg, const Point& direction, Survey& survey);
  std::vector<float> distanceFrom(const std::vector<uint8_t>& mask) const;
  void computeClearance();
  void removeNarrowParts(Survey& survey);
  bool removable(int i) const;
  bool besideLine(int i) const {
    for (int d : d8) if (line[i + d]) return true;
    return false;
  }
  void peel();
  void addBranches();
  std::vector<int> pathToLine(int from) const;
  void tidyEnd(std::vector<int>& path) const;
  double widthAlong(const std::vector<int>& path, double skipStart, double skipEnd) const;
  void makeNetwork();
  void splitIntoPassages(Survey& survey);
  void splitIntoSegments(Survey& survey) const;
};

double lengthOf(const std::vector<Point>& p) {
  double sum = 0;
  for (size_t i = 1; i < p.size(); i++) sum += distance(p[i-1], p[i]);
  return sum;
}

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

// Distance from every cell to the nearest one that is set in the mask, in cells. This is
// the exact Euclidean distance transform (Felzenszwalb & Huttenlocher), rows then columns.
std::vector<float> Finder::distanceFrom(const std::vector<uint8_t>& mask) const {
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

void Finder::computeClearance() {
  std::vector<uint8_t> rock(cave.size());
  for (size_t i = 0; i < cave.size(); i++) rock[i] = !cave[i];
  clearance = distanceFrom(rock);
  for (float& c : clearance) c = std::max(0.0f, c - 0.5f);    // to the edge of the rock cell, not its middle
}

// Leaves out cracks narrower than MINTUNNELWIDTH and everything behind them: only the
// places that a disc of that width can be moved to from the entrance remain.
void Finder::removeNarrowParts(Survey& survey) {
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

// True if removing the cell from the line changes nothing about how the rest connects
bool Finder::removable(int i) const {
  int crossings = 0;
  for (int k = 0; k < 8; k += 2) {
    bool a = !line[i + d8[k]], b = !line[i + d8[k + 1]], c = !line[i + d8[(k + 2) % 8]];
    crossings += a && !(b && c);
  }
  return crossings == 1;
}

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

// Way from a cell to the nearest center line, staying in the middle of the cave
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
      double c = cost + stepLength(d) / (r * r);
      auto it = seen.find(j);
      if (it == seen.end() || c < it->second.first) { seen[j] = {c, i}; queue.push({c, j}); }
    }
  }
  return {};
}

// The farthest spot of a tunnel is usually a corner. Go back to where the line
// is in the middle, and continue straight to the end wall from there.
void Finder::tidyEnd(std::vector<int>& path) const {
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

// Average width in meters, leaving out the given distances (in cells) at the ends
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

void Finder::addBranches() {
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
    int best = -1;
    double bestMargin = -infinity;
    for (int i : interior) {
      double margin = away[i] * cell - (first ? 0 : threshold(widths[owner[i]]));
      if (margin > bestMargin) { bestMargin = margin; best = i; }
    }
    if (best < 0 || (first ? away[best] <= 0 : bestMargin < 0)) break;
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

// Turns the line cells into nodes (ends and crossings) and edges between them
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
      int number = (int)edges.size();
      nodeEdges[e.a].push_back(number);
      if (e.b != e.a) nodeEdges[e.b].push_back(number);
      edges.push_back(e);
    }
  }
}

// Even spacing, then Gaussian smoothing that keeps both ends in place
std::vector<Point> smooth(const std::vector<Point>& in, double sigma) {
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
  int reach = std::min((int)std::ceil(3 * sigma), n - 1);
  std::vector<Point> out(n);
  for (int i = 0; i < n; i++) {
    double sum = 0;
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
  }
  return out;
}

void Finder::splitIntoPassages(Survey& survey) {
  std::vector<int> ownerOf(nodes.size(), 0);       // tunnel that first passed each node
  std::vector<std::vector<Point>> lines;           // smoothed lines in cell coordinates
  std::vector<bool> walked(nodes.size(), false);
  walked[0] = true;
  ownerOf[0] = 1;

  // Shortest ways over unused edges from the given nodes
  auto explore = [&](const std::vector<int>& from, std::vector<double>& reach, std::vector<Step>& via) {
    reach.assign(nodes.size(), infinity);
    via.assign(nodes.size(), {-1, true});
    std::priority_queue<std::pair<double, int>, std::vector<std::pair<double, int>>, std::greater<>> queue;
    for (int n : from) { reach[n] = 0; queue.push({0, n}); }
    while (!queue.empty()) {
      auto [r, n] = queue.top();
      queue.pop();
      if (r > reach[n]) continue;
      for (int k : nodeEdges[n]) {
        const Edge& e = edges[k];
        if (e.used) continue;
        int other = e.a == n ? e.b : e.a;
        if (r + e.length < reach[other]) {
          reach[other] = r + e.length;
          via[other] = {k, e.a == n};
          queue.push({reach[other], other});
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
    points = smooth(points, std::max(0.25 * t.width / cell, 2.0));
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
    if (!survey.passages.empty() && beyond < threshold(width)) {
      for (const Step& s : route) edges[s.edge].used = true;
      survey.ignoredLoops++;
      continue;
    }
    addPassage(route, loop);
  }
}

// Every passage is cut where another passage leaves it or joins it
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

Survey Finder::run(const Point& entranceSvg, const Point& direction) {
  Survey survey;
  makeGrid();
  placeEntrance(entranceSvg, direction, survey);
  computeClearance();
  removeNarrowParts(survey);
  line = cave;
  anchor.assign(cave.size(), 0);
  anchor[start] = 1;
  peel();
  addBranches();
  peel();
  makeNetwork();
  splitIntoPassages(survey);
  if (survey.passages.empty()) throw UserError("found no tunnel at the entrance");
  splitIntoSegments(survey);
  return survey;
}

} // namespace

Survey findPassages(const Outline& outline, const Point& entranceSvg, const Point& direction,
                   const Parameters& parameters) {
  return Finder(outline, parameters).run(entranceSvg, direction);
}
