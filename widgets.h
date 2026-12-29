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
  return ok && a->text_position >= 0 && a->text_position <= 6;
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
  return ok && widget_appearance(r, widget, w);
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
    page->widgets[page->widget_count++] = w;
  } else {
    clear_widget(&w);
    page->widgets_complete = 0;
  }
}
#endif
