#ifndef ZIRAN_PDF_OBJECTS_H
#define ZIRAN_PDF_OBJECTS_H
#include "dictionary.h"
#include "reader.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Only unconditional structure is described here. Version predicates and
 * cross-object requirements need the context of the complete document. */
enum {
  PT_NULL = 1,
  PT_BOOLEAN = 2,
  PT_NUMBER = 4,
  PT_INTEGER = 8,
  PT_BITMASK = 16,
  PT_NAME = 32,
  PT_STRING = 64,
  PT_STRING_TEXT = 128,
  PT_STRING_BYTE = 256,
  PT_STRING_ASCII = 512,
  PT_DATE = 1024,
  PT_ARRAY = 2048,
  PT_MATRIX = 4096,
  PT_RECTANGLE = 8192,
  PT_DICTIONARY = 16384,
  PT_NAME_TREE = 32768,
  PT_NUMBER_TREE = 65536,
  PT_STREAM = 131072
};

enum { EITHER, DIRECT, INDIRECT };

enum { PDF_DICT, PDF_ARRAY, PDF_STREAM };

enum { MAX_FIELDS = 4096, MAX_FIELD_BYTES = 65536, MAX_DECODED_BYTES = 1048576 };

typedef struct {
  const char *key;
  unsigned types;
  int reference, required;
  const char *names;
} FieldRule;

typedef struct {
  const char *name;
  int container, first, count, repeat;
} ObjectModel;

#include "object_model.inc"

void pdf_fields_clear(PdfFields *result) {
  for (size_t i = 0; i < result->count; ++i) {
    free(result->fields[i].key);
    free(result->fields[i].value);
  }
  free(result->fields);
  *result = (PdfFields){0};
}

static int model_compare(const void *name, const void *model) {
  return strcmp(name, ((const ObjectModel *)model)->name);
}

static int permitted_name(const char *names, const char *value) {
  if (!names) {
    return 1;
  }
  size_t size = strlen(value);
  while (*names) {
    size_t used = strcspn(names, ",");
    if (used == size && !memcmp(names, value, used)) {
      return 1;
    }
    names += used;
    if (*names) {
      ++names;
    }
  }
  return 0;
}

#include "pdf_text.h"

static char *field_string(Node *v, unsigned types) {
  if (v->len > MAX_FIELD_BYTES) {
    return NULL;
  }
  if ((types & PT_DATE) && v->len >= 2 && !memcmp(v->str, "D:", 2)) {
    return decode_text(v);
  }
  if (types & PT_STRING_ASCII) {
    size_t i = 0;
    while (i < v->len && v->str[i] && (unsigned char)v->str[i] < 128) {
      i++;
    }
    if (i == v->len) {
      return copy_bytes(v->str, i);
    }
  }
  if (types & (PT_STRING | PT_STRING_BYTE)) {
    char *s = malloc(2 * v->len + 1);
    if (!s) {
      return NULL;
    }
    const char *hex = "0123456789abcdef";
    for (size_t i = 0; i < v->len; i++) {
      unsigned x = (unsigned char)v->str[i];
      s[2 * i] = hex[x >> 4];
      s[2 * i + 1] = hex[x & 15];
    }
    s[2 * v->len] = 0;
    return s;
  }
  return types & (PT_DATE | PT_STRING_TEXT) ? decode_text(v) : NULL;
}

static size_t decimal(char *buf, size_t size, double value) {
  int n = snprintf(buf, size, "%.15g", value);
  if (n < 0 || (size_t)n >= size) {
    return 0;
  }
  char *comma = strchr(buf, ',');
  if (comma) {
    *comma = '.';
  }
  return (size_t)n;
}

