// cave-lengther -- draws the tunnels on top of the outline

#include "svgoutput.hh"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

struct Box { double x1, y1, x2, y2; };

// Writes one or two numbers as text.
//   pattern: printf pattern with a place for each number
//   a, b: the numbers; b is not needed if the pattern has only one place
//   Returns the text, at most 99 characters.
std::string format(const char* pattern, double a, double b = 0) {
  char buffer[100];
  snprintf(buffer, sizeof buffer, pattern, a, b);
  return buffer;
}

// Leaves out points of a line that are not needed for showing its shape.
//   in: the line
//   a, b: indexes of the first and last point of the part to simplify
//   tolerance: how far the result may be from the original line, in the units of the points
//   out: the points that are needed are added here, except the first one (a)
void simplify(const std::vector<Point>& in, size_t a, size_t b, double tolerance, std::vector<Point>& out) {
  // Douglas-Peucker algorithm
  double worst = 0;
  size_t at = a;
  double len = distance(in[a], in[b]);
  for (size_t i = a + 1; i < b; i++) {
    double d = len < 1e-9 ? distance(in[a], in[i])
      : std::fabs((in[b].x - in[a].x) * (in[a].y - in[i].y) - (in[a].x - in[i].x) * (in[b].y - in[a].y)) / len;
    if (d > worst) { worst = d; at = i; }
  }
  if (worst > tolerance) {
    simplify(in, a, at, tolerance, out);
    simplify(in, at, b, tolerance, out);
  } else {
    out.push_back(in[b]);
  }
}

// Reads the width or height of an SVG.
//   tag: the <svg ...> tag
//   name: name of the attribute, "width" or "height"
//   Returns the value, or 0 if the tag does not have the attribute.
double sizeAttribute(const std::string& tag, const std::string& name) {
  size_t at = tag.find(" " + name + "=\"");
  return at == std::string::npos ? 0 : atof(tag.c_str() + at + name.size() + 3);
}

// Changes the width or height of an SVG. Does nothing if the tag does not have the attribute.
//   tag: the <svg ...> tag, which is changed
//   name: name of the attribute, "width" or "height"
//   value: the new value, which is rounded up to a whole number
void setSizeAttribute(std::string& tag, const std::string& name, double value) {
  size_t at = tag.find(" " + name + "=\"");
  if (at == std::string::npos) return;
  at += name.size() + 3;
  tag.replace(at, tag.find('"', at) - at, format("%.0f", std::ceil(value)));
}

// Changes the thickness of the lines of the outline. Shapes that have no line around them stay so.
//   map: contents of the outline SVG, without the <svg> tags
//   thickness: the new thickness, in SVG units
//   Returns the changed contents. The corners and ends of the lines are round in it.
std::string setThickness(const std::string& map, double thickness) {
  const std::string name = " stroke-width=\"";
  std::string result = "\n<g stroke-linejoin=\"round\" stroke-linecap=\"round\">";
  size_t done = 0;
  for (size_t at = map.find(name); at != std::string::npos; at = map.find(name, done)) {
    at += name.size();
    size_t end = map.find('"', at);
    if (end == std::string::npos) break;
    result += map.substr(done, at - done);
    result += atof(map.c_str() + at) > 0 ? format("%g", thickness) : map.substr(at, end - at);
    done = end;
  }
  return result + map.substr(done) + "</g>\n";
}

// Makes an SVG text element.
//   x, y: start of the text on its baseline, in SVG coordinates
//   text: the text to show
//   size: font size in pixels
//   color: color of the letters
//   extra: more attributes for the element, starting with a space, or an empty string
//   Returns the element as SVG text.
std::string textAt(double x, double y, const std::string& text, double size, const std::string& color,
                   const std::string& extra) {
  return "<text x=\"" + format("%.1f\" y=\"%.1f", x, y) + "\" font-size=\"" + format("%.1f", size) +
    "px\" fill=\"" + color + "\"" + extra + ">" + text + "</text>\n";
}

// Turns the map clockwise by a multiple of 90 degrees.
struct Rotation {
  int degrees;               // 0, 90, 180 or 270
  double width, height;      // size of the map before turning it

