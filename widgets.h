#ifndef ZIRAN_PDF_WIDGETS_H
#define ZIRAN_PDF_WIDGETS_H
#include "reader.h"
#include "pdf_text.h"

/* Walk only the ancestors of widgets present on this page. Check both
 * directions of each edge without recursively visiting other pages. */
typedef struct {
  Node *array;
  int id, gen;
} FieldMember;

typedef struct {
  Document *d;
  Node *form;
  /* Shared button artwork can have different alignment on every widget. */
  Node *last_icon;
  double icon_bounds[4];
  size_t icon_length;
  FieldMember *members;
  int slots;
  size_t bytes, items, work;
} FormReader;

static void clear_widget(PdfWidget *w) {
  if (w->appearance) {
    free(w->appearance->caption);
    free(w->appearance->rollover_caption);
    free(w->appearance->down_caption);
    free(w->appearance);
  }
  free(w->name);
  free(w->alternate);
  free(w->mapping);
  free(w->appearance_state);
  free(w->default_appearance);
  PdfStrings *lists[] = {&w->values, &w->defaults, &w->exports, &w->labels};
  for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) {
    for (size_t j = 0; j < lists[i]->count; j++) {
      free(lists[i]->items[j]);
    }
    free(lists[i]->items);
  }
  free(w->indices);
}

static int field_member(FormReader *r, Node *list, Node *child) {
  if (!list || list->kind != Array || child->id <= 0) {
    return 0;
  }
  if (!r->members && list->count >= 16) {
    r->slots = r->d->size < 8192 ? r->d->size : 8192;
    r->members = reserve(r->d, r->slots * sizeof *r->members);
    if (!r->members) {
      return 0;
    }
  }
  if (r->members) {
    FieldMember *m = &r->members[child->id % r->slots];
    if (m->array == list && m->id == child->id && m->gen == child->gen) {
      return 1;
    }
  }
  int found = 0;
  for (Node *ref = list->first; ref; ref = ref->next) {
    if (++r->work > 1048576) {
      return 0;
    }
    if (ref->kind != Reference) {
      continue;
    }
    if (r->members) {
      r->members[ref->id % r->slots] = (FieldMember){list, ref->id, ref->gen};
    }
    if (ref->id == child->id && ref->gen == child->gen) {
      found = 1;
      if (!r->members) {
        break;
      }
    }
  }
  return found;
}

/* A missing entry inherits. A stale indirect reference must not expose a
 * different value from an ancestor. */
static Node *field_value(Document *d, Node **path, int depth, const char *key,
                         int *ok) {
  for (int i = 0; i < depth; i++) {
    Node *raw = raw_field(d, path[i], key);
    if (raw) {
      Node *v = resolve(d, raw);
      if (!v) {
        *ok = 0;
        return NULL;
      }
      if (v->kind != Null) {
        return v;
      }
    }
  }
  return NULL;
}

static char *field_text(FormReader *r, Node *v, enum Kind type, int *ok) {
  if (!v) {
    return NULL;
  }
  if (v->kind != type || v->len > r->bytes + 2) {
    *ok = 0;
    return NULL;
  }
  return note_string(v, &r->bytes, ok);
}

static int allocate_strings(FormReader *r, PdfStrings *list, int count) {
  if (count <= 0 || (size_t)count > r->items) {
    return 0;
  }
  r->items -= count;
  list->items = calloc(count, sizeof *list->items);
  if (!list->items) {
    return 0;
  }
  list->count = count;
  return 1;
}

static int widget_values(FormReader *r, Node *v, PdfStrings *out, int choice,
                         int button) {
  if (!v) {
    return 1;
  }
  int array = choice && v->kind == Array;
  if (!allocate_strings(r, out, array ? v->count : 1)) {
    return 0;
  }
  Node *item = array ? v->first : v;
  int ok = 1;
  for (size_t i = 0; i < out->count; i++, item = item->next) {
    out->items[i] = field_text(r, resolve(r->d, item), button ? Name : String, &ok);
    if (!out->items[i]) {
      return 0;
    }
  }
  return ok;
}

