#include "reader.h"
#include "annotations.h"
#include "objects.h"
#include <dlfcn.h>
#include <glib-object.h>
#include <math.h>

/* Poppler GLib ABI 8. Keep export and preview available on hosts without the
 * PDF viewer library. GLib registers process-wide types, so never unload it. */
typedef struct _PopplerDocument PopplerDocument;
typedef struct _PopplerPage PopplerPage;

typedef struct {
  PopplerDocument *(*open)(GBytes *, const char *, GError **);
  int (*count)(PopplerDocument *);
  PopplerPage *(*page)(PopplerDocument *, int);
  void (*size)(PopplerPage *, double *, double *);
  char *(*text)(PopplerPage *);
  void (*render)(PopplerPage *, cairo_t *);
} Reader;

static const Reader *provider(void) {
  static gsize ready;
  static Reader api;
  if (g_once_init_enter(&ready)) {
    void *lib = dlopen("libpoppler-glib.so.8", RTLD_NOW | RTLD_LOCAL);
    if (lib) {
      api.open = dlsym(lib, "poppler_document_new_from_bytes");
      api.count = dlsym(lib, "poppler_document_get_n_pages");
      api.page = dlsym(lib, "poppler_document_get_page");
      api.size = dlsym(lib, "poppler_page_get_size");
      api.text = dlsym(lib, "poppler_page_get_text");
      api.render = dlsym(lib, "poppler_page_render");
    }
    g_once_init_leave(&ready, 1);
  }
  return api.open && api.count && api.page && api.size && api.text && api.render ? &api
                                                                                 : NULL;
}

void pdf_page_clear(PdfPage *page) {
  for (size_t i = 0; i < page->annotation_count; ++i) {
    PdfAnnotation *a = &page->annotations[i];
    g_free(a->subtype);
    g_free(a->name);
    g_free(a->contents);
    g_free(a->modified);
    g_free(a->author);
    g_free(a->subject);
    g_free(a->created);
  }
  g_free(page->annotations);
  if (page->surface) {
    cairo_surface_destroy(page->surface);
  }
  g_free(page->text);
  *page = (PdfPage){0};
}

int pdf_read_page(const unsigned char *bytes, size_t length, int index, int edge,
                  PdfPage *out) {
  if (!bytes || !out || !length || length > 64u * 1024u * 1024u || index < 0 ||
      edge < 1 || edge > 4096) {
    return 0;
  }
  const Reader *api = provider();
  if (!api) {
    return 0;
  }
  GBytes *input = g_bytes_new_static(bytes, length);
  PopplerDocument *doc = api->open(input, NULL, NULL);
  g_bytes_unref(input);
  if (!doc) {
    return 0;
  }
  PdfPage result = {.count = api->count(doc)};
  PopplerPage *page = index < result.count ? api->page(doc, index) : NULL;
  int ok = 0;
  if (page) {
    api->size(page, &result.width, &result.height);
    double scale = edge / fmax(result.width, result.height);
    if (isfinite(scale) && scale > 0 && result.width > 0 && result.height > 0) {
      int w = (int)fmax(1, round(result.width * scale));
      int h = (int)fmax(1, round(result.height * scale));
      result.surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
      cairo_t *draw = cairo_create(result.surface);
      cairo_set_source_rgb(draw, 1, 1, 1);
      cairo_paint(draw);
      cairo_scale(draw, scale, scale);
      api->render(page, draw);
      ok = cairo_status(draw) == CAIRO_STATUS_SUCCESS &&
           cairo_surface_status(result.surface) == CAIRO_STATUS_SUCCESS;
      cairo_destroy(draw);
      pdf_annotations(bytes, length, index, &result);
      result.text = api->text(page);
      if (!result.text) {
        result.text = g_strdup("");
      }
    }
    g_object_unref(page);
  }
  g_object_unref(doc);
  if (!ok) {
    pdf_page_clear(&result);
    return 0;
  }
  *out = result;
  return 1;
}
