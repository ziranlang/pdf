#ifndef ZIRAN_PDF_DICTIONARY_H
#define ZIRAN_PDF_DICTIONARY_H
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

/* ISO 32000 objects. All token storage belongs to a single bounded document.
 * References are resolved lazily, never by scanning binary stream contents. */
typedef struct Node Node;
typedef struct Block Block;

typedef struct {
  const unsigned char *p, *end;
} Cursor;

enum Kind {
  Null,
  Boolean,
  Integer,
  Real,
  Name,
  String,
  Dict,
  Array,
  Stream,
  Reference,
  Operator
};

struct Node {
  enum Kind kind;
  int id, gen, count;
  double number;
  char *key, *str;
  /* Strings are bounded by the 64 MiB allocation limit. */
  uint32_t len, key_mask;
  Node *first, *next;
  Cursor bytes, decoded;
};

struct Block {
  Block *prev;
  size_t used, capacity;
  double data[];
};

typedef struct {
  int offset, gen, container, busy;
  Node *node;
} Entry;

typedef struct {
  Block *blocks;
  size_t allocated, work;
  Cursor file;
  Entry *xref;
  int size, depth, error;
  Node *trailer;
} Document;

static void release_doc(Document *d) {
  while (d->blocks) {
    Block *b = d->blocks;
    d->blocks = b->prev;
    free(b);
  }
  free(d->xref);
}

static void *reserve(Document *d, size_t n) {
  if (n > 67108864 || d->error) {
    d->error = 1;
    return NULL;
  }
  n = (n + 7) & ~(size_t)7;
  Block *b = d->blocks;
  if (!b || n > b->capacity - b->used) {
    size_t cap = n > 16384 ? n : 16384;
    if (d->allocated + cap > 134217728 || !(b = calloc(1, sizeof *b + cap))) {
      d->error = 1;
      return NULL;
    }
    b->prev = d->blocks;
    b->capacity = cap;
    d->blocks = b;
    d->allocated += cap;
  }
  void *p = (char *)b->data + b->used;
  b->used += n;
  return p;
}

static int space(int c) {
  return c == 0 || c == 9 || c == 10 || c == 12 || c == 13 || c == 32;
}

/* Names, numbers and object references all scan to the same token boundary. */
static int delim(unsigned char c) {
  static const unsigned char boundary[256] = {
      [0] = 1,   [9] = 1,   [10] = 1,  [12] = 1,  [13] = 1,  [32] = 1,
      ['('] = 1, [')'] = 1, ['<'] = 1, ['>'] = 1, ['['] = 1, [']'] = 1,
      ['{'] = 1, ['}'] = 1, ['/'] = 1, ['%'] = 1};
  return boundary[c];
}

static int hexval(int c) {
  return c >= '0' && c <= '9'                 ? c - '0'
         : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10
                                              : -1;
}

static void skip(Cursor *c) {
  while (c->p < c->end) {
    if (space(*c->p)) {
      c->p++;
    } else if (*c->p == '%') {
      while (c->p < c->end && *c->p != '\r' && *c->p != '\n') {
        c->p++;
      }
    } else {
      break;
    }
  }
}

static int accept(Cursor *c, const char *token) {
  skip(c);
  size_t n = strlen(token);
  if ((size_t)(c->end - c->p) < n || memcmp(c->p, token, n) ||
      (c->p + n < c->end && !delim(c->p[n]))) {
    return 0;
  }
  c->p += n;
  return 1;
}

static int natural(Cursor *c) {
  skip(c);
  int v = 0;
  const unsigned char *p = c->p;
  while (p < c->end && *p >= '0' && *p <= '9') {
    if (v > (2147483647 - (*p - '0')) / 10) {
      return -1;
    }
    v = v * 10 + *p++ - '0';
  }
  if (p == c->p || (p < c->end && !delim(*p))) {
    return -1;
  }
  c->p = p;
  return v;
}

static Node *parse(Document *, Cursor *, int, int);

