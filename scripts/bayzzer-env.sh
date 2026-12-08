#!/usr/bin/env bash
# Print shell export statements to configure a C/C++ build system (Autotools/CMake/Make)
# for Bayzzer Stage-1 LTO+ASan bitcode generation.
#
# Usage:
#   eval "$(bayzzer-env.sh)"
#   ./configure --disable-shared && make -j$(nproc)
#   # Then run bayzzer-instrument.sh on the generated <bin>.0.5.precodegen.bc

cat <<'EOF'
export CC="clang -g -fno-omit-frame-pointer -Wno-error -fsanitize=address -flto -fuse-ld=gold -Wl,-plugin-opt=save-temps -Wno-unused-command-line-argument"
export CXX="clang++ -g -fno-omit-frame-pointer -Wno-error -fsanitize=address -flto -fuse-ld=gold -Wl,-plugin-opt=save-temps -Wno-unused-command-line-argument"
export AR="llvm-ar"
export RANLIB="llvm-ranlib"
export NM="llvm-nm"
export ASAN_OPTIONS="detect_leaks=0"
EOF
