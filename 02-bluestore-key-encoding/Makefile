CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra

.PHONY: all test clean

all: test

test_public: key_codec.cc test_public.cc key_codec.h test_fixture.h ../common/test_util.h
	$(CXX) $(CXXFLAGS) -o $@ key_codec.cc test_public.cc

test: test_public
	./test_public

clean:
	rm -f test_public
