#ifndef ZIRAN_PDF_STRINGS_H
#define ZIRAN_PDF_STRINGS_H
#include "dictionary.h"

static char *copy_bytes(const char *p, size_t n) {
  char *s = malloc(n + 1);
  if (s) {
    memcpy(s, p, n);
    s[n] = 0;
  }
  return s;
}

static char *copy_text(const char *s) {
  return copy_bytes(s, strlen(s));
}

static int utf8(char *p, unsigned u) {
  if (!u || u > 0x10ffff || (u >= 0xd800 && u <= 0xdfff)) {
    u = 0xfffd;
  }
  if (u < 128) {
    *p = (char)u;
    return 1;
  }
  int n = u < 2048 ? 2 : u < 65536 ? 3 : 4;
  for (int i = n - 1; i > 0; i--) {
    p[i] = (char)(0x80 | (u & 63));
    u >>= 6;
  }
  p[0] = (char)((n == 2 ? 0xc0 : n == 3 ? 0xe0 : 0xf0) | u);
  return n;
}

static char *decode_text(Node *v) {
  if (!v || v->kind != String || v->len > 1048576) {
    return NULL;
  }
  const unsigned char *p = (const unsigned char *)v->str;
  size_t n = v->len;
  if (n >= 3 && !memcmp(p, "\xef\xbb\xbf", 3)) {
    return copy_bytes(v->str + 3, n - 3);
  }
  char *s = malloc(3 * n + 1);
  if (!s) {
    return NULL;
  }
  size_t used = 0;
  if (n >= 2 && p[0] == 254 && p[1] == 255) {
    for (size_t i = 2; i + 1 < n; i += 2) {
      unsigned u = p[i] * 256 + p[i + 1];
      if (u >= 0xd800 && u < 0xdc00 && i + 3 < n) {
        unsigned lo = p[i + 2] * 256 + p[i + 3];
        if (lo >= 0xdc00 && lo <= 0xdfff) {
          u = 65536 + (u - 0xd800) * 1024 + lo - 0xdc00;
          i += 2;
        }
      }
      used += utf8(s + used, u);
    }
  } else {
    static const unsigned special[] = {
        0x2022, 0x2020, 0x2021, 0x2026, 0x2014, 0x2013, 0x192,  0x2044, 0x2039,
        0x203a, 0x2212, 0x2030, 0x201e, 0x201c, 0x201d, 0x2018, 0x2019, 0x201a,
        0x2122, 0xfb01, 0xfb02, 0x141,  0x152,  0x160,  0x178,  0x17d,  0x131,
        0x142,  0x153,  0x161,  0x17e,  0xfffd, 0x20ac};
    for (size_t i = 0; i < n; i++) {
      unsigned u = p[i];
      used += utf8(s + used, u >= 128 && u <= 160 ? special[u - 128] : u);
    }
  }
  s[used] = 0;
  return s;
}
#endif
