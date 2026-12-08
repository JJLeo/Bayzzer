#!/usr/bin/env bash
# Launch Bayzzer fuzzing on an instrumented binary.
#
# Usage:
#   bayzzer-fuzz.sh -b <binary> -i <seed_dir> -o <out_dir> [options] [-- <target args>]
#
# Options:
#   -b, --binary <path>     Path to Bayzzer-instrumented binary (required)
#   -t, --tmp-dir <path>    Path to TMP_<name> directory (default: <dir_of_binary>/TMP_<basename>)
#   -i, --input <dir>       Initial seed corpus directory (required)
#   -o, --output <dir>      Fuzzer output directory (required)
#   -m, --mem <limit>       Memory limit for afl-fuzz (default: none)
#   -T, --timeout <ms>      Execution timeout for afl-fuzz (default: 1000+)
#   -V, --duration <sec>    Optional max fuzzing duration in seconds (passed to afl-fuzz -V)
#   -x, --dict <file>       Optional dictionary file for afl-fuzz
#   --stdin                 Pass input via stdin instead of @@ file argument
#   -h, --help              Show this help

set -euo pipefail

usage() {
  sed -n '2,18p' "$0" | sed 's/^# \{0,1\}//'
}

BINARY=""
TMP_DIR_ARG=""
IN_DIR=""
OUT_DIR=""
MEM_LIMIT="none"
TIMEOUT="1000+"
DURATION=""
DICT=""
USE_STDIN=0
TARGET_ARGS=()

while [[ $# -gt 0 ]]; do
  case "$1" in
    -b|--binary) BINARY="$2"; shift 2 ;;
    -t|--tmp-dir) TMP_DIR_ARG="$2"; shift 2 ;;
    -i|--input) IN_DIR="$2"; shift 2 ;;
    -o|--output) OUT_DIR="$2"; shift 2 ;;
    -m|--mem) MEM_LIMIT="$2"; shift 2 ;;
    -T|--timeout) TIMEOUT="$2"; shift 2 ;;
    -V|--duration) DURATION="$2"; shift 2 ;;
    -x|--dict) DICT="$2"; shift 2 ;;
    --stdin) USE_STDIN=1; shift ;;
    -h|--help) usage; exit 0 ;;
    --) shift; TARGET_ARGS=("$@"); break ;;
    *) echo "[Bayzzer] ERROR: Unknown option: $1" >&2; usage; exit 1 ;;
  esac
done

if [[ -z "$BINARY" || -z "$IN_DIR" || -z "$OUT_DIR" ]]; then
  echo "[Bayzzer] ERROR: -b, -i, and -o are required." >&2
  usage
  exit 1
fi

BINARY="$(realpath "$BINARY")"
IN_DIR="$(realpath "$IN_DIR")"
mkdir -p "$OUT_DIR"
OUT_DIR="$(realpath "$OUT_DIR")"

if [[ -z "$TMP_DIR_ARG" ]]; then
  TMP_DIR_ARG="$(dirname "$BINARY")/TMP_$(basename "$BINARY")"
fi
TMP_DIR_ARG="$(realpath "$TMP_DIR_ARG")"

if [[ ! -d "$TMP_DIR_ARG" || ! -f "$TMP_DIR_ARG/factor-graph.causal_fg" ]]; then
  echo "[Bayzzer] ERROR: Invalid TMP_DIR (missing factor-graph.causal_fg): $TMP_DIR_ARG" >&2
  exit 1
fi

BAYZZER_HOME="${BAYZZER_HOME:-/opt/bayzzer}"

export TMP_DIR="$TMP_DIR_ARG"
export AFL_NO_AFFINITY="${AFL_NO_AFFINITY:-1}"
export AFL_SKIP_CRASHES="${AFL_SKIP_CRASHES:-1}"
export AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES="${AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES:-1}"
export AFL_SKIP_CPUFREQ="${AFL_SKIP_CPUFREQ:-1}"
export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0:abort_on_error=1:symbolize=0:allocator_may_return_null=1}"

AFL_ARGS=(-i "$IN_DIR" -o "$OUT_DIR" -m "$MEM_LIMIT" -t "$TIMEOUT" -D)
if [[ -n "$DURATION" ]]; then
  AFL_ARGS+=(-V "$DURATION")
fi
if [[ -n "$DICT" ]]; then
  AFL_ARGS+=(-x "$DICT")
fi

if [[ ${#TARGET_ARGS[@]} -eq 0 && "$USE_STDIN" -eq 0 ]]; then
  TARGET_ARGS=("@@")
fi

echo "[Bayzzer] Starting afl-fuzz..."
echo "  Binary : $BINARY ${TARGET_ARGS[*]:-}"
echo "  TMP_DIR: $TMP_DIR"
echo "  Seeds  : $IN_DIR"
echo "  Output : $OUT_DIR"

exec "$BAYZZER_HOME/afl-fuzz" "${AFL_ARGS[@]}" -- "$BINARY" "${TARGET_ARGS[@]}"
