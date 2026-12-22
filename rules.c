#include "rules.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static ZxValue field(ZxRuntime *r, ZxValue v, const char *k) {
  return v.type == ZX_OBJECT ? zx_get(r, v, zx_utf8(r, k)) : zx_void();
}

static double number(ZxRuntime *r, ZxValue v, const char *k, double initial) {
  ZxValue n = field(r, v, k);
  return n.type == ZX_VOID ? initial : n.type == ZX_NUMBER ? n.number : NAN;
}

static int op(PdfRulePainter *p, PdfRuleOp kind, double a, double b, double c, double d,
              double e, const char *text) {
  PdfRuleCommand command = {kind, a, b, c, d, e, 0, text};
  return p->emit(p->host, &command);
}

static int color(PdfRulePainter *p, double r, double g, double b) {
  return op(p, PDF_RULE_COLOR, r, g, b, 0, 0, NULL);
}

static int accent(PdfRulePainter *p, int ink, double gray, double blue) {
  return ink < 0 ? color(p, gray, gray, blue)
                 : color(p, (ink >> 16) / 255., ((ink >> 8) & 255) / 255.,
                         (ink & 255) / 255.);
}

static int point(PdfRulePainter *p, PdfRuleOp kind, double x, double y) {
  return op(p, kind, x, y, 0, 0, 0, NULL);
}

static int simple(PdfRulePainter *p, PdfRuleOp kind) {
  return op(p, kind, 0, 0, 0, 0, 0, NULL);
}

static int width(PdfRulePainter *p, double v) {
  return op(p, PDF_RULE_WIDTH, v, 0, 0, 0, 0, NULL);
}

enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

static int text(PdfRulePainter *p, const char *s, double x, double baseline,
                double span, double size, int align, int ink) {
  if (!s || !*s) {
    return 1;
  }
  double advance = p->measure(p->host, s, size);
  if (!isfinite(advance) || advance < 0 || advance > span || strchr(s, '\n') ||
      strchr(s, '\r')) {
    return 0;
  }
  return accent(p, ink, .2, .2) &&
         op(p, PDF_RULE_TEXT, x + (span - advance) * align / 2, baseline, size, 0, 0,
            s);
}

static int line(PdfRulePainter *p, double x, double y, double span, int ink) {
  return accent(p, ink, .58, .55) && width(p, .35 * 25.4 / 72) &&
         point(p, PDF_RULE_MOVE, x, y) && point(p, PDF_RULE_LINE, x + span, y) &&
         simple(p, PDF_RULE_STROKE);
}

static int box(PdfRulePainter *p, double x, double baseline, int checked) {
  double y = baseline - 3.4;
  if (!color(p, .3, .3, .3) || !width(p, .45 * 25.4 / 72) ||
      !point(p, PDF_RULE_MOVE, x, y) || !point(p, PDF_RULE_LINE, x + 3, y) ||
      !point(p, PDF_RULE_LINE, x + 3, y + 3) || !point(p, PDF_RULE_LINE, x, y + 3) ||
      !simple(p, PDF_RULE_CLOSE) || !simple(p, PDF_RULE_STROKE)) {
    return 0;
  }
  return !checked ||
         (width(p, .8 * 25.4 / 72) && point(p, PDF_RULE_MOVE, x + .6, y + 1.65) &&
          point(p, PDF_RULE_LINE, x + 1.26, y + 2.4) &&
          point(p, PDF_RULE_LINE, x + 2.55, y + .6) && simple(p, PDF_RULE_STROKE));
}

static int ellipse(PdfRulePainter *p, double x, double y, double rx, double ry,
                   double start, double end, int fill) {
  for (int i = 0; i <= 64; i++) {
    double a = start + (end - start) * i / 64;
    if (!point(p, i ? PDF_RULE_LINE : PDF_RULE_MOVE, x + rx * cos(a),
               y + ry * sin(a))) {
      return 0;
    }
  }
  return simple(p, PDF_RULE_CLOSE) && simple(p, fill ? PDF_RULE_FILL : PDF_RULE_STROKE);
}

