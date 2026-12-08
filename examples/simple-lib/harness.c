#include <stddef.h>
#include <stdint.h>

extern int parse_packet(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  parse_packet(data, size);
  return 0;
}