static void decode_field(Document *d, Node *v, const FieldRule *rule, PdfField *f) {
  static const char *names[] = {"null",   "boolean", "integer",    "number",
                                "name",   "string",  "dictionary", "array",
                                "stream", "unknown", "unknown"};
  unsigned t = rule->types;
  f->object_number = v->id;
  f->generation = v->gen;
  f->type = "unknown";
  if ((rule->reference == DIRECT && v->id) || (rule->reference == INDIRECT && !v->id)) {
    f->status = "reference";
    return;
  }
  f->type = names[v->kind];
  f->status = "type";
  char buf[256] = {0};
  switch (v->kind) {
  case Null:
    if (t & PT_NULL) {
      f->value = copy_text("null");
    }
    break;
  case Boolean:
    if (t & PT_BOOLEAN) {
      f->value = copy_text(v->number ? "true" : "false");
    }
    break;
  case Integer:
    if (t & (PT_INTEGER | PT_NUMBER | PT_BITMASK)) {
      snprintf(buf, sizeof buf, "%.0f", v->number);
    }
    break;
  case Real:
    if (t & PT_NUMBER) {
      decimal(buf, sizeof buf, v->number);
    }
    break;
  case Name:
    if (t & PT_NAME) {
      f->value = copy_text(v->str);
      if (!permitted_name(rule->names, v->str)) {
        f->status = "choice";
        return;
      }
    }
    break;
  case String:
    f->value = field_string(v, t);
    break;
  case Array:
    if (t & PT_ARRAY) {
      snprintf(buf, sizeof buf, "%d", v->count);
    } else if ((v->count == 4 && (t & PT_RECTANGLE)) ||
               (v->count == 6 && (t & PT_MATRIX))) {
      double a[6];
      if (numbers(d, v, a, v->count)) {
        size_t pos = 0;
        for (int i = 0; i < v->count; i++) {
          if (i) {
            buf[pos++] = ' ';
          }
          pos += decimal(buf + pos, sizeof buf - pos, a[i]);
        }
      }
    }
    break;
  case Dict:
    if (t & (PT_DICTIONARY | PT_NAME_TREE | PT_NUMBER_TREE)) {
      snprintf(buf, sizeof buf, "%d", v->count);
    }
    break;
  case Stream:
    if (t & PT_STREAM) {
      snprintf(buf, sizeof buf, "%zu", (size_t)(v->bytes.end - v->bytes.p));
    }
    break;
  default:
    break;
  }
  if (*buf) {
    f->value = copy_text(buf);
  }
  if (f->value) {
    f->status = "ok";
  }
}

static int append_field(Document *d, PdfFields *out, const FieldRule *rule,
                        const char *key, Node *v, size_t *budget) {
  if (out->count >= MAX_FIELDS) {
    return 0;
  }
  PdfField *f = out->fields + out->count++;
  f->key = copy_text(key);
  f->declaration = rule->key;
  if (!v) {
    f->type = "null";
    f->status = rule->required ? "missing" : "absent";
  } else {
    decode_field(d, v, rule, f);
  }
  size_t n = strlen(key) + (f->value ? strlen(f->value) : 0);
  if (!f->key || n > *budget) {
    return 0;
  }
  *budget -= n;
  return 1;
}

static int read_container(Document *d, Node *obj, const ObjectModel *model,
                          PdfFields *out) {
  if (!obj) {
    return 0;
  }
  size_t budget = MAX_DECODED_BYTES;
  const FieldRule *rules = field_rules + model->first;
  if (model->container == PDF_ARRAY) {
    if (obj->kind != Array || obj->count > MAX_FIELDS) {
      return 0;
    }
    int repeat = model->repeat;
    if (!strcmp(rules[model->count - 1].key, "*")) {
      repeat = 1;
    }
    int start = model->count - repeat;
    Node *item = obj->first;
    for (int i = 0; i < start || (item && repeat); i++) {
      char key[20];
      snprintf(key, sizeof key, "%d", i);
      const FieldRule *rule = rules + (i < start ? i : start + (i - start) % repeat);
      if (!append_field(d, out, rule, key, resolve(d, item), &budget)) {
        return 0;
      }
      if (item) {
        item = item->next;
      }
    }
    return 1;
  }
  if (model->container == PDF_STREAM ? obj->kind != Stream
                                     : obj->kind != Dict && obj != d->trailer) {
    return 0;
  }
  const FieldRule *wild = NULL;
  for (int i = 0; i < model->count; i++) {
    const FieldRule *rule = rules + i;
    if (!strcmp(rule->key, "*")) {
      wild = rule;
      continue;
    }
    Node *v = get(d, obj, rule->key);
    if (v && v->kind == Null) {
      v = NULL;
    }
    if (!append_field(d, out, rule, rule->key, v, &budget)) {
      return 0;
    }
  }
  if (wild) {
    for (Node *v = obj->first; v; v = v->next) {
      int known = 0;
      for (int i = 0; i < model->count; i++) {
        if (rules + i != wild && !strcmp(rules[i].key, v->key)) {
          known = 1;
          break;
        }
      }
      if (!known && !append_field(d, out, wild, v->key, resolve(d, v), &budget)) {
        return 0;
      }
    }
  }
  return 1;
}

int pdf_read_object(const unsigned char *bytes, size_t length, int number,
                    int generation, const char *model, PdfFields *out) {
  if (!out || !model || number < 0 || generation < 0 || generation > 65535 ||
      (!number && generation)) {
    return 0;
  }
  const ObjectModel *spec =
      bsearch(model, object_models, sizeof object_models / sizeof *object_models,
              sizeof *object_models, model_compare);
  Document d = {0};
  PdfFields result = {0};
  int ok = 0;
  if (spec && open_doc(&d, bytes, length)) {
    Node *obj = number ? lookup(&d, number, generation) : d.trailer;
    result.fields = calloc(MAX_FIELDS, sizeof *result.fields);
    ok = result.fields && read_container(&d, obj, spec, &result) && !d.error;
  }
  release_doc(&d);
  if (!ok) {
    pdf_fields_clear(&result);
    return 0;
  }
  *out = result;
  return 1;
}
#endif
