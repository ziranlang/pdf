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

static void pdf_annotations(Document *d, Node *catalog, Node *owner, Node *list,
                            PdfPage *page, int requested) {
  page->links_complete = 1;
  page->annotations_complete = 1;
  if (!list || (list->kind == Array && !list->count)) {
    return;
  }
  if (list->kind != Array || list->count > 1024) {
    page->links_complete = page->annotations_complete = 0;
    return;
  }
  page->annotations = calloc(list->count, sizeof *page->annotations);
  if (!page->annotations) {
    page->links_complete = page->annotations_complete = 0;
    return;
  }
  Node *notes[1024];
  for (Node *it = list->first; it; it = it->next) {
    Node *v = resolve(d, it);
    if (!v || v->kind != Dict) {
      page->links_complete = page->annotations_complete = 0;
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
  size_t remaining = 1048576;
  LinkReader links = {.d = d, .catalog = catalog, .page = page, .remaining = 1048576};
  for (size_t index = 0; index < page->annotation_count; index++) {
    Node *v = notes[index];
    if (named(get(d, v, "Subtype"), "Link")) {
      read_link(&links, v, (int)index, requested);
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
      *fields[i] =
          note_string(get(d, v, keys[i]), &remaining, &page->annotations_complete);
    }
    a->rich_contents =
        rich_contents(d, get(d, v, "RC"), &remaining, &page->annotations_complete);
    a->popup = note_link(d, notes, page, v, "Popup");
    a->popup_parent = named(get(d, v, "Subtype"), "Popup")
                          ? note_link(d, notes, page, v, "Parent")
                          : -1;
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
