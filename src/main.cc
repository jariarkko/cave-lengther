// cave-lengther -- measures the total tunnel length of a cave
//
// Reads a 3D model (through cave-outliner) or a ready outline SVG, finds the
// passages, and draws and lists their lengths. See README.md.

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include <sys/wait.h>
#include <unistd.h>

#include "centerline.hh"
#include "outline.hh"
#include "svgoutput.hh"

namespace fs = std::filesystem;

namespace {

const char* usage =
  "Usage: cave-lengther [options] --entrance x y direction input output.svg\n"
  "\n"
  "input is a 3D model (.stl or anything else cave-outliner reads) or a 2D outline\n"
  "that cave-outliner has already made from it (.svg).\n"
  "\n"
  "  --entrance x y dir     Entrance, in the coordinates of the outline SVG, and the\n"
  "                         direction of the cave from it: up, down, left, right, or\n"
  "                         degrees clockwise from up. Required.\n"
  "  --step n               Meters per outline pixel; must be the --step that the\n"
  "                         outline was made with (default 0.07)\n"
  "  --multiplier n         The --multiplier the outline was made with (default 1)\n"
  "  --mintunnellen n       MINTUNNELLEN, meters (default 2)\n"
  "  --minnewtunnel n       MINNEWTUNNEL, percent (default 100)\n"
  "  --mintunnelwidth n     MINTUNNELWIDTH, meters (default 0.4); a tunnel ends where it\n"
  "                         gets narrower than this. 0 means no limit\n"
  "  --pillar-rule-min n    PILLARRULEMIN, percent (default 100). A pillar separates two\n"
  "                         passages if its largest dimension is greater than this much\n"
  "                         of their combined width. 0 turns the rule off\n"
  "  --cross-pillars        Let the lines go over pillars that do not separate passages.\n"
  "                         By default they go past them on one side\n"
  "  --no-path x y          No path may go through this place, given in the coordinates of\n"
  "                         the outline. Can be given many times\n"
  "  --room-rule-min n      ROOMRULEMIN, percent (default 100). A pocket is a passage and\n"
  "                         not the width of a room if its depth is at least this much of\n"
  "                         its width. 0 turns the rule off\n"
  "  --stations n           STATIONDISTANCE, meters, for example 50. Measures straight legs\n"
  "                         between stations at most this far apart, instead of the\n"
  "                         middle line. 0 is off (default)\n"
  "  --straight-where-possible n\n"
  "                         A segment is a straight line if that fits between its ends and\n"
  "                         never gets closer to a wall or a pillar than this many percent\n"
  "                         of the tunnel width, for example 10. With 0 it is enough that\n"
  "                         the line does not touch them. At most 50. Off by default\n"
  "  --minpillar n          Ignore rock islands smaller than this, m2 (default 0,\n"
  "                         as cave-outliner has already removed small holes)\n"
  "  --csv file             Write the table of passages also to this file\n"
  "  --fontsize n           Size of the length labels (default 9 times multiplier)\n"
  "  --line-thickness n     Draw the outline and the lines of the passages with lines this\n"
  "                         thick, for example 4, in the units of the SVG. By default the\n"
  "                         outline is as in the input, and the passages are 1.4 times\n"
  "                         multiplier\n"
  "  --rotate n             Turn the map clockwise by 90, 180 or 270 degrees in the output.\n"
  "                         Texts stay horizontal. --entrance and --no-path are still given\n"
  "                         in the coordinates of the outline\n"
  "  --separate-summary file.svg\n"
  "                         Write the summary table to this SVG file, and not below the map\n"
  "\n"
  "Only when the input is a 3D model:\n"
  "  --holethreshold n      Passed on to cave-outliner (default 40)\n"
  "  --outline file         Keep the plain outline in this file\n"
  "  --outliner program     cave-outliner to run (default ../cave-outliner/cave-outliner\n"
  "                         beside the directory of this program)\n";

struct Options {
  Parameters parameters;
  bool haveEntrance = false;
  Point entrance;
  Point direction;
  std::string input, output, csv, summary, outline, outliner;
  int holeThreshold = 40;
  double fontSize = 0;
  double lineThickness = 0;      // 0 is the usual one
  int rotation = 0;              // degrees clockwise
};

// Reads a number given by the user.
//   text: the number as text
//   what: what the number is for, such as the name of the option; used in the error message
//   Returns the number. Throws UserError if the text is not a number.
double number(const std::string& text, const std::string& what) {
  char* end;
  double value = strtod(text.c_str(), &end);
  if (text.empty() || *end || !std::isfinite(value)) throw UserError(what + ": expected a number, got '" + text + "'");
  return value;
}

// Reads a direction given by the user.
//   text: up, down, left, right, or degrees clockwise from up
//   Returns the direction as a vector of length 1, with y growing downwards as in an SVG. Throws UserError if the
//   text is not a direction.
Point parseDirection(const std::string& text) {
  if (text == "up") return {0, -1};
  if (text == "down") return {0, 1};
  if (text == "left") return {-1, 0};
  if (text == "right") return {1, 0};
  double angle = number(text, "direction") * M_PI / 180;
  return { std::sin(angle), -std::cos(angle) };
}

// Reads the command line. With --help, prints the instructions and ends the program.
//   argc, argv: the arguments of main()
//   Returns the options, with default values for those not given. Throws UserError if there is something wrong in them.
Options parseOptions(int argc, char** argv) {
  Options o;
  std::vector<std::string> files;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&]() -> std::string {
      if (++i >= argc) throw UserError(a + " needs a value");
      return argv[i];
    };
    auto positive = [&]() {
      double v = number(next(), a);
      if (v <= 0) throw UserError(a + " must be greater than 0");
      return v;
    };
    auto notNegative = [&]() {
      double v = number(next(), a);
      if (v < 0) throw UserError(a + " must not be negative");
      return v;
    };
    auto whole = [&](double v) {
      if (v != std::floor(v) || v > 1e6) throw UserError(a + " must be a whole number");
      return (int)v;
    };
    if (a == "--help" || a == "-h") { std::cout << usage; exit(0); }
    else if (a == "--entrance") {
      o.entrance.x = number(next(), a);
      o.entrance.y = number(next(), a);
      o.direction = parseDirection(next());
      o.haveEntrance = true;
    }
    else if (a == "--step") o.parameters.step = positive();
    else if (a == "--multiplier") o.parameters.multiplier = whole(positive());
    else if (a == "--mintunnellen") o.parameters.minTunnelLen = notNegative();
    else if (a == "--minnewtunnel") o.parameters.minNewTunnel = notNegative();
    else if (a == "--mintunnelwidth") o.parameters.minTunnelWidth = notNegative();
    else if (a == "--pillar-rule-min") o.parameters.pillarRule = notNegative();
    else if (a == "--cross-pillars") o.parameters.crossPillars = true;
    else if (a == "--no-path") {
      Point p;
      p.x = number(next(), a);
      p.y = number(next(), a);
      o.parameters.noPath.push_back(p);
    }
    else if (a == "--room-rule-min") o.parameters.roomRule = notNegative();
    else if (a == "--straight-where-possible") {
      o.parameters.straightClearance = notNegative();
      if (o.parameters.straightClearance > 50) throw UserError(a + " must be at most 50, which is the middle of the tunnel");
    }
    else if (a == "--stations") o.parameters.stationDistance = notNegative();
    else if (a == "--minpillar") o.parameters.minPillar = notNegative();
    else if (a == "--holethreshold") o.holeThreshold = whole(notNegative());
    else if (a == "--csv") o.csv = next();
    else if (a == "--outline") o.outline = next();
    else if (a == "--outliner") o.outliner = next();
    else if (a == "--fontsize") o.fontSize = positive();
    else if (a == "--line-thickness") o.lineThickness = positive();
    else if (a == "--rotate") {
      o.rotation = whole(notNegative());
      if (o.rotation % 90 || o.rotation > 270) throw UserError(a + " must be 0, 90, 180 or 270");
    }
    else if (a == "--separate-summary") {
      o.summary = next();
      if (o.summary.empty()) throw UserError(a + " needs the name of a file");
    }
    else if (a.size() > 1 && a[0] == '-') throw UserError("unknown option " + a + "; try --help");
    else files.push_back(a);
  }
  if (files.size() != 2) throw UserError("expected an input and an output file; try --help");
  if (!o.haveEntrance) throw UserError("--entrance is required; try --help");
  o.input = files[0];
  o.output = files[1];
  if (o.fontSize == 0) o.fontSize = 9.0 * o.parameters.multiplier;
  return o;
}

