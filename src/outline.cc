// cave-lengther -- reads a cave-outliner SVG and recovers which pixels are cave
//
// cave-outliner --borderline connects the centers of "border" pixels: pixels that
// have cave material and at least one neighbour without. All other pixels fall in
// areas separated by those lines, and each such area is entirely cave or entirely
// rock. So we redraw the lines on a pixel matrix, find the areas, and classify them.
// Border pixels themselves are always cave. That also keeps squeezes that are only
// one or two pixels wide open, though the lines there touch or cross each other.

#include "outline.hh"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <set>

namespace {

struct Segment { int x1, y1, x2, y2; };

// Reads the value of an attribute of an SVG element.
//   element: the text of the element, such as <line x1="1" ...
//   name: name of the attribute
//   Returns the value as text, or an empty string if the element does not have the attribute.
std::string attribute(const std::string& element, const std::string& name) {
  std::string key = " " + name + "=\"";
  size_t at = element.find(key);
  if (at == std::string::npos) return "";
  at += key.size();
  size_t end = element.find('"', at);
  return end == std::string::npos ? "" : element.substr(at, end - at);
}

// Finds all numbers in a text, such as the list of coordinates of a polyline.
//   text: the numbers, with any other characters between them
//   Returns the numbers in the order they are in the text.
std::vector<double> numbers(const std::string& text) {
  std::vector<double> result;
  const char* p = text.c_str();
  while (*p) {
    char* end;
    double value = strtod(p, &end);
    if (end == p) p++;
    else { result.push_back(value); p = end; }
  }
  return result;
}

// Finds the wall lines of an outline. Lines that are not walls, such as cross section markers, are left out.
//   svg: text of the outline SVG
//   multiplier: SVG units per outline pixel
//   Returns the straight pieces of the wall lines, in outline pixels without the padding.
std::vector<Segment> readSegments(const std::string& svg, int multiplier) {
  std::vector<Segment> segments;
  auto scaled = [multiplier](double v) { return (int)std::lround(v / multiplier); };
  for (size_t at = svg.find('<'); at != std::string::npos; at = svg.find('<', at + 1)) {
    bool line = svg.compare(at, 6, "<line ") == 0;
    bool polyline = svg.compare(at, 10, "<polyline ") == 0;
    if (!line && !polyline) continue;
    size_t end = svg.find('>', at);
    if (end == std::string::npos) break;
    std::string element = svg.substr(at, end - at);
    // Dashed lines are cross section markers; other colors are not cave walls.
    if (element.find("stroke-dasharray") != std::string::npos) continue;
    std::string stroke = attribute(element, "stroke");
    if (!stroke.empty() && stroke != "black" && stroke != "#000000" && stroke != "#000") continue;
    std::vector<double> c;
    if (line) {
      for (const char* name : {"x1", "y1", "x2", "y2"}) {
        std::vector<double> v = numbers(attribute(element, name));
        c.push_back(v.empty() ? 0.0 : v[0]);
      }
    } else {
      c = numbers(attribute(element, "points"));
    }
    for (size_t i = 0; i + 3 < c.size(); i += 2) {
      segments.push_back({scaled(c[i]), scaled(c[i+1]), scaled(c[i+2]), scaled(c[i+3])});
    }
  }
  return segments;
}

} // namespace

// Finds the first place that is set in a mask, when looking from a point in a given direction.
//   outline: gives the size of the pixel matrix
//   mask: one element per pixel; the places to look for are those that are not 0
//   from: where to look from, in pixel coordinates; may be outside the matrix
//   direction: where to look, a vector of length 1
//   found: set to the place that was found, in pixel coordinates; not changed if there is none
//   Returns true if a place was found.
bool lookForCave(const Outline& outline, const std::vector<uint8_t>& mask, const Point& from,
                 const Point& direction, Point& found) {
  auto inside = [&](const Point& p) {
    int x = (int)std::lround(p.x), y = (int)std::lround(p.y);
    return x >= 0 && y >= 0 && x < outline.width && y < outline.height && mask[(size_t)y * outline.width + x];
  };
  double reach = outline.width + outline.height + std::hypot(from.x, from.y);
  for (double t = 0; t < reach; t += 0.1) {
    Point p { from.x + t * direction.x, from.y + t * direction.y };
    if (inside(p)) { found = p; return true; }
  }
  return false;
}

