/*
 * Standalone libFuzzer-compatible driver for Bayzzer.
 *
 * Compile this file alongside a target implementing:
 *     int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
 * (and optional int LLVMFuzzerInitialize(int *argc, char ***argv);)
 *
 * Compiling this driver into the same LTO bitcode module ensures that
 * `main -> LLVMFuzzerTestOneInput -> target` is visible to both LLVM's
 * call-graph generator and SVF's value-flow analysis.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

extern int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
__attribute__((weak)) extern int LLVMFuzzerInitialize(int *argc, char ***argv);

static uint8_t *read_all(FILE *fp, size_t *out_size) {
  size_t cap = 4096;
  size_t len = 0;
  uint8_t *buf = (uint8_t *)malloc(cap);
  if (!buf) return NULL;

  for (;;) {
    if (len == cap) {
      size_t new_cap = cap * 2;
      uint8_t *nbuf = (uint8_t *)realloc(buf, new_cap);
      if (!nbuf) {
        free(buf);
        return NULL;
      }
      buf = nbuf;
      cap = new_cap;
    }
    size_t n = fread(buf + len, 1, cap - len, fp);
    len += n;
    if (n == 0) break;
  }

  *out_size = len;
  return buf;
}

int main(int argc, char **argv) {
  if (LLVMFuzzerInitialize) {
    LLVMFuzzerInitialize(&argc, &argv);
  }

  FILE *fp = stdin;
  if (argc > 1) {
    fp = fopen(argv[1], "rb");
    if (!fp) {
      perror("fopen");
      return 1;
    }
  }

  size_t size = 0;
  uint8_t *data = read_all(fp, &size);
  if (fp != stdin) fclose(fp);
  if (!data) return 1;

  LLVMFuzzerTestOneInput(data, size);
  free(data);
  return 0;
}
