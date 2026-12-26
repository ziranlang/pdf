#ifndef ZIRAN_PDF_READER_H
#define ZIRAN_PDF_READER_H
#include <cairo.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  int count;
  double width, height;
  char *text;
  cairo_surface_t *surface;
} PdfPage;

/* Zero-based page. On success the caller owns the result until pdf_page_clear. */
int pdf_read_page(const unsigned char *bytes, size_t length, int index, int edge,
                  PdfPage *out);
void pdf_page_clear(PdfPage *page);
#endif
