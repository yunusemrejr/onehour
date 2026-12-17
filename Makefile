# One Hour - build
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -pipe -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fno-exceptions -fno-rtti
LDFLAGS  ?=

# SDL2: use the system dev package when present, otherwise the vendored headers + the runtime library
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null)
SDL_LIBS   := $(shell pkg-config --libs sdl2 2>/dev/null)
ifeq ($(SDL_LIBS),)
  SDL_CFLAGS := -Ithird_party/SDL2/include -D_REENTRANT
  SDL_SO     := $(firstword $(wildcard /usr/lib/x86_64-linux-gnu/libSDL2-2.0.so.0 /usr/lib/x86_64-linux-gnu/sdl2-classic/libSDL2-2.0.so.0 /usr/lib/libSDL2-2.0.so.0 /usr/lib64/libSDL2-2.0.so.0))
  ifeq ($(SDL_SO),)
    SDL_LIBS := -lSDL2
  else
    SDL_LIBS := $(SDL_SO)
  endif
endif

SRC := $(wildcard src/*.cpp)
BUILD_DIR ?= build
OBJ := $(patsubst src/%.cpp,$(BUILD_DIR)/%.o,$(SRC))
BIN := $(BUILD_DIR)/onehour

.DELETE_ON_ERROR:

all: $(BIN)

$(BIN): $(OBJ)
	trap 'rm -f $@.tmp.$$$$' EXIT; trap 'rm -f $@.tmp.$$$$; exit 130' INT; trap 'rm -f $@.tmp.$$$$; exit 143' TERM; $(CXX) $(CXXFLAGS) -o $@.tmp.$$$$ $(OBJ) $(SDL_LIBS) $(LDFLAGS) -lm && mv -f $@.tmp.$$$$ $@

# Rebuild legacy objects once before relying on compiler-generated header dependencies.
-include $(OBJ:.o=.d)

$(BUILD_DIR)/%.o: src/%.cpp Makefile | $(BUILD_DIR)
	trap 'rm -f $@.tmp.$$$$ $(@:.o=.d).tmp.$$$$' EXIT; trap 'rm -f $@.tmp.$$$$ $(@:.o=.d).tmp.$$$$; exit 130' INT; trap 'rm -f $@.tmp.$$$$ $(@:.o=.d).tmp.$$$$; exit 143' TERM; $(CXX) $(CXXFLAGS) $(SDL_CFLAGS) -MMD -MP -MF $(@:.o=.d).tmp.$$$$ -MT $@ -c $< -o $@.tmp.$$$$ && mv -f $(@:.o=.d).tmp.$$$$ $(@:.o=.d) && mv -f $@.tmp.$$$$ $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all clean
