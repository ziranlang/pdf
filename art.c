#define _POSIX_C_SOURCE 200809L
#include "art.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PT_SUCCESS 0
#define PT_PI 3.14159265358979323846
#define PT_PI_2 (PT_PI / 2)

typedef struct {
  double x_advance;
} PtExtents;

typedef struct {
  int id;
  double w, h;
} PtImage;

typedef struct {
  PdfArtPainter *p;
  double size, x, y;
  int failed;
} PtCanvas;

typedef struct {
  double page_width, page_height;
  int bound, booklet, preview;
} Layout;

static int send(PtCanvas *c, int op, double a, double b, double d, double e, double f,
                double g, const char *text) {
  PdfArtCommand cmd = {op, a, b, d, e, f, g, text};
  if (!c->p->emit(c->p->host, &cmd)) {
    c->failed = 1;
  }
  return !c->failed;
}

static void pt_save(PtCanvas *c) {
  send(c, 0, 0, 0, 0, 0, 0, 0, NULL);
}

static void pt_restore(PtCanvas *c) {
  send(c, 1, 0, 0, 0, 0, 0, 0, NULL);
}

static void pt_set_source_rgb(PtCanvas *c, double a, double b, double d) {
  send(c, 3, a, b, d, 0, 0, 0, NULL);
}

static void pt_set_source_rgba(PtCanvas *c, double a, double b, double d, double e) {
  send(c, 16, a, b, d, e, 0, 0, NULL);
}

static void pt_set_line_width(PtCanvas *c, double a) {
  send(c, 4, a, 0, 0, 0, 0, 0, NULL);
}

static void pt_move_to(PtCanvas *c, double a, double b) {
  c->x = a;
  c->y = b;
  send(c, 5, a, b, 0, 0, 0, 0, NULL);
}

static void pt_line_to(PtCanvas *c, double a, double b) {
  send(c, 6, a, b, 0, 0, 0, 0, NULL);
}

static void pt_arc(PtCanvas *c, double a, double b, double d, double e, double f) {
  send(c, 7, a, b, d, e, f, 0, NULL);
}

static void pt_close_path(PtCanvas *c) {
  send(c, 8, 0, 0, 0, 0, 0, 0, NULL);
}

static void pt_fill(PtCanvas *c) {
  send(c, 9, 0, 0, 0, 0, 0, 0, NULL);
}

static void pt_stroke(PtCanvas *c) {
  send(c, 10, 0, 0, 0, 0, 0, 0, NULL);
}

static void pt_translate(PtCanvas *c, double a, double b) {
  send(c, 11, a, b, 0, 0, 0, 0, NULL);
}

static void pt_scale(PtCanvas *c, double a, double b) {
  send(c, 12, a, b, 0, 0, 0, 0, NULL);
}

static void pt_show_text(PtCanvas *c, const char *t) {
  send(c, 13, c->x, c->y, c->size, 0, 0, 0, t);
}

static void pt_curve_to(PtCanvas *c, double a, double b, double d, double e, double f,
                        double g) {
  send(c, 15, a, b, d, e, f, g, NULL);
}

static void pt_rotate(PtCanvas *c, double a) {
  send(c, 17, a, 0, 0, 0, 0, 0, NULL);
}

static void pt_set_font_size(PtCanvas *c, double a) {
  c->size = a;
}

static void pt_text_extents(PtCanvas *c, const char *t, PtExtents *e) {
  e->x_advance = c->p->measure(c->p->host, t, c->size);
  if (!isfinite(e->x_advance)) {
    c->failed = 1;
  }
}

static void pt_new_sub_path(PtCanvas *c) {
  send(c, 18, 0, 0, 0, 0, 0, 0, NULL);
}

static int pt_status(PtCanvas *c) {
  return c->failed;
}

static double pt_image_surface_get_width(PtImage *i) {
  return i->w;
}

static double pt_image_surface_get_height(PtImage *i) {
  return i->h;
}

static void pt_surface_destroy(PtImage *i) {
  free(i);
}

static ZxValue field(ZxRuntime *r, ZxValue v, const char *k) {
  return v.type == ZX_OBJECT ? zx_get(r, v, zx_utf8(r, k)) : zx_void();
}