static int moon(PdfRulePainter *p, double x, double y, double phase, int southern) {
  const double pi = 3.141592653589793;
  double radius = 2.7, axis = cos(phase * 2 * pi) * radius;
  int right = phase < .5;
  if (southern) {
    right = !right;
  }
  if (!color(p, .2, .2, .2) || !ellipse(p, x, y, radius, radius, 0, 2 * pi, 1) ||
      !color(p, 1, 1, 1) ||
      !ellipse(p, x, y, radius, radius, right ? -pi / 2 : pi / 2,
               right ? pi / 2 : 3 * pi / 2, 1)) {
    return 0;
  }
  if (fabs(axis) > .02 * radius) {
    double shade = axis > 0 ? .2 : 1;
    if (!color(p, shade, shade, shade) ||
        !ellipse(p, x, y, fabs(axis), radius, 0, 2 * pi, 1)) {
      return 0;
    }
  }
  return color(p, .2, .2, .2) && width(p, .45 * 25.4 / 72) &&
         ellipse(p, x, y, radius, radius, 0, 2 * pi, 0);
}

/* Wrap UTF-8 at measured word/codepoint boundaries without dropping words. */
static size_t wrap(PdfRulePainter *p, const char *s, double span, double size,
                   size_t limit, char *copy, char *wrapped) {
  size_t count = 0, used = 0;
  const char *start = s;
  while (*start) {
    const char *end = start, *space = NULL;
    while (*end && *end != '\n' && *end != '\r') {
      const char *next = end + 1;
      while (((unsigned char)*next & 0xc0) == 0x80) {
        next++;
      }
      size_t bytes = (size_t)(next - start);
      memcpy(copy, start, bytes);
      copy[bytes] = 0;
      double advance = p->measure(p->host, copy, size);
      if (!isfinite(advance) || advance < 0) {
        return SIZE_MAX;
      }
      if (advance > span) {
        if (space && space > start) {
          end = space;
        }
        if (end == start) {
          return SIZE_MAX;
        }
        break;
      }
      if (*end == ' ' || *end == '\t') {
        space = end;
      }
      end = next;
    }
    if (++count > limit) {
      return SIZE_MAX;
    }
    size_t bytes = (size_t)(end - start);
    memcpy(wrapped + used, start, bytes);
    used += bytes;
    wrapped[used++] = 0;
    if (*end == '\r' && end[1] == '\n') {
      end++;
    }
    if (*end == '\n' || *end == '\r') {
      end++;
    } else {
      while (*end == ' ' || *end == '\t') {
        end++;
      }
    }
    start = end;
  }
  return count;
}

static int wrap_buffers(const char *s, char **copy, char **wrapped) {
  size_t length = strlen(s);
  if (length > 65536) {
    return 0;
  }
  *copy = malloc(length + 1);
  *wrapped = malloc(length * 2 + 2);
  if (!*copy || !*wrapped) {
    free(*copy);
    free(*wrapped);
    return 0;
  }
  return 1;
}

static int task_text(PdfRulePainter *p, const char *s, double x, double y, double span,
                     double pitch) {
  if (!s || !*s) {
    return 1;
  }
  char *copy, *wrapped;
  if (span <= 0 || pitch <= 0 || !wrap_buffers(s, &copy, &wrapped)) {
    return 0;
  }
  int ok = 0;
  for (int step = 0; step <= 9 && !ok; step++) {
    double size = 3.3 - step * .1, leading = size * 1.15;
    size_t limit = (size_t)fmax(0, floor((.72 * pitch - .8) / leading));
    size_t count = wrap(p, s, span, size, limit, copy, wrapped);
    if (count != SIZE_MAX) {
      ok = 1;
      const char *row = wrapped;
      for (size_t i = 0; i < count && ok; i++) {
        ok = text(p, row, x, y - .8 * 25.4 / 72 - (count - 1 - i) * leading, span, size,
                  0, -1);
        row += strlen(row) + 1;
      }
      break;
    }
  }
  free(copy);
  free(wrapped);
  return ok;
}

static int body_text(PdfRulePainter *p, const char *s, double x, double first,
                     double span, double pitch, int rows, double bottom) {
  if (!s || !*s) {
    return 1;
  }
  char *copy, *wrapped;
  if (span <= 0 || pitch <= 0 || rows <= 0 || !wrap_buffers(s, &copy, &wrapped)) {
    return 0;
  }
  double size = fmin(3.3, pitch * .62);
  size_t count = wrap(p, s, span, size, (size_t)rows, copy, wrapped);
  int ok = count != SIZE_MAX;
  const char *row = wrapped;
  for (size_t i = 0; ok && i < count; i++) {
    double baseline = first + pitch * (double)i - .8 * 25.4 / 72;
    ok = baseline <= bottom && text(p, row, x, baseline, span, size, 0, -1);
    row += strlen(row) + 1;
  }
  free(copy);
  free(wrapped);
  return ok;
}

