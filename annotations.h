#ifndef ZIRAN_PDF_ANNOTATIONS_H
#define ZIRAN_PDF_ANNOTATIONS_H
#include "reader.h"
#include "links.h"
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

/* Rich text may be a PDF text string or a compressed XML stream. Preserve
 * the markup as data. Never process external entities or execute actions. */
static char *rich_contents(Document *d, Node *value, size_t *remaining, int *complete) {
  if (!value || value->kind != Stream) {
    return note_string(value, remaining, complete);
  }
  Cursor data = payload(d, value);
  if (!data.p || (size_t)(data.end - data.p) > *remaining) {
    *complete = 0;
    return NULL;
  }
  Node text = {.kind = String, .str = (char *)data.p, .len = data.end - data.p};
  if (text.len >= 2 && data.p[0] == 254 && data.p[1] == 255) {
    return note_string(&text, remaining, complete);
  }
  if (text.len >= 3 && !memcmp(text.str, "\xef\xbb\xbf", 3)) {
    text.str += 3;
    text.len -= 3;
  }
  char *xml = memchr(text.str, 0, text.len) ? NULL : copy_bytes(text.str, text.len);
  if (!xml) {
    *complete = 0;
    return NULL;
  }
  *remaining -= text.len;
  return xml;
}

/* Resolve against the compacted page list, including forward links. Never
 * recurse through the mutually referencing Popup and Parent entries. */
static int note_link(Document *d, Node **notes, PdfPage *page, Node *note,
                     const char *key) {
  Node *ref = raw_field(d, note, key);
  if (!ref || ref->kind == Null) {
    return -1;
  }
  Node *target = ref->kind == Reference ? resolve(d, ref) : NULL;
  if (target && target != note) {
    for (size_t i = 0; i < page->annotation_count; i++) {
      if (notes[i] == target) {
        return (int)i;
      }
    }
  }
  page->annotations_complete = 0;
  return -1;
}

static void annotation_color(Document *d, Node *c, char out[8]) {
  double channels[4];
  if (c && (c->count == 1 || c->count == 3 || c->count == 4) &&
      numbers(d, c, channels, c->count)) {
    unsigned rgb[3];
    for (int i = 0; i < 3; i++) {
      double x = c->count == 4 ? 1 - channels[i] - channels[3]
                               : channels[c->count == 1 ? 0 : i];
      rgb[i] = (unsigned)round(255 * unit(x));
    }
    snprintf(out, 8, "#%02x%02x%02x", rgb[0], rgb[1], rgb[2]);
  }
}

#include "widgets.h"

/* Keep the file's point order and user-space coordinates. Charge the page
 * budget before decoding so repeated malformed indirect arrays stay bounded. */
static int coordinate_array(Document *d, Node *v, PdfCoordinates *out, int min_count,
                            int max_count, int stride, size_t *remaining) {
  if (!v || v->kind != Array || v->count < min_count || v->count % stride ||
      (max_count && v->count > max_count) || (size_t)v->count > *remaining) {
    return 0;
  }
  *remaining -= v->count;
  double *values = malloc(sizeof *values * v->count);
  if (!values || !numbers(d, v, values, v->count)) {
    free(values);
    return 0;
  }
  for (int i = 0; i < v->count; ++i) {
    if (!isfinite(values[i])) {
      free(values);
      return 0;
    }
  }
  *out = (PdfCoordinates){values, (size_t)v->count};
  return 1;
}

static int ink_strokes(Document *d, Node *v, PdfAnnotation *a, size_t *remaining) {
  if (!v || v->kind != Array || !v->count || (size_t)v->count > *remaining / 2) {
    return 0;
  }
  PdfCoordinates *strokes = calloc(v->count, sizeof *strokes);
  if (!strokes) {
    return 0;
  }
  size_t count = 0;
  for (Node *it = v->first; it; it = it->next) {
    if (!coordinate_array(d, resolve(d, it), &strokes[count], 2, 0, 2, remaining)) {
      while (count) {
        free(strokes[--count].values);
      }
      free(strokes);
      return 0;
    }
    count++;
  }
  a->ink = strokes;
  a->stroke_count = count;
  return 1;
}

/* Return static names so the page never borrows storage from the parser. */
static const char *line_ending(Node *value) {
  static const char *const styles[] = {
      "None",        "Square", "Circle",     "Diamond",      "OpenArrow",
      "ClosedArrow", "Butt",   "ROpenArrow", "RClosedArrow", "Slash"};
  for (size_t i = 0; i < sizeof styles / sizeof *styles; i++) {
    if (named(value, styles[i])) {
      return styles[i];
    }
  }
  return NULL;
}

