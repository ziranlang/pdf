#include "services.h"
#include "../json/host.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static unsigned char *read_file(const char *path, size_t *size) {
  FILE *f = fopen(path, "rb");
  assert(f);
  assert(!fseek(f, 0, SEEK_END));
  long n = ftell(f);
  assert(n > 0 && !fseek(f, 0, SEEK_SET));
  unsigned char *bytes = calloc((size_t)n + 1, 1);
  assert(bytes && fread(bytes, 1, (size_t)n, f) == (size_t)n);
  fclose(f);
  *size = (size_t)n;
  return bytes;
}

void zx_pdf_prepare(ZxRuntime *, void *);

/* Replies are raw JSON data. A value with no RFC 8259 form is a defect in
 * this provider: fail with its name instead of dropping it. */
static ZxValue pdf_wire(ZxRuntime *r, ZxValue data) {
  ZiranJsonHostResult written = ziran_json_host_write(r, data);
  if (written.error) {
    zx_error("pdf JSON data: %s", written.error);
  }
  return written.value;
}

static ZxValue render(ZxRuntime *r, ZxValue request) {
  zx_set(r, request, zx_utf8(r, "op"), zx_utf8(r, "book"));
  return r->call_service(r, zx_utf8(r, "pdf"), pdf_wire(r, request));
}

int main(int argc, char **argv) {
  assert(argc == 6);
  ZxRuntime r = {0};
  zx_pdf_prepare(&r, NULL);
  for (int i = 1; i <= 3; i++) {
    size_t n;
    unsigned char *bytes = read_file(argv[i], &n);
    assert(zx_resource_append(&r, i == 1 ? "font/otf" : "image/png", bytes, n) ==
           (unsigned)i - 1);
  }
  size_t n;
  unsigned char *json = read_file(argv[4], &n);
  ZxValue request = ziran_json_host_read(&r, zx_utf8(&r, (char *)json)).value;
  ZxValue reply = render(&r, request);
  ZxValue object = ziran_json_host_read(&r, reply).value;
  ZxValue image = zx_get(&r, object, zx_utf8(&r, "image"));
  if (image.type == ZX_OBJECT) {
    ZxValue id = zx_get(&r, image, zx_utf8(&r, "__ziranResource"));
    assert(id.type == ZX_NUMBER && id.number >= 0 &&
           id.number < r.program.resource_count);
    const ZxResource *png = &r.program.resources[(unsigned)id.number];
    FILE *out = fopen(argv[5], "wb");
    assert(out && fwrite(png->bytes, 1, png->length, out) == png->length);
    assert(!fclose(out));
  }
  char *text = zx_to_utf8(&r, reply);
  assert(text);
  puts(text);
  free(text);
  free(json);
  zx_dispose(&r);
}