/* Free type: every newline ends a line and long lines wrap at words. The last
 * line keeps room for descenders. Text that does not fit fails the page. */
static int free_text(PdfRulePainter *p, const char *s, double x, double y, double w,
                     double h, double size, double leading, int align, int ink) {
  char *copy, *wrapped;
  if (!*s) {
    return 1;
  }
  if (h + 1e-6 < size * 1.3 || !wrap_buffers(s, &copy, &wrapped)) {
    return 0;
  }
  size_t limit = 1 + (size_t)floor((h - size * 1.3) / leading + 1e-6);
  size_t count = wrap(p, s, w, size, limit, copy, wrapped);
  int ok = count != SIZE_MAX;
  const char *row = wrapped;
  for (size_t i = 0; ok && i < count; i++) {
    ok = text(p, row, x, y + size + leading * (double)i, w, size, align, ink);
    row += strlen(row) + 1;
  }
  free(copy);
  free(wrapped);
  return ok;
}

/* A box with quarter-circle corners, drawn with the shared curve command. */
static int panel(PdfRulePainter *p, double x, double y, double w, double h, double r) {
  const double k = r * (1 - .5522847498);
  const double right = x + w, bottom = y + h;
  PdfRuleCommand corners[] = {
      {PDF_RULE_CURVE, right - k, y, right, y + k, right, y + r, NULL},
      {PDF_RULE_CURVE, right, bottom - k, right - k, bottom, right - r, bottom, NULL},
      {PDF_RULE_CURVE, x + k, bottom, x, bottom - k, x, bottom - r, NULL},
      {PDF_RULE_CURVE, x, y + k, x + k, y, x + r, y, NULL},
  };
  const double edges[][2] = {
      {right - r, y}, {right, bottom - r}, {x + r, bottom}, {x, y + r}};
  if (!point(p, PDF_RULE_MOVE, x + r, y)) {
    return 0;
  }
  for (int i = 0; i < 4; i++) {
    if (!point(p, PDF_RULE_LINE, edges[i][0], edges[i][1]) ||
        (r > 0 && !p->emit(p->host, &corners[i]))) {
      return 0;
    }
  }
  return simple(p, PDF_RULE_CLOSE) && simple(p, PDF_RULE_FILL);
}

/* The whole picture, centred in its box at its own proportions. */
static int picture(PdfRulePainter *p, ZxValue source, double x, double y, double w,
                   double h) {
  double iw = 0, ih = 0;
  int id = p->image ? p->image(p->host, source, &iw, &ih) : -1;
  if (id < 0 || !isfinite(iw) || !isfinite(ih) || iw <= 0 || ih <= 0) {
    return 0;
  }
  double scale = fmin(w / iw, h / ih);
  iw *= scale;
  ih *= scale;
  return op(p, PDF_RULE_IMAGE, x + (w - iw) / 2, y + (h - ih) / 2, iw, ih, id, NULL);
}

static int task(ZxRuntime *r, PdfRulePainter *p, ZxValue v, double x, double y,
                double span, double pitch, int ink) {
  if (v.type != ZX_OBJECT) {
    return 0;
  }
  ZxValue checked = field(r, v, "checked"), value = field(r, v, "text");
  char *s = value.type == ZX_STRING ? zx_to_utf8(r, value) : NULL;
  int ok = line(p, x, y, span, ink) &&
           box(p, x, y, checked.type == ZX_BOOLEAN && checked.number) &&
           (!s || task_text(p, s, x + 4.2, y, span - 4.2, pitch));
  free(s);
  return ok;
}

static const char *spaces(const char *s) {
  return s + strspn(s, " \t\r\n");
}

/* Decimal viewBox coordinates, independent of the host numeric locale. */
static int coordinate(const char **next, double limit, double *value) {
  const char *s = *next;
  if (*s == '+') {
    s++;
  }
  double n = 0, place = 1;
  int digits = 0;
  while (*s >= '0' && *s <= '9') {
    n = n * 10 + (*s++ - '0');
    digits++;
  }
  if (*s == '.') {
    s++;
    while (*s >= '0' && *s <= '9') {
      place *= .1;
      n += (*s++ - '0') * place;
      digits++;
    }
  }
  if (!digits || n > limit) {
    return 0;
  }
  *next = s;
  *value = n;
  return 1;
}

