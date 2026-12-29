#ifndef ZIRAN_PDF_MARKED_H
#define ZIRAN_PDF_MARKED_H
#include "number_tree.h"

/* ParentTree is keyed by the page or form, then by its local MCID.
 * Index the linked array once, including holes, for constant-time lookup. */
static void index_parents(Painter *p) {
  Canvas *canvas = p->canvas;
  Document *d = canvas->d;
  p->indexed = 1;
  int key = whole(get(d, p->form ? p->form : canvas->page, "StructParents"), -1);
  if (key < 0) {
    return;
  }
  Node *root = get(d, canvas->catalog, "StructTreeRoot");
  if (!root || root->kind != Dict || !named(get(d, root, "Type"), "StructTreeRoot")) {
    return;
  }
  int start = -1;
  Node *array =
      number_range(d, get(d, root, "ParentTree"), key, -1, 2147483647, &start);
  if (!array || start != key || array->kind != Array || !array->count) {
    return;
  }
  p->parents = reserve(d, (size_t)array->count * sizeof *p->parents);
  if (!p->parents) {
    return;
  }
  for (Node *it = array->first; it; it = it->next) {
    p->parents[p->parent_count++] = it;
  }
}

static int matches_content(Painter *p, Node *kid, Node *page, int mcid) {
  Document *d = p->canvas->d;
  if (!kid) {
    return 0;
  }
  if (kid->kind == Integer) {
    return !p->form && page == p->canvas->page && whole(kid, -1) == mcid;
  }
  if (kid->kind != Dict || !named(get(d, kid, "Type"), "MCR") ||
      whole(get(d, kid, "MCID"), -1) != mcid) {
    return 0;
  }
  Node *pg = raw_field(d, kid, "Pg"), *stream = raw_field(d, kid, "Stm");
  if ((pg ? resolve(d, pg) : page) != p->canvas->page) {
    return 0;
  }
  return stream ? p->form && resolve(d, stream) == p->form : !p->form;
}

static Node *structure_text(Painter *p, int mcid, int *owner) {
  if (mcid < 0) {
    return NULL;
  }
  if (!p->indexed) {
    index_parents(p);
  }
  if (mcid >= p->parent_count) {
    return NULL;
  }
  Document *d = p->canvas->d;
  Node *element = resolve(d, p->parents[mcid]);
  if (!element || element->kind != Dict || element->id <= 0 || element->id >= d->size) {
    return NULL;
  }
  Node *actual = get(d, element, "ActualText"), *type = get(d, element, "Type");
  if (!actual || actual->kind != String || (type && !named(type, "StructElem"))) {
    return NULL;
  }
  Node *page = get(d, element, "Pg"), *kids = get(d, element, "K");
  if (!kids) {
    return NULL;
  }
  int array = kids->kind == Array;
  for (Node *k = array ? kids->first : kids; k; k = array ? k->next : NULL) {
    if (++d->work > 5000000) {
      d->error = 1;
      return NULL;
    }
    if (matches_content(p, resolve(d, k), page, mcid)) {
      *owner = element->id;
      return actual;
    }
  }
  return NULL;
}

/* Replacement scopes are independent of graphics saves and text objects.
 * Forms inherit suppression without being able to close a caller's scope. */
static void begin_marked(Painter *p, Node *tag, Node *property) {
  Canvas *canvas = p->canvas;
  Document *d = canvas->d;
  p->marked++;
  if (p->hidden) {
    p->hidden++;
    return;
  }
  if (!property) {
    return;
  }
  if (property->kind == Name) {
    property = get(d, get(d, p->resources, "Properties"), property->str);
  }
  if (named(tag, "OC")) {
    p->hidden = !visible(canvas, property);
    return;
  }
  if (p->replacement || canvas->masking || !property || property->kind != Dict) {
    return;
  }
  int owner = 0;
  Node *actual = get(d, property, "ActualText");
  if (!actual) {
    actual = structure_text(p, whole(get(d, property, "MCID"), -1), &owner);
  }
  if (!actual || actual->kind != String) {
    return;
  }
  p->replacement = p->marked;
  if (owner) {
    if (!canvas->replaced) {
      canvas->replaced = reserve(d, (d->size + 7) / 8);
    }
    if (!canvas->replaced) {
      return;
    }
    unsigned char *byte = canvas->replaced + owner / 8;
    unsigned bit = 1u << (owner % 8);
    if (*byte & bit) {
      return;
    }
    *byte |= bit;
  }
  char *text = decode_text(actual);
  if (!text) {
    d->error = 1;
    return;
  }
  append_text(canvas, text);
  free(text);
}
#endif
