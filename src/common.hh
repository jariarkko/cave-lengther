// cave-lengther -- small shared types
#ifndef COMMON_HH
#define COMMON_HH

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

struct Point {
  double x = 0;
  double y = 0;
};

inline double distance(const Point& a, const Point& b) { return std::hypot(a.x - b.x, a.y - b.y); }

// A problem the user can fix; main() prints the text and exits.
struct UserError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct Parameters {
  double step = 0.3;             // meters per outline pixel (cave-outliner --step)
  int multiplier = 1;            // SVG units per outline pixel (cave-outliner --multiplier)
  double minTunnelLen = 2.0;     // MINTUNNELLEN, meters
  double minNewTunnel = 100.0;   // MINNEWTUNNEL, percent
  double minTunnelWidth = 0.4;   // MINTUNNELWIDTH, meters
  double minPillar = 1.0;        // rock islands smaller than this (m2) are treated as scan noise
};

#endif