static double number(ZxRuntime *r, ZxValue v, const char *k, double d) {
  ZxValue a = field(r, v, k);
  return a.type == ZX_NUMBER && isfinite(a.number) ? a.number : d;
}

static int flag(ZxRuntime *r, ZxValue v, const char *k) {
  ZxValue a = field(r, v, k);
  return a.type == ZX_BOOLEAN && a.number;
}

static PtImage *image(PtCanvas *c, ZxValue v) {
  PtImage *i = calloc(1, sizeof *i);
  if (!i) {
    return NULL;
  }
  i->id = c->p->image(c->p->host, v, &i->w, &i->h);
  if (i->id < 0 || !isfinite(i->w) || !isfinite(i->h) || i->w <= 0 || i->h <= 0) {
    free(i);
    return NULL;
  }
  return i;
}

static void draw_image(PtCanvas *c, PtImage *i, double x, double y, double w,
                       double h) {
  send(c, 14, x, y, w, h, i->id, 0, NULL);
}

static void clip(PtCanvas *c, double x, double y, double w, double h) {
  send(c, 2, x, y, w, h, 0, 0, NULL);
}

/* Wrap at words when possible, at Unicode character boundaries otherwise. */
static int caption(PtCanvas *draw, const char *text, double x, double y, double width,
                   double height, double size, int paint) {
  pt_set_font_size(draw, size);
  int lines = 0;
  while (*text) {
    size_t end = 0, fit = 0, space = 0;
    while (text[end] && text[end] != '\n') {
      end++;
      while (((unsigned char)text[end] & 0xc0) == 0x80) {
        end++;
      }
      char *line = strndup(text, end);
      if (!line) {
        return 0;
      }
      PtExtents extents;
      pt_text_extents(draw, line, &extents);
      free(line);
      if (extents.x_advance > width && fit) {
        break;
      }
      fit = end;
      if (text[end - 1] == ' ') {
        space = end;
      }
    }
    if (text[fit] && text[fit] != '\n' && space) {
      fit = space;
    }
    if (!fit && *text != '\n') {
      return 0;
    }
    lines++;
    if (lines * size * 1.4 > height) {
      return 0;
    }
    if (paint) {
      size_t ink = fit;
      while (ink && text[ink - 1] == ' ') {
        ink--;
      }
      char *line = strndup(text, ink);
      if (!line) {
        return 0;
      }
      PtExtents extents;
      pt_text_extents(draw, line, &extents);
      pt_move_to(draw, x + (width - extents.x_advance) / 2, y + lines * size * 1.4);
      pt_show_text(draw, line);
      free(line);
    }
    text += fit;
    if (*text == '\n') {
      text++;
    }
    while (*text == ' ') {
      text++;
    }
  }
  return lines ? lines : 1;
}

/* Two fine rules and a sprig on the axis of each leaf. */
static void sprig(PtCanvas *cr, double x, double y) {
  pt_save(cr);
  pt_translate(cr, x, y);
  pt_set_source_rgb(cr, .66, .48, .24);
  pt_set_line_width(cr, .65);
  for (int i = -1; i <= 1; i += 2) {
    pt_move_to(cr, 16 * i, 0);
    pt_line_to(cr, 58 * i, 0);
  }
  pt_stroke(cr);
  pt_set_source_rgb(cr, .15, .34, .26);
  for (int i = -1; i <= 1; i++) {
    pt_save(cr);
    pt_rotate(cr, i * 1.08);
    pt_move_to(cr, 0, 3);
    pt_curve_to(cr, -4, 0, -2.5, -4, 0, -7);
    pt_curve_to(cr, 2.5, -4, 4, 0, 0, 3);
    pt_fill(cr);
    pt_restore(cr);
  }
  pt_restore(cr);
}

static double text_height(PtCanvas *draw, const char *str, double width, double size) {
  return caption(draw, str, 0, 0, width, 100000, size, 0) * size * 1.4;
}