static Node *annotation_field(Document *d, Node *v, const char *key, int *complete) {
  Node *raw = raw_field(d, v, key), *value = resolve(d, raw);
  if (raw && !value) {
    *complete = 0;
  }
  return value && value->kind != Null ? value : NULL;
}

static int border_dashes(Document *d, Node *array, PdfBorderDetails *border,
                         size_t *remaining) {
  if (!array || array->kind != Array || !array->count ||
      (size_t)array->count > *remaining) {
    return 0;
  }
  *remaining -= array->count;
  double *values =
      array->count <= 4 ? border->short_pattern : malloc(sizeof *values * array->count);
  if (!values) {
    return 0;
  }
  int positive = 0;
  if (numbers(d, array, values, array->count)) {
    for (int i = 0; i < array->count; ++i) {
      if (!isfinite(values[i]) || values[i] < 0) {
        positive = 0;
        break;
      }
      if (values[i] > 0) {
        positive = 1;
      }
    }
  }
  if (!positive) {
    if (values != border->short_pattern) {
      free(values);
    }
    return 0;
  }
  border->dashes = (PdfCoordinates){values, (size_t)array->count};
  return 1;
}

static void read_border(Document *d, Node *v, int effects, PdfAnnotation *a,
                        size_t *remaining, int *complete) {
  /* BS supersedes the entire legacy Border array, including its radii. */
  Node *bs = annotation_field(d, v, "BS", complete);
  Node *legacy = bs ? NULL : annotation_field(d, v, "Border", complete);
  Node *be = effects ? annotation_field(d, v, "BE", complete) : NULL;
  a->border = -1;
  if (!bs && !legacy && !be) {
    return;
  }
  PdfBorderDetails *b = a->border_details = calloc(1, sizeof *b);
  if (!b) {
    *complete = 0;
    return;
  }
  b->style = b->effect = "S";
  if (bs) {
    Node *tag = annotation_field(d, bs, "Type", complete);
    Node *width = annotation_field(d, bs, "W", complete);
    Node *style = annotation_field(d, bs, "S", complete);
    if (bs->kind != Dict || (tag && !named(tag, "Border"))) {
      *complete = 0;
    }
    if (bs->kind == Dict &&
        (!width || (numeric(width) && isfinite(width->number) && width->number >= 0))) {
      a->border = num(width, 1);
    } else {
      *complete = 0;
    }
    if (style) {
      static const char *const names[] = {"S", "B", "D", "I", "U"};
      b->style = NULL;
      for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        if (named(style, names[i])) {
          b->style = names[i];
        }
      }
      if (!b->style) {
        b->style = "";
        *complete = 0;
      }
    }
    if (named(style, "D")) {
      Node *raw = raw_field(d, bs, "D");
      Node *dash = resolve(d, raw);
      if (raw && !dash) {
        *complete = 0;
      }
      Node three = {.kind = Integer, .number = 3};
      Node standard = {.kind = Array, .first = &three, .count = 1};
      if (!raw || (dash && dash->kind == Null)) {
        dash = &standard;
      }
      if (!border_dashes(d, dash, b, remaining)) {
        *complete = 0;
      }
    }
  } else if (legacy) {
    double fields[3];
    if (legacy->count > 4 || !numbers(d, legacy, fields, 3) || !isfinite(fields[0]) ||
        !isfinite(fields[1]) || !isfinite(fields[2]) || fields[0] < 0 ||
        fields[1] < 0 || fields[2] < 0) {
      *complete = 0;
    } else {
      b->horizontal_radius = fields[0];
      b->vertical_radius = fields[1];
      a->border = fields[2];
      if (legacy->count == 4) {
        Node *dash = at(d, legacy, 3);
        if (!dash || dash->kind != Array) {
          *complete = 0;
        } else if (dash->count) {
          if (border_dashes(d, dash, b, remaining)) {
            b->style = "D";
          } else {
            *complete = 0;
          }
        }
      }
    }
  }
  if (be) {
    Node *effect = annotation_field(d, be, "S", complete);
    if (be->kind != Dict || (effect && !named(effect, "C") && !named(effect, "S"))) {
      *complete = 0;
    } else if (named(effect, "C")) {
      b->effect = "C";
      Node *intensity = annotation_field(d, be, "I", complete);
      if (intensity && (!numeric(intensity) || !isfinite(intensity->number) ||
                        intensity->number < 0 || intensity->number > 2)) {
        *complete = 0;
      } else {
        b->intensity = num(intensity, 0);
      }
    }
  }
}

