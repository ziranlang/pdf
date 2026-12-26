#ifndef ZIRAN_PDF_ANNOTATIONS_H
#define ZIRAN_PDF_ANNOTATIONS_H
#include "reader.h"
#include <dlfcn.h>
#include <glib.h>
#include <math.h>
#include <string.h>

/* The Poppler GLib mapping omits several markup classes and may synthesize
 * flags. Read original dictionary values through the qpdf 12 C ABI. */
typedef struct _qpdf_data *PdfData;
typedef unsigned PdfObject;

typedef struct {
  PdfData (*init)(void);
  void (*cleanup)(PdfData *);
  void (*silence)(PdfData);
  void (*warnings)(PdfData, int);
  int (*read)(PdfData, const char *, const char *, unsigned long long, const char *);
  int (*error)(PdfData);
  PdfObject (*page)(PdfData, size_t);
  PdfObject (*key)(PdfData, PdfObject, const char *);
  PdfObject (*item)(PdfData, PdfObject, int);
  int (*array)(PdfData, PdfObject);
  int (*dict)(PdfData, PdfObject);
  int (*count)(PdfData, PdfObject);
  int (*number)(PdfData, PdfObject, double *);
  int (*uint_value)(PdfData, PdfObject, unsigned *);
  int (*name)(PdfData, PdfObject, const char **, size_t *);
  int (*text)(PdfData, PdfObject, const char **, size_t *);
} PdfDictionary;

static const PdfDictionary *dictionary_api(void) {
  static gsize ready;
  static PdfDictionary api;
  if (g_once_init_enter(&ready)) {
    void *lib = dlopen("libqpdf.so.30", RTLD_NOW | RTLD_LOCAL);
    if (lib) {
      api.init = dlsym(lib, "qpdf_init");
      api.cleanup = dlsym(lib, "qpdf_cleanup");
      api.silence = dlsym(lib, "qpdf_silence_errors");
      api.warnings = dlsym(lib, "qpdf_set_suppress_warnings");
      api.read = dlsym(lib, "qpdf_read_memory");
      api.error = dlsym(lib, "qpdf_has_error");
      api.page = dlsym(lib, "qpdf_get_page_n");
      api.key = dlsym(lib, "qpdf_oh_get_key");
      api.item = dlsym(lib, "qpdf_oh_get_array_item");
      api.array = dlsym(lib, "qpdf_oh_is_array");
      api.dict = dlsym(lib, "qpdf_oh_is_dictionary");
      api.count = dlsym(lib, "qpdf_oh_get_array_n_items");
      api.number = dlsym(lib, "qpdf_oh_get_value_as_number");
      api.uint_value = dlsym(lib, "qpdf_oh_get_value_as_uint");
      api.name = dlsym(lib, "qpdf_oh_get_value_as_name");
      api.text = dlsym(lib, "qpdf_oh_get_value_as_utf8");
    }
    g_once_init_leave(&ready, 1);
  }
  return api.init && api.cleanup && api.silence && api.warnings && api.read &&
                 api.error && api.page && api.key && api.item && api.array &&
                 api.dict && api.count && api.number && api.uint_value && api.name &&
                 api.text
             ? &api
             : NULL;
}

typedef struct {
  const PdfDictionary *api;
  PdfData doc;
  size_t remaining;
  int complete;
} NoteReader;

static char *note_string(NoteReader *reader, PdfObject note, const char *key,
                         int name) {
  const PdfDictionary *api = reader->api;
  const char *s = NULL;
  size_t length = 0;
  PdfObject value = api->key(reader->doc, note, key);
  if (!(name ? api->name : api->text)(reader->doc, value, &s, &length) || !length) {
    return NULL;
  }
  if (length > reader->remaining || !g_utf8_validate(s, length, NULL)) {
    reader->complete = 0;
    return NULL;
  }
  reader->remaining -= length;
  size_t skip = name && s[0] == '/';
  return g_strndup(s + skip, length - skip);
}

static double note_number(NoteReader *r, PdfObject value, double initial) {
  double n;
  return r->api->number(r->doc, value, &n) && isfinite(n) ? n : initial;
}

static int note_array(NoteReader *r, PdfObject note, const char *key, double *values,
                      int limit) {
  const PdfDictionary *api = r->api;
  PdfObject array = api->key(r->doc, note, key);
  if (!api->array(r->doc, array)) {
    return 0;
  }
  int count = api->count(r->doc, array);
  for (int i = 0; i < count && i < limit; ++i) {
    values[i] = note_number(r, api->item(r->doc, array, i), 0);
  }
  return count;
}

static void read_note(NoteReader *r, PdfObject note, PdfAnnotation *out) {
  const PdfDictionary *api = r->api;
  out->subtype = note_string(r, note, "/Subtype", 1);
  out->contents = note_string(r, note, "/Contents", 0);
  out->name = note_string(r, note, "/NM", 0);
  out->modified = note_string(r, note, "/M", 0);
  out->author = note_string(r, note, "/T", 0);
  out->subject = note_string(r, note, "/Subj", 0);
  out->created = note_string(r, note, "/CreationDate", 0);
  api->uint_value(r->doc, api->key(r->doc, note, "/F"), &out->flags);
  note_array(r, note, "/Rect", out->rect, 4);
  out->opacity = note_number(r, api->key(r->doc, note, "/CA"), 1);
  double border[3];
  PdfObject style = api->key(r->doc, note, "/BS");
  if (api->dict(r->doc, style)) {
    out->border = note_number(r, api->key(r->doc, style, "/W"), 1);
  } else {
    out->border = note_array(r, note, "/Border", border, 3) >= 3 ? border[2] : -1;
  }
  double channels[4];
  int count = note_array(r, note, "/C", channels, 4);
  if (count == 1 || count == 3 || count == 4) {
    unsigned rgb[3];
    for (int j = 0; j < 3; ++j) {
      double value =
          count == 4 ? 1 - channels[j] - channels[3] : channels[count == 1 ? 0 : j];
      rgb[j] = (unsigned)round(255 * CLAMP(value, 0, 1));
    }
    g_snprintf(out->color, sizeof out->color, "#%02x%02x%02x", rgb[0], rgb[1], rgb[2]);
  }
}

static void pdf_annotations(const unsigned char *bytes, size_t length, int index,
                            PdfPage *out) {
  const PdfDictionary *api = dictionary_api();
  if (!api) {
    return;
  }
  NoteReader r = {api, api->init(), 1024 * 1024, 1};
  if (!r.doc) {
    return;
  }
  api->silence(r.doc);
  api->warnings(r.doc, 1);
  if (!(api->read(r.doc, "PDF resource", (const char *)bytes, length, NULL) & 2)) {
    PdfObject page = api->page(r.doc, index);
    if (api->dict(r.doc, page)) {
      PdfObject list = api->key(r.doc, page, "/Annots");
      int count = api->array(r.doc, list) ? api->count(r.doc, list) : 0;
      int limit = CLAMP(count, 0, 1024);
      out->annotations = g_new0(PdfAnnotation, limit);
      for (int i = 0; i < limit; ++i) {
        PdfObject note = api->item(r.doc, list, i);
        if (api->dict(r.doc, note)) {
          read_note(&r, note, &out->annotations[out->annotation_count++]);
        }
      }
      out->annotations_complete =
          r.complete && out->annotation_count == (size_t)count && !api->error(r.doc);
    }
  }
  api->cleanup(&r.doc);
}
#endif
