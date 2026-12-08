#!/usr/bin/env bash
# Instrument an ASan-enabled whole-program LLVM 12 bitcode file (.bc)
# and build a Bayzzer-ready fuzzing binary + TMP_DIR metadata.
#
# Usage:
#   bayzzer-instrument.sh <input.bc> <output_dir> [options]
#
# Options:
#   --name <bin_name>       Output binary name (default: basename of input.bc)
#   --cxx                   Link with C++ frontend (afl-fish-fast++)
#   --ldflags "<flags>"     Additional linker flags (e.g., "-lm -lz -lpthread")
#   --help                  Show this message

set -euo pipefail

usage() {
  sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
}

if [[ $# -lt 2 ]] || [[ "${1:-}" == "-h" ]] || [[ "${1:-}" == "--help" ]]; then
  usage
  exit 1
fi

INPUT_BC="$(realpath "$1")"
OUT_DIR="$(mkdir -p "$2" && realpath "$2")"
shift 2

BIN_NAME=""
USE_CXX=0
EXTRA_LDFLAGS="-ldl -lpthread -lm -lrt"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --name)
      BIN_NAME="$2"
      shift 2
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
    *)
      echo "[Bayzzer] ERROR: Unknown option: $1" >&2
      usage
      exit 1
      ;;
  esac
done

if [[ ! -f "$INPUT_BC" ]]; then
  echo "[Bayzzer] ERROR: Bitcode file not found: $INPUT_BC" >&2
  exit 1
fi

if [[ -z "$BIN_NAME" ]]; then
  BIN_NAME="$(basename "$INPUT_BC")"
  BIN_NAME="${BIN_NAME%.0.5.precodegen.bc}"
  BIN_NAME="${BIN_NAME%.bc}"
fi

BAYZZER_HOME="${BAYZZER_HOME:-/opt/bayzzer}"
if [[ ! -f "$BAYZZER_HOME/afl-fish-pass.so" ]]; then
  echo "[Bayzzer] ERROR: afl-fish-pass.so not found in BAYZZER_HOME=$BAYZZER_HOME" >&2
  exit 1
fi

# Locate ASan static runtime matching clang-12
ASAN_RT="${BAYZZER_ASAN_RT:-}"
if [[ -z "$ASAN_RT" ]]; then
  CLANG_BIN="${AFL_CC:-clang}"
  RES_DIR="$("$CLANG_BIN" -print-resource-dir 2>/dev/null || true)"
  if [[ -n "$RES_DIR" && -f "$RES_DIR/lib/linux/libclang_rt.asan-x86_64.a" ]]; then
    ASAN_RT="$RES_DIR/lib/linux/libclang_rt.asan-x86_64.a"
  else
    ASAN_RT="$(find /usr/lib/llvm-12 /llvm/build/lib -name 'libclang_rt.asan-x86_64.a' 2>/dev/null | head -n 1 || true)"
  fi
fi

if [[ -z "$ASAN_RT" || ! -f "$ASAN_RT" ]]; then
  echo "[Bayzzer] ERROR: Could not locate libclang_rt.asan-x86_64.a. Set BAYZZER_ASAN_RT." >&2
  exit 1
fi

ASAN_CXX_RT=""
if [[ "$USE_CXX" -eq 1 ]]; then
  CANDIDATE="$(dirname "$ASAN_RT")/libclang_rt.asan_cxx-x86_64.a"
  if [[ -f "$CANDIDATE" ]]; then
    ASAN_CXX_RT="$CANDIDATE"
  fi
fi

TMP_DIR="$OUT_DIR/TMP_${BIN_NAME}"
WORK_DIR="$OUT_DIR/.work_${BIN_NAME}"
rm -rf "$TMP_DIR" "$WORK_DIR"
mkdir -p "$TMP_DIR" "$WORK_DIR"

cp "$INPUT_BC" "$WORK_DIR/input.bc"

echo "[Bayzzer] [1/5] Running FishFuzz rename, coverage, and analysis passes..."
opt -load "$BAYZZER_HOME/afl-fish-pass.so" -test -outdir="$TMP_DIR" -pmode=rename \
  "$WORK_DIR/input.bc" -o "$WORK_DIR/rename.bc"

opt -load "$BAYZZER_HOME/SanitizerCoveragePCGUARD.so" -cov \
  "$WORK_DIR/rename.bc" -o "$WORK_DIR/cov.bc"

opt -load "$BAYZZER_HOME/afl-fish-pass.so" -test -outdir="$TMP_DIR" -pmode=aonly \
  "$WORK_DIR/rename.bc" -o "$WORK_DIR/temp.bc"

echo "[Bayzzer] [2/5] Running SVF-taint to construct Bayesian factor graph..."
cp "$WORK_DIR/rename.bc" "$TMP_DIR/rename.bc"
(
  cd "$TMP_DIR"
  if ! svf-ex rename.bc; then
    echo "[Bayzzer] ERROR: svf-ex failed. Ensure the input bitcode was compiled with -fsanitize=address." >&2
    exit 1
  fi
)

if [[ ! -s "$TMP_DIR/factor-graph.causal_fg" || ! -s "$TMP_DIR/identifer.out" ]]; then
  echo "[Bayzzer] ERROR: SVF-taint did not produce factor-graph.causal_fg / identifer.out." >&2
  exit 1
fi

echo "[Bayzzer] [3/5] Generating callgraph and static CFG/CG distances..."
mkdir -p "$TMP_DIR/dot-files"
(
  cd "$WORK_DIR"
  opt -dot-callgraph input.bc -o /dev/null
  mv input.bc.callgraph.dot "$TMP_DIR/dot-files/callgraph.dot"
)
python3 "$BAYZZER_HOME/scripts/gen_initial_distance.py" "$TMP_DIR"

echo "[Bayzzer] [4/5] Building final instrumented fuzzing binary..."
COMPILER="$BAYZZER_HOME/afl-fish-fast"
if [[ "$USE_CXX" -eq 1 ]]; then
  COMPILER="$BAYZZER_HOME/afl-fish-fast++"
fi

# shellcheck disable=SC2086
AFL_PATH="$BAYZZER_HOME" "$COMPILER" \
  -pmode=fonly \
  -funcid="$TMP_DIR/funcid.csv" \
  -outdir="$TMP_DIR" \
  "$WORK_DIR/cov.bc" \
  -o "$OUT_DIR/$BIN_NAME" \
  $EXTRA_LDFLAGS \
  $ASAN_CXX_RT \
  "$ASAN_RT"

echo "[Bayzzer] [5/5] Cleaning temporary bitcode workdir..."
rm -rf "$WORK_DIR"

echo "[Bayzzer] Done!"
echo "  Binary : $OUT_DIR/$BIN_NAME"
echo "  TMP_DIR: $TMP_DIR"
echo "  Targets: $(wc -l < "$TMP_DIR/dbg_bug.csv" 2>/dev/null || echo 0) ASan alarm sites"
echo ""
echo "Run fuzzing with:"
echo "  bayzzer-fuzz.sh -b $OUT_DIR/$BIN_NAME -t $TMP_DIR -i <seed_dir> -o <out_dir>"
