#ifndef ZIRAN_PDF_LAYOUT_H
#define ZIRAN_PDF_LAYOUT_H
#include "zx/runtime.h"
#include <math.h>

typedef struct {
  double width, height, page_width, page_height;
  int booklet, landscape, staples, fold_line, staple_lines;
  int preview, bound, turns, moon_southern;
  int preview_turns, preview_size, valid;
} PdfLayout;

/* Millimetres shared by the native and Android painters. */
static inline PdfLayout zx_pdf_layout(ZxRuntime *r, ZxValue request) {
  ZxValue layout = zx_get(r, request, zx_utf8(r, "layout"));
  PdfLayout out = {0};
  out.valid = 1;
  out.bound = layout.type != ZX_OBJECT;
  ZxValue value = zx_get(r, request, zx_utf8(r, "preview"));
  out.preview = value.type == ZX_BOOLEAN && value.number;
  double short_edge = 210, long_edge = 297;
  out.moon_southern = 1;
  if (!out.bound) {
    ZxValue paper = zx_get(r, layout, zx_utf8(r, "paper"));
    int size = 4;
    if (paper.type != ZX_VOID) {
      if (paper.type != ZX_STRING || paper.heap->length != 2 ||
          paper.heap->text[0] != 'A' || paper.heap->text[1] < '3' ||
          paper.heap->text[1] > '6') {
        out.valid = 0;
        return out;
      }
      size = paper.heap->text[1] - '0';
    }
    if (size == 3) {
      short_edge = 297;
      long_edge = 420;
    }
    if (size == 5) {
      short_edge = 148.5;
      long_edge = 210;
    }
    if (size == 6) {
      short_edge = 105;
      long_edge = 148;
    }
    value = zx_get(r, layout, zx_utf8(r, "booklet"));
    out.booklet = size == 5 && value.type == ZX_BOOLEAN && value.number;
    value = zx_get(r, layout, zx_utf8(r, "landscape"));
    out.landscape = !out.booklet && value.type == ZX_BOOLEAN && value.number;
    value = zx_get(r, layout, zx_utf8(r, "staples"));
    out.staples = out.booklet && value.type == ZX_BOOLEAN && value.number;
    value = zx_get(r, layout, zx_utf8(r, "foldLine"));
    out.fold_line = out.booklet && !(value.type == ZX_BOOLEAN && !value.number);
    value = zx_get(r, layout, zx_utf8(r, "stapleLines"));
    out.staple_lines = out.booklet && value.type == ZX_BOOLEAN && value.number;
    value = zx_get(r, layout, zx_utf8(r, "moonSouthern"));
    out.moon_southern = !(value.type == ZX_BOOLEAN && !value.number);
    value = zx_get(r, layout, zx_utf8(r, "turns"));
    if (value.type == ZX_NUMBER && isfinite(value.number)) {
      out.turns = (int)fmod(fabs(value.number), 4);
    }
    /* Export never reads or validates this viewing preference. */
    if (out.preview) {
      value = zx_get(r, layout, zx_utf8(r, "previewTurns"));
      if (value.type != ZX_VOID) {
        if (value.type != ZX_NUMBER || !isfinite(value.number) || value.number < 0 ||
            value.number > 3 || floor(value.number) != value.number) {
          out.valid = 0;
          return out;
        }
        out.preview_turns = (int)value.number;
      }
      value = zx_get(r, layout, zx_utf8(r, "previewSize"));
      if (value.type != ZX_VOID) {
        if (value.type != ZX_NUMBER || !(value.number >= 64) || value.number > 2048 ||
            floor(value.number) != value.number) {
          out.valid = 0;
          return out;
        }
        out.preview_size = (int)value.number;
      }
    }
  }
  if (out.booklet) {
    short_edge = 210;
    long_edge = 297;
  }
  int wide = out.booklet || out.landscape;
  out.width = wide ? long_edge : short_edge;
  out.height = wide ? short_edge : long_edge;
  out.page_width = out.width / (out.booklet ? 2 : 1);
  out.page_height = out.height;
  if (out.turns % 2) {
    double edge = out.width;
    out.width = out.height;
    out.height = edge;
  }
  return out;
}
#endif
