#!/usr/bin/env bash
# =============================================================================
# run.sh — clickable launcher for macOS & Linux.
#
# What it does, automatically:
#   1. Moves into this project's folder (so it works no matter where it's run).
#   2. Detects the OS just to print it.
#   3. Builds the project — uses `make` if available, otherwise compiles
#      directly with cc/gcc (so it works even without make installed).
#   4. Starts the chat server.
#
# Usage:
#   ./run.sh            # build + run on default port 8080
#   ./run.sh 9000       # build + run on port 9000
#
# (On Linux you can usually double-click and choose "Run in Terminal".
#  On macOS, double-click run.command instead — it calls this script.)
# =============================================================================

set -e   # stop immediately if any command fails

# cd into the directory this script lives in, even if launched from elsewhere.
cd "$(dirname "$0")"

echo "=== TCP Chat Server launcher ==="
echo "Detected OS: $(uname -s)"   # e.g. "Darwin" (macOS) or "Linux"
echo

# ----- Step 1: build ---------------------------------------------------------
if command -v make >/dev/null 2>&1; then
    echo "Building with make..."
    make
else
    echo "make not found — compiling directly with a C compiler..."
    CC="${CC:-cc}"                 # use $CC if set, else the system default cc
    mkdir -p build
    "$CC" -Wall -Wextra -Iinclude -std=c11 -o build/server src/server.c
    "$CC" -Wall -Wextra -Iinclude -std=c11 -o build/client src/client.c
fi

# ----- Step 2: run -----------------------------------------------------------
PORT="${1:-8080}"                  # first argument, or 8080 if none given
echo
echo "Starting server on port $PORT ..."
echo "In ANOTHER terminal, connect a client with:"
echo "    ./build/client 127.0.0.1 $PORT"
echo "(or: nc 127.0.0.1 $PORT). Press Ctrl+C here to stop the server."
echo
exec ./build/server "$PORT"        # replace this shell with the server process
