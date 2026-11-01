CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra

.PHONY: all test clean

all: test

test_public: kv.cc test_public.cc kv.h
	$(CXX) $(CXXFLAGS) -o $@ kv.cc test_public.cc

test: test_public
	./test_public

clean:
	rm -f test_public
