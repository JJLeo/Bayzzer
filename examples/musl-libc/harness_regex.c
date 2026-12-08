/*
 * Example Bayzzer harness for fuzzing musl libc's regex engine
 * (musl_regcomp / musl_regexec / musl_regfree).
 *
 * Input format:
 *   byte 0       : flags selector
 *   bytes 1..k-1 : NUL-terminated (or split) regex pattern
 *   bytes k..end : input string to match against
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Matches musl's regex_t / regmatch_t layout on x86_64 Linux */
typedef struct {
  size_t re_nsub;
  void *__opaque;
  void *__padding[4];
  size_t __nsub2;
  char __padding2;
} musl_regex_t;

typedef struct {
  long rm_so;
  long rm_eo;
} musl_regmatch_t;

extern int musl_regcomp(musl_regex_t *preg, const char *regex, int cflags);
extern int musl_regexec(const musl_regex_t *preg, const char *string,
                        size_t nmatch, musl_regmatch_t pmatch[], int eflags);
extern void musl_regfree(musl_regex_t *preg);

/* musl cflags / eflags constants (from musl include/regex.h) */
#define MUSL_REG_EXTENDED 1
#define MUSL_REG_ICASE    2
#define MUSL_REG_NEWLINE  4
#define MUSL_REG_NOSUB    8
#define MUSL_REG_NOTBOL   1
#define MUSL_REG_NOTEOL   2

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 3 || size > 4096) return 0;

  uint8_t flags = data[0];
  int cflags = 0;
  if (flags & 0x01) cflags |= MUSL_REG_EXTENDED;
  if (flags & 0x02) cflags |= MUSL_REG_ICASE;
  if (flags & 0x04) cflags |= MUSL_REG_NEWLINE;
  if (flags & 0x08) cflags |= MUSL_REG_NOSUB;

  int eflags = 0;
  if (flags & 0x10) eflags |= MUSL_REG_NOTBOL;
  if (flags & 0x20) eflags |= MUSL_REG_NOTEOL;

  const uint8_t *body = data + 1;
  size_t body_len = size - 1;

  /* Split body into pattern and text at first NUL byte, or halfway */
  const uint8_t *sep = (const uint8_t *)memchr(body, '\0', body_len);
  size_t pat_len = sep ? (size_t)(sep - body) : (body_len / 2);
  size_t txt_off = sep ? (pat_len + 1) : pat_len;
  size_t txt_len = (txt_off < body_len) ? (body_len - txt_off) : 0;

  char *pattern = (char *)malloc(pat_len + 1);
  char *text = (char *)malloc(txt_len + 1);
  if (!pattern || !text) {
    free(pattern);
    free(text);
    return 0;
  }

  memcpy(pattern, body, pat_len);
  pattern[pat_len] = '\0';
  if (txt_len > 0) memcpy(text, body + txt_off, txt_len);
  text[txt_len] = '\0';

  musl_regex_t preg;
  memset(&preg, 0, sizeof(preg));
  if (musl_regcomp(&preg, pattern, cflags) == 0) {
    musl_regmatch_t pmatch[16];
    musl_regexec(&preg, text, 16, pmatch, eflags);
    musl_regfree(&preg);
  }

  free(pattern);
  free(text);
  return 0;
}
