#include <ziran_value.h>

static zx_value pdf_request(const char *op) {
  zx_value body = zxv_object();
  zxv_set(body, zxv_string("op"), zxv_string(op));
  return body;
}

static zx_value send_request(zx_value body) {
  return zxv_call1(zxv_service("pdf"), zxv_json_stringify(body));
}

static zx_value parse_reply(zx_value reply) {
  return zxv_get(zxv_json_parse_safe(reply), zxv_string("value"));
}

static zx_value pdf_export_book(zx_value pages, zx_value title, zx_value font,
                                zx_value layout, zx_value preview) {
  zx_value body = pdf_request("book");
  zxv_set(body, zxv_string("layout"), layout);
  zxv_set(body, zxv_string("preview"), preview);
  zxv_set(body, zxv_string("pages"), pages);
  zxv_set(body, zxv_string("title"), title);
  zxv_set(body, zxv_string("font"), font);
  zx_value reply = send_request(body);
  if (!zxv_is_string(reply)) {
    return zxv_undefined();
  }
  return zxv_get(parse_reply(reply),
                 zxv_string(zxv_equal(preview, zxv_boolean(1)) ? "image" : "path"));
}

static zx_value pdf_read(zx_value source, zx_value page, zx_value edge, zx_value view) {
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
  if (!zxv_equal(view, zxv_undefined())) {
    zxv_set(body, zxv_string("view"), view);
  }
  zx_value reply = send_request(body);
  if (!zxv_is_string(reply)) {
    return zxv_undefined();
  }
  return zxv_get(parse_reply(reply), zxv_string("page"));
}

static zx_value pdf_read_object_fields(zx_value source, zx_value number, zx_value model,
                                       zx_value generation) {
  if (zxv_equal(generation, zxv_undefined())) {
    generation = zxv_number(0);
  }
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
  zx_value reply = send_request(body);
  return zxv_is_string(reply) ? zxv_get(parse_reply(reply), zxv_string("fields"))
                              : zxv_undefined();
}

static zx_value export_book(zx_value pages, zx_value title, zx_value font,
                            zx_value layout) {
  return pdf_export_book(pages, title, font, layout, zxv_boolean(0));
}

static zx_value preview_book(zx_value pages, zx_value font, zx_value layout) {
  return pdf_export_book(pages, zxv_string(""), font, layout, zxv_boolean(1));
}

static void zx_module_init(void) {
  zxv_type_source(
      "import type { Resource } from 'ziran';\n"
      "import type { BookPage, BookLayout, PdfPage, PdfView, PdfObjectField } from "
      "'./pdf';\n"
      "export declare function readPage(source: Resource, page: number, edge: number, "
      "view?: PdfView): "
      "PdfPage | undefined;\n"
      "export declare function readObject(source: Resource, objectNumber: number, "
      "model: string, generation?: number): PdfObjectField[] | undefined;\n"
      "export declare function exportBookPdf(pages: BookPage[], title: string, font: "
      "Resource, layout?: BookLayout): string | undefined;\n"
      "export declare function previewBookSide(pages: BookPage[], font: Resource, "
      "layout: BookLayout): Resource | undefined;\n");
  zxv_declared_public();
  zxv_export("readPage", zxv_callback(pdf_read));
  zxv_export("readObject", zxv_callback(pdf_read_object_fields));
  zxv_export("exportBookPdf", zxv_callback(export_book));
  zxv_export("previewBookSide", zxv_callback(preview_book));
}
