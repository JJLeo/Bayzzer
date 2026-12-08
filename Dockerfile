# Multi-stage Dockerfile for Bayzzer (POPL 2026)
# Produces a slim, self-contained runtime image (~1.2 GB instead of 10+ GB)
# containing Bayzzer, SVF-taint (svf-ex), libDAI (bingo_wrapper), LLVM 12 toolchain,
# and helper scripts for fuzzing C/C++ programs and libraries (including musl libc).

# ==============================================================================
# Stage 1: Builder (builds libDAI, SVF-taint, and Bayzzer)
# ==============================================================================
FROM ubuntu:20.04 AS builder

ARG DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    ca-certificates \
    clang-12 \
    cmake \
    curl \
    git \
    libboost-dev \
    libboost-graph-dev \
    libboost-program-options-dev \
    libgmp-dev \
    libjsoncpp-dev \
    libncurses5-dev \
    lld-12 \
    llvm-12 \
    llvm-12-dev \
    llvm-12-tools \
    ninja-build \
    python3 \
    python3-dev \
    unzip \
    wget \
    xz-utils \
    zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*

# Make LLVM 12 tools available under unversioned names, and install CMake >= 3.20
RUN for tool in clang clang++ opt llc llvm-config llvm-link llvm-ar llvm-ranlib llvm-nm llvm-dis llvm-as llvm-objcopy; do \
      if [ -x "/usr/bin/${tool}-12" ]; then \
        ln -sf "/usr/bin/${tool}-12" "/usr/local/bin/${tool}"; \
      fi; \
    done \
    && curl -fsSL "https://github.com/Kitware/CMake/releases/download/v3.28.3/cmake-3.28.3-linux-x86_64.tar.gz" \
       | tar -xz --strip-components=1 -C /usr/local

# 1. Build libDAI (bingo_wrapper)
COPY libdai /src/libdai
WORKDIR /src/libdai
RUN cmake -B build -S . \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX=/opt/bayzzer \
    && cmake --build build -j"$(nproc)" --target bingo_wrapper \
    && mkdir -p /opt/bayzzer/bin \
    && cp build/bingo_wrapper /opt/bayzzer/bin/bingo_wrapper

# 2. Build SVF-taint (svf-ex + extapi.bc) using pinned LLVM 14.0.0 & Z3 4.8.8 prebuilts
WORKDIR /src/svf-deps
RUN curl -fsSL "https://github.com/llvm/llvm-project/releases/download/llvmorg-14.0.0/clang+llvm-14.0.0-x86_64-linux-gnu-ubuntu-18.04.tar.xz" -o llvm.tar.xz \
    && mkdir -p llvm-14.0.0.obj \
    && tar -xf llvm.tar.xz -C llvm-14.0.0.obj --strip-components 1 \
    && rm -f llvm.tar.xz \
    && curl -fsSL "https://github.com/Z3Prover/z3/releases/download/z3-4.8.8/z3-4.8.8-x64-ubuntu-16.04.zip" -o z3.zip \
    && unzip -q z3.zip \
    && mv z3-* z3.obj \
    && rm -f z3.zip

COPY svf-taint /src/svf-taint
WORKDIR /src/svf-taint
RUN LLVM_DIR=/src/svf-deps/llvm-14.0.0.obj \
    Z3_DIR=/src/svf-deps/z3.obj \
    cmake -G Ninja \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX=/opt/bayzzer \
      -DSVF_ENABLE_ASSERTIONS=ON \
      -DBUILD_SHARED_LIBS=OFF \
      -S /src/svf-taint -B /src/svf-taint/Release-build \
    && cmake --build /src/svf-taint/Release-build -j"$(nproc)" --target svf-ex gen_extapi_ir \
    && mkdir -p /opt/bayzzer/bin /opt/bayzzer/lib /opt/bayzzer/include/svf/SVF-LLVM \
    && cp /src/svf-taint/Release-build/bin/svf-ex /opt/bayzzer/bin/svf-ex \
    && cp /src/svf-taint/Release-build/svf-llvm/extapi.bc /opt/bayzzer/include/svf/SVF-LLVM/extapi.bc \
    && cp -a /src/svf-deps/z3.obj/bin/libz3.so* /opt/bayzzer/lib/

