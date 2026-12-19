.RECIPEPREFIX := >

PS5_CXX ?= $(PS5_PAYLOAD_SDK)/bin/prospero-clang++
AR ?= ar
HOST_CXX ?= c++
CXXFLAGS ?= -O2 -Wall -Wextra
CPPFLAGS += -Iinclude

LIBRARY = lib/libps5-overlay.a
OBJECT = build/ps5-overlay.o

.PHONY: all clean host-test
all: $(LIBRARY)

$(OBJECT): src/ps5-overlay.cpp include/ps5-overlay.hpp
>mkdir -p build
>$(PS5_CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC -c $< -o $@

$(LIBRARY): $(OBJECT)
>mkdir -p lib
>$(AR) rcs $@ $<

host-test: build/host-test
>./build/host-test

build/host-test: src/ps5-overlay.cpp tests/MockPui.cpp examples/demo.cpp include/ps5-overlay.hpp
>mkdir -p build
>$(HOST_CXX) $(CPPFLAGS) -std=c++20 -Wall -Wextra -Werror src/ps5-overlay.cpp tests/MockPui.cpp examples/demo.cpp -o $@

clean:
>rm -f $(OBJECT) $(LIBRARY) build/host-test