/* Map points before stroking so even a very narrow box uses a physical pen. */
static int graphic(PdfRulePainter *p, const char *s, double x, double y, double w,
                   double h, int ink, double pen, PdfRuleOp paint) {
  char cmd = 0;
  double px = 0, py = 0, startX = 0, startY = 0;
  int drawn = 0, open = 0;
  s = spaces(s);
  if (*s != 'M' || !accent(p, ink, .2, .2) || !width(p, pen)) {
    return 0;
  }
  while (*s) {
    if (*s == 'Z') {
      if (!open || !simple(p, PDF_RULE_CLOSE)) {
        return 0;
      }
      px = startX;
      py = startY;
      open = 0;
      cmd = 0;
      s = spaces(s + 1);
      continue;
    }
    int repeat = !strchr("MLQC", *s);
    if (!repeat) {
      cmd = *s++;
    } else if (!cmd) {
      return 0;
    }
    int count = cmd == 'C' ? 6 : cmd == 'Q' ? 4 : 2;
    double v[6];
    for (int i = 0; i < count; i++) {
      s = spaces(s);
      if ((i || repeat) && *s == ',') {
        s = spaces(s + 1);
      }
      if (!coordinate(&s, i % 2 ? 20 : 40, &v[i])) {
        return 0;
      }
      v[i] = i % 2 ? y + h * v[i] / 20 : x + w * v[i] / 40;
    }
    double ex = v[count - 2], ey = v[count - 1];
    if (cmd == 'M') {
      startX = ex;
      startY = ey;
      if (!point(p, PDF_RULE_MOVE, ex, ey)) {
        return 0;
      }
      cmd = 'L';
    } else if (cmd == 'L') {
      if (!point(p, PDF_RULE_LINE, ex, ey)) {
        return 0;
      }
      drawn = 1;
    } else {
      /* Elevate the quadratic to an exactly equivalent cubic. */
      double ax = v[0], ay = v[1], bx = v[2], by = v[3];
      if (cmd == 'Q') {
        bx = (ex + 2 * ax) / 3;
        by = (ey + 2 * ay) / 3;
        ax = (px + 2 * ax) / 3;
        ay = (py + 2 * ay) / 3;
      }
      PdfRuleCommand curve = {PDF_RULE_CURVE, ax, ay, bx, by, ex, ey, NULL};
      if (!p->emit(p->host, &curve)) {
        return 0;
      }
      drawn = 1;
    }
    px = ex;
    py = ey;
    open = 1;
    s = spaces(s);
  }
  return drawn && simple(p, paint);
}

/* #RRGGBB, or -1 when absent. Anything else fails the page. */
static int tint(ZxRuntime *r, ZxValue value, int *ink) {
  *ink = -1;
  if (value.type == ZX_VOID) {
    return 1;
  }
  if (value.type != ZX_STRING || value.heap->length != 7) {
    return 0;
  }
  char *hex = zx_to_utf8(r, value);
  int ok = hex && hex[0] == '#' && strspn(hex + 1, "0123456789abcdefABCDEF") == 6;
  if (ok) {
    *ink = (int)strtol(hex + 1, NULL, 16);
  }
  free(hex);
  return ok;
}

static int alignment(ZxRuntime *r, ZxValue value, int initial) {
  static const char *const names[] = {"left", "center", "right"};
  if (value.type == ZX_VOID) {
    return initial;
  }
  char *name = value.type == ZX_STRING ? zx_to_utf8(r, value) : NULL;
  int found = -1;
  for (int i = 0; name && i < 3; i++) {
    if (!strcmp(name, names[i])) {
      found = i;
    }
  }
  free(name);
  return found;
}

