#!/usr/bin/env bash
# One-step compiler + Bayzzer instrumentation helper for C/C++ harnesses & libraries
# (including musl libc targets and LLVMFuzzerTestOneInput harnesses).
#
# Usage:
#   bayzzer-compile-harness.sh -o <output_dir> -n <bin_name> [options] -- <src/obj/archive files & compiler flags>
#
# Options:
#   -o, --out <dir>         Output directory for binary + TMP_<name> (required)
#   -n, --name <name>       Target binary name (required)
#   --libfuzzer             Link built-in LLVMFuzzerTestOneInput driver (bayzzer-driver.c)
#   --cxx                   Use clang++ / afl-fish-fast++ (for C++ targets)
#   --ldflags "<flags>"     Extra flags for final link step (default: "-ldl -lpthread -lm -lrt")
#   -h, --help              Show this help
#
# Example (standalone C harness):
#   bayzzer-compile-harness.sh -o /work/out -n my_harness -- harness.c libtarget.a -I/path/to/inc
#
# Example (LLVMFuzzerTestOneInput harness):
#   bayzzer-compile-harness.sh -o /work/out -n musl_regex --libfuzzer -- harness.c regcomp.c regexec.c -I./include

set -euo pipefail

usage() {
  sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'
}

OUT_DIR=""
BIN_NAME=""
USE_LIBFUZZER=0
USE_CXX=0
EXTRA_LDFLAGS="-ldl -lpthread -lm -lrt"
COMPILE_ARGS=()

while [[ $# -gt 0 ]]; do
  case "$1" in
    -o|--out)
      OUT_DIR="$2"
      shift 2
      ;;
    -n|--name)
      BIN_NAME="$2"
      shift 2
      ;;
    --libfuzzer)
      USE_LIBFUZZER=1
      shift
      ;;
    --cxx)
      USE_CXX=1
      shift
      ;;
    --ldflags)
      EXTRA_LDFLAGS="$2"
      shift 2
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    --)
      shift
      COMPILE_ARGS=("$@")
      break
      ;;
    *)
      COMPILE_ARGS+=("$1")
      shift
      ;;
  esac
done

if [[ -z "$OUT_DIR" || -z "$BIN_NAME" || ${#COMPILE_ARGS[@]} -eq 0 ]]; then
  echo "[Bayzzer] ERROR: -o, -n, and source files are required." >&2
  usage
  exit 1
fi

BAYZZER_HOME="${BAYZZER_HOME:-/opt/bayzzer}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$OUT_DIR"
OUT_DIR="$(realpath "$OUT_DIR")"

STAGE_DIR="$OUT_DIR/.stage_${BIN_NAME}"
rm -rf "$STAGE_DIR"
mkdir -p "$STAGE_DIR"

DRIVER_ARGS=()
if [[ "$USE_LIBFUZZER" -eq 1 ]]; then
  DRIVER_C="$SCRIPT_DIR/bayzzer-driver.c"
  if [[ ! -f "$DRIVER_C" ]]; then
    DRIVER_C="$BAYZZER_HOME/scripts/bayzzer-driver.c"
  fi
  DRIVER_ARGS+=("$DRIVER_C")
fi

COMPILER="clang"
INST_EXTRA=()
if [[ "$USE_CXX" -eq 1 ]]; then
  COMPILER="clang++"
  INST_EXTRA+=("--cxx")
fi

echo "[Bayzzer] Compiling harness + target with ASan + LTO save-temps..."
"$COMPILER" \
  -g -O1 -fno-omit-frame-pointer -Wno-error \
  -fsanitize=address \
  -flto -fuse-ld=gold -Wl,-plugin-opt=save-temps \
  -Wno-unused-command-line-argument \
  "${DRIVER_ARGS[@]}" \
  "${COMPILE_ARGS[@]}" \
  -o "$STAGE_DIR/$BIN_NAME"

BC_FILE="$STAGE_DIR/${BIN_NAME}.0.5.precodegen.bc"
if [[ ! -f "$BC_FILE" ]]; then
  BC_FILE="$(find "$STAGE_DIR" -maxdepth 2 -name '*.0.5.precodegen.bc' | head -n 1 || true)"
fi

if [[ -z "$BC_FILE" || ! -f "$BC_FILE" ]]; then
  echo "[Bayzzer] ERROR: Expected LTO bitcode *.0.5.precodegen.bc not found in $STAGE_DIR" >&2
  exit 1
fi

"$SCRIPT_DIR/bayzzer-instrument.sh" "$BC_FILE" "$OUT_DIR" \
  --name "$BIN_NAME" \
  --ldflags "$EXTRA_LDFLAGS" \
  "${INST_EXTRA[@]}"

rm -rf "$STAGE_DIR"
