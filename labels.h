#ifndef ZIRAN_PDF_LABELS_H
#define ZIRAN_PDF_LABELS_H
#include "pdf_text.h"

#include "number_tree.h"

static char *page_label(Document *d, Node *catalog, int index, int count) {
  Node *tree = raw_field(d, catalog, "PageLabels");
  char suffix[4097];
  if (!tree || tree->kind == Null) {
    snprintf(suffix, sizeof suffix, "%d", index + 1);
    return copy_text(suffix);
  }
  int start = 0;
  Node *range = number_range(d, resolve(d, tree), index, 0, count - 1, &start);
  if (!range || range->kind != Dict) {
    return NULL;
  }
  const char *keys[] = {"Type", "S", "P", "St"};
  Node *fields[4];
  for (int i = 0; i < 4; i++) {
    Node *raw = raw_field(d, range, keys[i]);
    Node *value = resolve(d, raw);
    if (raw && !value) {
      return NULL;
    }
    fields[i] = value && value->kind != Null ? value : NULL;
  }
  Node *type = fields[0], *style = fields[1], *prefix = fields[2], *st = fields[3];
  if ((type && !named(type, "PageLabel")) ||
      (prefix && (prefix->kind != String || prefix->len > 8192))) {
    return NULL;
  }
  int base = st ? whole(st, 0) : 1;
  if (base < 1) {
    return NULL;
  }
  unsigned n = (unsigned)base + (unsigned)(index - start);
  size_t used = 0;
  if (named(style, "D")) {
    used = snprintf(suffix, sizeof suffix, "%u", n);
  } else if (named(style, "a") || named(style, "A")) {
    /* PDF alphabetic labels repeat a single letter: Z, AA, BB, ... */
    used = (n - 1) / 26 + 1;
    if (used >= sizeof suffix) {
      return NULL;
    }
    memset(suffix, style->str[0] + (n - 1) % 26, used);
  } else if (named(style, "r") || named(style, "R")) {
    static const unsigned values[] = {1000, 900, 500, 400, 100, 90, 50,
                                      40,   10,  9,   5,   4,   1};
    static const char *const digits[] = {"M",  "CM", "D",  "CD", "C",  "XC", "L",
                                         "XL", "X",  "IX", "V",  "IV", "I"};
    for (size_t i = 0; n; i++) {
      while (n >= values[i]) {
        for (const char *p = digits[i]; *p; p++) {
          if (used == sizeof suffix - 1) {
            return NULL;
          }
          suffix[used++] = *p + (style->str[0] == 'r' ? 'a' - 'A' : 0);
        }
        n -= values[i];
      }
    }
  } else if (style) {
    return NULL;
  }
  suffix[used] = 0;
  if (!prefix) {
    return copy_bytes(suffix, used);
  }
  char *text = decode_text(prefix);
  if (!text) {
    return NULL;
  }
  size_t length = strlen(text);
  char *label = length + used <= 4096 ? realloc(text, length + used + 1) : NULL;
  if (!label) {
    free(text);
    return NULL;
  }
  memcpy(label + length, suffix, used + 1);
  return label;
}
#endif