static Node *literal(Document *d, Cursor *c, Node *v, int hex) {
  const unsigned char *start = ++c->p, *p = start;
  int depth = 1;
  while (p < c->end && depth) {
    int ch = *p++;
    if (hex) {
      if (ch == '>') {
        depth = 0;
      }
    } else if (ch == '\\' && p < c->end) {
      p++;
    } else if (ch == '(') {
      depth++;
    } else if (ch == ')') {
      depth--;
    }
  }
  if (depth || p - start > 8388608) {
    return NULL;
  }
  c->p = p;
  v->kind = String;
  v->str = reserve(d, p - start);
  if (!v->str) {
    return NULL;
  }
  int hi = -1;
  while (start < p - 1) {
    int ch = *start++;
    if (hex) {
      if (space(ch)) {
        continue;
      }
      int h = hexval(ch);
      if (h < 0) {
        return NULL;
      }
      if (hi < 0) {
        hi = h;
        continue;
      }
      ch = hi * 16 + h;
      hi = -1;
    } else if (ch == '\\') {
      ch = *start++;
      if (ch == '\n' || ch == '\r') {
        if (ch == '\r' && start < p - 1 && *start == '\n') {
          start++;
        }
        continue;
      }
      if (ch >= '0' && ch <= '7') {
        ch -= '0';
        for (int i = 0; i < 2 && start < p - 1 && *start >= '0' && *start <= '7'; i++) {
          ch = ch * 8 + *start++ - '0';
        }
      } else {
        const char *esc = "nrtbf";
        const char *e = ch ? strchr(esc, ch) : NULL;
        if (e) {
          ch = "\n\r\t\b\f"[e - esc];
        }
      }
    } else if (ch == '\r') {
      if (start < p - 1 && *start == '\n') {
        start++;
      }
      ch = '\n';
    }
    v->str[v->len++] = (char)ch;
  }
  if (hi >= 0) {
    v->str[v->len++] = (char)(hi * 16);
  }
  return v;
}

/* Index decoded names. Collisions only cause an ordinary exact lookup.
 * Include the second byte to distinguish common pairs such as Ff and FT. */
static uint32_t key_bit(const char *key) {
  const unsigned char *p = (const unsigned char *)key;
  unsigned hash = p[0] ? p[0] * 13u + p[1] : 0;
  return UINT32_C(1) << (hash & 31);
}

/* Dictionary keys need the same escape decoding as name objects, but only
 * their string is retained. Avoid allocating a throwaway Node for each key. */
static char *parse_name(Document *d, Cursor *c, uint32_t *length) {
  const unsigned char *p = ++c->p;
  while (c->p < c->end && !delim(*c->p)) {
    c->p++;
  }
  size_t n = c->p - p;
  if (n > 65536) {
    return NULL;
  }
  char *text = reserve(d, n + 1);
  if (!text) {
    return NULL;
  }
  uint32_t used = 0;
  while (p < c->p) {
    int b = *p++;
    if (b == '#' && c->p - p >= 2 && hexval(p[0]) >= 0 && hexval(p[1]) >= 0) {
      b = 16 * hexval(p[0]) + hexval(p[1]);
      p += 2;
    }
    if (!b) {
      return NULL;
    }
    text[used++] = (char)b;
  }
  if (length) {
    *length = used;
  }
  return text;
}

