# cave-lengther -- measures the total tunnel length of a cave
# Needs only a C++17 compiler (clang on macOS, g++ on Linux). No libraries.

CXX ?=		c++
CXXFLAGS ?=	-O3 -Wall -Wextra
SRCS =		src/main.cc src/outline.cc src/centerline.cc src/svgoutput.cc
OBJS =		$(SRCS:.cc=.o)
HDRS =		src/outline.hh src/centerline.hh src/svgoutput.hh src/common.hh
TESTS =		test/run-tests.py

all:	cave-lengther

cave-lengther:	$(OBJS)
	$(CXX) $(CXXFLAGS) -std=c++17 -o $@ $(OBJS)

src/%.o:	src/%.cc $(HDRS)
	$(CXX) $(CXXFLAGS) -std=c++17 -c $< -o $@

test:	cave-lengther
	python3 $(TESTS)

# Lines of code
wc:
	wc -l $(SRCS) $(HDRS) $(TESTS)

clean:
	rm -f cave-lengther $(OBJS)

.PHONY:	all test wc clean
