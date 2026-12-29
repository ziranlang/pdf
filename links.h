#ifndef ZIRAN_PDF_LINKS_H
#define ZIRAN_PDF_LINKS_H
#include "reader.h"
#include "pdf_text.h"

/* A destination identifies a page object, not its position in the xref.
 * Count preceding siblings on the path back to the catalog's page tree. */
static int destination_page(Document *d, Node *catalog, Node *target) {
  if (!target || target->kind != Dict || !named(get(d, target, "Type"), "Page")) {
    return -1;
  }
  Node *root = get(d, catalog, "Pages");
  int count = whole(get(d, root, "Count"), 0), index = 0;
  for (int depth = 0; depth < 48; depth++) {
    Node *parent = get(d, target, "Parent"), *kids = get(d, parent, "Kids");
    if (!named(get(d, parent, "Type"), "Pages") || !kids || kids->kind != Array) {
      return -1;
    }
    Node *item = kids->first;
    for (; item; item = item->next) {
      if (++d->work > 5000000) {
        d->error = 1;
        return -1;
      }
      Node *sibling = resolve(d, item);
      if (sibling == target) {
        break;
      }
      Node *type = get(d, sibling, "Type");
      int pages = named(type, "Page")    ? 1
                  : named(type, "Pages") ? whole(get(d, sibling, "Count"), 0)
                                         : 0;
      if (pages <= 0 || pages >= count - index) {
        return -1;
      }
      index += pages;
    }
    if (!item) {
      return -1;
    }
    if (parent == root) {
      return index;
    }
    target = parent;
  }
  return -1;
}

/* Destination strings are byte keys, including embedded zero bytes. */
static int compare_key(Node *a, Node *b) {
  size_t n = a->len < b->len ? a->len : b->len;
  int delta = memcmp(a->str, b->str, n);
  return delta ? delta : (a->len > b->len) - (a->len < b->len);
}

static Node *destination_name(Document *d, Node *tree, Node *key) {
  for (int depth = 0; depth < 32 && tree && tree->kind == Dict; depth++) {
    Node *names = get(d, tree, "Names"), *kids = get(d, tree, "Kids");
    if (names && kids) {
      return NULL;
    }
    if (names && names->kind == Array && !(names->count % 2)) {
      for (Node *it = names->first; it; it = it->next->next) {
        Node *k = resolve(d, it);
        if (!k || k->kind != String || !it->next) {
          return NULL;
        }
        if ((d->work += 1 + (k->len < key->len ? k->len : key->len)) > 5000000) {
          d->error = 1;
          return NULL;
        }
        int cmp = compare_key(k, key);
        if (!cmp) {
          return resolve(d, it->next);
        }
        if (cmp > 0) {
          return NULL;
        }
      }
      return NULL;
    }
    if (!kids || kids->kind != Array || kids->count > 4096) {
      return NULL;
    }
    tree = NULL;
    for (Node *it = kids->first; it; it = it->next) {
      Node *child = resolve(d, it), *limits = get(d, child, "Limits");
      Node *low = at(d, limits, 0), *high = at(d, limits, 1);
      if (!low || !high || low->kind != String || high->kind != String ||
          limits->count != 2) {
        return NULL;
      }
      if ((d->work += 1 + 2 * key->len) > 5000000) {
        d->error = 1;
        return NULL;
      }
      if (compare_key(low, key) <= 0 && compare_key(high, key) >= 0) {
        tree = child;
        break;
      }
    }
  }
  return NULL;
}

