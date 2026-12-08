#!/usr/bin/env bash
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${1:-$DIR/build}"
OUT_DIR="${2:-$DIR/out}"
DURATION="${3:-30}"

mkdir -p "$BUILD_DIR" "$OUT_DIR"

bayzzer-compile-harness.sh \
  -o "$BUILD_DIR" \
  -n simple_harness \
  --libfuzzer \
  -- "$DIR/harness.c" "$DIR/lib.c"

bayzzer-fuzz.sh \
  -b "$BUILD_DIR/simple_harness" \
  -t "$BUILD_DIR/TMP_simple_harness" \
  -i "$DIR/seeds" \
  -o "$OUT_DIR" \
  -V "$DURATION"