static int choice_options(FormReader *r, Node *options, Node *indices, PdfWidget *w) {
  int ok = 1;
  if (options) {
    if (options->kind != Array) {
      return 0;
    }
    if (options->count && (!allocate_strings(r, &w->exports, options->count) ||
                           !allocate_strings(r, &w->labels, options->count))) {
      return 0;
    }
    size_t i = 0;
    for (Node *item = options->first; item; item = item->next, i++) {
      Node *v = resolve(r->d, item);
      int pair = v && v->kind == Array && v->count == 2;
      w->exports.items[i] = field_text(r, pair ? at(r->d, v, 0) : v, String, &ok);
      w->labels.items[i] = field_text(r, pair ? at(r->d, v, 1) : v, String, &ok);
      if (!w->exports.items[i] || !w->labels.items[i]) {
        return 0;
      }
    }
  }
  if (indices) {
    if (indices->kind != Array || (size_t)indices->count > w->exports.count) {
      return 0;
    }
    if (indices->count && !(w->indices = calloc(indices->count, sizeof *w->indices))) {
      return 0;
    }
    int last = -1;
    for (Node *item = indices->first; item; item = item->next) {
      int index = whole(resolve(r->d, item), -1);
      if (index <= last || (size_t)index >= w->exports.count) {
        return 0;
      }
      w->indices[w->index_count++] = last = index;
    }
  }
  return ok;
}

static int appearance_bounds(Document *d, Node *form, double *bounds);

static int widget_icons(FormReader *r, Node *mk, PdfWidgetAppearance *a) {
  Document *d = r->d;
  int ok = 1;
  Node *fit = field_value(d, &mk, 1, "IF", &ok);
  if (fit && fit->kind != Dict) {
    return 0;
  }
  Node *when = field_value(d, &fit, 1, "SW", &ok);
  Node *scale = field_value(d, &fit, 1, "S", &ok);
  Node *align = field_value(d, &fit, 1, "A", &ok);
  Node *full = field_value(d, &fit, 1, "FB", &ok);
  a->scale_when = !when || named(when, "A") ? "A"
                  : named(when, "B")        ? "B"
                  : named(when, "S")        ? "S"
                  : named(when, "N")        ? "N"
                                            : NULL;
  a->scale_type = !scale || named(scale, "P") ? "P" : named(scale, "A") ? "A" : NULL;
  if (!a->scale_when || !a->scale_type || (full && full->kind != Boolean)) {
    return 0;
  }
  a->fit_bounds = full && full->number;
  a->alignment[0] = a->alignment[1] = 0.5;
  if (align && (align->count != 2 || !numbers(d, align, a->alignment, 2))) {
    return 0;
  }
  for (int i = 0; i < 2; ++i) {
    if (!(a->alignment[i] >= 0 && a->alignment[i] <= 1)) {
      return 0;
    }
  }
  const char *keys[] = {"I", "RI", "IX"};
  const char *states[] = {"normal", "rollover", "down"};
  for (int i = 0; i < 3; i++) {
    Node *ref = raw_field(d, mk, keys[i]);
    if (!ref || ref->kind == Null) {
      continue;
    }
    Node *form = ref->kind == Reference && r->last_icon &&
                         r->last_icon->id == ref->id && r->last_icon->gen == ref->gen
                     ? r->last_icon
                     : resolve(d, ref);
    if (form && form->kind == Null) {
      continue;
    }
    if (ref->kind != Reference || !form || form->kind != Stream) {
      return 0;
    }
    if (form != r->last_icon) {
      if (!named(get(d, form, "Subtype"), "Form")) {
        return 0;
      }
      Node *box = field_value(d, &form, 1, "BBox", &ok);
      Node *matrix = field_value(d, &form, 1, "Matrix", &ok);
      double bounds[4];
      if (!ok || !box || box->count != 4 || (matrix && matrix->count != 6) ||
          !appearance_bounds(d, form, bounds)) {
        return 0;
      }
      for (int j = 0; j < 4; j++) {
        if (!isfinite(bounds[j])) {
          return 0;
        }
      }
      Cursor bytes = payload(d, form);
      if (!bytes.p) {
        return 0;
      }
      memcpy(r->icon_bounds, bounds, sizeof bounds);
      r->icon_length = bytes.end - bytes.p;
      r->last_icon = form;
    }
    PdfWidgetIcon *icon = &a->icons[a->icon_count++];
    memcpy(icon->bounds, r->icon_bounds, sizeof icon->bounds);
    icon->state = states[i];
    icon->object_number = ref->id;
    icon->generation = ref->gen;
    icon->decoded_length = r->icon_length;
  }
  return ok;
}

