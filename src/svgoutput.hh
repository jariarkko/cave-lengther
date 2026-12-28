// cave-lengther -- draws the tunnels on top of the outline
#ifndef SVGOUTPUT_HH
#define SVGOUTPUT_HH

#include "centerline.hh"

// How a passage is connected, for example "from P1, loops to P5"
std::string describe(const Passage& passage);

// Returns the outline SVG with center lines, lengths and a summary table added.
std::string drawSurvey(const std::string& svgText, const Outline& outline, const Survey& survey, double fontSize);

#endif
