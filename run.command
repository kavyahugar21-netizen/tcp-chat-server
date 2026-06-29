#!/usr/bin/env bash
# =============================================================================
# run.command — DOUBLE-CLICKABLE launcher for macOS.
#
# macOS Finder treats a ".command" file as an executable: double-clicking it
# opens Terminal and runs it. This wrapper simply jumps into the project folder
# and hands off to run.sh (which does the real build + run work).
#
# (One-time setup if double-click is blocked: right-click -> Open the first
#  time, or run `chmod +x run.command` in Terminal.)
# =============================================================================

cd "$(dirname "$0")"   # the folder this file lives in
exec ./run.sh "$@"     # run the shared POSIX launcher, passing any arguments