/* Icon-only and overlaid captions share the entire button face. Split
 * layouts need caption metrics before their available area is known. */
static void fit_widget_icons(PdfWidgetAppearance *a, const PdfAnnotation *note) {
  if (!a || !a->icon_count || (a->text_position != 1 && a->text_position != 6)) {
    return;
  }
  const double *r = note->rect;
  double w = fabs(r[2] - r[0]), h = fabs(r[3] - r[1]);
  double inset = a->fit_bounds ? 0 : note->border < 0 ? 1 : note->border;
  int swap = a->rotation == 90 || a->rotation == 270;
  double width = (swap ? h : w) - 2 * inset, height = (swap ? w : h) - 2 * inset;
  if (!(width > 0 && height > 0)) {
    return;
  }
  for (int i = 0; i < a->icon_count; i++) {
    PdfWidgetIcon *icon = &a->icons[i];
    double iw = icon->bounds[2] - icon->bounds[0],
           ih = icon->bounds[3] - icon->bounds[1];
    char mode = a->scale_when[0];
    if (mode == 'A' || (mode == 'B' && (iw > width || ih > height)) ||
        (mode == 'S' && iw < width && ih < height)) {
      if (a->scale_type[0] == 'P') {
        double factor = fmin(width / iw, height / ih);
        iw *= factor;
        ih *= factor;
      } else {
        iw = width;
        ih = height;
      }
    }
    double x = inset + (width - iw) * a->alignment[0];
    double y = inset + (height - ih) * a->alignment[1];
    double left = a->rotation == 90    ? w - y - ih
                  : a->rotation == 180 ? w - x - iw
                  : a->rotation == 270 ? y
                                       : x;
    double bottom = a->rotation == 90    ? x
                    : a->rotation == 180 ? h - y - ih
                    : a->rotation == 270 ? h - x - iw
                                         : y;
    icon->rect[0] = fmin(r[0], r[2]) + left;
    icon->rect[1] = fmin(r[1], r[3]) + bottom;
    icon->rect[2] = icon->rect[0] + (swap ? ih : iw);
    icon->rect[3] = icon->rect[1] + (swap ? iw : ih);
    icon->fitted = isfinite(icon->rect[0]) && isfinite(icon->rect[1]) &&
                   isfinite(icon->rect[2]) && isfinite(icon->rect[3]);
  }
}

/* Highlight and MK belong to this annotation, even when the field and
 * its inherited values are shared with other widgets. */
static int widget_appearance(FormReader *r, Node *widget, PdfWidget *w) {
  Document *d = r->d;
  int ok = 1;
  Node *h = field_value(d, &widget, 1, "H", &ok);
  w->highlight = "I";
  if (h) {
    static const char *const modes[] = {"N", "I", "O", "P", "T"};
    w->highlight = NULL;
    for (size_t i = 0; i < sizeof modes / sizeof *modes; i++) {
      if (named(h, modes[i])) {
        w->highlight = modes[i];
      }
    }
    if (!w->highlight) {
      return 0;
    }
  }
  Node *mk = field_value(d, &widget, 1, "MK", &ok);
  if (!mk) {
    return ok;
  }
  if (mk->kind != Dict) {
    return 0;
  }
  PdfWidgetAppearance *a = w->appearance = calloc(1, sizeof *a);
  if (!a) {
    return 0;
  }
  Node *rotation = field_value(d, &mk, 1, "R", &ok);
  int degrees = rotation ? whole(rotation, -1) : 0;
  if (degrees % 90) {
    return 0;
  }
  a->rotation = (degrees % 360 + 360) % 360;
  const char *keys[] = {"BC", "BG"};
  char *colors[] = {a->border_color, a->background_color};
  for (int i = 0; i < 2; i++) {
    Node *color = field_value(d, &mk, 1, keys[i], &ok);
    if (!color) {
      continue;
    }
    if (color->kind != Array) {
      return 0;
    }
    if (color->count) {
      annotation_color(d, color, colors[i]);
      if (!colors[i][0]) {
        return 0;
      }
    }
  }
  a->caption = field_text(r, field_value(d, &mk, 1, "CA", &ok), String, &ok);
  a->rollover_caption = field_text(r, field_value(d, &mk, 1, "RC", &ok), String, &ok);
  a->down_caption = field_text(r, field_value(d, &mk, 1, "AC", &ok), String, &ok);
  Node *position = field_value(d, &mk, 1, "TP", &ok);
  a->text_position = position ? whole(position, -1) : 0;
  return ok && a->text_position >= 0 && a->text_position <= 6 && widget_icons(r, mk, a);
}

