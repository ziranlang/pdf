#ifndef ZIRAN_PDF_ANNOTATIONS_H
#define ZIRAN_PDF_ANNOTATIONS_H
#include "reader.h"
#include "pdf_text.h"

static double unit(double x) {
  return x < 0 ? 0 : x > 1 ? 1 : x;
}

static char *note_string(Node *v, size_t *remaining, int *complete) {
  if (!v) {
    return NULL;
  }
  char *s = v->kind == Name ? copy_text(v->str) : decode_text(v);
  if (!s || strlen(s) > *remaining) {
    free(s);
    *complete = 0;
    return NULL;
  }
  *remaining -= strlen(s);
  return s;
}

static void pdf_annotations(Document *d, Node *list, PdfPage *page) {
  page->annotations_complete = 1;
  if (!list) {
    return;
  }
  if (list->kind != Array || list->count > 1024) {
    page->annotations_complete = 0;
    return;
  }
  page->annotations = calloc(list->count, sizeof *page->annotations);
  if (!page->annotations) {
    page->annotations_complete = 0;
    return;
  }
  size_t remaining = 1048576;
  for (Node *it = list->first; it; it = it->next) {
    Node *v = resolve(d, it);
    if (!v || v->kind != Dict) {
      page->annotations_complete = 0;
      continue;
    }
    PdfAnnotation *a = &page->annotations[page->annotation_count++];
    const char *keys[] = {"Subtype", "Contents", "NM",          "M",
                          "T",       "Subj",     "CreationDate"};
    char **fields[] = {&a->subtype, &a->contents, &a->name,   &a->modified,
                       &a->author,  &a->subject,  &a->created};
    for (int i = 0; i < 7; i++) {
      *fields[i] =
          note_string(get(d, v, keys[i]), &remaining, &page->annotations_complete);
    }
    numbers(d, get(d, v, "Rect"), a->rect, 4);
    a->opacity = num(get(d, v, "CA"), 1);
    a->flags = whole(get(d, v, "F"), 0);
    Node *style = get(d, v, "BS");
    a->border =
        style ? num(get(d, style, "W"), 1) : num(at(d, get(d, v, "Border"), 2), -1);
    Node *c = get(d, v, "C");
    double channels[4];
    if (c && (c->count == 1 || c->count == 3 || c->count == 4) &&
        numbers(d, c, channels, c->count)) {
      unsigned rgb[3];
      for (int i = 0; i < 3; i++) {
        double x = c->count == 4 ? 1 - channels[i] - channels[3]
                                 : channels[c->count == 1 ? 0 : i];
        rgb[i] = (unsigned)round(255 * unit(x));
      }
      snprintf(a->color, sizeof a->color, "#%02x%02x%02x", rgb[0], rgb[1], rgb[2]);
    }
  }
}
#endif