static void read_endings(Document *d, Node *v, PdfAnnotation *a, int single,
                         int *complete) {
  a->start_ending = "None";
  a->end_ending = single ? NULL : "None";
  Node *ends = annotation_field(d, v, "LE", complete);
  if (!ends) {
    return;
  }
  const char *start = line_ending(single ? ends : at(d, ends, 0));
  const char *end = single ? NULL : line_ending(at(d, ends, 1));
  if (!start || (!single && (ends->count != 2 || !end))) {
    *complete = 0;
    return;
  }
  a->start_ending = start;
  a->end_ending = end;
}

static void read_leaders(Document *d, Node *v, PdfAnnotation *a, int *complete) {
  const char *keys[] = {"LL", "LLE", "LLO"};
  double *values[] = {&a->leader_length, &a->leader_extension, &a->leader_offset};
  for (int i = 0; i < 3; i++) {
    Node *n = annotation_field(d, v, keys[i], complete);
    if (!n) {
      continue;
    }
    if (!numeric(n) || !isfinite(n->number) || (i && n->number < 0)) {
      *complete = 0;
    } else {
      *values[i] = n->number;
    }
  }
  Node *cap = annotation_field(d, v, "Cap", complete);
  if (cap && cap->kind != Boolean) {
    *complete = 0;
  }
  a->show_caption = cap && cap->kind == Boolean && cap->number;
  Node *position = annotation_field(d, v, "CP", complete);
  a->caption_position = named(position, "Top") ? "Top" : "Inline";
  if (position && !named(position, "Inline") && !named(position, "Top")) {
    *complete = 0;
  }
  Node *offset = annotation_field(d, v, "CO", complete);
  double pair[2];
  if (offset) {
    if (offset->count != 2 || !numbers(d, offset, pair, 2) || !isfinite(pair[0]) ||
        !isfinite(pair[1])) {
      *complete = 0;
    } else {
      memcpy(a->caption_offset, pair, sizeof pair);
    }
  }
}

static void read_geometry(Document *d, Node *v, Node *type, PdfAnnotation *a,
                          size_t *remaining, int *complete) {
  int line = named(type, "Line"), polygon = named(type, "Polygon");
  int poly = polygon || named(type, "PolyLine");
  int box = named(type, "Square") || named(type, "Circle");
  int free_text = named(type, "FreeText"), redact = named(type, "Redact");
  read_border(d, v, box || poly || free_text, a, remaining, complete);
  int quads = redact || named(type, "Link") || named(type, "Highlight") ||
              named(type, "Underline") || named(type, "Squiggly") ||
              named(type, "StrikeOut");
  if (line || poly || free_text) {
    read_endings(d, v, a, free_text, complete);
  }
  if (line) {
    read_leaders(d, v, a, complete);
  }
  if (line || poly || box || redact) {
    Node *raw = raw_field(d, v, "IC");
    Node *color = resolve(d, raw);
    annotation_color(d, color, a->interior_color);
    if (raw && !a->interior_color[0] &&
        !(color && (color->kind == Null || (color->kind == Array && !color->count)))) {
      *complete = 0;
    }
  }

  struct {
    int applies;
    const char *key;
    PdfCoordinates *out;
    int minimum, maximum, stride;
  } fields[] = {
      {quads, "QuadPoints", &a->quad_points, 8, 0, 8},
      {line, "L", &a->line, 4, 4, 2},
      {poly, "Vertices", &a->vertices, polygon ? 6 : 4, 0, 2},
      {free_text, "CL", &a->callout, 4, 6, 2},
      {box || free_text || named(type, "Caret"), "RD", &a->insets, 4, 4, 1},
  };

  for (size_t i = 0; i < sizeof fields / sizeof *fields; i++) {
    Node *raw = fields[i].applies ? raw_field(d, v, fields[i].key) : NULL;
    if (raw && raw->kind != Null &&
        !coordinate_array(d, resolve(d, raw), fields[i].out, fields[i].minimum,
                          fields[i].maximum, fields[i].stride, remaining)) {
      *complete = 0;
    }
  }
  Node *ink = named(type, "Ink") ? raw_field(d, v, "InkList") : NULL;
  if (ink && ink->kind != Null && !ink_strokes(d, resolve(d, ink), a, remaining)) {
    *complete = 0;
  }
}

