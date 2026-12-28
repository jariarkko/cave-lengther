# cave-lengther -- measures the total tunnel length of a cave
# Needs only a C++17 compiler (clang on macOS, g++ on Linux). No libraries.

CXX ?=		c++
CXXFLAGS ?=	-O3 -Wall -Wextra
OBJS =		src/main.o src/outline.o src/centerline.o src/svgoutput.o
HDRS =		src/outline.hh src/centerline.hh src/svgoutput.hh src/common.hh

all:	cave-lengther

cave-lengther:	$(OBJS)
	$(CXX) $(CXXFLAGS) -std=c++17 -o $@ $(OBJS)

src/%.o:	src/%.cc $(HDRS)
	$(CXX) $(CXXFLAGS) -std=c++17 -c $< -o $@

test:	cave-lengther
	python3 test/run-tests.py

clean:
	rm -f cave-lengther $(OBJS)

.PHONY:	all test clean
