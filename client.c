#include <ziran_value.h>

static zx_value pdf_request(const char *op) {
  zx_value body = zxv_object();
  zxv_set(body, zxv_string("op"), zxv_string(op));
  return body;
}

static zx_value send_request(zx_value transport, zx_value body) {
  return zxv_call1(transport, zxv_json_stringify(body));
}

static zx_value parse_reply(zx_value reply) {
  return zxv_get(zxv_json_parse_safe(reply), zxv_string("value"));
}

zx_value pdf_export_book(zx_value transport, zx_value pages, zx_value title,
                         zx_value font, zx_value layout, zx_value preview) {
  zx_value body = pdf_request("book");
  zxv_set(body, zxv_string("layout"), layout);
  zxv_set(body, zxv_string("preview"), preview);
  zxv_set(body, zxv_string("pages"), pages);
  zxv_set(body, zxv_string("title"), title);
  zxv_set(body, zxv_string("font"), font);
  zx_value reply = send_request(transport, body);
  if (!zxv_is_string(reply)) {
    return zxv_undefined();
  }
  return zxv_get(parse_reply(reply),
                 zxv_string(zxv_equal(preview, zxv_boolean(1)) ? "image" : "path"));
}

zx_value pdf_read(zx_value transport, zx_value source, zx_value page, zx_value edge) {
  if (!zxv_is_number(page) || !zxv_is_number(edge)) {
    return zxv_undefined();
  }
  double index = zxv_as_number(page), size = zxv_as_number(edge);
  if (!(index >= 0 && index <= 2147483647 && size >= 1 && size <= 4096) ||
      index != (int)index || size != (int)size) {
    return zxv_undefined();
  }
  zx_value body = pdf_request("read");
  zxv_set(body, zxv_string("source"), source);
  zxv_set(body, zxv_string("page"), page);
  zxv_set(body, zxv_string("edge"), edge);
  zx_value reply = send_request(transport, body);
  if (!zxv_is_string(reply)) {
    return zxv_undefined();
  }
  return zxv_get(parse_reply(reply), zxv_string("page"));
}

zx_value pdf_read_object_fields(zx_value transport, zx_value source, zx_value number,
                                zx_value model, zx_value generation) {
  if (!zxv_is_number(number) || !zxv_is_number(generation) || !zxv_is_string(model)) {
    return zxv_undefined();
  }
  double id = zxv_as_number(number), gen = zxv_as_number(generation);
  if (!(id >= 0 && id <= 2147483647 && gen >= 0 && gen <= 65535) || id != (int)id ||
      gen != (int)gen || (!id && gen)) {
    return zxv_undefined();
  }
  zx_value body = pdf_request("info");
  zxv_set(body, zxv_string("source"), source);
  zxv_set(body, zxv_string("number"), number);
  zxv_set(body, zxv_string("generation"), generation);
  zxv_set(body, zxv_string("model"), model);
  zx_value reply = send_request(transport, body);
  return zxv_is_string(reply) ? zxv_get(parse_reply(reply), zxv_string("fields"))
                              : zxv_undefined();
}