static Node *parse(Document *d, Cursor *c, int depth, int content) {
  skip(c);
  if (c->p == c->end || depth > 48 || ++d->work > 2000000) {
    return NULL;
  }
  Node *v = reserve(d, sizeof *v);
  if (!v) {
    return NULL;
  }
  int ch = *c->p;
  if (ch == '[' || (ch == '<' && c->end - c->p >= 2 && c->p[1] == '<')) {
    v->kind = ch == '[' ? Array : Dict;
    c->p += ch == '[' ? 1 : 2;
    Node **tail = &v->first;
    for (;;) {
      skip(c);
      if (c->p >= c->end) {
        return NULL;
      }
      if (v->kind == Array && *c->p == ']') {
        c->p++;
        break;
      }
      if (v->kind == Dict && c->end - c->p >= 2 && !memcmp(c->p, ">>", 2)) {
        c->p += 2;
        break;
      }
      char *key = NULL;
      if (v->kind == Dict) {
        if (*c->p != '/' || depth >= 48 || ++d->work > 2000000 ||
            !(key = parse_name(d, c, NULL))) {
          return NULL;
        }
        v->key_mask |= key_bit(key);
      }
      Node *item = parse(d, c, depth + 1, content);
      if (!item) {
        return NULL;
      }
      item->key = key;
      *tail = item;
      tail = &item->next;
      v->count++;
    }
    return v;
  }
  if (ch == '(' || ch == '<') {
    return literal(d, c, v, ch == '<');
  }
  if (ch == '/') {
    v->kind = Name;
    v->str = parse_name(d, c, &v->len);
    return v->str ? v : NULL;
  }
  const unsigned char *p = c->p;
  while (c->p < c->end && !delim(*c->p)) {
    c->p++;
  }
  size_t n = c->p - p;
  if (n > 65536 || !n) {
    return NULL;
  }
  if (n == 4 && !memcmp(p, "null", 4)) {
    return v;
  }
  if ((n == 4 && !memcmp(p, "true", 4)) || (n == 5 && !memcmp(p, "false", 5))) {
    v->kind = Boolean;
    v->number = n == 4;
    return v;
  }
  if ((ch >= '0' && ch <= '9') || ch == '-' || ch == '+' || ch == '.') {
    v->kind = Integer;
    /* Scale the decimal significand once. Repeated multiplication by
     * 0.1 perturbs even exactly representable values such as 0.75. */
    int decimals = 0, digits = 0;
    if (ch == '-' || ch == '+') {
      p++;
    }
    while (p < c->p) {
      int b = *p++;
      if (b == '.' && v->kind == Integer) {
        v->kind = Real;
        continue;
      }
      if (b < '0' || b > '9') {
        return NULL;
      }
      digits++;
      if (v->kind == Real) {
        if (v->number >= 1e17) {
          continue;
        }
        decimals++;
      }
      v->number = 10 * v->number + (b - '0');
    }
    if (decimals) {
      while (decimals > 300 && v->number != 0) {
        v->number /= 1e300;
        decimals -= 300;
      }
      double divisor = 1;
      while (decimals-- > 0 && v->number != 0) {
        divisor *= 10;
      }
      v->number /= divisor;
    }
    if (!digits || v->number > 9007199254740991.) {
      return NULL;
    }
    if (ch == '-') {
      v->number = -v->number;
    }
    if (!content && v->kind == Integer && v->number > 0 && v->number <= 2147483647) {
      /* The usual generation-zero suffix needs no second token scan. */
      if (c->end - c->p >= 4 && !memcmp(c->p, " 0 R", 4) &&
          (c->end - c->p == 4 || delim(c->p[4]))) {
        v->kind = Reference;
        v->id = (int)v->number;
        c->p += 4;
        return v;
      }
      Cursor look = *c;
      int gen = natural(&look);
      if (gen >= 0 && gen <= 65535 && accept(&look, "R")) {
        v->kind = Reference;
        v->id = (int)v->number;
        v->gen = gen;
        *c = look;
      }
    }
    return v;
  }
  if (!content) {
    return NULL;
  }
  v->kind = Operator;
  v->str = reserve(d, n + 1);
  if (!v->str) {
    return NULL;
  }
  memcpy(v->str, p, n);
  return v;
}

static Node *lookup(Document *, int, int);

static Node *resolve(Document *d, Node *n) {
  return n && n->kind == Reference ? lookup(d, n->id, n->gen) : n;
}

static Node *raw_field(Document *d, Node *obj, const char *key) {
  if (!obj || (obj->kind != Dict && obj->kind != Stream) || !key) {
    return NULL;
  }
  if (!(obj->key_mask & key_bit(key))) {
    /* Preserve the existing work limit for unsuccessful searches. */
    if ((d->work += obj->count) > 5000000) {
      d->error = 1;
    }
    return NULL;
  }
  for (Node *v = obj->first; v; v = v->next) {
    if (++d->work > 5000000) {
      d->error = 1;
      return NULL;
    }
    /* Most candidates differ at the first byte. Single-letter keys are
     * common in widget, appearance and action dictionaries. */
    if (v->key[0] == key[0] && (!key[0] || !strcmp(v->key + 1, key + 1))) {
      return v;
    }
  }
  return NULL;
}

