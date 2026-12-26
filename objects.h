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

typedef struct {
  const PdfDictionary *api;
  PdfData doc;
  const ObjectModel *model;
  size_t remaining;
  PdfFields result;
} ObjectReader;

void pdf_fields_clear(PdfFields *result) {
  for (size_t i = 0; i < result->count; ++i) {
    g_free(result->fields[i].key);
    g_free(result->fields[i].value);
  }
  g_free(result->fields);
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

static char *array_value(ObjectReader *r, PdfObject obj, unsigned types) {
  int n = r->api->count(r->doc, obj);
  if (types & PT_ARRAY) {
    return g_strdup_printf("%d", n);
  }
  if (!((n == 4 && (types & PT_RECTANGLE)) || (n == 6 && (types & PT_MATRIX)))) {
    return NULL;
  }
  GString *values = g_string_new(NULL);
  for (int i = 0; i < n; ++i) {
    double number;
    char buffer[G_ASCII_DTOSTR_BUF_SIZE];
    if (!r->api->number(r->doc, r->api->item(r->doc, obj, i), &number) ||
        !isfinite(number)) {
      g_string_free(values, TRUE);
      return NULL;
    }
    if (i) {
      g_string_append_c(values, ' ');
    }
    g_string_append(values, g_ascii_dtostr(buffer, sizeof buffer, number));
  }
  return g_string_free(values, FALSE);
}

static char *field_string(const char *bytes, size_t length, unsigned types) {
  if (length > MAX_FIELD_BYTES) {
    return NULL;
  }
  if (types & (PT_STRING_BYTE | PT_STRING)) {
    static const char hex[] = "0123456789abcdef";
    char *encoded = g_malloc(2 * length + 1);
    for (size_t i = 0; i < length; ++i) {
      unsigned byte = (unsigned char)bytes[i];
      encoded[2 * i] = hex[byte >> 4];
      encoded[2 * i + 1] = hex[byte & 15];
    }
    encoded[2 * length] = 0;
    return encoded;
  }
  if (!g_utf8_validate(bytes, length, NULL) ||
      ((types & PT_STRING_ASCII) && !g_str_is_ascii(bytes))) {
    return NULL;
  }
  return g_strndup(bytes, length);
}

/* Return decoded scalars and bounded summaries of composite values. Never
 * recursively expand references, execute actions or decompress embedded files. */
static int decode_field(ObjectReader *r, PdfObject obj, const FieldRule *rule,
                        PdfField *f) {
  const PdfDictionary *a = r->api;
  PdfData d = r->doc;
  unsigned types = rule->types;
  f->object_number = a->id(d, obj);
  f->generation = a->generation(d, obj);
  f->status = "type";
  f->type = "unknown";
  if ((rule->reference == INDIRECT && !f->object_number) ||
      (rule->reference == DIRECT && f->object_number)) {
    f->status = "reference";
    return 1;
  }
  const char *text;
  size_t size;
  long long integer;
  int boolean;
  double number;
  if (a->null_value(d, obj)) {
    f->type = "null";
    if (types & PT_NULL) {
      f->value = g_strdup("null");
    }
  } else if (a->array(d, obj)) {
    f->type = "array";
    f->value = array_value(r, obj, types);
  } else if (a->dict(d, obj)) {
    f->type = "dictionary";
    if (types & (PT_DICTIONARY | PT_NAME_TREE | PT_NUMBER_TREE)) {
      int count = 0;
      a->keys(d, obj);
      while (a->more(d)) {
        if (++count > MAX_FIELDS || !a->next(d)) {
          return 0;
        }
      }
      f->value = g_strdup_printf("%d", count);
    }
  } else if (a->stream(d, obj)) {
    f->type = "stream";
    if ((types & PT_STREAM) &&
        a->integer(d, a->key(d, a->stream_dict(d, obj), "/Length"), &integer) &&
        integer >= 0) {
      f->value = g_strdup_printf("%lld", integer);
    }
  } else if (a->name(d, obj, &text, &size)) {
    f->type = "name";
    if ((types & PT_NAME) && size && text[0] == '/' && size <= MAX_FIELD_BYTES &&
        g_utf8_validate(text, size, NULL)) {
      f->value = g_strndup(text + 1, size - 1);
      if (!permitted_name(rule->names, f->value)) {
        f->status = "choice";
        return 1;
      }
    }
  } else if (a->boolean(d, obj, &boolean)) {
    f->type = "boolean";
    if (types & PT_BOOLEAN) {
      f->value = g_strdup(boolean ? "true" : "false");
    }
  } else if (a->integer(d, obj, &integer)) {
    f->type = "integer";
    if (types & (PT_NUMBER | PT_INTEGER | PT_BITMASK)) {
      f->value = g_strdup_printf("%lld", integer);
    }
  } else if (a->number(d, obj, &number)) {
    f->type = "number";
    if ((types & PT_NUMBER) && isfinite(number)) {
      char buffer[G_ASCII_DTOSTR_BUF_SIZE];
      f->value = g_strdup(g_ascii_dtostr(buffer, sizeof buffer, number));
    }
  } else if (a->raw(d, obj, &text, &size)) {
    f->type = "string";
    if (types &
        (PT_STRING | PT_STRING_BYTE | PT_STRING_ASCII | PT_STRING_TEXT | PT_DATE)) {
      if (size > MAX_FIELD_BYTES) {
        return 0;
      }
      /* A union may allow arbitrary bytes alongside a more specific text
       * representation. Never transcode binary data through PDFDocEncoding. */
      if (types & (PT_STRING_BYTE | PT_STRING)) {
        if ((types & PT_DATE) && size >= 2 && !memcmp(text, "D:", 2)) {
          types = PT_DATE;
        } else if ((types & PT_STRING_ASCII) && !memchr(text, 0, size) &&
                   g_str_is_ascii(text)) {
          types = PT_STRING_ASCII;
        } else {
          types = PT_STRING_BYTE;
        }
      }
      if ((types & (PT_STRING_TEXT | PT_DATE)) && !a->text(d, obj, &text, &size)) {
        return 0;
      }
      f->value = field_string(text, size, types);
    }
  }
  if (f->value) {
    f->status = "ok";
  }
  return 1;
}

static int append_field(ObjectReader *r, const FieldRule *rule, const char *key,
                        PdfObject obj, int present) {
  if (r->result.count >= MAX_FIELDS) {
    return 0;
  }
  PdfField *field = &r->result.fields[r->result.count++];
  field->key = g_strdup(key);
  field->declaration = rule->key;
  if (!present) {
    field->type = "null";
    field->status = rule->required ? "missing" : "absent";
  } else if (!decode_field(r, obj, rule, field)) {
    return 0;
  }
  size_t used = strlen(key) + (field->value ? strlen(field->value) : 0);
  if (used > r->remaining) {
    return 0;
  }
  r->remaining -= used;
  return 1;
}

static int read_array_model(ObjectReader *r, PdfObject obj) {
  const ObjectModel *model = r->model;
  int n = r->api->count(r->doc, obj);
  if (n < 0 || n > MAX_FIELDS) {
    return 0;
  }
  const FieldRule *rules = field_rules + model->first;
  int repeat = model->repeat;
  if (!strcmp(rules[model->count - 1].key, "*")) {
    repeat = 1;
  }
  int start = model->count - repeat;
  int limit = MAX(n, start);
  for (int i = 0; i < limit; ++i) {
    if (i >= start && !repeat) {
      break;
    }
    const FieldRule *rule = &rules[i < start ? i : start + (i - start) % repeat];
    char key[16];
    g_snprintf(key, sizeof key, "%d", i);
    PdfObject value = i < n ? r->api->item(r->doc, obj, i) : 0;
    if (!append_field(r, rule, key, value, i < n)) {
      return 0;
    }
  }
  return 1;
}

static int read_dictionary_model(ObjectReader *r, PdfObject obj) {
  const PdfDictionary *a = r->api;
  PdfData d = r->doc;
  const FieldRule *rules = field_rules + r->model->first;
  const FieldRule *wildcard = NULL;
  for (int i = 0; i < r->model->count; ++i) {
    const FieldRule *rule = rules + i;
    if (!strcmp(rule->key, "*")) {
      wildcard = rule;
      continue;
    }
    char key[64];
    g_snprintf(key, sizeof key, "/%s", rule->key);
    int present = a->has(d, obj, key);
    if (!append_field(r, rule, rule->key, present ? a->key(d, obj, key) : 0, present)) {
      return 0;
    }
  }
  if (!wildcard) {
    return 1;
  }
  /* qpdf has one active dictionary iterator per document. Save the keys
   * before inspecting values which might themselves be dictionaries. */
  GPtrArray *keys = g_ptr_array_new_with_free_func(g_free);
  int ok = 1;
  size_t remaining = r->remaining;
  a->keys(d, obj);
  while (a->more(d)) {
    const char *key = a->next(d);
    if (!key || key[0] != '/' || strlen(key) > remaining || keys->len >= MAX_FIELDS ||
        !g_utf8_validate(key, -1, NULL)) {
      ok = 0;
      break;
    }
    remaining -= strlen(key);
    int known = 0;
    for (int i = 0; i < r->model->count; ++i) {
      if (!strcmp(rules[i].key, key + 1) && &rules[i] != wildcard) {
        known = 1;
        break;
      }
    }
    if (!known) {
      g_ptr_array_add(keys, g_strdup(key));
    }
  }
  for (guint i = 0; ok && i < keys->len; ++i) {
    const char *key = g_ptr_array_index(keys, i);
    ok = append_field(r, wildcard, key + 1, a->key(d, obj, key), 1);
  }
  g_ptr_array_unref(keys);
  return ok;
}

int pdf_read_object(const unsigned char *bytes, size_t length, int number,
                    int generation, const char *model, PdfFields *out) {
  if (!out || !bytes || !length || length > 64u * 1024u * 1024u || !model ||
      number < 0 || generation < 0 || generation > 65535 || (!number && generation)) {
    return 0;
  }
  const ObjectModel *spec = bsearch(model, object_models, G_N_ELEMENTS(object_models),
                                    sizeof *object_models, model_compare);
  const PdfDictionary *api = dictionary_api();
  if (!spec || !api || !api->object || !api->trailer || !api->stream_dict ||
      !api->keys || !api->more || !api->next || !api->has || !api->id ||
      !api->generation || !api->boolean || !api->integer || !api->raw || !api->stream ||
      !api->null_value) {
    return 0;
  }
  ObjectReader r = {api, api->init(), spec, MAX_DECODED_BYTES, {0}};
  if (!r.doc) {
    return 0;
  }
  api->silence(r.doc);
  api->warnings(r.doc, 1);
  int ok = 0;
  if (!(api->read(r.doc, "PDF resource", (const char *)bytes, length, NULL) & 2)) {
    PdfObject obj =
        number ? api->object(r.doc, number, generation) : api->trailer(r.doc);
    r.result.fields = g_new0(PdfField, MAX_FIELDS);
    if (spec->container == PDF_ARRAY && api->array(r.doc, obj)) {
      ok = read_array_model(&r, obj);
    } else if (spec->container == PDF_STREAM && api->stream(r.doc, obj)) {
      ok = read_dictionary_model(&r, api->stream_dict(r.doc, obj));
    } else if (spec->container == PDF_DICT && api->dict(r.doc, obj)) {
      ok = read_dictionary_model(&r, obj);
    }
    ok = ok && !api->error(r.doc);
  }
  api->cleanup(&r.doc);
  if (!ok) {
    pdf_fields_clear(&r.result);
    return 0;
  }
  *out = r.result;
  return 1;
}
#endif
