#ifndef ZIRAN_PDF_READER_H
#define ZIRAN_PDF_READER_H
#include <cairo.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  char *subtype;
  double rect[4];
  unsigned flags;
  char *name, *contents, *modified, *author, *subject;
  char color[8], *created;
  double border, opacity;
} PdfAnnotation;

typedef struct {
  int count;
  double width, height;
  char *text;
  cairo_surface_t *surface;
  PdfAnnotation *annotations;
  size_t annotation_count;
  int annotations_complete;
} PdfPage;

/* Zero-based page. On success the caller owns the result until pdf_page_clear. */
int pdf_read_page(const unsigned char *bytes, size_t length, int index, int edge,
                  PdfPage *out);
void pdf_page_clear(PdfPage *page);
#endif
