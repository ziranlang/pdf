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

/* Borrowed UTF-8 viewer attributes for optional content. NULL fields are
 * unspecified. Language is a hyphen-separated language tag. */
typedef struct {
  const char *language, *name, *title, *organization;
} PdfView;

int pdf_read_page_view(const unsigned char *bytes, size_t length, int index, int edge,
                       const PdfView *view, PdfPage *out);

/* Zero-based page. On success the caller owns the result until pdf_page_clear. */
int pdf_read_page(const unsigned char *bytes, size_t length, int index, int edge,
                  PdfPage *out);
void pdf_page_clear(PdfPage *page);

/* A declared key or array slot with a decoded value and original reference.
 * A model describes one container, not the entire document. */
typedef struct {
  char *key, *value;
  const char *declaration, *type, *status;
  int object_number, generation;
} PdfField;

typedef struct {
  PdfField *fields;
  size_t count;
} PdfFields;

int pdf_read_object(const unsigned char *bytes, size_t length, int number,
                    int generation, const char *model, PdfFields *out);
void pdf_fields_clear(PdfFields *fields);
#endif
