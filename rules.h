#ifndef ZIRAN_PDF_RULES_H
#define ZIRAN_PDF_RULES_H
#include "zx/runtime.h"

typedef enum {
  PDF_RULE_SAVE,
  PDF_RULE_RESTORE,
  PDF_RULE_CLIP,
  PDF_RULE_COLOR,
  PDF_RULE_WIDTH,
  PDF_RULE_MOVE,
  PDF_RULE_LINE,
  PDF_RULE_ARC,
  PDF_RULE_CLOSE,
  PDF_RULE_FILL,
  PDF_RULE_STROKE,
  PDF_RULE_TRANSLATE,
  PDF_RULE_SCALE,
  PDF_RULE_TEXT,
  PDF_RULE_IMAGE, /* Box in a..d, host image token in e. */
  PDF_RULE_CURVE  /* Shared with the art serializer. */
} PdfRuleOp;

typedef struct {
  PdfRuleOp op;
  double a, b, c, d, e, f;
  const char *text;
} PdfRuleCommand;

typedef struct {
  void *host;
  int (*emit)(void *, const PdfRuleCommand *);
  double (*measure)(void *, const char *, double);
  /* Pixel size of a picture and its host token, or -1. As in art.h. */
  int (*image)(void *, ZxValue, double *, double *);
} PdfRulePainter;

/* Coordinates, line widths and font sizes are millimetres. Text is borrowed. */
int zx_pdf_rules(ZxRuntime *, ZxValue, double, double, int, PdfRulePainter *);
#endif