// Tells if a file is an SVG, based on its name.
//   name: name of the file
//   Returns true if the name ends with .svg, in small or capital letters.
bool isSvg(const std::string& name) {
  std::string e = fs::path(name).extension().string();
  for (char& c : e) c = (char)tolower(c);
  return e == ".svg";
}

// Reads a whole file.
//   name: name of the file
//   Returns the contents. Throws UserError if the file cannot be read.
std::string readFile(const std::string& name) {
  std::ifstream in(name, std::ios::binary);
  std::ostringstream text;
  if (!in || !(text << in.rdbuf())) throw UserError("cannot read " + name);
  return text.str();
}

// Writes a file, replacing an old one with the same name. Throws UserError if that does not succeed.
//   name: name of the file
//   text: the contents
void writeFile(const std::string& name, const std::string& text) {
  std::ofstream out(name, std::ios::binary);
  out << text;
  out.close();
  if (!out) throw UserError("cannot write " + name);
}

// Makes sure that the input file exists, that no output would be written over it, and that the separate summary would not
// be written over another output. Throws UserError otherwise.
//   o: the options, which have the names of the files
void protectInput(const Options& o) {
  if (!fs::exists(o.input)) throw UserError("cannot find " + o.input);
  for (const std::string& name : {o.output, o.csv, o.summary, o.outline}) {
    std::error_code error;
    if (!name.empty() && fs::equivalent(o.input, name, error)) {
      throw UserError(name + " is the input file; choose another output");
    }
  }
  if (o.summary.empty()) return;
  for (const std::string& name : {o.output, o.csv, o.outline}) {
    if (!name.empty() && fs::weakly_canonical(fs::absolute(name)) == fs::weakly_canonical(fs::absolute(o.summary))) {
      throw UserError(o.summary + " is also another output; choose another file for --separate-summary");
    }
  }
}

