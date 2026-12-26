#include "book.h"
#include "../json/host.h"
#ifdef __EMSCRIPTEN__
#include "platform/web/service.h"
#include <stdlib.h>
#else
#include "services.h"
#include "reader.h"
#include <glib.h>
#include <math.h>

typedef struct {
  ZxRuntime *runtime;
  GByteArray *png;
  int base, id;
} Viewer;

static int load_page(void *state, int id, const unsigned char **bytes, size_t *length,
                     const char **mime, int *edge) {
  Viewer *viewer = state;
  if (!viewer->png || viewer->id != id) {
    return 0;
  }
  *bytes = viewer->png->data;
  *length = viewer->png->len;
  *mime = "image/png";
  *edge = 0;
  return 1;
}

static void dispose(void *state) {
  Viewer *viewer = state;
  if (viewer->png) {
    zx_image_provider_close(viewer->runtime, viewer);
    g_byte_array_unref(viewer->png);
  }
  g_free(viewer);
}

static cairo_status_t append(void *state, const unsigned char *bytes, unsigned length) {
  g_byte_array_append(state, bytes, length);
  return CAIRO_STATUS_SUCCESS;
}

static int integer(ZxRuntime *r, ZxValue object, const char *key) {
  if (object.type != ZX_OBJECT) {
    return -1;
  }
  ZxValue n = zx_get(r, object, zx_utf8(r, key));
  return n.type == ZX_NUMBER && n.number >= 0 && n.number <= G_MAXINT &&
                 floor(n.number) == n.number
             ? (int)n.number
             : -1;
}

static ZxValue annotation_values(ZxRuntime *r, const PdfPage *page) {
  ZxValue notes = zx_array(r, NULL, 0);
  ZxValue keys[] = {
      zx_utf8(r, "subtype"), zx_utf8(r, "rect"),        zx_utf8(r, "flags"),
      zx_utf8(r, "name"),    zx_utf8(r, "contents"),    zx_utf8(r, "modified"),
      zx_utf8(r, "color"),   zx_utf8(r, "borderWidth"), zx_utf8(r, "author"),
      zx_utf8(r, "subject"), zx_utf8(r, "created"),     zx_utf8(r, "opacity")};
  for (size_t i = 0; i < page->annotation_count; ++i) {
    const PdfAnnotation *a = &page->annotations[i];
    ZxValue rect[] = {zx_number(a->rect[0]), zx_number(a->rect[1]),
                      zx_number(a->rect[2]), zx_number(a->rect[3])};
    ZxValue values[] = {zx_utf8(r, a->subtype ? a->subtype : ""),
                        zx_array(r, rect, 4),
                        zx_number(a->flags),
                        zx_utf8(r, a->name ? a->name : ""),
                        zx_utf8(r, a->contents ? a->contents : ""),
                        zx_utf8(r, a->modified ? a->modified : ""),
                        zx_utf8(r, a->color),
                        zx_number(a->border),
                        zx_utf8(r, a->author ? a->author : ""),
                        zx_utf8(r, a->subject ? a->subject : ""),
                        zx_utf8(r, a->created ? a->created : ""),
                        zx_number(a->opacity)};
    zx_set(r, notes, zx_number(i), zx_object(r, keys, values, G_N_ELEMENTS(keys)));
  }
  return notes;
}

static ZxValue read_fields(ZxRuntime *r, ZxValue request) {
  int index = integer(r, zx_get(r, request, zx_utf8(r, "source")), "__ziranResource");
  ZxValue model = zx_get(r, request, zx_utf8(r, "model"));
  char name[128];
  if (index < 0 || (unsigned)index >= r->program.resource_count ||
      model.type != ZX_STRING || !model.heap->length ||
      model.heap->length >= sizeof name) {
    return zx_utf8(r, "{}");
  }
  for (size_t i = 0; i < model.heap->length; ++i) {
    if (!model.heap->text[i] || model.heap->text[i] > 127) {
      return zx_utf8(r, "{}");
    }
    name[i] = (char)model.heap->text[i];
  }
  name[model.heap->length] = 0;
  const ZxResource *source = &r->program.resources[index];
  PdfFields fields = {0};
  if (!pdf_read_object(source->bytes, source->length, integer(r, request, "number"),
                       integer(r, request, "generation"), name, &fields)) {
    return zx_utf8(r, "{}");
  }
  ZxValue items = zx_array(r, NULL, 0);
  ZxValue keys[] = {zx_utf8(r, "key"),       zx_utf8(r, "declaration"),
                    zx_utf8(r, "type"),      zx_utf8(r, "status"),
                    zx_utf8(r, "value"),     zx_utf8(r, "objectNumber"),
                    zx_utf8(r, "generation")};
  for (size_t i = 0; i < fields.count; ++i) {
    const PdfField *f = &fields.fields[i];
    ZxValue values[] = {zx_utf8(r, f->key),
                        zx_utf8(r, f->declaration),
                        zx_utf8(r, f->type),
                        zx_utf8(r, f->status),
                        zx_utf8(r, f->value ? f->value : ""),
                        zx_number(f->object_number),
                        zx_number(f->generation)};
    zx_set(r, items, zx_number(i), zx_object(r, keys, values, G_N_ELEMENTS(keys)));
  }
  pdf_fields_clear(&fields);
  ZxValue key = zx_utf8(r, "fields");
  ZiranJsonHostResult result = ziran_json_host_write(r, zx_object(r, &key, &items, 1));
  return result.error ? zx_utf8(r, "{}") : result.value;
}