/* Keep type clear of the fold. Balance the last line without changing leading. */
static void set_block(PtCanvas *draw, const char *str, double width, double y,
                      double size, double span) {
  double height = text_height(draw, str, span, size);
  if (height > size * 1.5 && !strchr(str, '\n')) {
    while (span > width * .62 && text_height(draw, str, span - 5, size) <= height) {
      span -= 5;
    }
  }
  caption(draw, str, (width - span) / 2, y - size * .34, span, height + 1, size, 1);
}

/* Reserve space for stacked captions before scaling the illustration. A
 * chapter heading and its prose are a single story, not parallel captions. */
static double booklet_art_height(PtCanvas *draw, const char *heading, const char *text,
                                 double width, double height, int chapter) {
  if (chapter) {
    /* A chapter opener keeps its large art while the heading and every
     * translation fit below it at the smallest type book_text accepts. A
     * longer caption scales the art down uniformly, never cropping it, until
     * the caption fits at clearly readable type. */
    const double span = width * .856, art = height * .71;
    double gap = heading && *text ? 10 : 0;
    double smallest = (heading ? text_height(draw, heading, span, 12) : 0) + gap +
                      (*text ? text_height(draw, text, span, 8) : 0);
    if (smallest <= height - art - 92) {
      return art;
    }
    double readable = (heading ? text_height(draw, heading, span, 16) : 0) + gap +
                      (*text ? text_height(draw, text, span, 11) : 0);
    return fmin(art, fmax(height * .3, height - 92 - readable));
  }
  if ((!heading && !strchr(text, '\n')) || !*text) {
    return height * .71;
  }
  int rows = heading ? 2 : 1;
  for (const char *p = text; *p && rows < 4; p++) {
    if (*p == '\n') {
      rows++;
    }
  }
  /* Keep at least 12 pt body type where possible, accounting for wrapped
   * translations and the larger first line of an illustrated cover. */
  double span = width * .856;
  double required = text_height(draw, text, span, 12);
  if (heading) {
    required += text_height(draw, heading, span, 25) + 10;
  }
  double box = height * (rows > 3 ? .49 : .62);
  return fmin(box, fmax(height * .3, height - 65 - 27 - required));
}

static int book_text(PtCanvas *draw, const char *heading, const char *text,
                     double width, double height, double bottom, int folio, int cover,
                     int hide_folio) {
  const double span = width * .856;
  double title = cover ? 32 : 23, size = bottom > 0 ? 19 : 16;
  double available = height - bottom - 65;
  double header, body;
  for (;;) {
    header = heading ? text_height(draw, heading, span, title) : 0;
    body = *text ? text_height(draw, text, span, size) : 0;
    if (header + body + (header && body ? 10 : 0) <= available - 27) {
      break;
    }
    if (size <= 8) {
      return 0;
    }
    size -= .5;
    title -= .5;
  }
  double y =
      bottom + (available - header - body - (header && body ? 10 : 0) - 27) * .48 + 12;
  sprig(draw, width / 2, y + 5);
  y += 27;
  if (heading) {
    pt_set_source_rgb(draw, .10, .29, .22);
    set_block(draw, heading, width, y, title, span);
    y += header + 10;
  }
  pt_set_source_rgb(draw, .16, .14, .11);
  if (*text) {
    set_block(draw, text, width, y, size, span);
  }
  if (!cover && !hide_folio) {
    char digits[24];
    snprintf(digits, sizeof digits, "%d", folio);
    pt_set_source_rgb(draw, .16, .32, .25);
    set_block(draw, digits, width, height - 36, 11, span);
    pt_set_source_rgb(draw, .66, .48, .24);
    pt_set_line_width(draw, .55);
    for (int d = -1; d <= 1; d += 2) {
      pt_move_to(draw, width / 2 + 17 * d, height - 28);
      pt_line_to(draw, width / 2 + 35 * d, height - 28);
    }
    pt_stroke(draw);
  }
  return pt_status(draw) == PT_SUCCESS;
}

/* Two columns of independently captioned illustrations. Reserve equal art
 * height within each row, including when the last item stands alone. */