// Finds the cave-outliner program.
//   o: the options; the program given with --outliner is used if there is one
//   program: how this program was started (argv[0]), for looking in the directory beside it
//   Returns the path of cave-outliner. Throws UserError if it is not found.
std::string findOutliner(const Options& o, const char* program) {
  if (!o.outliner.empty()) return o.outliner;
  std::error_code error;
  fs::path here = fs::path(program).has_parent_path() ? fs::canonical(program, error).parent_path() : fs::path();
  for (const fs::path& base : {here, fs::current_path()}) {
    if (base.empty()) continue;
    fs::path candidate = base / ".." / "cave-outliner" / "cave-outliner";
    if (access(candidate.c_str(), X_OK) == 0) return candidate.lexically_normal().string();
  }
  throw UserError("cannot find ../cave-outliner/cave-outliner; build it, or give its place with --outliner");
}

// Makes an outline of the 3D model with cave-outliner, and waits until it is ready. Throws UserError if that fails.
//   o: the options, which have the name of the model and the settings of the outline
//   outliner: path of cave-outliner
//   outlineFile: name of the SVG file to make
void runOutliner(const Options& o, const std::string& outliner, const std::string& outlineFile) {
  std::ostringstream step;
  step << o.parameters.step;
  std::vector<std::string> arguments { outliner, "--label", "--borderline", "--nofill",
    "--step", step.str(),
    "--holethreshold", std::to_string(o.holeThreshold) };
  if (o.parameters.multiplier != 1) {
    arguments.push_back("--multiplier");
    arguments.push_back(std::to_string(o.parameters.multiplier));
  }
  arguments.push_back(o.input);
  arguments.push_back(outlineFile);
  std::vector<char*> pointers;
  for (std::string& a : arguments) pointers.push_back(&a[0]);
  pointers.push_back(nullptr);
  std::cout << "Running " << outliner << std::endl;
  pid_t child = fork();
  if (child < 0) throw UserError(std::string("cannot start cave-outliner: ") + strerror(errno));
  if (child == 0) {
    execv(outliner.c_str(), pointers.data());
    std::cerr << "cave-lengther: cannot run " << outliner << ": " << strerror(errno) << "\n";
    _exit(127);
  }
  int status = 0;
  while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) throw UserError("cave-outliner failed");
}

// Gets the outline of the cave, from the input file if it is an SVG, and otherwise by running cave-outliner.
//   o: the options
//   program: how this program was started (argv[0]), for finding cave-outliner
//   Returns the text of the outline SVG. Throws UserError if there is no outline.
std::string outlineOf(const Options& o, const char* program) {
  if (isSvg(o.input)) return readFile(o.input);
  std::string outliner = findOutliner(o, program);
  if (!o.outline.empty()) {
    runOutliner(o, outliner, o.outline);
    return readFile(o.outline);
  }
  std::string pattern = (fs::temp_directory_path() / "cave-lengther-XXXXXX").string();
  if (!mkdtemp(&pattern[0])) throw UserError("cannot make a temporary directory");
  std::string text;
  try {
    std::string file = (fs::path(pattern) / "outline.svg").string();
    runOutliner(o, outliner, file);
    text = readFile(file);
  } catch (...) {
    fs::remove_all(pattern);
    throw;
  }
  fs::remove_all(pattern);
  return text;
}

