#ifndef ZIRAN_PDF_OUTLINES_H
#define ZIRAN_PDF_OUTLINES_H
#include "annotations.h"

typedef struct {
  LinkReader links;
  Node **seen;
  size_t capacity;
  int requested;
} OutlineReader;

/* The sibling list must lead back to this exact parent and predecessor.
 * Keep missing entries distinct from broken indirect references. */
static int outline_ref(Document *d, Node *node, const char *key, Node *expected) {
  Node *raw = raw_field(d, node, key);
  return expected ? raw && raw->kind == Reference && resolve(d, raw) == expected
                  : !raw || raw->kind == Null;
}

static int outline_style(Document *d, Node *node, PdfOutline *item) {
  Node *color = raw_field(d, node, "C"), *flags = raw_field(d, node, "F"),
       *ref = raw_field(d, node, "SE");
  strcpy(item->color, "#000000");
  if (color && color->kind != Null) {
    double rgb[3];
    color = resolve(d, color);
    if (!color || color->count != 3 || !numbers(d, color, rgb, 3)) {
      return 0;
    }
    for (int i = 0; i < 3; i++) {
      if (rgb[i] < 0 || rgb[i] > 1) {
        return 0;
      }
    }
    annotation_color(d, color, item->color);
  }
  if (flags && flags->kind != Null) {
    int value = whole(resolve(d, flags), -1);
    if (value < 0 || value > 3) {
      return 0;
    }
    item->flags = value;
  }
  if (ref && ref->kind != Null) {
    Node *element = resolve(d, ref), *type = get(d, element, "Type"),
         *role = get(d, element, "S");
    if (ref->kind != Reference || !element || element->kind != Dict ||
        (type && !named(type, "StructElem")) || !role || role->kind != Name) {
      return 0;
    }
    item->structure_number = ref->id;
    item->structure_generation = ref->gen;
  }
  return 1;
}

/* Return the number of entries visible if this branch is expanded. A
 * collapsed child contributes its own row but none of its descendants. */
static int outline_children(OutlineReader *r, Node *owner, int parent, int visible,
                            int depth) {
  LinkReader *links = &r->links;
  Document *d = links->d;
  PdfPage *page = links->page;
  Node *ref = raw_field(d, owner, "First"), *prev = NULL;
  int rows = 0;
  while (ref && ref->kind != Null) {
    if (depth >= 32 || page->outline_count >= 1024 || ref->kind != Reference) {
      return -1;
    }
    Node *node = resolve(d, ref);
    if (!node || node->kind != Dict || !outline_ref(d, node, "Parent", owner) ||
        !outline_ref(d, node, "Prev", prev)) {
      return -1;
    }
    unsigned slot = (unsigned)ref->id % 2048;
    while (r->seen[slot]) {
      if (r->seen[slot] == node) {
        return -1;
      }
      slot = (slot + 1) % 2048;
    }
    r->seen[slot] = node;
    if (page->outline_count == r->capacity) {
      size_t capacity = r->capacity ? 2 * r->capacity : 8;
      PdfOutline *items = realloc(page->outlines, capacity * sizeof *items);
      if (!items) {
        return -1;
      }
      page->outlines = items;
      r->capacity = capacity;
    }
    Node *raw = raw_field(d, node, "Count");
    int count = raw ? whole(resolve(d, raw), -1025) : 0;
    char *title = target_string(links, get(d, node, "Title"), 0);
    if (!title) {
      return -1;
    }
    int index = (int)page->outline_count++;
    PdfOutline *item = &page->outlines[index];
    *item = (PdfOutline){
        .title = title, .parent = parent, .visible = visible, .expanded = count > 0};
    if (!outline_style(d, node, item)) {
      page->outlines_complete = 0;
    }
    Node *action = raw_field(d, node, "A"), *dest = raw_field(d, node, "Dest");
    if (action || dest) {
      links->items = &item->actions;
      links->length = &item->action_count;
      links->capacity = 0;
      links->current = r->requested;
      if ((action && dest) ||
          !link_sequence(links, resolve(d, action), resolve(d, dest), -1, 0)) {
        page->outlines_complete = 0;
      }
    }
    /* Recursion can relocate the output array. Only indices survive it. */
    int children = outline_children(r, node, index, visible && count > 0, depth + 1);
    if (children < 0) {
      return -1;
    }
    if (raw && count != children && count != -children) {
      page->outlines_complete = 0;
    }
    rows += 1 + (count > 0 ? children : 0);
    prev = node;
    ref = raw_field(d, node, "Next");
  }
  return outline_ref(d, owner, "Last", prev) ? rows : -1;
}

static void pdf_outlines(Document *d, Node *catalog, PdfPage *page, int requested) {
  page->outlines_complete = 1;
  Node *raw = raw_field(d, catalog, "Outlines");
  if (!raw || raw->kind == Null) {
    return;
  }
  Node *root = resolve(d, raw), *type = raw_field(d, root, "Type");
  if (!root || root->kind != Dict || (type && !named(resolve(d, type), "Outlines"))) {
    page->outlines_complete = 0;
    return;
  }
  OutlineReader r = {.links = {.d = d,
                               .catalog = catalog,
                               .page = page,
                               .annotation = -1,
                               .remaining = 1048576},
                     .requested = requested};
  r.seen = reserve(d, 2048 * sizeof *r.seen);
  if (!r.seen) {
    page->outlines_complete = 0;
    return;
  }
  int rows = outline_children(&r, root, -1, 1, 0);
  Node *count = raw_field(d, root, "Count");
  if (rows < 0 || (count && whole(resolve(d, count), -1) != rows)) {
    page->outlines_complete = 0;
  }
}
#endif