  // Tells if the map ends up on its side, so that its width and height change places.
  bool sideways() const { return degrees == 90 || degrees == 270; }

  // Finds the place of a point on the turned map.
  //   p: the point on the original map, in SVG coordinates
  //   Returns the point on the turned map, in SVG coordinates.
  Point turn(const Point& p) const {
    if (degrees == 90) return { height - p.y, p.x };
    if (degrees == 180) return { width - p.x, height - p.y };
    if (degrees == 270) return { p.y, width - p.x };
    return p;
  }

  // Finds the place of a point on the original map. This is the opposite of turn().
  //   p: the point on the turned map, in SVG coordinates
  //   Returns the point on the original map, in SVG coordinates.
  Point turnBack(const Point& p) const {
    if (degrees == 90) return { p.y, height - p.x };
    if (degrees == 180) return { width - p.x, height - p.y };
    if (degrees == 270) return { width - p.y, p.x };
    return p;
  }

  // Tells how to turn the original map in the SVG.
  //   Returns the value for a transform attribute.
  std::string transform() const {
    Point corner = turn({0, 0});
    return "translate(" + format("%.10g %.10g", corner.x, corner.y) + ") rotate(" + std::to_string(degrees) + ")";
  }
};

// Counts the walls in an area, such as under a label.
//   outline: the outline, which has not been turned
//   rotation: how the map is turned
//   b: the area on the turned map, in SVG coordinates
//   Returns how many pairs of neighbouring pixels have a wall between them. It is 0 only if the area is all cave or all rock.
int wallsUnder(const Outline& outline, const Rotation& rotation, const Box& b) {
  Point p = outline.toPixel(rotation.turnBack({b.x1, b.y1})), q = outline.toPixel(rotation.turnBack({b.x2, b.y2}));
  int x1 = (int)std::floor(std::min(p.x, q.x)), x2 = (int)std::ceil(std::max(p.x, q.x));
  int y1 = (int)std::floor(std::min(p.y, q.y)), y2 = (int)std::ceil(std::max(p.y, q.y));
  int walls = 0;
  for (int y = y1; y <= y2; y++) for (int x = x1; x <= x2; x++) {
    bool cave = outline.isCave(x, y);
    walls += (x < x2 && cave != outline.isCave(x + 1, y)) + (y < y2 && cave != outline.isCave(x, y + 1));
  }
  return walls;
}

// Makes an area larger.
//   b: the area
//   margin: how much to add on each side, in SVG units
//   Returns the larger area.
Box grow(const Box& b, double margin) {
  return { b.x1 - margin, b.y1 - margin, b.x2 + margin, b.y2 + margin };
}

// Tells if two areas have a common part.
//   a, b: the areas
//   Returns true if they do; touching at the edge is not enough.
bool overlap(const Box& a, const Box& b) {
  return a.x1 < b.x2 && a.x2 > b.x1 && a.y1 < b.y2 && a.y2 > b.y1;
}

// Tells if a straight line goes through an area.
//   b: the area
//   p, q: ends of the line
//   Returns true if some part of the line is inside the area.
bool goesThrough(const Box& b, const Point& p, const Point& q) {
  double from = 0, to = 1;         // the part of the line that is inside, as shares of its length
  for (auto [at, change, low, high] : { std::array<double, 4>{p.x, q.x - p.x, b.x1, b.x2},
                                        std::array<double, 4>{p.y, q.y - p.y, b.y1, b.y2} }) {
    if (change == 0) {
      if (at <= low || at >= high) return false;
    } else {
      from = std::max(from, std::min((low - at) / change, (high - at) / change));
      to = std::min(to, std::max((low - at) / change, (high - at) / change));
    }
  }
  return from < to;
}

// Place of a label, and of the thin line from it to its segment
struct Label {
  Box box;
  bool hasLine = false;      // false if there was no room for the label on the map
  Point from, to;            // ends of the thin line, at the label and at the segment
};