static void pdf_annotations(Document *d, Node *catalog, Node *owner, Node *list,
                            PdfPage *page, int requested) {
  LinkReader events = {.d = d,
                       .catalog = catalog,
                       .page = page,
                       .remaining = 1048576,
                       .items = &page->page_actions,
                       .length = &page->page_action_count,
                       .complete = &page->page_actions_complete};
  page->page_actions_complete = 1;
  read_event_actions(&events, owner, -1, requested, PageEvents);
  page->widget_actions_complete = 1;
  page->widgets_complete = 1;
  page->links_complete = 1;
  page->annotations_complete = 1;
  if (!list || (list->kind == Array && !list->count)) {
    return;
  }
  if (list->kind != Array || list->count > 1024) {
    page->page_actions_complete = page->widget_actions_complete =
        page->widgets_complete = page->links_complete = page->annotations_complete = 0;
    return;
  }
  page->annotations = calloc(list->count, sizeof *page->annotations);
  if (!page->annotations) {
    page->page_actions_complete = page->widget_actions_complete =
        page->widgets_complete = page->links_complete = page->annotations_complete = 0;
    return;
  }
  Node *notes[1024];
  for (Node *it = list->first; it; it = it->next) {
    Node *v = resolve(d, it);
    if (!v || v->kind != Dict) {
      page->page_actions_complete = page->widget_actions_complete =
          page->widgets_complete = page->links_complete = page->annotations_complete =
              0;
      continue;
    }
    Node *type = get(d, v, "Type"), *parent = raw_field(d, v, "P");
    if ((type && type->kind != Null && !named(type, "Annot")) ||
        (parent && parent->kind != Null &&
         (parent->kind != Reference || resolve(d, parent) != owner))) {
      page->annotations_complete = 0;
    }
    notes[page->annotation_count++] = v;
  }
  size_t remaining = 1048576, coordinates = 65536;
  FormReader form = {.d = d, .bytes = 1048576, .items = 16384};
  LinkReader links = {.d = d,
                      .catalog = catalog,
                      .page = page,
                      .remaining = 1048576,
                      .items = &page->links,
                      .length = &page->link_count,
                      .complete = &page->links_complete};
  LinkReader actions = {.d = d,
                        .catalog = catalog,
                        .page = page,
                        .remaining = 1048576,
                        .items = &page->widget_actions,
                        .length = &page->widget_action_count,
                        .complete = &page->widget_actions_complete};
  for (size_t index = 0; index < page->annotation_count; index++) {
    Node *v = notes[index];
    Node *subtype = get(d, v, "Subtype");
    int widget = named(subtype, "Widget");
    if (!widget && named(subtype, "Link")) {
      read_link(&links, v, (int)index, requested);
    } else if (!widget && named(subtype, "Screen")) {
      read_event_actions(&events, v, (int)index, requested, ScreenEvents);
    }
    PdfAnnotation *a = &page->annotations[index];
    const char *keys[] = {"Subtype", "Contents",     "NM",        "M",  "T",
                          "Subj",    "CreationDate", "Lang",      "BM", "IT",
                          "Name",    "State",        "StateModel"};
    char **fields[] = {&a->subtype,    &a->contents, &a->name,    &a->modified,
                       &a->author,     &a->subject,  &a->created, &a->language,
                       &a->blend_mode, &a->intent,   &a->icon,    &a->state,
                       &a->state_model};
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
      /* Widget /T is a partial field name, not a markup author. */
      if (widget && fields[i] == &a->author) {
        continue;
      }
      *fields[i] = note_string(i == 0 ? subtype : get(d, v, keys[i]), &remaining,
                               &page->annotations_complete);
    }
    a->rich_contents =
        rich_contents(d, get(d, v, "RC"), &remaining, &page->annotations_complete);
    a->popup = note_link(d, notes, page, v, "Popup");
    a->popup_parent =
        named(subtype, "Popup") ? note_link(d, notes, page, v, "Parent") : -1;
    a->in_reply_to = note_link(d, notes, page, v, "IRT");
    if (a->in_reply_to >= 0) {
      Node *rt = get(d, v, "RT");
      Node reply = {.kind = Name, .str = "R"};
      a->reply_type =
          note_string(rt ? rt : &reply, &remaining, &page->annotations_complete);
    }
    Node *open = get(d, v, "Open");
    a->open = open && open->kind == Boolean && open->number;
    a->structure_parent = whole(get(d, v, "StructParent"), -1);
    a->fill_opacity = num(get(d, v, "ca"), -1);
    numbers(d, get(d, v, "Rect"), a->rect, 4);
    a->opacity = num(get(d, v, "CA"), 1);
    a->flags = whole(get(d, v, "F"), 0);
    annotation_color(d, get(d, v, "C"), a->color);
    if (widget) {
      read_border(d, v, 0, a, &coordinates, &page->annotations_complete);
      append_widget(&form, catalog, v, page, (int)index);
      read_event_actions(&actions, v, (int)index, requested, WidgetEvents);
    } else {
      read_geometry(d, v, subtype, a, &coordinates, &page->annotations_complete);
    }
  }
}
#endif
