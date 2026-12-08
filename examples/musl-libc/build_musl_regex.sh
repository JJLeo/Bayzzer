#!/usr/bin/env bash
# Build a Bayzzer-instrumented fuzzing binary for musl libc's regex engine.
#
# Usage:
#   build_musl_regex.sh [musl_src_dir] [output_dir]
#
# If musl_src_dir is omitted, downloads musl-1.2.5 automatically into ./musl-1.2.5.

set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MUSL_SRC="${1:-$DIR/musl-1.2.5}"
OUT_DIR="${2:-$DIR/build}"

if [[ ! -d "$MUSL_SRC/src/regex" ]]; then
  echo "[musl] Downloading musl-1.2.5 into $MUSL_SRC..."
  mkdir -p "$(dirname "$MUSL_SRC")"
  TMP_TGZ="$(mktemp /tmp/musl-XXXXXX.tar.gz)"
  curl -fsSL "https://musl.libc.org/releases/musl-1.2.5.tar.gz" -o "$TMP_TGZ"
  mkdir -p "$MUSL_SRC"
  tar -xzf "$TMP_TGZ" -C "$MUSL_SRC" --strip-components=1
  rm -f "$TMP_TGZ"
fi

MUSL_SRC="$(realpath "$MUSL_SRC")"
mkdir -p "$OUT_DIR"
OUT_DIR="$(realpath "$OUT_DIR")"

# Generate musl internal headers (obj/include/bits/alltypes.h, etc.)
if [[ ! -f "$MUSL_SRC/obj/include/bits/alltypes.h" ]]; then
  echo "[musl] Configuring musl to generate arch headers..."
  (
    cd "$MUSL_SRC"
    CC=clang ./configure --target=x86_64-linux-musl >/dev/null
    make obj/include/bits/alltypes.h obj/include/bits/syscall.h obj/src/internal/version.h >/dev/null
  )
fi

OBJ_DIR="$OUT_DIR/.musl_objs"
rm -rf "$OBJ_DIR"
mkdir -p "$OBJ_DIR"

# Compile selected musl subsystem C files to LTO+ASan LLVM bitcode objects.
# Rename exported libc symbols with -D so they do not collide with host glibc / ASan runtime.
MUSL_CFLAGS=(
  -g -O1 -fno-omit-frame-pointer
  -fsanitize=address
  -flto
  -fno-builtin
  -D_XOPEN_SOURCE=700
  -Dregcomp=musl_regcomp
  -Dregexec=musl_regexec
  -Dregfree=musl_regfree
  -Dregerror=musl_regerror
  -I"$MUSL_SRC/arch/x86_64"
  -I"$MUSL_SRC/arch/generic"
  -I"$MUSL_SRC/obj/src/internal"
  -I"$MUSL_SRC/src/include"
  -I"$MUSL_SRC/src/internal"
  -I"$MUSL_SRC/obj/include"
  -I"$MUSL_SRC/include"
  -Wno-unused-command-line-argument
  -Wno-ignored-attributes
)

echo "[musl] Compiling musl regex subsystem to ASan+LTO bitcode..."
for src in tre-mem.c regcomp.c regexec.c regerror.c; do
  clang "${MUSL_CFLAGS[@]}" -c "$MUSL_SRC/src/regex/$src" -o "$OBJ_DIR/${src%.c}.o"
done

# Link musl bitcode objects + libFuzzer harness + Bayzzer driver, then instrument with Bayzzer
bayzzer-compile-harness.sh \
  -o "$OUT_DIR" \
  -n musl_regex \
  --libfuzzer \
  -- "$DIR/harness_regex.c" \
     "$OBJ_DIR/tre-mem.o" \
     "$OBJ_DIR/regcomp.o" \
     "$OBJ_DIR/regexec.o" \
     "$OBJ_DIR/regerror.o"

rm -rf "$OBJ_DIR"

echo ""
echo "[musl] Ready to fuzz! Run:"
echo "  bayzzer-fuzz.sh -b $OUT_DIR/musl_regex -t $OUT_DIR/TMP_musl_regex -i $DIR/seeds -o $DIR/out"
