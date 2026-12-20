#ifndef ZIRAN_PDF_ART_H
#define ZIRAN_PDF_ART_H
#include "zx/runtime.h"

typedef struct {
  int op;
  double a, b, c, d, e, f;
  const char *text;
} PdfArtCommand;

typedef struct {
  void *host;
  int (*emit)(void *, const PdfArtCommand *);
  double (*measure)(void *, const char *, double);
  int (*image)(void *, ZxValue, double *, double *);
} PdfArtPainter;

/* Commands 0..13 match rules.h; 14=image, 15=curve, 16=RGBA, 17=rotate,
 * 18=new subpath. Image callback returns a nonnegative host token, -1 on error.
 * Leaf coordinates are points; poster commands scale to millimetres. */
int zx_pdf_art(ZxRuntime *, ZxValue, double, double, int, int, int, PdfArtPainter *);
#endif