static int section(ZxRuntime *r, ZxValue s, double pw, double ph, int southern,
                   PdfRulePainter *p) {
  ZxValue path = field(r, s, "svgPath"), art = field(r, s, "picture"),
          prose = field(r, s, "text");
  double gap = number(r, s, "headingGap", 0);
  int ink, fill;
  if (!tint(r, field(r, s, "ink"), &ink) || !tint(r, field(r, s, "fill"), &fill)) {
    return 0;
  }
  double pen = number(r, s, "strokeWidth", .25), radius = number(r, s, "radius", 0),
         type = number(r, s, "textSize", 0),
         leading = number(r, s, "leading", type > 0 ? type * 1.4 : 3.3 * 1.4);
  int align = alignment(r, field(r, s, "align"), -2);
  if (!(pen >= .05 && pen <= 5) || !(radius >= 0 && radius <= 100) ||
      !(type == 0 || (type >= 1 && type <= 100)) || !(leading >= 1 && leading <= 200) ||
      align == -1 || (prose.type != ZX_VOID && prose.type != ZX_STRING)) {
    return 0;
  }
  if (path.type != ZX_VOID && (path.type != ZX_STRING || path.heap->length > 8192)) {
    return 0;
  }
  double x = number(r, s, "x", -1), y = number(r, s, "y", -1),
         w = number(r, s, "width", 0), h = number(r, s, "height", 0),
         spacing = number(r, s, "spacing", 0), lines = number(r, s, "lines", 0),
         share = number(r, s, "notesShare", .5), phase = number(r, s, "moon", -1);
  if (!isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h) ||
      !isfinite(lines) || !isfinite(spacing) || !isfinite(share) || !isfinite(phase) ||
      x < 0 || y < 0 || w <= 0 || h <= 0 || !isfinite(gap) || gap < 0 || gap > h ||
      x + w > pw + .5 || y + h > ph + .5 || lines < 0 || lines > 1000 ||
      floor(lines) != lines || spacing < 0) {
    return 0;
  }
  ZxValue tasks = field(r, s, "tasks");
  size_t rows = tasks.type == ZX_ARRAY ? tasks.heap->length : 0;
  if (rows > 1000) {
    return 0;
  }
  char *heading = NULL, *date = NULL, *columns = NULL, *notes = NULL, *label = NULL,
       *body = NULL;
  int ok = 0;
  ZxValue v = field(r, s, "heading");
  if (v.type == ZX_STRING) {
    heading = zx_to_utf8(r, v);
  }
  v = field(r, s, "date");
  if (v.type == ZX_STRING) {
    date = zx_to_utf8(r, v);
  }
  v = field(r, s, "columns");
  if (v.type == ZX_STRING) {
    columns = zx_to_utf8(r, v);
  }
  v = field(r, s, "notesLabel");
  if (v.type == ZX_STRING) {
    notes = zx_to_utf8(r, v);
  }
  v = field(r, s, "tasksLabel");
  if (v.type == ZX_STRING) {
    label = zx_to_utf8(r, v);
  }
  v = field(r, s, "body");
  if (v.type == ZX_STRING) {
    body = zx_to_utf8(r, v);
  }
  int split = columns && !strcmp(columns, "notes_tasks"),
      hasmoon = phase >= 0 && phase <= 1;
  double headingBand = heading && *heading ? 6.5 + gap : 0,
         band = headingBand + (date && *date ? 6 : 0), size = 4.6;
  if (!band && hasmoon) {
    band = 6.5;
  }
  int drawn = path.type == ZX_STRING || fill >= 0 || art.type != ZX_VOID ||
              prose.type == ZX_STRING;
  if ((h < 4 && (!drawn || band || rows || lines || split || (body && *body))) ||
      (gap && heading && *heading && band > h) || (band >= h && (rows || lines))) {
    goto done;
  }
  share = fmax(.2, fmin(.8, share));
  if (!simple(p, PDF_RULE_SAVE) || !op(p, PDF_RULE_CLIP, x, y, w, h, 0, NULL)) {
    goto done;
  }
  if (fill >= 0 && path.type != ZX_STRING &&
      !(accent(p, fill, 0, 0) && panel(p, x, y, w, h, fmin(radius, fmin(w, h) / 2)))) {
    goto restore;
  }
  if (art.type != ZX_VOID && !picture(p, art, x, y, w, h)) {
    goto restore;
  }
  if (path.type == ZX_STRING) {
    /* A filled path is outlined only when it names an ink. */
    char *svg = zx_to_utf8(r, path);
    int valid = svg && strlen(svg) == path.heap->length &&
                (fill < 0 || graphic(p, svg, x, y, w, h, fill, pen, PDF_RULE_FILL)) &&
                ((fill >= 0 && ink < 0) ||
                 graphic(p, svg, x, y, w, h, ink, pen, PDF_RULE_STROKE));
    free(svg);
    if (!valid) {
      goto restore;
    }
  }
  if (prose.type == ZX_STRING) {
    char *words = zx_to_utf8(r, prose);
    int valid = words && free_text(p, words, x, y, w, h, type > 0 ? type : 3.3, leading,
                                   align < 0 ? ALIGN_LEFT : align, ink);
    free(words);
    if (!valid) {
      goto restore;
    }
  }
  if (heading && *heading) {
    while (size > 2.4 && p->measure(p->host, heading, size) > w) {
      size -= .1;
    }
    if (!text(p, heading, x, y + size * 1.4, w, size, ALIGN_CENTER, ink)) {
      goto restore;
    }
  }
  if (date && *date &&
      !text(p, date, x, y + headingBand + 4.9, w - (hasmoon ? 8 : 0),
            type > 0 ? type : 3.5, align < 0 ? ALIGN_CENTER : align, ink)) {
    goto restore;
  }
  if (hasmoon && !moon(p, x + w - 3.6, y + (date && *date ? headingBand + 3 : 3.25),
                       phase, southern)) {
    goto restore;
  }
  double top = y + band, freeHeight = h - band, bottom = y + h - .4 * 25.4 / 72;
  if (split) {
    double lw = w * share - 2.25, rx = x + w * share + 2.25,
           rw = w * (1 - share) - 2.25, labelBand = notes || label ? 4.6 : 0;
    if (labelBand >= freeHeight) {
      goto restore;
    }
    if (notes && !text(p, notes, x, top + 3.4, lw, 3.2, 0, ink)) {
      goto restore;
    }
    if (label && !text(p, label, rx, top + 3.4, rw, 3.2, 0, ink)) {
      goto restore;
    }
    double lp = (freeHeight - labelBand) / fmax(1, lines),
           rp = (freeHeight - labelBand) / (rows ? rows : 1);
    if (spacing > 0) {
      lp = fmin(lp, spacing);
      rp = fmin(rp, spacing);
    }
    for (int i = 0; i < (int)lines; i++) {
      double yy = top + labelBand + lp * (i + .72);
      if (yy > bottom) {
        break;
      }
      if (!line(p, x, yy, lw, ink)) {
        goto restore;
      }
    }
    if (!body_text(p, body, x, top + labelBand + lp * .72, lw, lp, (int)lines,
                   bottom)) {
      goto restore;
    }
    for (size_t i = 0; i < rows; i++) {
      double yy = top + labelBand + rp * (i + .72);
      if (yy > bottom) {
        break;
      }
      if (!task(r, p, tasks.heap->items[i], rx, yy, rw, rp, ink)) {
        goto restore;
      }
    }
  } else if (rows || lines) {
    double pitch = freeHeight / (rows + lines);
    if (spacing > 0) {
      pitch = fmin(pitch, spacing);
    }
    for (int i = 0; i < (int)lines; i++) {
      double yy = top + pitch * (i + .72);
      if (yy > bottom) {
        break;
      }
      if (!line(p, x, yy, w, ink)) {
        goto restore;
      }
    }
    if (!body_text(p, body, x, top + pitch * .72, w, pitch, (int)lines, bottom)) {
      goto restore;
    }
    for (size_t i = 0; i < rows; i++) {
      double yy = top + pitch * (lines + i + .72);
      if (yy > bottom) {
        break;
      }
      if (!task(r, p, tasks.heap->items[i], x, yy, w, pitch, ink)) {
        goto restore;
      }
    }
  }
  ok = 1;
restore:
  if (!simple(p, PDF_RULE_RESTORE)) {
    ok = 0;
  }
done:
  free(heading);
  free(date);
  free(columns);
  free(notes);
  free(label);
  free(body);
  return ok;
}

int zx_pdf_rules(ZxRuntime *r, ZxValue rules, double pw, double ph, int southern,
                 PdfRulePainter *p) {
  if (!p || !p->emit || !p->measure || rules.type != ZX_ARRAY ||
      rules.heap->length > 256 || !isfinite(pw) || !isfinite(ph) || pw <= 0 ||
      ph <= 0) {
    return 0;
  }
  for (size_t i = 0; i < rules.heap->length; i++) {
    if (!section(r, rules.heap->items[i], pw, ph, southern, p)) {
      return 0;
    }
  }
  return 1;
}
