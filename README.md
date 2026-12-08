# Bayzzer

**Bayzzer** is a Bayesian-guided Large-scale Target-Guided Greybox Fuzzer (LTGF) from the POPL 2026 paper *"Fuzzing Guided by Bayesian Program Analysis"* (Yifan Zhang and Xin Zhang, Peking University).

This repository packages Bayzzer as a **standalone, lightweight fuzzing tool** for C/C++ programs and libraries (including **musl libc** and `LLVMFuzzerTestOneInput` harnesses), built into a slim Docker image (~1.5 GB uncompressed / ~350 MB compressed, vs. the 10+ GB full paper evaluation artifact).

> For full paper reproduction scripts and raw experiment data across all 24 benchmarks and baselines, see the [POPL 2026 Zenodo Artifact](https://doi.org/10.5281/zenodo.17784906).

---

## Repository Structure

```text
Bayzzer/
├── Dockerfile                    # Multi-stage build producing slim runtime image
├── bayzzer/                      # Bayzzer fuzzer, LLVM passes, and dyncfg/dis_calc
├── svf-taint/                    # Modified SVF (svf-ex) constructing the Bayesian factor graph
├── libdai/                       # Modified libDAI (bingo_wrapper) for online belief propagation
├── scripts/
│   ├── bayzzer-driver.c          # Built-in main() driver for LLVMFuzzerTestOneInput harnesses
│   ├── bayzzer-compile-harness.sh# One-step compile + instrument helper for C/C++ harnesses & libraries
│   ├── bayzzer-instrument.sh     # Instrument any ASan+LTO LLVM 12 bitcode (.bc) for Bayzzer
│   ├── bayzzer-fuzz.sh           # Wrapper to launch afl-fuzz with TMP_DIR and ASan defaults
│   └── bayzzer-env.sh            # Exports CC/CXX/AR/RANLIB for Autotools/CMake/Make builds
├── examples/
│   ├── simple-lib/               # Offline smoke test (C library + libFuzzer harness)
│   └── musl-libc/                # End-to-end musl libc regex fuzzing example
├── LICENSE                       # MIT License (Bayzzer additions & scripts)
└── THIRD_PARTY_LICENSES.md       # Licenses for bundled FishFuzz/AFL++, SVF, and libDAI
```

---

## Prerequisites (Linux x86-64)

1. **Docker** (Linux `x86_64` / `amd64`).
2. **Host kernel settings** recommended by AFL++ (run once on the host):
   ```bash
   echo core | sudo tee /proc/sys/kernel/core_pattern
   echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
   ```
3. *(Optional)* Limit Docker JSON log growth in `/etc/docker/daemon.json` for long fuzzing runs:
   ```json
   {
     "log-driver": "json-file",
     "log-opts": {
       "max-size": "10m",
       "max-file": "3"
     }
   }
   ```

---

## Quick Start

### 1. Build the Docker Image

```bash
docker build -t bayzzer:latest .
```

### 2. Run the 30-Second Offline Smoke Test

```bash
docker run --rm bayzzer:latest \
  /opt/bayzzer/examples/simple-lib/run.sh /tmp/build /tmp/out 15
```

This compiles `examples/simple-lib/lib.c` + `harness.c` with ASan+LTO, runs SVF-taint and CFG/CG distance analysis, instruments the binary, and runs Bayzzer (with live `bingo_wrapper` Bayesian inference) for 15 seconds.

---

## Usage Workflows

Mount your working directory into `/work` when running the container:

```bash
docker run --rm -it -v "$(pwd):/work" bayzzer:latest
```

### Workflow 1: Fuzzing a C/C++ Library with a Harness (`LLVMFuzzerTestOneInput` or `main()`)

If your harness implements `int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)`, pass `--libfuzzer` so Bayzzer compiles its built-in `bayzzer-driver.c` directly into the same LTO bitcode module (keeping `main -> LLVMFuzzerTestOneInput -> target` intact for callgraph and SVF analysis):

```bash
bayzzer-compile-harness.sh \
  -o /work/build \
  -n my_target \
  --libfuzzer \
  -- /work/harness.c /work/lib_src1.c /work/lib_src2.c -I/work/include
```

For C++ harnesses, add `--cxx` and pass any extra link libraries via `--ldflags "..."`:

```bash
bayzzer-compile-harness.sh \
  -o /work/build \
  -n my_cpp_target \
  --libfuzzer --cxx \
  --ldflags "-ldl -lpthread -lm -lrt -lz" \
  -- /work/harness.cpp /work/lib.cpp -I/work/include
```

If your harness already defines its own `main(int argc, char **argv)` (reading a file path from `argv[1]` or stdin), simply omit `--libfuzzer`.

Then launch Bayzzer:

```bash
bayzzer-fuzz.sh \
  -b /work/build/my_target \
  -t /work/build/TMP_my_target \
  -i /work/seeds \
  -o /work/out
```

---

### Workflow 2: Fuzzing `musl libc`

Fuzzing `musl libc` with an ASan-instrumented binary on a glibc host requires two specific precautions:
1. **Generate musl's internal headers first** (`obj/include/bits/alltypes.h`, `syscall.h`, etc.) via `./configure` + targeted `make`.
2. **Avoid symbol collisions with host glibc and ASan interceptors**: compile the target musl `.c` files with `-fsanitize=address -flto -fno-builtin` and rename the exported entry-point symbols (e.g., `-Dregcomp=musl_regcomp -Dregexec=musl_regexec -Dregfree=musl_regfree`), then link those LTO bitcode `.o` files with your harness compiled normally against host glibc.

#### Ready-to-Run `musl libc` Regex Example

Inside the container:

```bash
# 1. Download musl-1.2.5 (or pass your local musl source path as arg 1) and build+instrument
/opt/bayzzer/examples/musl-libc/build_musl_regex.sh /work/musl-1.2.5 /work/musl_build

# 2. Start fuzzing
bayzzer-fuzz.sh \
  -b /work/musl_build/musl_regex \
  -t /work/musl_build/TMP_musl_regex \
  -i /opt/bayzzer/examples/musl-libc/seeds \
  -o /work/musl_out
```

#### Adapting to Other `musl libc` Subsystems

To fuzz other musl subsystems (e.g., `fnmatch`, `glob`, `strptime`, `strtod`, `vfscanf`, `inet_pton`, `iconv`, `dns`, `crypt`), follow the same pattern in [examples/musl-libc/build_musl_regex.sh](examples/musl-libc/build_musl_regex.sh):

1. Compile the needed musl `.c` files into LLVM 12 LTO+ASan bitcode `.o` objects:
   ```bash
   clang -g -O1 -fno-omit-frame-pointer -fsanitize=address -flto -fno-builtin \
     -D_XOPEN_SOURCE=700 \
     -Dfnmatch=musl_fnmatch \
     -I"$MUSL/arch/x86_64" -I"$MUSL/arch/generic" \
     -I"$MUSL/obj/src/internal" -I"$MUSL/src/include" \
     -I"$MUSL/src/internal" -I"$MUSL/obj/include" -I"$MUSL/include" \
     -c "$MUSL/src/regex/fnmatch.c" -o fnmatch.o
   ```
   *(Tip: if a subsystem pulls in multiple musl `.c` files, compile each with `-fsanitize=address -flto -fno-builtin` and pass all resulting `.o` files to `bayzzer-compile-harness.sh`. Every ASan check inside those musl objects automatically becomes a Bayesian-prioritized target in Bayzzer.)*
2. Write a `LLVMFuzzerTestOneInput` harness calling `musl_fnmatch(...)`.
3. Build & instrument with `bayzzer-compile-harness.sh -o /work/out -n musl_fnmatch --libfuzzer -- harness.c fnmatch.o`.
4. Fuzz with `bayzzer-fuzz.sh`.

---

### Workflow 3: Autotools / CMake / Make Projects

For existing C/C++ projects with their own build system:

```bash
# 1. Configure Stage-1 ASan + LTO save-temps compiler flags
eval "$(bayzzer-env.sh)"

# 2. Build the project normally (static linking preferred)
./configure --disable-shared
make -j"$(nproc)"

# 3. Locate the whole-program bitcode emitted by ld.gold LTO
#    (usually <binary>.0.5.precodegen.bc next to the built binary)
find . -name "*.0.5.precodegen.bc"

# 4. Run Bayzzer static analysis + instrumentation
bayzzer-instrument.sh ./src/mybin.0.5.precodegen.bc /work/bayzzer_out \
  --name mybin \
  --ldflags "-ldl -lpthread -lm -lrt -lz"

# 5. Start fuzzing
bayzzer-fuzz.sh \
  -b /work/bayzzer_out/mybin \
  -t /work/bayzzer_out/TMP_mybin \
  -i /work/seeds \
  -o /work/fuzz_out
```

---

## Running in Production & Inspecting Results

### Binding Dedicated CPU Cores

```bash
docker run -d \
  --name bayzzer_musl \
  --cpuset-cpus="0" \
  -v "$(pwd):/work" \
  bayzzer:latest \
  bayzzer-fuzz.sh \
    -b /work/musl_build/musl_regex \
    -t /work/musl_build/TMP_musl_regex \
    -i /work/seeds \
    -o /work/out_0
```

Monitor progress:

```bash
cat out_0/default/fuzzer_stats
ls -la out_0/default/crashes/
```

Bayzzer also writes Bayesian inference diagnostics into `out_0/default/`:
* `rank*.out`: posterior alarm probabilities computed by `bingo_wrapper`
* `reach.out` / `reach_rank*.out`: reached alarm tracking and feedback rounds

### Reproducing a Crash with Stack Trace

```bash
ASAN_OPTIONS="detect_leaks=0:symbolize=1" \
  /work/musl_build/musl_regex /work/out_0/default/crashes/id:000000*
```

---

## How Bayzzer Works Under the Hood

`bayzzer-instrument.sh` automates the full 4-stage pipeline:

1. **Bitcode Preparation**: Takes a whole-program LLVM 12 bitcode file compiled with `-fsanitize=address -flto -fuse-ld=gold -Wl,-plugin-opt=save-temps`.
2. **FishFuzz Passes (`opt`)**: Runs `afl-fish-pass.so` (`rename` & `aonly`) and `SanitizerCoveragePCGUARD.so` (`cov`) to label basic blocks, extract CFG `.dot` files, and record all ASan alarm sites (`dbg_bug.csv`).
3. **Bayesian Model Construction (`svf-ex`)**: Runs SVF-taint on `rename.bc` to extract the sparse value-flow graph (SVFG), maps ASan alarm checks (`__asan_report*` / `__asan_handle*`) as target queries, and writes `factor-graph.causal_fg` and `identifer.out` into `TMP_DIR`.
4. **Distance Calculation & Final Instrumentation**: Computes static CFG/CG distances via `dyncfg/dis_calc` (`gen_initial_distance.py`) and compiles the final fuzzing binary via `afl-fish-fast`.
5. **Online Bayesian-Guided Fuzzing**: `afl-fuzz` spawns `bingo_wrapper` (libDAI) over pipes to continuously update posterior probabilities from positive/negative fuzzing feedback and prioritize the most reachable targets.

---

## Troubleshooting

* **`svf-ex` aborts with `No UBSAN!`**: The input bitcode contains zero ASan check calls (`__asan_report*`). Verify that both the target code and harness were compiled with `-fsanitize=address` and that the target functions were not eliminated as dead code during LTO.
* **Missing `TMP_DIR` at runtime**: Always export `TMP_DIR=/path/to/TMP_<name>` (or use `bayzzer-fuzz.sh`, which sets it automatically). Keep `TMP_<name>` alongside the binary—Bayzzer reads `factor-graph.causal_fg`, `identifer.out`, `dbg_bug.csv`, `funcid.csv`, `vulnfunc.csv`, and `runtimes/calldst.json` from it.
* **LSan / `ptrace` errors inside Docker**: `bayzzer-fuzz.sh` sets `ASAN_OPTIONS=detect_leaks=0:abort_on_error=1:symbolize=0:allocator_may_return_null=1` by default. If invoking `afl-fuzz` manually, keep `detect_leaks=0:abort_on_error=1`.
* **File ownership on host volumes**: Files written into mounted `/work` directories from inside Docker are owned by `root`; run `sudo chown -R "$USER:$USER" out/` on the host if needed, or pass `-u "$(id -u):$(id -g)"` when running `docker run`.

---

## Citation

```bibtex
@article{zhang2026bayzzer,
  author  = {Zhang, Yifan and Zhang, Xin},
  title   = {Fuzzing Guided by Bayesian Program Analysis},
  journal = {Proceedings of the ACM on Programming Languages},
  volume  = {10},
  number  = {POPL},
  year    = {2026}
}
```
