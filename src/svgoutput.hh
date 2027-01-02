// cave-lengther -- draws the tunnels on top of the outline
#ifndef SVGOUTPUT_HH
#define SVGOUTPUT_HH

#include "centerline.hh"

// How a passage is connected, for example "from P1, loops to P5"
std::string describe(const Passage& passage);

// Texts of the SVG files to write
struct Drawing {
  std::string map;
  std::string summary;     // empty if the summary table is in the map
};

// Returns the outline SVG with center lines, lengths and a summary table added. The map can be turned clockwise
// by 90, 180 or 270 degrees, and the table can be put into an SVG of its own. A lineThickness of 0 is the usual one.
Drawing drawSurvey(const std::string& svgText, const Outline& outline, const Survey& survey, double fontSize,
                   int rotation, bool separateSummary, double lineThickness);

#endif
