// cave-lengther -- reads a cave-outliner SVG and recovers which pixels are cave
#ifndef OUTLINE_HH
#define OUTLINE_HH

#include "common.hh"

// One element per cave-outliner pixel. Pixel (x,y) of the matrix is at SVG
// coordinate ((x-padding)*multiplier, (y-padding)*multiplier).
struct Outline {
  static constexpr int padding = 3;
  int width = 0;
  int height = 0;
  int multiplier = 1;
  std::vector<uint8_t> cave;     // 1 = cave, 0 = rock

  bool isCave(int x, int y) const {
    return x >= 0 && y >= 0 && x < width && y < height && cave[(size_t)y * width + x];
  }
  Point toPixel(const Point& svg) const {
    return { svg.x / multiplier + padding, svg.y / multiplier + padding };
  }
  Point toSvg(const Point& pixel) const {
    return { (pixel.x - padding) * multiplier, (pixel.y - padding) * multiplier };
  }
};

// entrance and direction are needed to tell cave from rock pillars.
Outline readOutline(const std::string& svgText, const Point& entranceSvg, const Point& direction,
                    const Parameters& parameters);

// First cave pixel met when looking from "from" (pixel coordinates) towards direction.
bool lookForCave(const Outline& outline, const std::vector<uint8_t>& mask, const Point& from,
                 const Point& direction, Point& found);

#endif
