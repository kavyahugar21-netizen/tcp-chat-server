# =============================================================================
# Makefile — cross-platform build automation for the TCP Chat Server.
#
# Works on macOS, Linux, and Windows (via MSYS2/MinGW, where `make` and `gcc`
# are available). Run it from this folder:
#
#     make            # builds both server and client into ./build/
#     make run        # build, then start the server on the default port
#     make clean      # delete everything in ./build/
#
# NOTE: the indented "recipe" lines below MUST start with a real TAB character,
# not spaces. That is a hard rule of the make tool.
# =============================================================================

# --- Compiler & flags (comments on their own lines: no stray trailing spaces) -
CC := cc
CFLAGS := -Wall -Wextra -Iinclude -std=c11
BUILD := build

# --- Platform detection -------------------------------------------------------
# make sets the OS variable to "Windows_NT" on Windows. We use that to add the
# Winsock library and an .exe suffix only when building on Windows.
ifeq ($(OS),Windows_NT)
	LDLIBS := -lws2_32
	EXE := .exe
else
	LDLIBS :=
	EXE :=
endif

# --- Default target: build everything ----------------------------------------
all: $(BUILD)/server$(EXE) $(BUILD)/client$(EXE)

# How to build the server. $@ = target name; $(LDLIBS) links Winsock on Windows.
$(BUILD)/server$(EXE): src/server.c include/server.h include/netcompat.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ src/server.c $(LDLIBS)

# How to build the client.
$(BUILD)/client$(EXE): src/client.c include/netcompat.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ src/client.c $(LDLIBS)

# Create the build directory if it does not exist yet.
$(BUILD):
	mkdir -p $(BUILD)

# --- Convenience targets ------------------------------------------------------
# `make run` builds then launches the server.
run: $(BUILD)/server$(EXE)
	./$(BUILD)/server$(EXE)

# `make clean` removes all build artifacts.
clean:
	rm -rf $(BUILD)

# Targets that are NOT real files, so make never confuses them with filenames.
.PHONY: all run clean