static int destination(Document *d, Node *catalog, Node *dest, PdfLink *link) {
  if (!dest) {
    return 0;
  }
  if (dest->kind == Name || dest->kind == String) {
    if (dest->len > 4096) {
      return 0;
    }
    dest = dest->kind == Name
               ? get(d, get(d, catalog, "Dests"), dest->str)
               : destination_name(d, get(d, get(d, catalog, "Names"), "Dests"), dest);
    if (dest && dest->kind == Dict) {
      dest = get(d, dest, "D");
    }
  }
  if (!dest || dest->kind != Array || !dest->first || dest->first->kind != Reference) {
    return 0;
  }
  Node *fit = at(d, dest, 1);
  static const char *const modes[] = {"Fit",   "FitB",  "FitH", "FitV",
                                      "FitBH", "FitBV", "XYZ",  "FitR"};
  static const int counts[] = {0, 0, 1, 1, 1, 1, 3, 4};
  for (size_t i = 0; i < sizeof modes / sizeof *modes; i++) {
    if (named(fit, modes[i])) {
      link->fit = modes[i];
      link->count = counts[i];
      break;
    }
  }
  if (!link->fit || dest->count != link->count + 2) {
    return 0;
  }
  for (int i = 0; i < link->count; i++) {
    Node *v = at(d, dest, i + 2);
    if (v && v->kind == Null && link->count != 4) {
      link->retain |= 1u << i;
    } else if (!v || (v->kind != Integer && v->kind != Real) || !isfinite(v->number)) {
      return 0;
    } else {
      link->args[i] = v->number;
    }
  }
  if (link->count == 3 && link->args[2] < 0) {
    return 0;
  }
  link->page = destination_page(d, catalog, at(d, dest, 0));
  return link->page >= 0;
}

/* URI actions declare ASCII bytes. Never open a resource or interpret a
 * relative target against the host's working directory. */
static char *link_uri(Node *value, size_t *remaining) {
  if (!value || value->kind != String || value->len > *remaining) {
    return NULL;
  }
  *remaining -= value->len;
  for (size_t i = 0; i < value->len; i++) {
    unsigned char ch = value->str[i];
    if (ch < 32 || ch > 126) {
      return NULL;
    }
  }
  return copy_bytes(value->str, value->len);
}

static void read_link(Document *d, Node *catalog, Node *note, PdfPage *page, int index,
                      size_t *remaining) {
  Node *dest = raw_field(d, note, "Dest"), *action = raw_field(d, note, "A");
  if (!dest && !action) {
    return;
  }
  if (!page->links) {
    page->links = calloc(page->annotation_count, sizeof *page->links);
  }
  PdfLink link = {.annotation = index, .page = -1, .highlight = "I"};
  if (!page->links || (dest && action)) {
    goto invalid;
  }
  Node *h = get(d, note, "H");
  if (h) {
    if (named(h, "N")) {
      link.highlight = "N";
    } else if (named(h, "O")) {
      link.highlight = "O";
    } else if (named(h, "P")) {
      link.highlight = "P";
    } else if (!named(h, "I")) {
      goto invalid;
    }
  }
  if (action) {
    Node *a = resolve(d, action), *type = get(d, a, "Type"), *kind = get(d, a, "S");
    if (!a || a->kind != Dict || (type && !named(type, "Action"))) {
      goto invalid;
    }
    if (raw_field(d, a, "Next")) {
      page->links_complete = 0;
    }
    if (named(kind, "GoTo")) {
      dest = raw_field(d, a, "D");
    } else if (named(kind, "URI")) {
      Node *flag = get(d, a, "IsMap"), *base = get(d, get(d, catalog, "URI"), "Base");
      if (flag && flag->kind != Boolean) {
        goto invalid;
      }
      link.is_map = flag && flag->number;
      link.uri = link_uri(get(d, a, "URI"), remaining);
      if (!link.uri) {
        goto invalid;
      }
      if (base && !(link.base = link_uri(base, remaining))) {
        goto invalid;
      }
    } else {
      goto invalid;
    }
  }
  if (!link.uri && !destination(d, catalog, resolve(d, dest), &link)) {
    goto invalid;
  }
  page->links[page->link_count++] = link;
  return;
invalid:
  free(link.uri);
  free(link.base);
  page->links_complete = 0;
}
#endif