static Node *get(Document *d, Node *obj, const char *key) {
  return resolve(d, raw_field(d, obj, key));
}

static Node *at(Document *d, Node *a, int index) {
  if (!a || a->kind != Array || index < 0 || index >= a->count) {
    return NULL;
  }
  Node *p = a->first;
  while (index--) {
    p = p->next;
  }
  return resolve(d, p);
}

static int numeric(Node *v) {
  return v && (v->kind == Integer || v->kind == Real);
}

static double num(Node *v, double def) {
  return numeric(v) ? v->number : def;
}

static int whole(Node *v, int def) {
  return v && v->kind == Integer && v->number >= -2147483647 && v->number <= 2147483647
             ? (int)v->number
             : def;
}

static int named(Node *v, const char *s) {
  return v && v->kind == Name && !strcmp(v->str, s);
}

static int numbers(Document *d, Node *a, double *out, int count) {
  if (!a || a->kind != Array || a->count < count) {
    return 0;
  }
  Node *v = a->first;
  for (int i = 0; i < count; i++, v = v->next) {
    Node *p = resolve(d, v);
    if (!numeric(p)) {
      return 0;
    }
    out[i] = p->number;
  }
  return 1;
}

/* TIFF differences are per component, modulo the sample width. Each
 * row begins on a byte boundary even when its final byte has padding. */
static void tiff_row(unsigned char *row, int columns, int colors, int bits) {
  int samples = columns * colors;
  if (bits == 1 && colors == 1) {
    /* Prefix XOR reconstructs all eight levels in parallel. Preserve
     * padding and use the previous byte's low bit as the carry. */
    unsigned carry = 0;
    for (int i = 0; i < columns; i += 8) {
      unsigned v = row[i / 8];
      v ^= v >> 1;
      v ^= v >> 2;
      v ^= v >> 4;
      v ^= carry;
      unsigned padding = columns - i < 8 ? (1u << (8 - columns + i)) - 1 : 0;
      row[i / 8] = (v & ~padding) | (row[i / 8] & padding);
      carry = (v & 1) * 255;
    }
  } else if (bits == 8) {
    for (int i = colors; i < samples; i++) {
      row[i] += row[i - colors];
    }
  } else if (bits == 16) {
    for (int i = 2 * colors; i < 2 * samples; i += 2) {
      int prev = i - 2 * colors;
      unsigned low = row[i + 1] + row[prev + 1];
      row[i] += row[prev] + (low >> 8);
      row[i + 1] = (unsigned char)low;
    }
  } else {
    unsigned mask = (1u << bits) - 1;
    unsigned previous[32] = {0};
    for (int i = 0; i < samples; i++) {
      int bit = i * bits, shift = 8 - bits - bit % 8;
      unsigned char *byte = row + bit / 8;
      unsigned value = ((*byte >> shift) + previous[i % colors]) & mask;
      previous[i % colors] = value;
      *byte = (*byte & ~(mask << shift)) | (value << shift);
    }
  }
}