static int picture_grid(ZxRuntime *r, PtCanvas *draw, ZxValue items, const char *title,
                        const Layout *layout, int folio) {
  const double mm = 72.0 / 25.4;
  double width = layout->page_width, height = layout->page_height;
  size_t count = items.heap->length;
  double cell = width * .445, span = cell - 4 * mm;
  double pitch = (height - 29 * mm) / ((count + 1) / 2);
  pt_set_source_rgb(draw, .13, .31, .25);
  pt_set_font_size(draw, 5 * mm);
  PtExtents extents;
  pt_text_extents(draw, title, &extents);
  double heading = 5 * mm * fmin(1, width * .86 / fmax(1, extents.x_advance));
  if (!caption(draw, title, 0, 10 * mm - heading * 1.4, width, 10 * mm, heading, 1)) {
    return 0;
  }
  for (size_t first = 0; first < count; first += 2) {
    int n = first + 1 < count ? 2 : 1;
    double top = 14 * mm + pitch * (first / 2);
    char *labels[2] = {NULL, NULL};
    int ok = 1;
    for (int i = 0; i < n; i++) {
      ZxValue value = field(r, items.heap->items[first + i], "caption");
      if (value.type != ZX_STRING || !(labels[i] = zx_to_utf8(r, value))) {
        ok = 0;
      }
    }
    double size = 4.2 * mm, space = 0;
    while (ok) {
      double used = 0;
      for (int i = 0; i < n; i++) {
        used = fmax(used, text_height(draw, labels[i], span, size));
      }
      space = pitch - 4 * mm - used;
      if (space >= pitch * .37) {
        break;
      }
      size -= .1 * mm;
      if (size < 2.65 * mm) {
        ok = 0;
      }
    }
    for (int i = 0; ok && i < n; i++) {
      ZxValue item = items.heap->items[first + i];
      PtImage *art = image(draw, field(r, item, "picture"));
      if (!art) {
        ok = 0;
        break;
      }
      double x = width / 2 + (i - (n - 1) * .5) * cell;
      double w = pt_image_surface_get_width(art), h = pt_image_surface_get_height(art);
      double scale = fmin((cell - 5 * mm) / w, space / h);
      draw_image(draw, art, x - w * scale / 2, top + (space - h * scale) / 2, w * scale,
                 h * scale);
      pt_surface_destroy(art);
      pt_set_source_rgb(draw, .16, .14, .11);
      ok = caption(draw, labels[i], x - span / 2, top + space, span, pitch - space,
                   size, 1);
    }
    free(labels[0]);
    free(labels[1]);
    if (!ok) {
      return 0;
    }
  }
  if (folio) {
    char digits[24];
    snprintf(digits, sizeof digits, "%d", folio);
    pt_set_source_rgb(draw, .16, .32, .25);
    set_block(draw, digits, width, height - 36, 11, span);
  }
  return pt_status(draw) == PT_SUCCESS;
}

/* Poster coordinates use millimetres from the top left of the sheet. The
 * background covers the printable area. Each layer fits inside its own box. */
static int poster_image(ZxRuntime *r, PtCanvas *draw, ZxValue item, double x, double y,
                        double w, double h, int cover) {
  if (w <= 0 || h <= 0) {
    return 0;
  }
  PtImage *art = image(draw, field(r, item, "picture"));
  if (!art) {
    return 0;
  }
  double iw = pt_image_surface_get_width(art), ih = pt_image_surface_get_height(art);
  double scale = cover ? fmax(w / iw, h / ih) : fmin(w / iw, h / ih);
  iw *= scale;
  ih *= scale;
  draw_image(draw, art, x + (w - iw) / 2, y + (h - ih) / 2, iw, ih);
  pt_surface_destroy(art);
  return 1;
}

