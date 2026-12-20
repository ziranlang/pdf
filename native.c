#include "book.h"
#include "zx/json.h"
#ifdef __EMSCRIPTEN__
#include "platform/web/service.h"
#include <stdlib.h>
#else
#include "services.h"
#endif

static ZxValue call(ZxRuntime *r, void *state, ZxValue input) {
  (void)state;
  ZxValue parsed = zx_json_parse(r, input, 1);
  ZxValue request = zx_get(r, parsed, zx_utf8(r, "value"));
  if (request.type == ZX_OBJECT) {
    ZxValue op = zx_get(r, request, zx_utf8(r, "op"));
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
  zx_register_service(runtime, "pdf", call, NULL, NULL);
#endif
}