/* Check the complete row geometry before decoding in place. */
static int unfilter(Document *d, Node *params, unsigned char *bytes, size_t *length) {
  int predictor = whole(get(d, params, "Predictor"), 1);
  if (predictor == 1) {
    return 1;
  }
  int columns = whole(get(d, params, "Columns"), 1),
      colors = whole(get(d, params, "Colors"), 1),
      bits = whole(get(d, params, "BitsPerComponent"), 8);
  if (columns <= 0 || columns > 1048576 || colors <= 0 || colors > 32 ||
      (bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 16)) {
    return 0;
  }
  size_t stride = ((size_t)columns * colors * bits + 7) / 8,
         bpp = (colors * bits + 7) / 8;
  if (predictor == 2 && *length % stride == 0) {
    for (size_t i = 0; i < *length; i += stride) {
      tiff_row(bytes + i, columns, colors, bits);
    }
    return 1;
  }
  if (predictor < 10 || predictor > 15 || *length % (stride + 1)) {
    return 0;
  }
  size_t out = 0;
  for (size_t pos = 0; pos < *length;) {
    int filter = bytes[pos++];
    if (filter > 4) {
      return 0;
    }
    for (size_t col = 0; col < stride; col++) {
      int left = col >= bpp ? bytes[out - bpp] : 0,
          up = out >= stride ? bytes[out - stride] : 0,
          corner = col >= bpp && out >= stride ? bytes[out - stride - bpp] : 0;
      int delta = 0;
      if (filter == 1) {
        delta = left;
      } else if (filter == 2) {
        delta = up;
      } else if (filter == 3) {
        delta = (left + up) / 2;
      } else if (filter == 4) {
        int a = abs(up - corner), b = abs(left - corner),
            c = abs(left + up - 2 * corner);
        delta = a <= b && a <= c ? left : b <= c ? up : corner;
      }
      bytes[out++] = (unsigned char)(bytes[pos++] + delta);
    }
  }
  *length = out;
  return 1;
}

typedef struct {
  unsigned char *data;
  size_t used, capacity;
} FilterBuffer;

static int filter_space(FilterBuffer *out, size_t count) {
  if (count > 33554432 - out->used) {
    return 0;
  }
  if (out->used + count <= out->capacity) {
    return 1;
  }
  size_t cap = out->capacity ? out->capacity : 16384;
  while (cap < out->used + count) {
    cap *= 2;
  }
  unsigned char *p = realloc(out->data, cap);
  if (!p) {
    return 0;
  }
  out->data = p;
  out->capacity = cap;
  return 1;
}

static int flate_decode(Cursor in, FilterBuffer *out) {
  z_stream z = {0};
  z.next_in = (Bytef *)in.p;
  z.avail_in = in.end - in.p;
  if (inflateInit(&z) != Z_OK) {
    return 0;
  }
  int result = Z_OK;
  while (result == Z_OK && filter_space(out, 1)) {
    z.next_out = out->data + out->used;
    z.avail_out = out->capacity - out->used;
    result = inflate(&z, Z_NO_FLUSH);
    out->used = z.total_out;
  }
  inflateEnd(&z);
  return result == Z_STREAM_END;
}

/* Each LZW phrase already appears in the decoded bytes as the previous
 * phrase followed by the first byte of its successor. Offsets stay valid
 * when the output grows, and clear codes simply reset the table frontier. */
static int lzw_decode(Cursor in, FilterBuffer *out, int early) {
  if (early != 0 && early != 1) {
    return 0;
  }
  uint32_t offsets[4096];
  uint16_t lengths[4096];
  unsigned bits = 0;
  int available = 0, width = 9, next = 258, previous = 0;
  for (;;) {
    while (available < width) {
      if (in.p == in.end) {
        return 0;
      }
      bits = (bits << 8) | *in.p++;
      available += 8;
    }
    available -= width;
    int code = (bits >> available) & ((1u << width) - 1);
    if (code == 257) {
      return 1;
    }
    if (code == 256) {
      width = 9;
      next = 258;
      previous = 0;
      continue;
    }
    if (code > next || (code == next && !previous)) {
      return 0;
    }
    int length = code < 256 ? 1 : code == next ? previous + 1 : lengths[code];
    if (!filter_space(out, length)) {
      return 0;
    }
    unsigned char *dst = out->data + out->used;
    if (code < 256) {
      *dst = (unsigned char)code;
    } else if (code == next) {
      memcpy(dst, dst - previous, previous);
      dst[previous] = dst[0];
    } else {
      memcpy(dst, out->data + offsets[code], length);
    }
    if (previous && next < 4096) {
      offsets[next] = out->used - previous;
      lengths[next] = previous + 1;
      next++;
      if (width < 12 && next + early == (1 << width)) {
        width++;
      }
    }
    previous = length;
    out->used += length;
  }
}