// Finds out which pixels of an outline SVG are cave and which are rock.
//   svgText: text of an SVG that cave-outliner has made with --borderline
//   entranceSvg: the entrance, in SVG coordinates
//   direction: direction of the cave from the entrance, a vector of length 1
//   parameters: the settings; the step, the multiplier and the smallest pillar are used here
//   Returns the pixel matrix of the cave. Throws UserError if the SVG is not a usable outline.
Outline readOutline(const std::string& svgText, const Point& entranceSvg, const Point& direction,
                    const Parameters& parameters) {
  std::vector<Segment> segments = readSegments(svgText, parameters.multiplier);
  if (segments.empty()) {
    throw UserError("the SVG has no wall lines; make it with cave-outliner --borderline");
  }
  Outline o;
  o.multiplier = parameters.multiplier;
  int maxX = 0, maxY = 0;
  for (const Segment& s : segments) {
    if (std::min({s.x1, s.y1, s.x2, s.y2}) < 0) throw UserError("the SVG has negative coordinates");
    maxX = std::max({maxX, s.x1, s.x2});
    maxY = std::max({maxY, s.y1, s.y2});
  }
  if ((double)maxX * maxY > 1e9) throw UserError("the SVG is too large");
  o.width = maxX + 1 + 2 * Outline::padding;
  o.height = maxY + 1 + 2 * Outline::padding;
  size_t n = (size_t)o.width * o.height;

  // Areas: -1 not visited, -2 border pixel, otherwise the number of the area
  std::vector<int> area(n, -1);
  for (const Segment& s : segments) {
    int dx = std::abs(s.x2 - s.x1), dy = std::abs(s.y2 - s.y1), k = std::max({dx, dy, 1});
    for (int i = 0; i <= k; i++) {
      int x = (int)std::lround(s.x1 + (s.x2 - s.x1) * (double)i / k) + Outline::padding;
      int y = (int)std::lround(s.y1 + (s.y2 - s.y1) * (double)i / k) + Outline::padding;
      area[(size_t)y * o.width + x] = -2;
    }
  }
  std::vector<size_t> sizes;
  std::vector<size_t> stack;
  const long offsets4[4] = {1, -1, o.width, -(long)o.width};
  auto neighbour4 = [&](size_t i, int d, size_t& j) {
    int x = i % o.width, y = i / o.width;
    if ((d == 0 && x == o.width-1) || (d == 1 && x == 0) ||
        (d == 2 && y == o.height-1) || (d == 3 && y == 0)) return false;
    j = i + offsets4[d];
    return true;
  };
  for (size_t i = 0; i < n; i++) {     // pixel 0 is padding, so area 0 is the outside
    if (area[i] != -1) continue;
    int id = (int)sizes.size();
    sizes.push_back(0);
    area[i] = id;
    stack.push_back(i);
    while (!stack.empty()) {
      size_t c = stack.back(); stack.pop_back();
      sizes[id]++;
      for (int d = 0; d < 4; d++) {
        size_t j;
        if (neighbour4(c, d, j) && area[j] == -1) { area[j] = id; stack.push_back(j); }
      }
    }
  }

  // For every border pixel, the set of areas around it (8 neighbours)
  std::set<std::vector<int>> contacts;
  std::vector<size_t> outsideContact(sizes.size(), 0);
  std::vector<size_t> contactCount(sizes.size(), 0);
  for (int y = 1; y + 1 < o.height; y++) {
    for (int x = 1; x + 1 < o.width; x++) {
      if (area[(size_t)y * o.width + x] != -2) continue;
      std::vector<int> around;
      for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
        int a = area[(size_t)(y + dy) * o.width + x + dx];
        if (a >= 0) around.push_back(a);
      }
      std::sort(around.begin(), around.end());
      around.erase(std::unique(around.begin(), around.end()), around.end());
      bool outside = !around.empty() && around[0] == 0;
      for (int a : around) { contactCount[a]++; if (outside) outsideContact[a]++; }
      if (around.size() > 1) contacts.insert(around);
    }
  }

  // Classification. The outside is rock. An area sharing walls with the outside is
  // cave, one sharing walls with cave is rock (a pillar), and so on. Areas with the
  // most evidence are settled first; the area at the entrance is cave by definition.
  enum { unknown = 0, isCave = 1, isRock = 2 };
  std::vector<int> kind(sizes.size(), unknown);
  kind[0] = isRock;
  {
    std::vector<uint8_t> indoors(n);
    for (size_t i = 0; i < n; i++) indoors[i] = area[i] > 0;
    Point p;
    if (lookForCave(o, indoors, o.toPixel(entranceSvg), direction, p)) {
      int a = area[(size_t)std::lround(p.y) * o.width + std::lround(p.x)];
      if (a > 0 && outsideContact[a] > 0) kind[a] = isCave;
    }
  }
  while (true) {
    std::vector<double> evidence(sizes.size(), 0);   // positive: cave, negative: rock
    for (const std::vector<int>& c : contacts) {
      bool rock = false, cave = false;
      for (int a : c) { rock |= kind[a] == isRock; cave |= kind[a] == isCave; }
      for (int a : c) {
        if (kind[a] != unknown) continue;
        if (rock) { if (evidence[a] == 0) evidence[a] = 1; }
        else if (cave) evidence[a] = -1;    // this wall needs rock on one side, and it is us
      }
    }
    int best = -1;
    double bestScore = -1;
    for (size_t a = 1; a < sizes.size(); a++) {
      if (kind[a] != unknown || evidence[a] == 0) continue;
      double score = evidence[a] < 0 ? 1e18 : (double)outsideContact[a] + 1e-6 * contactCount[a];
      if (score > bestScore) { bestScore = score; best = (int)a; }
    }
    if (best < 0) break;
    kind[best] = evidence[best] < 0 ? isRock : isCave;
  }

  o.cave.assign(n, 0);
  for (size_t i = 0; i < n; i++) o.cave[i] = area[i] == -2 || kind[area[i]] == isCave;

  // Rock areas that meet at the corners of their pixels are one piece of rock, as they are for
  // cave-outliner. Otherwise the tip of a pillar could look like another, tiny pillar. They are
  // joined by making one of the two wall pixels between them rock.
  std::vector<int> piece(sizes.size());               // areas joined together have the same root
  for (size_t a = 0; a < piece.size(); a++) piece[a] = (int)a;
  auto root = [&](int a) {
    while (piece[a] != a) a = piece[a];
    return a;
  };
  for (size_t y = 0; y + 1 < (size_t)o.height; y++) {
    for (size_t x = 0; x + 1 < (size_t)o.width; x++) {
      size_t i = y * o.width + x;
      for (size_t left : {i, i + o.width}) {          // the diagonals down and up from the left
        size_t right = left == i ? i + o.width + 1 : i + 1;
        size_t wall = left == i ? i + 1 : i;
        if (o.cave[left] || o.cave[right] || area[left] < 0 || area[right] < 0) continue;
        int a = root(area[left]), b = root(area[right]);
        if (a == b) continue;
        piece[std::max(a, b)] = std::min(a, b);       // the outside, 0, stays as a root
        sizes[std::min(a, b)] += sizes[std::max(a, b)];
        o.cave[wall] = 0;
      }
    }
  }

  // Optionally leave out small pillars
  double pixelArea = parameters.step * parameters.step;
  for (size_t i = 0; i < n; i++) {
    if (o.cave[i] || area[i] < 0) continue;
    int a = root(area[i]);
    if (a > 0 && sizes[a] * pixelArea < parameters.minPillar) o.cave[i] = 1;
  }
  return o;
}
