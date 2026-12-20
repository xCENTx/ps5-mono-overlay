.RECIPEPREFIX := >
PS5_CXX ?= $(PS5_PAYLOAD_SDK)/bin/prospero-clang++
AR ?= ar
HOST_CXX ?= c++
CXXFLAGS ?= -O2 -Wall -Wextra
CPPFLAGS += -Iinclude
include ps5-mono-overlay.mk

LIBRARY = lib/libps5-overlay.a
NATIVE = lib/libps5-overlay-native.a
SOURCES = $(shell find host src include -type f)
.PHONY: all native demo controller-demo lifecycle-demo host-test clean
all: $(LIBRARY)

$(LIBRARY): $(SOURCES) Makefile
>AR="$(AR)" bash host/build.sh

# Advanced mode: an application already supplies the UI thread and Mono runtime.
native: $(NATIVE)
$(NATIVE): src/ps5-overlay.cpp include/ps5-overlay.hpp
>mkdir -p lib build
>$(PS5_CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC -c $< -o build/native.o
>$(AR) rcs $@ build/native.o

demo: bin/NightFyreOverlayDemo.elf
bin/NightFyreOverlayDemo.elf: examples/standalone.cpp $(LIBRARY)
>mkdir -p bin
>$(PS5_CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $< $(LIBRARY) $(NF_OVERLAY_LIBS) -o $@

controller-demo: bin/NightFyreControllerDemo.elf
bin/NightFyreControllerDemo.elf: examples/controller.cpp examples/controller-menu.hpp $(LIBRARY)
>mkdir -p bin
>$(PS5_CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $< $(LIBRARY) $(NF_OVERLAY_LIBS) -o $@

lifecycle-demo: bin/NightFyreLifecycleDemo.elf
bin/NightFyreLifecycleDemo.elf: examples/lifecycle.cpp $(LIBRARY)
>mkdir -p bin
>$(PS5_CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $< $(LIBRARY) $(NF_OVERLAY_LIBS) -o $@

host-test: build/host-test
>./build/host-test
build/host-test: src/ps5-overlay.cpp tests/MockPui.cpp examples/demo.cpp include/ps5-overlay.hpp src/Wire.hpp src/ClientFrame.hpp src/InputTracker.hpp src/FocusLease.hpp src/Lifecycle.hpp host/HostSession.hpp host/PadReader.hpp examples/controller-menu.hpp
>mkdir -p build
>$(HOST_CXX) $(CPPFLAGS) -std=c++20 -Wall -Wextra -Werror src/ps5-overlay.cpp tests/MockPui.cpp examples/demo.cpp -o $@

clean:
>rm -f $(LIBRARY) $(NATIVE) build/native.o build/host-test bin/NightFyreOverlayDemo.elf bin/NightFyreControllerDemo.elf bin/NightFyreLifecycleDemo.elf