static int run_length_decode(Cursor in, FilterBuffer *out) {
  while (in.p < in.end) {
    unsigned code = *in.p++;
    if (code == 128) {
      return 1;
    }
    size_t n = code < 128 ? code + 1 : 257 - code;
    if (!filter_space(out, n)) {
      return 0;
    }
    if (code < 128) {
      if ((size_t)(in.end - in.p) < n) {
        return 0;
      }
      memcpy(out->data + out->used, in.p, n);
      in.p += n;
    } else {
      if (in.p == in.end) {
        return 0;
      }
      memset(out->data + out->used, *in.p++, n);
    }
    out->used += n;
  }
  return 0;
}

static int ascii_hex_decode(Cursor in, FilterBuffer *out) {
  int high = -1;
  while (in.p < in.end) {
    int c = *in.p++;
    if (space(c)) {
      continue;
    }
    if (c == '>') {
      if (high >= 0) {
        if (!filter_space(out, 1)) {
          return 0;
        }
        out->data[out->used++] = high << 4;
      }
      return 1;
    }
    int digit = hexval(c);
    if (digit < 0) {
      return 0;
    }
    if (high < 0) {
      high = digit;
    } else {
      if (!filter_space(out, 1)) {
        return 0;
      }
      out->data[out->used++] = (high << 4) | digit;
      high = -1;
    }
  }
  return 0;
}

static int ascii85_decode(Cursor in, FilterBuffer *out) {
  uint64_t word = 0;
  int n = 0;
  while (in.p < in.end) {
    int c = *in.p++;
    if (space(c)) {
      continue;
    }
    int count = 4;
    if (c == '~') {
      if (in.p == in.end || *in.p != '>' || n == 1) {
        return 0;
      }
      if (!n) {
        return 1;
      }
      count = n - 1;
      /* Pad a final partial tuple with 'u' and emit only its high bytes. */
      while (n++ < 5) {
        word = word * 85 + 84;
      }
    } else if (c == 'z') {
      if (n) {
        return 0;
      }
    } else {
      if (c < '!' || c > 'u') {
        return 0;
      }
      word = word * 85 + c - '!';
      if (++n < 5) {
        continue;
      }
    }
    if (word > UINT32_MAX || !filter_space(out, count)) {
      return 0;
    }
    for (int i = 0; i < count; i++) {
      out->data[out->used++] = (unsigned char)(word >> (24 - 8 * i));
    }
    if (c == '~') {
      return 1;
    }
    n = 0;
    word = 0;
  }
  return 0;
}

static Cursor payload(Document *d, Node *s) {
  if (!s || s->kind != Stream) {
    return (Cursor){0};
  }
  if (s->decoded.p) {
    return s->decoded;
  }
  Node *filters = get(d, s, "Filter");
  if (!filters) {
    return s->bytes;
  }
  Node *params = get(d, s, "DecodeParms");
  int count = filters->kind == Array ? filters->count : 1;
  if (count < 1 || count > 16 ||
      (params && params->kind != Null &&
       (params->kind == Array ? params->count != count
                              : count != 1 || params->kind != Dict))) {
    return (Cursor){0};
  }
  Cursor in = s->bytes;
  unsigned char *previous = NULL;
  for (int i = 0; i < count; i++) {
    Node *filter = filters->kind == Array ? at(d, filters, i) : filters;
    Node *options = params && params->kind == Array ? at(d, params, i) : params;
    FilterBuffer out = {0};
    int ok = 0, predicted = 0;
    if (named(filter, "ASCIIHexDecode") || named(filter, "AHx")) {
      ok = ascii_hex_decode(in, &out);
    } else if (named(filter, "ASCII85Decode") || named(filter, "A85")) {
      ok = ascii85_decode(in, &out);
    } else if (named(filter, "RunLengthDecode") || named(filter, "RL")) {
      ok = run_length_decode(in, &out);
    } else if (named(filter, "FlateDecode") || named(filter, "Fl")) {
      predicted = 1;
      ok = flate_decode(in, &out);
    } else if (named(filter, "LZWDecode") || named(filter, "LZW")) {
      Node *early = get(d, options, "EarlyChange");
      predicted = 1;
      ok = lzw_decode(in, &out, early ? whole(early, -1) : 1);
    }
    free(previous);
    if (!ok || (options && options->kind != Null && options->kind != Dict) ||
        (predicted && !unfilter(d, options, out.data, &out.used)) ||
        !filter_space(&out, out.used ? 0 : 1)) {
      free(out.data);
      return (Cursor){0};
    }
    previous = out.data;
    in = (Cursor){previous, previous + out.used};
  }
  size_t length = in.end - in.p;
  unsigned char *dst = reserve(d, length + 1);
  if (dst) {
    memcpy(dst, in.p, length);
    s->decoded = (Cursor){dst, dst + length};
  }
  free(previous);
  return s->decoded;
}

