#ifndef ZIRAN_PDF_LINKS_H
#define ZIRAN_PDF_LINKS_H
#include "reader.h"
#include "pdf_text.h"
#include "objects.h"

typedef struct {
  Node *parent, *child;
  int preceding;
} PageOffset;

typedef struct {
  Node *child, *low, *high, *next;
} DestinationRange;

typedef struct NameLeaf {
  struct NameLeaf *next;
  Node *names, *last;
  int indexed, stride, used;
  Node *pairs[];
} NameLeaf;

typedef struct {
  Document *d;
  Node *catalog, *path[32];
  PdfPage *page;
  PdfLink **items;
  size_t *length;
  int *complete;
  PageOffset *offsets;
  int slots;
  Node *last_page;
  int last_index;
  Node *scan_parent, *scan_item;
  int scan_offset;
  size_t capacity, remaining, target_steps, total;
  NameLeaf *leaves;
  int cached_pairs;
  Node **legacy_slots;
  unsigned legacy_mask;
  Node *range_kids;
  DestinationRange *ranges;
  int range_count;
  int current, annotation;
  const char *highlight, *trigger;
} LinkReader;

/* Keep missing entries distinct from broken indirect references. */
static int matches_reference(Document *d, Node *node, const char *key, Node *expected) {
  Node *raw = raw_field(d, node, key);
  return expected ? raw && raw->kind == Reference && resolve(d, raw) == expected
                  : !raw || raw->kind == Null;
}

/* A destination identifies a page object, not its position in the xref.
 * Count preceding siblings on the path back to the catalog's page tree. */
