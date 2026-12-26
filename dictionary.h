#ifndef ZIRAN_PDF_DICTIONARY_H
#define ZIRAN_PDF_DICTIONARY_H
#include <dlfcn.h>
#include <glib.h>

/* qpdf 12 C ABI, shared by annotation extraction and structured object reads. */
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
  PdfObject (*object)(PdfData, int, int);
  PdfObject (*trailer)(PdfData);
  PdfObject (*stream_dict)(PdfData, PdfObject);
  void (*keys)(PdfData, PdfObject);
  int (*more)(PdfData);
  const char *(*next)(PdfData);
  int (*has)(PdfData, PdfObject, const char *);
  int (*id)(PdfData, PdfObject);
  int (*generation)(PdfData, PdfObject);
  int (*boolean)(PdfData, PdfObject, int *);
  int (*integer)(PdfData, PdfObject, long long *);
  int (*raw)(PdfData, PdfObject, const char **, size_t *);
  int (*stream)(PdfData, PdfObject);
  int (*null_value)(PdfData, PdfObject);
} PdfDictionary;

static const PdfDictionary *dictionary_api(void) {
  static gsize ready;
  static PdfDictionary api;
  if (g_once_init_enter(&ready)) {
    void *lib = dlopen("libqpdf.so.30", RTLD_NOW | RTLD_LOCAL);
    if (lib) {
      api.object = dlsym(lib, "qpdf_get_object_by_id");
      api.trailer = dlsym(lib, "qpdf_get_trailer");
      api.stream_dict = dlsym(lib, "qpdf_oh_get_dict");
      api.keys = dlsym(lib, "qpdf_oh_begin_dict_key_iter");
      api.more = dlsym(lib, "qpdf_oh_dict_more_keys");
      api.next = dlsym(lib, "qpdf_oh_dict_next_key");
      api.has = dlsym(lib, "qpdf_oh_has_key");
      api.id = dlsym(lib, "qpdf_oh_get_object_id");
      api.generation = dlsym(lib, "qpdf_oh_get_generation");
      api.boolean = dlsym(lib, "qpdf_oh_get_value_as_bool");
      api.integer = dlsym(lib, "qpdf_oh_get_value_as_longlong");
      api.raw = dlsym(lib, "qpdf_oh_get_value_as_string");
      api.stream = dlsym(lib, "qpdf_oh_is_stream");
      api.null_value = dlsym(lib, "qpdf_oh_is_null");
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

#endif
