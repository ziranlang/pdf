#include "book.h"
#include "../json/host.h"
#ifdef __EMSCRIPTEN__
#include "platform/web/service.h"
#include <stdlib.h>
#else
#include "services.h"
#endif
#include "viewer.h"

static void dispose(void *state) {
  viewer_clear(state);
  free(state);
}

static ZxValue call(ZxRuntime *r, void *state, ZxValue input) {
  ZxValue request = ziran_json_host_read(r, input).value;
  if (request.type == ZX_OBJECT) {
    ZxValue op = zx_get(r, request, zx_utf8(r, "op"));
    ZxValue reply = viewer_call(r, state, request, op);
    if (reply.type != ZX_VOID) {
      return reply;
    }
    if (op.type == ZX_STRING && op.heap->length == 4 && op.heap->text[0] == 'b' &&
        op.heap->text[1] == 'o' && op.heap->text[2] == 'o' && op.heap->text[3] == 'k') {
      return zx_pdf_book(r, request);
    }
  }
  return zx_utf8(r, "{\"error\":\"request\"}");
}

#ifdef __EMSCRIPTEN__
static ptrdiff_t call_web(void *state, ptrdiff_t length, const uint16_t **response) {
  ZxRuntime *runtime = ((Viewer *)state)->runtime;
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
  ZxValue reply = call(runtime, state, input);
  *response = reply.heap->text;
  return reply.heap->length;
}
#endif

void zx_pdf_prepare(ZxRuntime *runtime, void *platform) {
  (void)platform;
  Viewer *viewer = calloc(1, sizeof *viewer);
  if (!viewer) {
    zx_error("cannot allocate PDF viewer");
  }
  viewer->runtime = runtime;
#ifdef __EMSCRIPTEN__
  zx_web_register_service("pdf", call_web, dispose, viewer);
#else
  zx_register_service(runtime, "pdf", call, viewer, dispose);
#endif
}