// Finds a place for the label of a segment: beside the segment and as near its middle as possible, but not on top of the
// lines of the passages, the walls or other labels, if there is such a place. Otherwise the least bad place is chosen.
//   outline: the outline, which has not been turned
//   rotation: how the map is turned
//   survey: the passages, with the coordinates of the turned map
//   t, s: the passage and its segment
//   boxW, boxH: size of the label, in SVG units; the height is the font size
//   width, height: size of the turned map, or 0 if not known
//   pathMargin, wallMargin: how far to stay from the middle of the lines of the passages and of the walls, in SVG units
//   placed: the labels that have a place already
//   Returns the place.
Label placeLabel(const Outline& outline, const Rotation& rotation, const Survey& survey, const Passage& t, const Segment& s,
                 double boxW, double boxH, double width, double height, double pathMargin, double wallMargin,
                 const std::vector<Label>& placed) {
  // Each place has a cost, and the lowest one wins. The costs of overlaps are so large that even a distant free place is
  // better. The quick checks come first, and a place is given up as soon as it costs more than the best one so far.
  const double onLabel = 2000, onPath = 1000, onWall = 500, lineOverLabel = 300, lineOverPath = 40;
  const int m = outline.multiplier;
  double bestCost = std::numeric_limits<double>::infinity();
  Label best;
  best.box = {0, 0, boxW, boxH};
  for (int step = 0; step <= 40; step++) {
    double share = 0.5 + (step % 2 ? 1 : -1) * ((step + 1) / 2) * 0.0225;
    const Point& p = t.line[s.first + (size_t)(share * (s.last - s.first))];
    for (double away : {0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 8.0, 10.0, 13.0}) for (int side = 0; side < 16; side++) {
      double angle = side * M_PI / 8;
      double cx = p.x + std::cos(angle) * (boxW / 2 + away * boxH);
      double cy = p.y + std::sin(angle) * (boxH / 2 + away * boxH);
      Box b { cx - boxW / 2, cy - boxH / 2, cx + boxW / 2, cy + boxH / 2 };
      if (b.x1 < 1 || b.y1 < 1 || (width > 0 && b.x2 > width - 1) || (height > 0 && b.y2 > height - 1)) continue;
      double cost = 4.0 * away + 0.2 * step;
      if (cost >= bestCost) continue;
      Point near { std::clamp(p.x, b.x1, b.x2), std::clamp(p.y, b.y1, b.y2) };
      for (const Label& o : placed) {
        if (overlap(b, grow(o.box, 0.2 * boxH))) cost += onLabel;
        if (goesThrough(o.box, p, near) || (o.hasLine && goesThrough(b, o.from, o.to))) cost += lineOverLabel;
      }
      if (cost >= bestCost) continue;
      const Box clear = grow(b, pathMargin);
      for (const Passage& other : survey.passages) {
        for (size_t i = 1; i < other.line.size(); i++) {
          if (goesThrough(clear, other.line[i - 1], other.line[i])) { cost += onPath; break; }
        }
      }
      if (cost >= bestCost) continue;
      // The thin line to the label should not cross other segments
      double reach = distance(p, near);
      for (const Passage& other : survey.passages) {
        if (reach == 0) break;
        for (size_t i = 0; i < other.line.size(); i++) {
          if (other.number == t.number && i + 10 >= s.first && i <= s.last + 10) continue;   // this segment
          const Point& q = other.line[i];
          double along = ((q.x - p.x) * (near.x - p.x) + (q.y - p.y) * (near.y - p.y)) / reach;
          double aside = ((q.x - p.x) * (near.y - p.y) - (q.y - p.y) * (near.x - p.x)) / reach;
          if (along >= 0 && along <= reach && std::fabs(aside) < m) { cost += lineOverPath; break; }
        }
      }
      if (cost >= bestCost) continue;
      int walls = wallsUnder(outline, rotation, grow(b, wallMargin));
      if (walls) cost += onWall + 8.0 * walls * m / boxH;
      if (cost < bestCost) { bestCost = cost; best = { b, true, near, p }; }
    }
  }
  return best;
}