static int poster_label(ZxRuntime *r, PtCanvas *draw, ZxValue label) {
  double x = number(r, label, "x", 0), y = number(r, label, "y", 0);
  double w = number(r, label, "width", 0), h = number(r, label, "height", 0);
  double size = number(r, label, "size", 0);
  ZxValue value = field(r, label, "caption");
  if (value.type != ZX_STRING || !value.heap->length || w <= 0 || h <= 0 || size <= 0) {
    return 0;
  }
  char *text = zx_to_utf8(r, value);
  if (!text) {
    return 0;
  }
  double used = text_height(draw, text, w, size);
  int ok = used > 0 && used <= h;
  if (ok) {
    /* Soft translucent edges, with an opaque enough centre for small type. */
    ZxValue background = field(r, label, "background");
    int backing = background.type != ZX_BOOLEAN || background.number;
    for (int i = 0; backing && i < 5; i++) {
      double inset = i * .3;
      double radius = fmin(6, fmin(w, h) / 2);
      double edge = fmax(.01, radius - inset);
      pt_new_sub_path(draw);
      pt_arc(draw, x + w - radius, y + radius, edge, -PT_PI_2, 0);
      pt_arc(draw, x + w - radius, y + h - radius, edge, 0, PT_PI_2);
      pt_arc(draw, x + radius, y + h - radius, edge, PT_PI_2, PT_PI);
      pt_arc(draw, x + radius, y + radius, edge, PT_PI, 3 * PT_PI_2);
      pt_close_path(draw);
      pt_set_source_rgba(draw, 1, 1, 1, .12 + i * .14);
      pt_fill(draw);
    }
    double red = .145, green = .306, blue = .251;
    ZxValue color = field(r, label, "color");
    if (color.type == ZX_STRING) {
      char *hex = zx_to_utf8(r, color);
      unsigned rgb;
      if (!hex || strlen(hex) != 7 || hex[0] != '#' ||
          strspn(hex + 1, "0123456789abcdefABCDEF") != 6 ||
          sscanf(hex + 1, "%x", &rgb) != 1) {
        free(hex);
        free(text);
        return 0;
      }
      red = ((rgb >> 16) & 255) / 255.;
      green = ((rgb >> 8) & 255) / 255.;
      blue = (rgb & 255) / 255.;
      free(hex);
    }
    pt_set_source_rgb(draw, red, green, blue);
    ok = caption(draw, text, x, y + (h - used) / 2 - size * .34, w, h, size, 1);
  }
  free(text);
  return ok;
}

static int poster_page(ZxRuntime *r, PtCanvas *draw, ZxValue page, ZxValue poster,
                       const Layout *layout) {
  const double mm = 72.0 / 25.4;
  double margin = number(r, poster, "margin", 0);
  double w = layout->page_width / mm - margin * 2;
  double h = layout->page_height / mm - margin * 2;
  ZxValue layers = field(r, page, "layers"), labels = field(r, poster, "labels");
  if (margin < 0 || labels.type != ZX_ARRAY || layers.type != ZX_ARRAY) {
    return 0;
  }
  pt_scale(draw, mm, mm);
  clip(draw, margin, margin, w, h);
  ZxValue fit = field(r, poster, "fit");
  int cover = 1;
  if (fit.type == ZX_STRING) {
    char *name = zx_to_utf8(r, fit);
    if (!name || (strcmp(name, "contain") && strcmp(name, "cover"))) {
      free(name);
      return 0;
    }
    cover = strcmp(name, "contain") != 0;
    free(name);
  }
  if (!poster_image(r, draw, page, margin, margin, w, h, cover)) {
    return 0;
  }
  for (size_t i = 0; i < layers.heap->length; i++) {
    ZxValue layer = layers.heap->items[i];
    if (!poster_image(r, draw, layer, number(r, layer, "x", 0),
                      number(r, layer, "y", 0), number(r, layer, "width", 0),
                      number(r, layer, "height", 0), 0)) {
      return 0;
    }
  }
  for (size_t i = 0; i < labels.heap->length; i++) {
    if (!poster_label(r, draw, labels.heap->items[i])) {
      return 0;
    }
  }
  return pt_status(draw) == PT_SUCCESS;
}