// Prints the results: the table of passages, the pillars, and what was not measured. Also writes the CSV file, if
// one was asked for.
//   s: the results
//   outline: the outline, for printing its size
//   o: the options
void report(const Survey& s, const Outline& outline, const Options& o) {
  printf("The outline is %.0f x %.0f m, when one pixel is %g m\n",
         (outline.width - 2 * Outline::padding) * o.parameters.step,
         (outline.height - 2 * Outline::padding) * o.parameters.step, o.parameters.step);
  if (s.entranceMoved > 1) {
    printf("Note: the cave starts %.1f m from the given entrance, at x=%.0f y=%.0f\n",
           s.entranceMoved, s.entrance.x, s.entrance.y);
  }
  printf("\n%-8s %8s   %9s\n", "Passage", "Length", "Avg width");
  for (const Passage& p : s.passages) {
    printf("%-8s %6.1f m    %6.1f m   %s\n", p.name().c_str(), p.length, p.width, describe(p).c_str());
    if (p.segments.size() == 1) continue;
    for (size_t i = 0; i < p.segments.size(); i++) {
      printf("  %-6s %6.1f m\n", p.segmentName(i).c_str(), p.segments[i].length);
    }
  }
  printf("%-8s %6.1f m\n\n", "Total", s.total);
  if (o.parameters.straightClearance >= 0) {
    std::string straight, close;       // with the distance to the rock, percent of the tunnel width
    for (const Passage& p : s.passages) for (size_t i = 0; i < p.segments.size(); i++) {
      const Segment& g = p.segments[i];
      char text[60];
      snprintf(text, sizeof text, " %s (%.1f%%)", p.segmentName(i).c_str(), g.straightShare);
      if (g.straight) straight += text; else if (g.straightShare >= 0) close += text;
    }
    printf("Straight segments, and how close to rock they get:%s\n", straight.empty() ? " none" : straight.c_str());
    if (!close.empty()) printf("Not straight, as they would get too close to rock:%s\n", close.c_str());
    printf("\n");
  }
  if (o.parameters.stationDistance > 0) {
    size_t legs = 0;
    for (const Passage& p : s.passages) legs += p.stations.size() - 1;
    printf("Measured as %zu straight legs between stations, at most %g m apart along the middle line\n\n",
           legs, o.parameters.stationDistance);
  }
  if (!s.pillars.empty()) {
    printf("Pillars           Size   Passages beside it\n");
    for (const Pillar& p : s.pillars) {
      printf("x=%-5.0f y=%-5.0f %5.1f m   %.1f + %.1f = %.1f m wide, %s\n", p.at.x, p.at.y, p.size, p.width1, p.width2,
             p.width1 + p.width2, p.separates ? "separate" : "not separate");
    }
    printf("\n");
  }
  for (const ClosedPlace& c : s.closed) {
    printf("No path through x=%.0f y=%.0f, where the cave is %.1f m wide\n", c.at.x, c.at.y, c.width);
  }
  if (s.ignoredRooms) printf("Room widths not counted: %d\n", s.ignoredRooms);
  if (s.ignoredLoops) printf("Ways around pillars too small to count: %d\n", s.ignoredLoops);
  if (s.narrowArea > 1) {
    printf("Not measured, narrower than %g m or behind such places: %.0f m2\n", o.parameters.minTunnelWidth, s.narrowArea);
  }
  if (s.behindArea > 1) printf("Not measured, behind the entrance: %.0f m2\n", s.behindArea);
  if (s.unreachedArea > 1) printf("Not measured, not connected to the entrance: %.0f m2\n", s.unreachedArea);
  if (!o.csv.empty()) {
    std::ostringstream csv;
    csv << "passage,segment,length_m,average_width_m,branches_from,joins\n";
    auto name = [](int number) { return number ? "P" + std::to_string(number) : std::string(); };
    char row[200];
    for (const Passage& p : s.passages) {
      snprintf(row, sizeof row, "%s,,%.1f,%.1f,", p.name().c_str(), p.length, p.width);
      csv << row << name(p.parent) << "," << name(p.joins) << "\n";
      if (p.segments.size() == 1) continue;
      for (size_t i = 0; i < p.segments.size(); i++) {
        snprintf(row, sizeof row, "%s,%s,%.1f,,,\n", p.name().c_str(), p.segmentName(i).c_str(), p.segments[i].length);
        csv << row;
      }
    }
    snprintf(row, sizeof row, "total,,%.1f,,,\n", s.total);
    csv << row;
    writeFile(o.csv, csv.str());
  }
}

} // namespace

// Measures a cave as told on the command line, and writes the results.
//   argc, argv: the command line
//   Returns 0 if everything went well, and 1 after an error, which is printed.
int main(int argc, char** argv) {
  try {
    Options options = parseOptions(argc, argv);
    protectInput(options);
    std::string svg = outlineOf(options, argv[0]);
    Outline outline = readOutline(svg, options.entrance, options.direction, options.parameters);
    Survey survey = findPassages(outline, options.entrance, options.direction, options.parameters);
    Drawing drawing = drawSurvey(svg, outline, survey, options.fontSize, options.rotation, !options.summary.empty(),
                                 options.lineThickness);
    writeFile(options.output, drawing.map);
    if (!options.summary.empty()) writeFile(options.summary, drawing.summary);
    report(survey, outline, options);
  } catch (const std::exception& e) {
    std::cerr << "cave-lengther: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