static Node *indirect(Document *d, Cursor c, int id, int gen) {
  if (natural(&c) != id || natural(&c) != gen || !accept(&c, "obj")) {
    return NULL;
  }
  Node *v = parse(d, &c, 0, 0);
  if (!v || v->kind == Reference) {
    return NULL;
  }
  v->id = id;
  v->gen = gen;
  if (v->kind == Dict && accept(&c, "stream")) {
    if (c.p < c.end && *c.p == '\r') {
      c.p++;
    }
    if (c.p < c.end && *c.p == '\n') {
      c.p++;
    }
    int len = whole(get(d, v, "Length"), -1);
    if (len < 0 || len > c.end - c.p) {
      return NULL;
    }
    v->kind = Stream;
    v->bytes = (Cursor){c.p, c.p + len};
    c.p += len;
    if (!accept(&c, "endstream")) {
      return NULL;
    }
  }
  return accept(&c, "endobj") ? v : NULL;
}

static Node *lookup(Document *d, int id, int gen) {
  if (id <= 0 || id >= d->size || d->depth >= 32) {
    return NULL;
  }
  Entry *e = d->xref + id;
  if (e->gen != gen || e->busy || e->offset < 0) {
    return NULL;
  }
  if (e->node) {
    return e->node;
  }
  e->busy = 1;
  d->depth++;
  if (e->container) {
    Node *s = lookup(d, e->container, 0);
    Cursor c = payload(d, s);
    int first = whole(get(d, s, "First"), -1), count = whole(get(d, s, "N"), 0);
    if (c.p && named(get(d, s, "Type"), "ObjStm") && first > 0 &&
        first <= c.end - c.p && e->offset < count && count <= 65536) {
      const unsigned char *base = c.p + first;
      int obj = -1, off = -1;
      for (int i = 0; i <= e->offset; i++) {
        obj = natural(&c);
        off = natural(&c);
        if (obj < 0 || off < 0) {
          break;
        }
      }
      if (obj == id && off >= 0 && off < c.end - base) {
        c.p = base + off;
        e->node = parse(d, &c, 0, 0);
        if (e->node) {
          e->node->id = id;
        }
      }
    }
  } else if (e->offset > 0 && e->offset < d->file.end - d->file.p) {
    e->node = indirect(d, (Cursor){d->file.p + e->offset, d->file.end}, id, gen);
  }
  d->depth--;
  e->busy = 0;
  return e->node;
}

static int grow_index(Document *d, int size) {
  if (size <= d->size) {
    return 1;
  }
  if (size > 1000000) {
    return 0;
  }
  Entry *x = realloc(d->xref, (size_t)size * sizeof *x);
  if (!x) {
    return 0;
  }
  memset(x + d->size, 0, (size - d->size) * sizeof *x);
  d->xref = x;
  d->size = size;
  return 1;
}