static int page_tree_index(LinkReader *r, Node *target) {
  Document *d = r->d;
  Node *catalog = r->catalog;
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
    /* Only index wide trees on pages with multiple potential destinations.
     * Slots hold the first occurrence in this parent. A collision or a
     * different parent never supplies an offset for another child. */
    if (!r->offsets && kids->count >= 16 &&
        (r->page->annotation_count > 1 || r->total)) {
      r->scan_parent = NULL;
      r->slots = d->size < 8192 ? d->size : 8192;
      r->offsets = reserve(d, r->slots * sizeof *r->offsets);
      if (!r->offsets) {
        return -1;
      }
    }
    PageOffset *hit = r->offsets ? &r->offsets[target->id % r->slots] : NULL;
    if (hit && hit->child == target && hit->parent == parent) {
      if (hit->preceding >= count - index) {
        return -1;
      }
      index += hit->preceding;
      if (parent == root) {
        return index;
      }
      target = parent;
      continue;
    }
    int start = index;
    Node *item = kids->first;
    /* An empty slot proves this target was never encountered. Resume at
     * the last match so ascending destinations also scan each prefix once. */
    if (hit && !hit->child && r->scan_parent == parent) {
      if (r->scan_offset >= count - index) {
        return -1;
      }
      item = r->scan_item;
      index += r->scan_offset;
    }
    for (; item; item = item->next) {
      if (++d->work > 5000000) {
        d->error = 1;
        return -1;
      }
      Node *sibling = resolve(d, item);
      if (r->offsets && sibling && sibling->kind == Dict) {
        PageOffset *slot = &r->offsets[sibling->id % r->slots];
        if (!slot->child) {
          *slot = (PageOffset){parent, sibling, index - start};
        }
      }
      if (sibling == target) {
        r->scan_parent = parent;
        r->scan_item = item;
        r->scan_offset = index - start;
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

/* Consecutive links and article regions often share a destination. Cache
 * only a validated page object within this document, never an object number. */
static int destination_page(LinkReader *r, Node *target) {
  if (target && target == r->last_page) {
    return r->last_index;
  }
  int index = page_tree_index(r, target);
  if (index >= 0) {
    r->last_page = target;
    r->last_index = index;
  }
  return index;
}

/* Destination strings are byte keys, including embedded zero bytes. */
static int compare_key(Node *a, Node *b) {
  size_t n = a->len < b->len ? a->len : b->len;
  int delta = memcmp(a->str, b->str, n);
  return delta ? delta : (a->len > b->len) - (a->len < b->len);
}

static Node *destination_name(LinkReader *r, Node *tree, Node *key) {
  Document *d = r->d;
  for (int depth = 0; depth < 32 && tree && tree->kind == Dict; depth++) {
    Node *names = get(d, tree, "Names"), *kids = get(d, tree, "Kids");
    if (names && kids) {
      return NULL;
    }
    if (names && names->kind == Array && !(names->count % 2)) {
      /* Share the original 4096-pair budget across wide leaves. Extend
       * sorted prefixes lazily so later bad keys cannot hide earlier hits. */
      NameLeaf *cache = NULL;
      if (names->count >= 64 && names->count <= 32768 && r->total) {
        cache = r->leaves;
        while (cache && cache->names != names) {
          cache = cache->next;
        }
        /* Sample leaves over 256 pairs so sixteen 1024-entry leaves fit.
         * The binary search narrows each lookup to
         * at most four previously validated keys between checkpoints. */
        int stride = names->count > 512 ? 4 : 1;
        int pairs = (names->count / 2 + stride - 1) / stride;
        if (!cache && r->cached_pairs + pairs <= 4096) {
          cache = reserve(d, sizeof *cache + pairs * sizeof *cache->pairs);
          if (!cache) {
            return NULL;
          }
          cache->names = names;
          cache->stride = stride;
          cache->next = r->leaves;
          r->leaves = cache;
          r->cached_pairs += pairs;
        }
      }
      Node *it = names->first;
      if (cache && cache->indexed) {
        int low = 0, high = cache->indexed;
        while (low < high) {
          int mid = low + (high - low) / 2;
          Node *pair = cache->pairs[mid], *k = resolve(d, pair);
          if ((d->work += 1 + (k->len < key->len ? k->len : key->len)) > 5000000) {
            d->error = 1;
            return NULL;
          }
          int cmp = compare_key(k, key);
          if (!cmp) {
            return resolve(d, pair->next);
          }
          if (cmp < 0) {
            low = mid + 1;
          } else {
            high = mid;
          }
        }
        if (low < cache->indexed ||
            (cache->stride > 1 && compare_key(resolve(d, cache->last), key) >= 0)) {
          if (!low || cache->stride == 1) {
            return NULL;
          }
          it = cache->pairs[low - 1]->next->next;
          cache = NULL;
        } else {
          it = cache->last->next->next;
        }
      }
      for (; it; it = it->next->next) {
        Node *k = resolve(d, it);
        if (!k || k->kind != String || !it->next) {
          return NULL;
        }
        if ((d->work += 1 + (k->len < key->len ? k->len : key->len)) > 5000000) {
          d->error = 1;
          return NULL;
        }
        if (cache) {
          if (k->len > 4096 ||
              (cache->last && compare_key(resolve(d, cache->last), k) >= 0)) {
            cache = NULL;
          } else {
            if (!(cache->used++ & (cache->stride - 1))) {
              cache->pairs[cache->indexed++] = it;
            }
            cache->last = it;
          }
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
    /* Index the disjoint prefix already visited in a wide Kids array. Never
     * inspect later children to answer a hit in that prefix. */
    if (!r->range_kids && kids->count >= 16 && r->total) {
      r->ranges = reserve(d, kids->count * sizeof *r->ranges);
      if (!r->ranges) {
        return NULL;
      }
      r->range_kids = kids;
    }
    int cache = r->range_kids == kids;
    Node *it = kids->first;
    if (cache && r->range_count) {
      int low = 0, high = r->range_count;
      while (low < high) {
        int mid = low + (high - low) / 2;
        DestinationRange *range = r->ranges + mid;
        if ((d->work += 1 + 2 * key->len) > 5000000) {
          d->error = 1;
          return NULL;
        }
        if (compare_key(range->high, key) < 0) {
          low = mid + 1;
        } else {
          high = mid;
        }
      }
      if (low < r->range_count) {
        DestinationRange *range = r->ranges + low;
        if (compare_key(range->low, key) <= 0) {
          tree = range->child;
          continue;
        }
        /* Overlapping or unordered children beyond the prefix can still
         * contain a key in a gap. Check them in the original order. */
      }
      it = r->ranges[r->range_count - 1].next;
    }
    tree = NULL;
    for (; it; it = it->next) {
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
      if (cache) {
        if (low->len > 4096 || high->len > 4096 || compare_key(low, high) > 0 ||
            (r->range_count &&
             compare_key(r->ranges[r->range_count - 1].high, low) >= 0)) {
          cache = 0;
        } else {
          r->ranges[r->range_count++] = (DestinationRange){child, low, high, it->next};
        }
      }
      if (compare_key(low, key) <= 0 && compare_key(high, key) >= 0) {
        tree = child;
        break;
      }
    }
  }
  return NULL;
}

/* Catalog Dests is an unordered dictionary. Keep the first definition of
 * each decoded name and resolve only the selected value, as raw_field does. */
static Node **legacy_slot(LinkReader *r, const char *key) {
  unsigned hash = 2166136261u;
  for (const unsigned char *p = (const unsigned char *)key; *p; p++) {
    hash = (hash ^ *p) * 16777619u;
  }
  for (;;) {
    if (++r->d->work > 5000000) {
      r->d->error = 1;
      return NULL;
    }
    Node **slot = r->legacy_slots + (hash++ & r->legacy_mask);
    if (!*slot || !strcmp((*slot)->key, key)) {
      return slot;
    }
  }
}

static Node *legacy_destination(LinkReader *r, const char *key) {
  Document *d = r->d;
  Node *dict = get(d, r->catalog, "Dests");
  if (!dict || dict->kind != Dict || dict->count < 32 || dict->count > 4096 ||
      !r->total) {
    return get(d, dict, key);
  }
  if (!r->legacy_slots) {
    unsigned size = 64;
    while (size < 2u * dict->count) {
      size *= 2;
    }
    r->legacy_slots = reserve(d, size * sizeof *r->legacy_slots);
    if (!r->legacy_slots) {
      return NULL;
    }
    r->legacy_mask = size - 1;
    for (Node *v = dict->first; v; v = v->next) {
      Node **slot = legacy_slot(r, v->key);
      if (!slot) {
        return NULL;
      }
      if (!*slot) {
        *slot = v;
      }
    }
  }
  Node **slot = legacy_slot(r, key);
  return slot ? resolve(d, *slot) : NULL;
}

static int destination(LinkReader *r, Node *dest, PdfLink *link) {
  Document *d = r->d;
  Node *catalog = r->catalog;
  if (!dest) {
    return 0;
  }
  if (dest->kind == Name || dest->kind == String) {
    if (dest->len > 4096) {
      return 0;
    }
    dest = dest->kind == Name
               ? legacy_destination(r, dest->str)
               : destination_name(r, get(d, get(d, catalog, "Names"), "Dests"), dest);
    if (dest && dest->kind == Dict) {
      dest = get(d, dest, "D");
    }
  }
  if (!dest || dest->kind != Array || !dest->first ||
      (!link->filename && !link->target && dest->first->kind != Reference)) {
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
  link->page = (link->filename || link->target) ? whole(at(d, dest, 0), -1)
                                                : destination_page(r, at(d, dest, 0));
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

static void clear_link(PdfLink *link) {
  free(link->uri);
  free(link->base);
  free(link->filename);
  free(link->key_hex);
  while (link->target) {
    PdfTarget *step = link->target;
    link->target = step->next;
    free(step->name_hex);
    free(step->page_key_hex);
    free(step->annotation_name);
    free(step);
  }
}

static char *target_string(LinkReader *r, Node *value, int bytes) {
  if (!value || value->kind != String || value->len > r->remaining / (bytes ? 2 : 1)) {
    return NULL;
  }
  char *text = bytes ? field_string(value, PT_STRING_BYTE) : decode_text(value);
  if (!text || strlen(text) > r->remaining) {
    free(text);
    return NULL;
  }
  r->remaining -= strlen(text);
  return text;
}

/* Keep the declared route through containing and embedded documents. Page
 * and annotation selectors belong to each step's document, never the host. */
static int embedded_path(LinkReader *r, Node *raw, PdfLink *link) {
  Document *d = r->d;
  Node *seen[32];
  PdfTarget **tail = &link->target;
  for (size_t depth = 0; raw && raw->kind != Null; depth++) {
    Node *dict = resolve(d, raw);
    if (!dict || dict->kind != Dict || depth >= 32 || r->target_steps >= 1024) {
      return 0;
    }
    for (size_t i = 0; i < depth; i++) {
      if (seen[i] == dict) {
        return 0;
      }
    }
    seen[depth] = dict;
    Node *relation = get(d, dict, "R"), *name = raw_field(d, dict, "N"),
         *page = raw_field(d, dict, "P"), *annotation = raw_field(d, dict, "A");
    PdfTarget *step = calloc(1, sizeof *step);
    if (!step) {
      return 0;
    }
    r->target_steps++;
    *tail = step;
    tail = &step->next;
    step->page = step->annotation = -1;
    if (named(relation, "P")) {
      if (name || page || annotation) {
        return 0;
      }
      step->relation = "P";
    } else if (named(relation, "C")) {
      step->relation = "C";
      if (name) {
        if (page || annotation ||
            !(step->name_hex = target_string(r, resolve(d, name), 1))) {
          return 0;
        }
      } else {
        page = resolve(d, page);
        annotation = resolve(d, annotation);
        step->page = whole(page, -1);
        step->annotation = whole(annotation, -1);
        if (step->page < 0 && !(step->page_key_hex = target_string(r, page, 1))) {
          return 0;
        }
        if (step->annotation < 0 &&
            !(step->annotation_name = target_string(r, annotation, 0))) {
          return 0;
        }
      }
    } else {
      return 0;
    }
    raw = raw_field(d, dict, "T");
  }
  return 1;
}

static int remote_file(LinkReader *r, Node *file, PdfLink *link) {
  Document *d = r->d;
  if (file->kind == Dict) {
    Node *type = get(d, file, "Type");
    if (type && !named(type, "Filespec")) {
      return 0;
    }
    file = get(d, file, raw_field(d, file, "UF") ? "UF" : "F");
  }
  link->filename = target_string(r, file, 0);
  return link->filename && *link->filename;
}

static int remote_target(LinkReader *r, Node *a, PdfLink *link, int embedded) {
  Document *d = r->d;
  Node *file = raw_field(d, a, "F"), *dest = get(d, a, "D"),
       *window = raw_field(d, a, "NewWindow");
  if (!dest) {
    return 0;
  }
  if (window && window->kind != Null) {
    window = resolve(d, window);
    if (!window || window->kind != Boolean) {
      return 0;
    }
    link->new_window = window->number != 0;
  }
  if (file && file->kind != Null) {
    file = resolve(d, file);
    if (!file || !remote_file(r, file, link)) {
      return 0;
    }
  }
  if (embedded && !embedded_path(r, raw_field(d, a, "T"), link)) {
    return 0;
  }
  if (!link->filename && !link->target) {
    return 0;
  }
  if (dest->kind == Name || dest->kind == String) {
    if (dest->len > r->remaining / 2) {
      return 0;
    }
    link->key_type = dest->kind == Name ? "name" : "string";
    link->key_hex = field_string(dest, PT_STRING_BYTE);
    r->remaining -= 2 * dest->len;
    return link->key_hex != NULL;
  }
  return destination(r, dest, link);
}

static int action_target(LinkReader *r, Node *a, PdfLink *link) {
  Document *d = r->d;
  Node *type = get(d, a, "Type"), *kind = get(d, a, "S");
  if (type && !named(type, "Action")) {
    return 0;
  }
  if (named(kind, "GoTo")) {
    link->action = "GoTo";
    return destination(r, get(d, a, "D"), link);
  }
  if (named(kind, "GoToR")) {
    link->action = "GoToR";
    return remote_target(r, a, link, 0);
  }
  if (named(kind, "GoToE")) {
    link->action = "GoToE";
    return remote_target(r, a, link, 1);
  }
  if (named(kind, "Named")) {
    link->action = "Named";
    Node *name = get(d, a, "N");
    int last = r->page->count - 1;
    if (named(name, "FirstPage")) {
      link->command = "FirstPage";
      link->page = 0;
    } else if (named(name, "LastPage")) {
      link->command = "LastPage";
      link->page = last;
    } else if (named(name, "NextPage")) {
      link->command = "NextPage";
      link->page = r->current < last ? r->current + 1 : last;
    } else if (named(name, "PrevPage")) {
      link->command = "PrevPage";
      link->page = r->current > 0 ? r->current - 1 : 0;
    } else {
      return 0;
    }
    return 1;
  }
  if (!named(kind, "URI")) {
    return 0;
  }
  link->action = "URI";
  Node *flag = get(d, a, "IsMap"), *base = get(d, get(d, r->catalog, "URI"), "Base");
  if (flag && flag->kind != Boolean) {
    return 0;
  }
  link->is_map = flag && flag->number;
  link->uri = link_uri(get(d, a, "URI"), &r->remaining);
  return link->uri && (!base || (link->base = link_uri(base, &r->remaining)));
}

/* Flatten Next in execution order without performing any actions. Track only
 * the current path: a sibling may legally invoke the same dictionary again. */
static int link_sequence(LinkReader *r, Node *action, Node *dest, int parent,
                         unsigned depth) {
  size_t *length = r->length;
  PdfLink **items = r->items;
  if (depth >= 32 || r->total >= 1024) {
    return 0;
  }
  if (action) {
    if (action->kind != Dict) {
      return 0;
    }
    for (unsigned i = 0; i < depth; i++) {
      if (r->path[i] == action) {
        return 0;
      }
    }
    r->path[depth] = action;
  }
  if ((*length) == r->capacity) {
    size_t count = r->capacity ? 2 * r->capacity : (r->annotation < 0 ? 1 : 8);
    PdfLink *links = realloc((*items), count * sizeof *links);
    if (!links) {
      return 0;
    }
    (*items) = links;
    r->capacity = count;
  }
  PdfLink link = {.annotation = r->annotation,
                  .page = -1,
                  .parent = parent,
                  .new_window = -1,
                  .highlight = r->highlight,
                  .trigger = r->trigger,
                  .action = "Dest"};
  if (!(action ? action_target(r, action, &link) : destination(r, dest, &link))) {
    clear_link(&link);
    return 0;
  }
  if (link.page >= 0 && !link.filename && !link.target) {
    r->current = link.page;
  }
  int index = (int)(*length);
  (*items)[(*length)++] = link;
  r->total++;
  Node *raw = raw_field(r->d, action, "Next");
  if (!raw || raw->kind == Null) {
    return 1;
  }
  Node *next = resolve(r->d, raw);
  if (!next) {
    return 0;
  }
  if (next->kind != Array) {
    return link_sequence(r, next, NULL, index, depth + 1);
  }
  for (Node *item = next->first; item; item = item->next) {
    Node *child = resolve(r->d, item);
    if (!child || !link_sequence(r, child, NULL, index, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

/* Event triggers are independent chains. Never execute them or let a
 * destination on one trigger change the starting page of another. */
static void read_trigger(LinkReader *r, Node *raw, const char *trigger, int requested) {
  if (!raw || raw->kind == Null) {
    return;
  }
  Node *action = resolve(r->d, raw);
  if (action && action->kind == Null) {
    return;
  }
  r->current = requested;
  r->trigger = trigger;
  if (!action || !link_sequence(r, action, NULL, -1, 0)) {
    *r->complete = 0;
  }
}

enum EventSource { PageEvents, ScreenEvents, WidgetEvents };

static void read_event_actions(LinkReader *r, Node *note, int index, int requested,
                               enum EventSource source) {
  Node *primary = source == PageEvents ? NULL : raw_field(r->d, note, "A");
  Node *raw = raw_field(r->d, note, "AA");
  if (!primary && !raw) {
    return;
  }
  r->annotation = index;
  read_trigger(r, primary, "A", requested);
  if (!raw || raw->kind == Null) {
    return;
  }
  Node *events = resolve(r->d, raw);
  if (events && events->kind == Null) {
    return;
  }
  if (!events || events->kind != Dict) {
    *r->complete = 0;
    return;
  }
  static const char *const page[] = {"O", "C", NULL};
  static const char *const screen[] = {"E",  "X",  "D",  "U", "PO",
                                       "PC", "PV", "PI", NULL};
  static const char *const widget[] = {"E",  "X",  "D",  "U",  "Fo", "Bl",
                                       "PO", "PC", "PV", "PI", NULL};
  const char *const *keys = source == PageEvents     ? page
                            : source == ScreenEvents ? screen
                                                     : widget;
  for (size_t i = 0; keys[i]; i++) {
    read_trigger(r, raw_field(r->d, events, keys[i]), keys[i], requested);
  }
}

static void read_link(LinkReader *r, Node *note, int index, int requested) {
  Document *d = r->d;
  Node *dest = raw_field(d, note, "Dest"), *action = raw_field(d, note, "A");
  if (!dest && !action) {
    return;
  }
  r->current = requested;
  r->annotation = index;
  Node *h = get(d, note, "H");
  r->highlight = !h || named(h, "I") ? "I"
                 : named(h, "N")     ? "N"
                 : named(h, "O")     ? "O"
                 : named(h, "P")     ? "P"
                                     : NULL;
  if (!r->highlight || (dest && action) ||
      !link_sequence(r, resolve(d, action), resolve(d, dest), -1, 0)) {
    *r->complete = 0;
  }
}
#endif