// Chooses a color for each passage. Passages have different colors as long as there are enough of them, and
// passages that meet do not get two shades of the same color if that can be avoided.
//   survey: the passages
//   Returns the colors in the order of the passages, in the form #rrggbb.
std::vector<std::string> chooseColors(const Survey& survey) {
  // Two reds, two blues, two greens and so on. Each passage gets the first suitable color not in use yet.
  const std::vector<std::string> palette {
    "#c00000", "#1546c8", "#0a7a28", "#b35300", "#7a1fa2", "#007a87",      // dark shades
    "#f0506e", "#3f94ee", "#58a618", "#e08a00", "#c063d8", "#1fb0a8" };    // light shades, same order
  const size_t hues = palette.size() / 2;
  std::vector<size_t> chosen;
  std::vector<bool> used(palette.size(), false);
  for (const Passage& p : survey.passages) {
    if (chosen.size() % palette.size() == 0) used.assign(palette.size(), false);
    size_t pick = palette.size();
    for (size_t c = 0; c < palette.size() && pick == palette.size(); c++) {
      bool clash = used[c];
      for (int other : {p.parent, p.joins}) clash |= other > 0 && other < p.number && chosen[other - 1] % hues == c % hues;
      if (!clash) pick = c;
    }
    for (size_t c = 0; pick == palette.size(); c++) if (!used[c]) pick = c;     // only clashing ones left
    used[pick] = true;
    chosen.push_back(pick);
  }
  std::vector<std::string> colors;
  for (size_t c : chosen) colors.push_back(palette[c]);
  return colors;
}

// Draws the summary table: the lengths, widths and connections of the passages, and the total length.
//   survey: the passages and their lengths
//   colors: colors of the passages, in the same order
//   fontSize: size of the length labels on the map, in SVG units; the table is a little larger
//   top: where the table starts, in SVG coordinates
//   width, height: set to the size that the SVG needs so that the table fits in it, margins included
//   Returns the table as an SVG group.
std::string drawSummary(const Survey& survey, const std::vector<std::string>& colors, double fontSize, double top,
                        double& width, double& height) {
  std::string drawing;
  const double size = 1.2 * fontSize, row = 1.5 * size, left = size;
  const double nameAt = left + 3 * size, lengthAt = left + 13 * size, widthAt = left + 19 * size, noteAt = left + 21 * size;
  const double right = left + 36 * size;
  const std::string bold = " font-weight=\"bold\"", toRight = " text-anchor=\"end\"";
  double y = top + 1.5 * row;
  auto rule = [&](double at) {
    drawing += "<line x1=\"" + format("%.1f\" y1=\"%.1f", left, at) + "\" x2=\"" + format("%.1f\" y2=\"%.1f", right, at) +
      "\" stroke=\"black\" stroke-width=\"" + format("%.2f", 0.06 * size) + "\" />\n";
  };
  drawing += "<g id=\"summary\">\n";
  drawing += textAt(nameAt, y, "Passage", size, "black", bold) + textAt(lengthAt, y, "Length", size, "black", bold + toRight) +
    textAt(widthAt, y, "Avg width", size, "black", bold + toRight) + textAt(noteAt, y, "Connection", size, "black", bold);
  rule(y + 0.4 * row);
  for (const Passage& p : survey.passages) {
    const std::string& color = colors[p.number - 1];
    y += 1.15 * row;
    drawing += "<line x1=\"" + format("%.1f\" y1=\"%.1f", left, y - 0.35 * size) + "\" x2=\"" +
      format("%.1f\" y2=\"%.1f", left + 2 * size, y - 0.35 * size) + "\" stroke=\"" + color +
      "\" stroke-width=\"" + format("%.1f", 0.3 * size) + "\" />\n";
    drawing += textAt(nameAt, y, p.name(), size, color, bold) +
      textAt(lengthAt, y, format("%.1f m", p.length), size, color, bold + toRight) +
      textAt(widthAt, y, format("%.1f m", p.width), size, color, toRight) + textAt(noteAt, y, describe(p), size, color, "");
    if (p.segments.size() == 1) continue;
    for (size_t i = 0; i < p.segments.size(); i++) {
      y += row;
      drawing += textAt(nameAt + size, y, p.segmentName(i), size, color, "") +
        textAt(lengthAt, y, format("%.1f m", p.segments[i].length), size, color, toRight);
    }
  }
  rule(y + 0.4 * row);
  y += 1.3 * row;
  drawing += textAt(nameAt, y, "Total", size, "black", bold) +
    textAt(lengthAt, y, format("%.1f m", survey.total), size, "black", bold + toRight) +
    textAt(noteAt, y, std::to_string(survey.passages.size()) + (survey.passages.size() == 1 ? " passage" : " passages") +
           (survey.passages[0].stations.empty() ? "" : ", station legs"), size, "black", "");
  drawing += "</g>\n";
  width = right + left;
  height = y + row;
  return drawing;
}

} // namespace