static Node *index_stream(Document *d, Cursor c) {
  Cursor header = c;
  int id = natural(&header), gen = natural(&header);
  if (id <= 0 || gen < 0) {
    return NULL;
  }
  Node *s = indirect(d, c, id, gen);
  if (!s || !named(get(d, s, "Type"), "XRef")) {
    return NULL;
  }
  int size = whole(get(d, s, "Size"), 0);
  if (size <= 0 || !grow_index(d, size)) {
    return NULL;
  }
  Node *index = get(d, s, "Index"), *widths = get(d, s, "W");
  if (!widths || widths->kind != Array || widths->count != 3) {
    return NULL;
  }
  int w[3];
  for (int i = 0; i < 3; i++) {
    w[i] = whole(at(d, widths, i), -1);
    if (w[i] < 0 || w[i] > 8) {
      return NULL;
    }
  }
  c = payload(d, s);
  if (!c.p || w[0] + w[1] + w[2] == 0) {
    return NULL;
  }
  if (index && (index->kind != Array || index->count > 2048 || index->count % 2)) {
    return NULL;
  }
  for (int k = 0; k < (index ? index->count : 2); k += 2) {
    int start = index ? whole(at(d, index, k), -1) : 0,
        n = index ? whole(at(d, index, k + 1), -1) : size;
    if (start < 0 || n < 0 || start > size - n) {
      return NULL;
    }
    for (int i = start; i < start + n; i++) {
      int values[3] = {1, 0, 0};
      for (int j = 0; j < 3; j++) {
        if (w[j]) {
          values[j] = 0;
        }
        for (int b = 0; b < w[j]; b++) {
          if (c.p == c.end || values[j] > 0x7fffff) {
            return NULL;
          }
          values[j] = 256 * values[j] + *c.p++;
        }
      }
      Entry *e = &d->xref[i];
      if (e->offset || e->container) {
        continue;
      }
      if (values[0] == 1) {
        e->offset = values[1];
        e->gen = values[2];
      } else if (values[0] == 2) {
        e->container = values[1];
        e->offset = values[2];
      } else {
        e->offset = -1;
      }
    }
  }
  return s;
}

static int open_doc(Document *d, const unsigned char *bytes, size_t length) {
  if (!bytes || length < 16 || length > 67108864 || memcmp(bytes, "%PDF-", 5)) {
    return 0;
  }
  d->file = (Cursor){bytes, bytes + length};
  size_t i = length - 9;
  while (i > 0 && memcmp(bytes + i, "startxref", 9)) {
    i--;
  }
  if (!i) {
    return 0;
  }
  Cursor c = {bytes + i + 9, bytes + length};
  int offset = natural(&c);
  int visited[64];
  for (int pass = 0; pass < 64; pass++) {
    if (offset <= 0 || (size_t)offset >= length) {
      return 0;
    }
    /* Linearized PDFs can place the main xref later in the file. */
    for (int j = 0; j < pass; j++) {
      if (visited[j] == offset) {
        return 0;
      }
    }
    visited[pass] = offset;
    c.p = bytes + offset;
    Node *trailer;
    if (accept(&c, "xref")) {
      while (!accept(&c, "trailer")) {
        int start = natural(&c), n = natural(&c);
        if (start < 0 || n <= 0 || start > 1000000 - n || !grow_index(d, start + n)) {
          return 0;
        }
        for (int j = start; j < start + n; j++) {
          int pos = natural(&c), gen = natural(&c);
          if (pos < 0 || gen < 0) {
            return 0;
          }
          int used = accept(&c, "n");
          if (!used && !accept(&c, "f")) {
            return 0;
          }
          Entry *e = d->xref + j;
          if (!e->offset && !e->container) {
            e->offset = used ? pos : -1;
            e->gen = gen;
          }
        }
      }
      trailer = parse(d, &c, 0, 0);
    } else {
      trailer = index_stream(d, c);
    }
    if (!trailer || (trailer->kind != Dict && trailer->kind != Stream) ||
        raw_field(d, trailer, "Encrypt")) {
      return 0;
    }
    if (!d->trailer) {
      d->trailer = trailer;
    }
    int prev = whole(get(d, trailer, "Prev"), 0);
    if (!prev) {
      return !d->error;
    }
    offset = prev;
  }
  return 0;
}
#endif