/* Only measure a single horizontal run with an explicit WinAnsi mapping.
 * Neither substituted glyphs nor the appearance's artwork establish the
 * spacing between caption and icon. Leave the split rectangle unspecified. */
static void measure_caption(FormReader *r, Node **path, int depth,
                            PdfWidgetAppearance *a) {
  if (!a || !a->caption || !*a->caption || !a->icon_count || a->text_position < 2 ||
      a->text_position > 5) {
    return;
  }
  Document *d = r->d;
  int ok = 1;
  path[depth] = r->form;
  Node *da = field_value(d, path, depth + 1, "DA", &ok);
  if (!ok || !da || da->kind != String || da->len > 256) {
    return;
  }
  const unsigned char *bytes = (const unsigned char *)da->str;
  Cursor c = {bytes, bytes + da->len};
  skip(&c);
  if (c.p == c.end || *c.p != '/') {
    return;
  }
  Node *name = parse(d, &c, 0, 1);
  skip(&c);
  if (!name || name->kind != Name || c.p == c.end ||
      (*c.p != '.' && (*c.p < '0' || *c.p > '9'))) {
    return;
  }
  Node *size = parse(d, &c, 0, 1);
  if (!numeric(size) || !(size->number > 0) || !accept(&c, "Tf")) {
    return;
  }
  skip(&c);
  if (c.p != c.end && !(accept(&c, "0") && accept(&c, "g"))) {
    return;
  }
  skip(&c);
  if (c.p != c.end) {
    return;
  }
  Node *font = get(d, get(d, get(d, r->form, "DR"), "Font"), name->str);
  Node *kind = get(d, font, "Subtype");
  if ((!named(kind, "Type1") && !named(kind, "TrueType")) ||
      !named(get(d, font, "Encoding"), "WinAnsiEncoding")) {
    return;
  }
  Node *desc = get(d, font, "FontDescriptor"), *widths = get(d, font, "Widths");
  double ascent = num(get(d, desc, "Ascent"), 0),
         descent = num(get(d, desc, "Descent"), 1);
  int first = whole(get(d, font, "FirstChar"), -1),
      last = whole(get(d, font, "LastChar"), -1);
  if (first < 0 || last > 255 || last < first || !widths || widths->kind != Array ||
      widths->count != last - first + 1 || !(ascent > 0 && descent <= 0)) {
    return;
  }
  double advances[256];
  if (!numbers(d, widths, advances, widths->count)) {
    return;
  }
  double width = 0;
  for (const unsigned char *p = (const unsigned char *)a->caption; *p; ++p) {
    if (*p < 32 || *p > 126 || *p < first || *p > last || advances[*p - first] < 0) {
      return;
    }
    width += advances[*p - first];
  }
  a->caption_width = width * size->number / 1000;
  a->caption_height = (ascent - descent) * size->number / 1000;
  a->caption_measured = isfinite(a->caption_width) && isfinite(a->caption_height);
}