static int render_page(ZxRuntime *r, PtCanvas *draw, ZxValue page, int folio,
                       const Layout *layout) {
  if (flag(r, page, "blank")) {
    return 1;
  }
  ZxValue poster = field(r, page, "poster");
  if (poster.type == ZX_OBJECT) {
    return poster_page(r, draw, page, poster, layout);
  }
  double width = layout->page_width, height = layout->page_height;
  double left = layout->bound ? (folio % 2 ? 54 : 36) : 0;
  double span = layout->bound ? width - 90 : width;
  double top = layout->bound ? 48 : 0;
  double bottom = layout->bound ? 72 : 0;
  double footer = layout->bound ? 90 : 21;
  double gap = layout->bound ? 12 : 0;
  ZxValue value = field(r, page, "caption");
  char *text = value.type == ZX_STRING ? zx_to_utf8(r, value) : NULL;
  if (!text) {
    return 0;
  }
  int ok = 0;
  ZxValue items = field(r, page, "items");
  if (items.type == ZX_ARRAY && items.heap->length) {
    ok = picture_grid(r, draw, items, text, layout,
                      flag(r, page, "hideFolio") ? 0 : folio);
    goto done;
  }
  ZxValue base = field(r, page, "picture");
  PtImage *picture = image(draw, base);
  const int chapter = flag(r, page, "rightHand");
  const ZxValue cover_override = field(r, page, "cover");
  const int cover = cover_override.type == ZX_BOOLEAN
                        ? cover_override.number != 0
                        : folio == 1 && !chapter && picture;
  const int hide_folio = flag(r, page, "hideFolio");
  const char *heading = NULL;
  const char *body = text;
  if (layout->booklet && (chapter || cover)) {
    heading = text;
    char *line = strchr(text, '\n');
    if (line) {
      *line = 0;
      body = line + 1;
    } else {
      body = text + strlen(text);
    }
  }
  double size = layout->bound ? 20 : fmin(width, height) / 26;
  if (picture) {
    double crop = fmax(0.01, fmin(1, number(r, page, "crop", 1)));
    double pw = pt_image_surface_get_width(picture);
    double ph = pt_image_surface_get_height(picture) * crop;
    double box = 530;
    if (layout->booklet) {
      box = booklet_art_height(draw, heading, body, width, height, chapter);
    } else if (!layout->bound) {
      /* Only the lines actually needed for text reduce the painting area. */
      double lines = 1;
      while (lines < 7 &&
             !caption(draw, text, 0, 0, span, lines * size * 1.4, size, 0)) {
        lines++;
      }
      box = fmax(height * .48, height - footer - lines * size * 1.4 - 2);
    }
    double scale = fmin(span / pw, box / ph);
    double x = left + (span - pw * scale) / 2;
    bottom = top + ph * scale;
    draw_image(draw, picture, x, top, pw * scale, ph * scale);
    pt_surface_destroy(picture);
    ZxValue layers = field(r, page, "layers");
    if (layers.type == ZX_ARRAY) {
      for (size_t i = 0; i < layers.heap->length; i++) {
        ZxValue layer = layers.heap->items[i];
        picture = image(draw, field(r, layer, "picture"));
        if (!picture) {
          goto done;
        }
        draw_image(draw, picture, x + number(r, layer, "x", 0) * scale,
                   top + number(r, layer, "y", 0) * scale,
                   number(r, layer, "width", 0) * scale,
                   number(r, layer, "height", 0) * scale);
        pt_surface_destroy(picture);
      }
    }
  } else if (base.type != ZX_VOID) {
    goto done;
  }
  if (layout->booklet) {
    ok =
        book_text(draw, heading, body, width, height, bottom, folio, cover, hide_folio);
    goto done;
  }
  pt_set_source_rgb(draw, 0.22, 0.19, 0.15);
  double available = height - bottom - footer;
  while (size >= 7 &&
         !caption(draw, text, left, bottom + gap, span, available, size, 0)) {
    size--;
  }
  ok = size >= 7 && caption(draw, text, left, bottom + gap, span, available, size, 1);
  if (hide_folio) {
    goto done;
  }
  char number_text[24];
  snprintf(number_text, sizeof number_text, "%d", folio);
  pt_set_font_size(draw, 10);
  PtExtents extents;
  pt_text_extents(draw, number_text, &extents);
  pt_move_to(draw, (width - extents.x_advance) / 2, height - (layout->bound ? 28 : 4));
  pt_show_text(draw, number_text);
done:
  free(text);
  return ok && pt_status(draw) == PT_SUCCESS;
}

int zx_pdf_art(ZxRuntime *r, ZxValue page, double w, double h, int folio, int bound,
               int booklet, PdfArtPainter *p) {
  PtCanvas c = {.p = p};
  Layout l = {.page_width = w, .page_height = h, .bound = bound, .booklet = booklet};
  return render_page(r, &c, page, folio, &l) && !c.failed;
}
