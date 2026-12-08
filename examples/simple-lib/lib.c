#include <stddef.h>
#include <stdint.h>

/* Minimal C library target with a reachable stack buffer overflow for smoke testing. */
int parse_packet(const uint8_t *data, size_t size) {
  char buf[16];
  volatile int stage = 0;
  if (size < 4) return 0;

  if (data[0] == 'B') {
    stage = 1;
    if (data[1] == 'A') {
      stage = 2;
      if (data[2] == 'Y') {
        stage = 3;
        size_t n = size - 3;
        /* Deliberate out-of-bounds write when size > 19 */
        for (size_t i = 0; i < n; i++) {
          buf[i] = (char)data[3 + i];
        }
        return (int)buf[0] + stage;
      }
    }
  }
  return stage;
}