static int read_widget(FormReader *r, Node *widget, PdfWidget *w) {
  Document *d = r->d;
  Node *path[33];
  int depth = 0, ok = 1;
  for (Node *v = widget; v;) {
    if (v->kind != Dict || depth == 32) {
      return 0;
    }
    for (int i = 0; i < depth; i++) {
      if (path[i] == v) {
        return 0;
      }
    }
    path[depth++] = v;
    Node *ref = raw_field(d, v, "Parent");
    Node *parent = ref && ref->kind != Null ? resolve(d, ref) : NULL;
    if ((ref && ref->kind != Null && (ref->kind != Reference || !parent)) ||
        !field_member(r, parent ? get(d, parent, "Kids") : get(d, r->form, "Fields"),
                      v)) {
      return 0;
    }
    v = parent;
  }
  /* A separate widget annotation has no field name of its own. Alternate
   * and mapping names belong to the terminal field and are not inherited. */
  Node *terminal =
      depth > 1 && !get(d, widget, "T") && !get(d, widget, "FT") ? path[1] : widget;
  w->alternate = field_text(r, field_value(d, &terminal, 1, "TU", &ok), String, &ok);
  w->mapping = field_text(r, field_value(d, &terminal, 1, "TM", &ok), String, &ok);
  w->appearance_state = field_text(r, field_value(d, &widget, 1, "AS", &ok), Name, &ok);
  for (int i = depth - 1; i >= 0; i--) {
    char *part = field_text(r, field_value(d, &path[i], 1, "T", &ok), String, &ok);
    if (!part) {
      continue;
    }
    if (!w->name) {
      w->name = part;
      continue;
    }
    size_t n = strlen(w->name), m = strlen(part);
    char *name = r->bytes ? realloc(w->name, n + m + 2) : NULL;
    if (!name) {
      free(part);
      return 0;
    }
    r->bytes--;
    name[n] = '.';
    memcpy(name + n + 1, part, m + 1);
    free(part);
    w->name = name;
  }
  Node *type = field_value(d, path, depth, "FT", &ok);
  Node *flags = field_value(d, path, depth, "Ff", &ok);
  w->flags = flags ? whole(flags, -1) : 0;
  int button = named(type, "Btn"), choice = named(type, "Ch"), text = named(type, "Tx");
  if (w->flags < 0 || (!button && !choice && !text && !named(type, "Sig"))) {
    return 0;
  }
  w->kind = button   ? (w->flags & 65536   ? "pushButton"
                        : w->flags & 32768 ? "radio"
                                           : "checkbox")
            : choice ? (w->flags & 131072 ? "comboBox" : "listBox")
            : text   ? "text"
                     : "signature";
  w->max_length = -1;
  if (text || choice) {
    path[depth] = r->form;
    w->default_appearance =
        field_text(r, field_value(d, path, depth + 1, "DA", &ok), String, &ok);
    Node *q = field_value(d, path, depth + 1, "Q", &ok);
    w->alignment = q ? whole(q, -1) : 0;
    if (w->alignment < 0 || w->alignment > 2) {
      return 0;
    }
  }
  if (text) {
    Node *max = field_value(d, path, depth, "MaxLen", &ok);
    if (max && (w->max_length = whole(max, -1)) < 0) {
      return 0;
    }
  }
  if (choice) {
    Node *top = field_value(d, &terminal, 1, "TI", &ok);
    w->top_index = top ? whole(top, -1) : 0;
    if (!choice_options(r, field_value(d, &terminal, 1, "Opt", &ok),
                        field_value(d, &terminal, 1, "I", &ok), w) ||
        w->top_index < 0 ||
        (w->top_index && (size_t)w->top_index >= w->exports.count)) {
      return 0;
    }
  }
  if (text || choice || (button && !(w->flags & 65536))) {
    if (!widget_values(r, field_value(d, path, depth, "V", &ok), &w->values, choice,
                       button) ||
        !widget_values(r, field_value(d, path, depth, "DV", &ok), &w->defaults, choice,
                       button)) {
      return 0;
    }
  }
  if (!ok || !widget_appearance(r, widget, w)) {
    return 0;
  }
  if (button && (w->flags & 65536)) {
    measure_caption(r, path, depth, w->appearance);
  }
  return 1;
}

static void append_widget(FormReader *r, Node *catalog, Node *v, PdfPage *page,
                          int index) {
  if (!page->widgets) {
    r->form = get(r->d, catalog, "AcroForm");
    page->widgets = calloc(page->annotation_count, sizeof *page->widgets);
    if (!page->widgets) {
      page->widgets_complete = 0;
      return;
    }
  }
  PdfWidget w = {.annotation = index};
  if (read_widget(r, v, &w)) {
    fit_widget_icons(w.appearance, &page->annotations[index]);
    page->widgets[page->widget_count++] = w;
  } else {
    clear_widget(&w);
    page->widgets_complete = 0;
  }
}
#endif
