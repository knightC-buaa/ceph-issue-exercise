CXX ?= g++
CXXFLAGS ?= -std=c++17 -O0 -g -Wall -Wextra

.PHONY: all test clean

all: test

test_public: kv.cc test_public.cc kv.h test_fixture.h ../common/test_util.h
	$(CXX) $(CXXFLAGS) -o $@ kv.cc test_public.cc

test: test_public
	./test_public

clean:
	rm -f test_public