// Tells in words how a passage is connected to the others.
//   p: the passage
//   Returns for example "main passage" or "from P1, loops to P5".
std::string describe(const Passage& p) {
  if (p.parent == 0) return "main passage";
  std::string text = "from P" + std::to_string(p.parent);
  if (p.joins == p.parent) return text + ", loops back to it";
  if (p.joins) return text + ", loops to P" + std::to_string(p.joins);
  return text;
}

// Draws the results on the outline: the lines of the passages, their names and lengths, and a summary table below the map
// or separately. Texts are horizontal also when the map is turned.
//   svgText: text of the outline SVG
//   outline: the same outline as a pixel matrix
//   original: the passages and their lengths, with the coordinates of the outline
//   fontSize: size of the length labels, in SVG units; the table is a little larger
//   rotation: how much to turn the map clockwise: 0, 90, 180 or 270 degrees
//   separateSummary: true if the summary table goes to an SVG of its own and not below the map
//   lineThickness: thickness of the outline and the lines of the passages, in SVG units; 0 keeps the outline as it is
//     and draws the passages with the usual thickness
//   Returns the texts of the new SVGs. Throws UserError if svgText is not an SVG, or if it has to be turned but does not
//   tell its size.
Drawing drawSurvey(const std::string& svgText, const Outline& outline, const Survey& original, double fontSize,
                   int rotation, bool separateSummary, double lineThickness) {
  size_t tagStart = svgText.find("<svg");
  size_t tagEnd = tagStart == std::string::npos ? tagStart : svgText.find('>', tagStart);
  size_t close = svgText.rfind("</svg>");
  if (tagEnd == std::string::npos || close == std::string::npos) throw UserError("the outline is not an SVG file");
  std::string tag = svgText.substr(tagStart, tagEnd + 1 - tagStart);
  double width = sizeAttribute(tag, "width"), height = sizeAttribute(tag, "height");
  if (rotation && (width <= 0 || height <= 0)) throw UserError("cannot rotate, as the outline SVG has no width and height");
  const Rotation rotated { rotation, width, height };
  if (rotated.sideways()) std::swap(width, height);
  Survey survey = original;                          // with the coordinates of the turned map
  survey.entrance = rotated.turn(survey.entrance);
  for (Passage& p : survey.passages) {
    for (Point& q : p.line) q = rotated.turn(q);
    for (Point& q : p.stations) q = rotated.turn(q);
  }
  int m = outline.multiplier;
  const double lineWidth = lineThickness > 0 ? lineThickness : 1.4 * m;
  const double dot = lineWidth / 1.4;                // the circles grow with the lines, so that they can be seen
  std::vector<std::string> colors = chooseColors(survey);

  std::string drawing;
  for (const Passage& p : survey.passages) {
    for (size_t i = 0; i < p.segments.size(); i++) {
      const Segment& s = p.segments[i];
      std::vector<Point> points { p.line[s.first] };
      simplify(p.line, s.first, s.last, 0.1 * m, points);
      drawing += "<polyline id=\"" + p.segmentName(i) + "\" points=\"";
      for (const Point& q : points) drawing += format("%.1f,%.1f ", q.x, q.y);
      drawing += "\" fill=\"none\" stroke=\"" + colors[p.number - 1] +
        "\" stroke-linejoin=\"round\" stroke-width=\"" + format(lineThickness > 0 ? "%g" : "%.1f", lineWidth) + "\" />\n";
    }
  }
  // Stations, branching points, then the entrance
  for (const Passage& p : survey.passages) {
    for (const Point& q : p.stations) {
      drawing += "<circle cx=\"" + format("%.1f\" cy=\"%.1f", q.x, q.y) + "\" r=\"" + format("%.1f", 1.6 * dot) +
        "\" fill=\"" + colors[p.number - 1] + "\" />\n";
    }
  }
  for (const Passage& p : survey.passages) {
    for (size_t i = 1; i < p.segments.size(); i++) {
      const Point& q = p.line[p.segments[i].first];
      drawing += "<circle cx=\"" + format("%.1f\" cy=\"%.1f", q.x, q.y) + "\" r=\"" + format("%.1f", 1.6 * dot) +
        "\" fill=\"white\" stroke=\"black\" stroke-width=\"" + format("%.1f", 0.6 * dot) + "\" />\n";
    }
  }
  drawing += "<circle cx=\"" + format("%.1f\" cy=\"%.1f", survey.entrance.x, survey.entrance.y) +
    "\" r=\"" + format("%g", 2 * dot) + "\" fill=\"black\" />\n";

  // Labels, with some space between them and the lines
  const double space = 0.15 * fontSize;
  const double wallWidth = lineThickness > 0 ? lineThickness : m;
  std::vector<Label> labels;
  for (const Passage& t : survey.passages) for (size_t k = 0; k < t.segments.size(); k++) {
    std::string label = t.segmentName(k) + ": " + format("%.1f m", t.segments[k].length);
    Label place = placeLabel(outline, rotated, survey, t, t.segments[k], 0.56 * fontSize * label.size(), fontSize, width, height,
                             lineWidth / 2 + space, wallWidth / 2 + space, labels);
    labels.push_back(place);
    const Box& best = place.box;
    const std::string& color = colors[t.number - 1];
    if (place.hasLine) {
      drawing += "<line x1=\"" + format("%.1f\" y1=\"%.1f", place.from.x, place.from.y) + "\" x2=\"" +
        format("%.1f\" y2=\"%.1f", place.to.x, place.to.y) + "\" stroke=\"" + color +
        "\" stroke-width=\"" + format("%.1f", 0.4 * m) + "\" />\n";
    }
    // The white edge is a separate text under the label, since not all programs know paint-order
    drawing += textAt(best.x1, best.y2 - 0.15 * fontSize, label, fontSize, "white",
                      " stroke=\"white\" stroke-linejoin=\"round\" stroke-width=\"" + format("%.1f", fontSize / 4) + "\"");
    drawing += textAt(best.x1, best.y2 - 0.15 * fontSize, label, fontSize, color, "");
  }

  const std::string groupStart = "<g id=\"cave-lengther\" font-family=\"Helvetica, Arial, sans-serif\">\n";
  const std::string background = "\n<rect width=\"100%\" height=\"100%\" fill=\"white\" />";
  Drawing result;
  double tableWidth, tableHeight;
  if (separateSummary) {
    std::string table = drawSummary(survey, colors, fontSize, 0, tableWidth, tableHeight);
    result.summary = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" version=\"1.1\" width=\"" +
      format("%.0f\" height=\"%.0f", std::ceil(tableWidth), std::ceil(tableHeight)) + "\">" + background + "\n" +
      groupStart + table + "</g>\n</svg>\n";
  } else {
    // Below the map, with an empty line between them
    drawing += drawSummary(survey, colors, fontSize, height + 1.8 * fontSize, tableWidth, tableHeight);
    width = std::max(width, tableWidth);
    height = tableHeight;
  }
  setSizeAttribute(tag, "width", width);
  setSizeAttribute(tag, "height", height);

  std::string map = svgText.substr(tagEnd + 1, close - tagEnd - 1);
  if (lineThickness > 0) map = setThickness(map, lineThickness);
  if (rotation) map = "\n<g transform=\"" + rotated.transform() + "\">" + map + "</g>\n";
  result.map = svgText.substr(0, tagStart) + tag + background + map + groupStart + drawing + "</g>\n" + svgText.substr(close);
  return result;
}