static ZxValue read_page(ZxRuntime *r, Viewer *viewer, ZxValue request) {
  int index = integer(r, zx_get(r, request, zx_utf8(r, "source")), "__ziranResource");
  if (index < 0 || (unsigned)index >= r->program.resource_count) {
    return zx_utf8(r, "{}");
  }
  const ZxResource *source = &r->program.resources[index];
  PdfPage page = {0};
  if (!pdf_read_page(source->bytes, source->length, integer(r, request, "page"),
                     integer(r, request, "edge"), &page)) {
    return zx_utf8(r, "{}");
  }
  GByteArray *png = g_byte_array_new();
  if (cairo_surface_write_to_png_stream(page.surface, append, png) !=
      CAIRO_STATUS_SUCCESS) {
    g_byte_array_unref(png);
    pdf_page_clear(&page);
    return zx_utf8(r, "{}");
  }
  if (!viewer->png) {
    viewer->base = zx_image_provider(r, load_page, NULL, viewer);
    viewer->id = viewer->base;
  } else {
    g_byte_array_unref(viewer->png);
  }
  viewer->png = png;
  viewer->id = viewer->base + (viewer->id - viewer->base) % (ZX_IMAGE_SPAN - 1) + 1;
  ZxValue image_keys[] = {zx_utf8(r, "__ziranImage"), zx_utf8(r, "mime")};
  ZxValue image_values[] = {zx_number(viewer->id), zx_utf8(r, "image/png")};
  ZxValue keys[] = {zx_utf8(r, "count"),
                    zx_utf8(r, "width"),
                    zx_utf8(r, "height"),
                    zx_utf8(r, "text"),
                    zx_utf8(r, "image"),
                    zx_utf8(r, "annotations"),
                    zx_utf8(r, "annotationsComplete")};
  ZxValue values[] = {zx_number(page.count),
                      zx_number(page.width),
                      zx_number(page.height),
                      zx_utf8(r, page.text),
                      zx_object(r, image_keys, image_values, 2),
                      annotation_values(r, &page),
                      zx_boolean(page.annotations_complete)};
  pdf_page_clear(&page);
  ZxValue key = zx_utf8(r, "page"),
          value = zx_object(r, keys, values, G_N_ELEMENTS(keys));
  ZiranJsonHostResult result = ziran_json_host_write(r, zx_object(r, &key, &value, 1));
  return result.error ? zx_utf8(r, "{}") : result.value;
}
#endif

static ZxValue call(ZxRuntime *r, void *state, ZxValue input) {
  (void)state;
  ZxValue request = ziran_json_host_read(r, input).value;
  if (request.type == ZX_OBJECT) {
    ZxValue op = zx_get(r, request, zx_utf8(r, "op"));
#ifndef __EMSCRIPTEN__
    if (op.type == ZX_STRING && op.heap->length == 4 && op.heap->text[0] == 'r' &&
        op.heap->text[1] == 'e' && op.heap->text[2] == 'a' && op.heap->text[3] == 'd') {
      return read_page(r, state, request);
    }
    if (op.type == ZX_STRING && op.heap->length == 4 && op.heap->text[0] == 'i' &&
        op.heap->text[1] == 'n' && op.heap->text[2] == 'f' && op.heap->text[3] == 'o') {
      return read_fields(r, request);
    }
#endif
    if (op.type == ZX_STRING && op.heap->length == 4 && op.heap->text[0] == 'b' &&
        op.heap->text[1] == 'o' && op.heap->text[2] == 'o' && op.heap->text[3] == 'k') {
      return zx_pdf_book(r, request);
    }
  }
  return zx_utf8(r, "{\"error\":\"request\"}");
}

#ifdef __EMSCRIPTEN__
static ptrdiff_t call_web(void *state, ptrdiff_t length, const uint16_t **response) {
  ZxRuntime *runtime = state;
  if (length < 0 || length > 32768) {
    return -1;
  }
  uint16_t *request = malloc((length + 1) * sizeof *request);
  if (!request) {
    return -1;
  }
  zx_web_request_units(0, length, request);
  ZxValue input = zx_string(runtime, request, length);
  free(request);
  ZxValue reply = call(runtime, NULL, input);
  *response = reply.heap->text;
  return reply.heap->length;
}
#endif

void zx_pdf_prepare(ZxRuntime *runtime, void *platform) {
  (void)platform;
#ifdef __EMSCRIPTEN__
  zx_web_register_service("pdf", call_web, NULL, runtime);
#else
  Viewer *viewer = g_new0(Viewer, 1);
  viewer->runtime = runtime;
  zx_register_service(runtime, "pdf", call, viewer, dispose);
#endif
}
