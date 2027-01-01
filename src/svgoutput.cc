// cave-lengther -- draws the tunnels on top of the outline

#include "svgoutput.hh"

#include <algorithm>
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

// Draws the results on the outline: the lines of the passages, their names and lengths, and a summary table below the map.
//   svgText: text of the outline SVG
//   outline: the same outline as a pixel matrix
//   survey: the passages and their lengths
//   fontSize: size of the length labels, in SVG units; the table is a little larger
//   Returns the text of the new SVG. Throws UserError if svgText is not an SVG.
std::string drawSurvey(const std::string& svgText, const Outline& outline, const Survey& survey, double fontSize) {
  size_t tagStart = svgText.find("<svg");
  size_t tagEnd = tagStart == std::string::npos ? tagStart : svgText.find('>', tagStart);
  size_t close = svgText.rfind("</svg>");
  if (tagEnd == std::string::npos || close == std::string::npos) throw UserError("the outline is not an SVG file");
  std::string tag = svgText.substr(tagStart, tagEnd + 1 - tagStart);
  double width = sizeAttribute(tag, "width"), height = sizeAttribute(tag, "height");
  int m = outline.multiplier;
  std::vector<std::string> colors = chooseColors(survey);

  std::string drawing = "<g id=\"cave-lengther\" font-family=\"Helvetica, Arial, sans-serif\">\n";
  for (const Passage& p : survey.passages) {
    for (size_t i = 0; i < p.segments.size(); i++) {
      const Segment& s = p.segments[i];
      std::vector<Point> points { p.line[s.first] };
      simplify(p.line, s.first, s.last, 0.1 * m, points);
      drawing += "<polyline id=\"" + p.segmentName(i) + "\" points=\"";
      for (const Point& q : points) drawing += format("%.1f,%.1f ", q.x, q.y);
      drawing += "\" fill=\"none\" stroke=\"" + colors[p.number - 1] +
        "\" stroke-linejoin=\"round\" stroke-width=\"" + format("%.1f", 1.4 * m) + "\" />\n";
    }
  }
  // Stations, branching points, then the entrance
  for (const Passage& p : survey.passages) {
    for (const Point& q : p.stations) {
      drawing += "<circle cx=\"" + format("%.1f\" cy=\"%.1f", q.x, q.y) + "\" r=\"" + format("%.1f", 1.6 * m) +
        "\" fill=\"" + colors[p.number - 1] + "\" />\n";
    }
  }
  for (const Passage& p : survey.passages) {
    for (size_t i = 1; i < p.segments.size(); i++) {
      const Point& q = p.line[p.segments[i].first];
      drawing += "<circle cx=\"" + format("%.1f\" cy=\"%.1f", q.x, q.y) + "\" r=\"" + format("%.1f", 1.6 * m) +
        "\" fill=\"white\" stroke=\"black\" stroke-width=\"" + format("%.1f", 0.6 * m) + "\" />\n";
    }
  }
  drawing += "<circle cx=\"" + format("%.1f\" cy=\"%.1f", survey.entrance.x, survey.entrance.y) +
    "\" r=\"" + std::to_string(2 * m) + "\" fill=\"black\" />\n";

  // Labels: beside the segment, as near its middle as possible, clear of walls and other labels
  std::vector<Box> taken;
  for (const Passage& t : survey.passages) for (size_t k = 0; k < t.segments.size(); k++) {
    const Segment& s = t.segments[k];
    std::string label = t.segmentName(k) + ": " + format("%.1f m", s.length);
    double boxW = 0.56 * fontSize * label.size(), boxH = fontSize;
    double bestCost = std::numeric_limits<double>::infinity();
    Box best {0, 0, boxW, boxH};
    Point anchor;
    for (int step = 0; step <= 20; step++) {
      double share = 0.5 + (step % 2 ? 1 : -1) * ((step + 1) / 2) * 0.045;
      const Point& p = t.line[s.first + (size_t)(share * (s.last - s.first))];
      for (double away : {0.5, 1.5, 2.5, 4.0, 6.0, 8.0}) for (int side = 0; side < 8; side++) {
        double angle = side * M_PI / 4;
        double cx = p.x + std::cos(angle) * (boxW / 2 + away * fontSize);
        double cy = p.y + std::sin(angle) * (boxH / 2 + away * fontSize);
        Box b { cx - boxW / 2, cy - boxH / 2, cx + boxW / 2, cy + boxH / 2 };
        if (b.x1 < 1 || b.y1 < 1 || (width > 0 && b.x2 > width - 1) || (height > 0 && b.y2 > height - 1)) continue;
        double cost = 4.0 * away + 0.4 * step;
        for (const Box& o : taken) if (b.x1 < o.x2 && b.x2 > o.x1 && b.y1 < o.y2 && b.y2 > o.y1) cost += 1000;
        for (const Passage& other : survey.passages) for (const Point& q : other.line) {
          if (q.x > b.x1 && q.x < b.x2 && q.y > b.y1 && q.y < b.y2) { cost += 200; break; }
        }
        // The thin line to the label should not cross other segments
        Point near { std::clamp(p.x, b.x1, b.x2), std::clamp(p.y, b.y1, b.y2) };
        double reach = distance(p, near);
        for (const Passage& other : survey.passages) {
          if (reach == 0) break;
          for (size_t i = 0; i < other.line.size(); i++) {
            if (other.number == t.number && i + 10 >= s.first && i <= s.last + 10) continue;   // this segment
            const Point& q = other.line[i];
            double along = ((q.x - p.x) * (near.x - p.x) + (q.y - p.y) * (near.y - p.y)) / reach;
            double aside = ((q.x - p.x) * (near.y - p.y) - (q.y - p.y) * (near.x - p.x)) / reach;
            if (along >= 0 && along <= reach && std::fabs(aside) < m) { cost += 40; break; }
          }
        }
        // Count walls under the label
        int walls = 0;
        Point a = outline.toPixel({b.x1, b.y1}), c = outline.toPixel({b.x2, b.y2});
        for (int y = (int)a.y; y <= (int)c.y; y++) for (int x = (int)a.x; x < (int)c.x; x++) {
          walls += outline.isCave(x, y) != outline.isCave(x + 1, y);
        }
        cost += 8.0 * walls * m / fontSize;
        if (cost < bestCost) { bestCost = cost; best = b; anchor = p; }
      }
    }
    taken.push_back(best);
    // A thin line from the label to its segment
    const std::string& color = colors[t.number - 1];
    if (bestCost < std::numeric_limits<double>::infinity()) {
      Point from { std::clamp(anchor.x, best.x1, best.x2), std::clamp(anchor.y, best.y1, best.y2) };
      drawing += "<line x1=\"" + format("%.1f\" y1=\"%.1f", from.x, from.y) + "\" x2=\"" +
        format("%.1f\" y2=\"%.1f", anchor.x, anchor.y) + "\" stroke=\"" + color +
        "\" stroke-width=\"" + format("%.1f", 0.4 * m) + "\" />\n";
    }
    // The white edge is a separate text under the label, since not all programs know paint-order
    drawing += textAt(best.x1, best.y2 - 0.15 * fontSize, label, fontSize, "white",
                      " stroke=\"white\" stroke-linejoin=\"round\" stroke-width=\"" + format("%.1f", fontSize / 4) + "\"");
    drawing += textAt(best.x1, best.y2 - 0.15 * fontSize, label, fontSize, color, "");
  }

  // The table goes below the outline
  const double size = 1.2 * fontSize, row = 1.5 * size, left = size;
  const double nameAt = left + 3 * size, lengthAt = left + 13 * size, widthAt = left + 19 * size, noteAt = left + 21 * size;
  const double right = left + 36 * size;
  const std::string bold = " font-weight=\"bold\"", toRight = " text-anchor=\"end\"";
  double y = height + 2.5 * row;                     // with an empty line above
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
  drawing += "</g>\n</g>\n";
  setSizeAttribute(tag, "width", std::max(width, right + left));
  setSizeAttribute(tag, "height", y + row);

  return svgText.substr(0, tagStart) + tag + "\n<rect width=\"100%\" height=\"100%\" fill=\"white\" />" +
    svgText.substr(tagEnd + 1, close - tagEnd - 1) + drawing + svgText.substr(close);
}