# 3. Build Bayzzer (fuzzer, LLVM passes, runtime objects, dyncfg/dis_calc)
COPY bayzzer /src/bayzzer
WORKDIR /src/bayzzer
ENV NO_ARCH_OPT=1
ENV LLVM_CONFIG=llvm-config-12
RUN make -j"$(nproc)" afl-fuzz afl-showmap afl-tmin afl-analyze afl-gotcpu afl-as as \
    && make -f GNUmakefile.llvm -j"$(nproc)" \
       ./afl-cc ./afl-compiler-rt.o ./afl-compiler-rt-64.o \
       ./afl-fish-fast ./afl-fish-pass.so ./SanitizerCoveragePCGUARD.so \
       ./afl-llvm-pass.so \
    && ln -sf afl-fish-fast afl-fish-fast++ \
    && make -C dyncfg -j"$(nproc)" \
    && mkdir -p /opt/bayzzer/dyncfg /opt/bayzzer/scripts \
    && cp -a \
       afl-fuzz afl-showmap afl-tmin afl-analyze afl-gotcpu afl-as as \
       afl-cc afl-c++ afl-fish-fast afl-fish-fast++ \
       afl-fish-pass.so SanitizerCoveragePCGUARD.so afl-llvm-pass.so \
       afl-compiler-rt.o afl-compiler-rt-64.o \
       /opt/bayzzer/ \
    && cp -a dyncfg/dis_calc /opt/bayzzer/dyncfg/ \
    && cp -a scripts/gen_initial_distance.py /opt/bayzzer/scripts/

# ==============================================================================
# Stage 2: Slim Runtime Image
# ==============================================================================
FROM ubuntu:20.04 AS runtime

ARG DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    autoconf \
    automake \
    build-essential \
    ca-certificates \
    clang-12 \
    cmake \
    curl \
    git \
    libboost-graph1.71.0 \
    libboost-program-options1.71.0 \
    libgmp10 \
    libjsoncpp1 \
    libpython3.8 \
    libtool \
    lld-12 \
    llvm-12 \
    llvm-12-dev \
    llvm-12-tools \
    pkg-config \
    python3 \
    && rm -rf /var/lib/apt/lists/*

# Unversioned LLVM 12 symlinks
RUN for tool in clang clang++ opt llc llvm-config llvm-link llvm-ar llvm-ranlib llvm-nm llvm-dis llvm-as llvm-objcopy; do \
      if [ -x "/usr/bin/${tool}-12" ]; then \
        ln -sf "/usr/bin/${tool}-12" "/usr/local/bin/${tool}"; \
      fi; \
    done

COPY --from=builder /opt/bayzzer /opt/bayzzer
COPY scripts/ /opt/bayzzer/scripts/
COPY examples/ /opt/bayzzer/examples/

RUN chmod +x /opt/bayzzer/scripts/*.sh /opt/bayzzer/scripts/gen_initial_distance.py \
    && ln -sf /opt/bayzzer/scripts/bayzzer-instrument.sh /opt/bayzzer/bin/bayzzer-instrument.sh \
    && ln -sf /opt/bayzzer/scripts/bayzzer-compile-harness.sh /opt/bayzzer/bin/bayzzer-compile-harness.sh \
    && ln -sf /opt/bayzzer/scripts/bayzzer-fuzz.sh /opt/bayzzer/bin/bayzzer-fuzz.sh \
    && ln -sf /opt/bayzzer/scripts/bayzzer-env.sh /opt/bayzzer/bin/bayzzer-env.sh \
    && echo "/opt/bayzzer/lib" > /etc/ld.so.conf.d/bayzzer.conf \
    && ldconfig

ENV BAYZZER_HOME=/opt/bayzzer
ENV AFL_PATH=/opt/bayzzer
ENV PATH="/opt/bayzzer/bin:/opt/bayzzer:${PATH}"
ENV LD_LIBRARY_PATH="/opt/bayzzer/lib"
ENV AFL_NO_AFFINITY=1
ENV AFL_SKIP_CPUFREQ=1
ENV AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES=1

WORKDIR /work
CMD ["/bin/bash"]
