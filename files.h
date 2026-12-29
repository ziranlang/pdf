#ifndef ZIRAN_PDF_FILES_H
#define ZIRAN_PDF_FILES_H
#include "annotations.h"
#include "objects.h"
#include "number_tree.h"

/* Bound the whole read, including repeated names and cyclic name trees. */
typedef struct {
  Document *d;
  PdfPage *page;
  size_t capacity, remaining, input_remaining;
  unsigned nodes, attempts;
  Node *path[32], *root, *page_node;
  unsigned char *visited;
  Node *initial, *folder_root;
  unsigned char *column_index;
  size_t collection_bytes;
} FileList;

static void pdf_files_clear(PdfPage *page) {
  for (size_t i = 0; i < page->file_count; ++i) {
    PdfFile *file = page->files + i;
    free(file->key);
    free(file->filename);
    free(file->unicode_name);
    free(file->description);
    free(file->relationship);
    free(file->file_system);
    free(file->mime);
    free(file->created);
    free(file->modified);
    free(file->checksum);
  }
  free(page->files);
  PdfCollection *c = &page->collection;
  for (size_t i = 0; i < c->columns; i++) {
    free(c->fields[i].key);
    free(c->fields[i].label);
  }
  for (size_t i = 0; i < c->columns * c->rows; i++) {
    free(c->cells[i].text);
    free(c->cells[i].prefix);
  }
  for (size_t i = 0; i < c->folder_count; i++) {
    PdfCollectionFolder *f = c->folders + i;
    free(f->name);
    free(f->description);
    for (size_t j = 0; f->cells && j < c->columns; j++) {
      free(f->cells[j].text);
      free(f->cells[j].prefix);
    }
    free(f->cells);
  }
  free(c->folders);
  free(c->row_folders);
  free(c->fields);
  free(c->cells);
}

static char *file_text(FileList *list, Node *value) {
  if (!value || value->kind == Null) {
    return NULL;
  }
  if (value->len > list->input_remaining) {
    list->page->files_complete = 0;
    return NULL;
  }
  list->input_remaining -= value->len;
  return note_string(value, &list->remaining, &list->page->files_complete);
}

/* Inspect only the stream dictionary. Neither external paths nor the embedded
 * contents are opened or executed while rendering a page. */
static void embedded_info(FileList *list, PdfFile *file, Node *ef) {
  Document *d = list->d;
  Node *f = raw_field(d, ef, "F"), *uf = raw_field(d, ef, "UF");
  Node *stream = resolve(d, uf ? uf : f);
  if (!stream || stream->kind != Stream || (uf && f && resolve(d, f) != stream)) {
    list->page->files_complete = 0;
    return;
  }
  Node *type = get(d, stream, "Type");
  if (type && !named(type, "EmbeddedFile")) {
    list->page->files_complete = 0;
    return;
  }
  file->stream_number = stream->id;
  file->stream_generation = stream->gen;
  file->encoded_length = (int)(stream->bytes.end - stream->bytes.p);
  file->decoded_length = whole(get(d, stream, "DL"), -1);
  file->mime = file_text(list, get(d, stream, "Subtype"));
  Node *params = get(d, stream, "Params");
  if (params && params->kind != Null && params->kind != Dict) {
    list->page->files_complete = 0;
  }
  file->size = whole(get(d, params, "Size"), -1);
  file->created = file_text(list, get(d, params, "CreationDate"));
  file->modified = file_text(list, get(d, params, "ModDate"));
  Node *checksum = get(d, params, "CheckSum");
  if (checksum && checksum->kind != Null) {
    if (checksum->kind == String && checksum->len == 16 && list->remaining >= 32) {
      file->checksum = field_string(checksum, PT_STRING_BYTE);
      list->remaining -= 32;
    }
    if (!file->checksum) {
      list->page->files_complete = 0;
    }
  }
}

static void add_file(FileList *list, Node *spec, const char *source, int annotation,
                     Node *key) {
  Document *d = list->d;
  PdfPage *page = list->page;
  if (++list->attempts > 1024 || !spec ||
      (spec->kind != Dict && spec->kind != String)) {
    page->files_complete = 0;
    return;
  }
  if (page->file_count == list->capacity) {
    size_t count = list->capacity ? list->capacity * 2 : 8;
    PdfFile *files = realloc(page->files, count * sizeof *files);
    if (!files) {
      page->files_complete = 0;
      return;
    }
    list->capacity = count;
    page->files = files;
  }
  PdfFile *file = &page->files[page->file_count++];
  *file = (PdfFile){.source = source,
                    .annotation = annotation,
                    .object_number = spec->id,
                    .generation = spec->gen,
                    .size = -1,
                    .encoded_length = -1,
                    .decoded_length = -1};
  file->key = file_text(list, key);
  if (spec->kind == String) {
    file->filename = file_text(list, spec);
    return;
  }
  Node *type = get(d, spec, "Type");
  if ((type && !named(type, "Filespec")) || (!type && raw_field(d, spec, "EF"))) {
    page->files_complete = 0;
  }
  file->filename = file_text(list, get(d, spec, "F"));
  file->unicode_name = file_text(list, get(d, spec, "UF"));
  file->description = file_text(list, get(d, spec, "Desc"));
  file->relationship = file_text(list, get(d, spec, "AFRelationship"));
  file->file_system = file_text(list, get(d, spec, "FS"));
  Node *flag = get(d, spec, "V");
  file->volatile_file = flag && flag->kind == Boolean && flag->number;
  Node *ef = raw_field(d, spec, "EF");
  if (ef && ef->kind != Null) {
    embedded_info(list, file, resolve(d, ef));
  }
}

static void associated_files(FileList *list, Node *owner, const char *source,
                             int annotation) {
  Node *ref = raw_field(list->d, owner, "AF");
  if (!ref || ref->kind == Null) {
    return;
  }
  Node *array = resolve(list->d, ref);
  if (!array || array->kind != Array || !array->count) {
    list->page->files_complete = 0;
    return;
  }
  for (Node *item = array->first; item; item = item->next) {
    if (list->attempts >= 1024) {
      list->page->files_complete = 0;
      break;
    }
    add_file(list, resolve(list->d, item), source, annotation, NULL);
  }
}

static Node *optional_field(Document *, Node *, const char *, int *);
static int metadata_date(Node *, char[26]);

static int collection_dict(Document *d, Node *v, const char *type) {
  int ok = 1;
  Node *t = optional_field(d, v, "Type", &ok);
  return ok && v && v->kind == Dict && (!t || named(t, type));
}

static char *collection_text(FileList *list, Node *v) {
  PdfCollection *c = &list->page->collection;
  if (!v || v->kind != String || v->len > list->collection_bytes) {
    c->complete = 0;
    return NULL;
  }
  list->collection_bytes -= v->len;
  return note_string(v, &list->collection_bytes, &c->complete);
}

/* Keep file order independent of display order. Resolve each sort key to
 * its column after the stable ordering by the schema's O entries. */
static int collection_sort(Document *d, PdfCollection *c, Node *sort) {
  if (!collection_dict(d, sort, "CollectionSort")) {
    return 0;
  }
  Node *keys = get(d, sort, "S"), *flags = optional_field(d, sort, "A", &c->complete);
  if (!keys || (keys->kind != Array && keys->kind != Name)) {
    return 0;
  }
  int array = keys->kind == Array, count = array ? keys->count : 1;
  if (count < 1 || (size_t)count > c->columns ||
      (array && flags && (flags->kind != Array || flags->count != count))) {
    return 0;
  }
  int indices[64], ascending[64];
  for (int i = 0; i < count; i++) {
    Node *key = array ? at(d, keys, i) : keys;
    Node *flag = array ? at(d, flags, i) : flags;
    if (!key || key->kind != Name || (flags && (!flag || flag->kind != Boolean))) {
      return 0;
    }
    size_t j = 0;
    while (j < c->columns && strcmp(key->str, c->fields[j].key)) {
      j++;
    }
    if (j == c->columns) {
      return 0;
    }
    for (int k = 0; k < i; k++) {
      if (indices[k] == (int)j) {
        return 0;
      }
    }
    indices[i] = (int)j;
    ascending[i] = !flag || flag->number;
  }
  for (int i = 0; i < count; i++) {
    c->fields[indices[i]].sort_rank = i;
    c->fields[indices[i]].ascending = ascending[i];
  }
  return 1;
}

static void collection_layout(FileList *list, Node *dict) {
  Document *d = list->d;
  PdfCollection *c = &list->page->collection;
  Node *split = optional_field(d, dict, "Split", &c->complete);
  if (split && !collection_dict(d, split, "CollectionSplit")) {
    c->complete = 0;
  } else if (split) {
    Node *dir = optional_field(d, split, "Direction", &c->complete);
    if (named(dir, "H")) {
      c->direction = "H";
    } else if (named(dir, "V")) {
      c->direction = "V";
    } else if (named(dir, "N")) {
      c->direction = "N";
    } else if (dir) {
      c->complete = 0;
    }
    if (!named(dir, "N")) {
      Node *pos = optional_field(d, split, "Position", &c->complete);
      if (numeric(pos) && pos->number >= 0 && pos->number <= 100) {
        c->position = pos->number;
      } else if (pos) {
        c->complete = 0;
      }
    }
  }
  Node *colors = optional_field(d, dict, "Colors", &c->complete);
  if (!colors) {
    return;
  }
  if (!collection_dict(d, colors, "CollectionColors")) {
    c->complete = 0;
    return;
  }
  static const char *const keys[] = {"Background", "CardBackground", "CardBorder",
                                     "PrimaryText", "SecondaryText"};
  for (int i = 0; i < 5; i++) {
    Node *rgb = optional_field(d, colors, keys[i], &c->complete);
    if (!rgb) {
      continue;
    }
    double v[3];
    if (rgb->count != 3 || !numbers(d, rgb, v, 3) ||
        !(v[0] >= 0 && v[0] <= 1 && v[1] >= 0 && v[1] <= 1 && v[2] >= 0 && v[2] <= 1)) {
      c->complete = 0;
      continue;
    }
    annotation_color(d, rgb, c->colors[i]);
  }
}

static void collection_start(FileList *list, Node *raw) {
  Document *d = list->d;
  PdfCollection *c = &list->page->collection;
  Node *dict = resolve(d, raw);
  if (dict && dict->kind == Null) {
    return;
  }
  c->view = "D";
  c->position = -1;
  c->initial_file = -1;
  c->complete = 1;
  list->collection_bytes = 2097152;
  if (!collection_dict(d, dict, "Collection")) {
    c->complete = 0;
    return;
  }
  Node *view = optional_field(d, dict, "View", &c->complete);
  if (named(view, "H")) {
    c->view = "H";
  } else if (named(view, "T")) {
    c->view = "T";
  } else if (named(view, "C")) {
    c->view = "C";
    Node *nav = raw_field(d, dict, "Navigator");
    Node *target = resolve(d, nav);
    if (!nav || nav->kind != Reference || !target || target->kind != Dict) {
      c->complete = 0;
    }
  } else if (view && !named(view, "D")) {
    c->complete = 0;
  }
  collection_layout(list, dict);
  list->folder_root = raw_field(d, dict, "Folders");
  list->initial = optional_field(d, dict, "D", &c->complete);
  Node *schema = optional_field(d, dict, "Schema", &c->complete);
  if (schema && (!collection_dict(d, schema, "CollectionSchema") ||
                 schema->count > 65 || !(c->fields = calloc(64, sizeof *c->fields)))) {
    c->complete = 0;
    return;
  }
  static const char *const types[] = {
      "S", "N", "D", "F", "Desc", "Size", "CompressedSize", "ModDate", "CreationDate",
      NULL};
  for (Node *it = schema ? schema->first : NULL; it; it = it->next) {
    if (!strcmp(it->key, "Type")) {
      continue;
    }
    Node *field = resolve(d, it);
    if (!collection_dict(d, field, "CollectionField") || c->columns == 64 ||
        strlen(it->key) > 4096) {
      c->complete = 0;
      continue;
    }
    Node *sub = get(d, field, "Subtype");
    int k = 0;
    while (types[k] && !named(sub, types[k])) {
      k++;
    }
    Node *order = optional_field(d, field, "O", &c->complete);
    Node *visible = optional_field(d, field, "V", &c->complete);
    Node *edit = optional_field(d, field, "E", &c->complete);
    if (!types[k] ||
        (order && (order->kind != Integer || fabs(order->number) > 2147483647)) ||
        (visible && visible->kind != Boolean) || (edit && edit->kind != Boolean)) {
      c->complete = 0;
      continue;
    }
    PdfCollectionField f = {.key = copy_text(it->key),
                            .label = collection_text(list, get(d, field, "N")),
                            .subtype = types[k],
                            .order = whole(order, 2147483647),
                            .visible = !visible || visible->number,
                            .editable = edit && edit->number,
                            .sort_rank = -1,
                            .ascending = 1};
    if (!f.key || !f.label) {
      free(f.key);
      free(f.label);
      c->complete = 0;
      continue;
    }
    size_t pos = c->columns++;
    while (pos && c->fields[pos - 1].order > f.order) {
      c->fields[pos] = c->fields[pos - 1];
      pos--;
    }
    c->fields[pos] = f;
  }
  Node *sort = optional_field(d, dict, "Sort", &c->complete);
  if (sort && !collection_sort(d, c, sort)) {
    c->complete = 0;
  }
}

/* At most 64 schema fields in 128 slots, including collisions. */
static unsigned column_slot(FileList *list, const char *key) {
  unsigned h = 2166136261u;
  /* Unknown item keys can be much longer than any schema key. Bound
   * hashing independently of their length and compare full keys on a hit. */
  for (unsigned i = 0; i < 64 && key[i]; i++) {
    h = (h ^ (unsigned char)key[i]) * 16777619u;
  }
  unsigned slot = h & 127;
  while (list->column_index[slot] &&
         strcmp(list->page->collection.fields[list->column_index[slot] - 1].key, key)) {
    slot = (slot + 1) & 127;
  }
  return slot;
}

static void collection_index(FileList *list) {
  PdfCollection *c = &list->page->collection;
  if (c->columns < 8) {
    return;
  }
  list->column_index = reserve(list->d, 128);
  if (!list->column_index) {
    return;
  }
  for (size_t i = 0; i < c->columns; i++) {
    unsigned slot = column_slot(list, c->fields[i].key);
    if (list->column_index[slot]) {
      list->column_index = NULL;
      return;
    }
    list->column_index[slot] = (unsigned char)(i + 1);
  }
}

static void collection_cells(FileList *list, Node *spec, const PdfFile *file,
                             PdfCollectionCell *cells) {
  PdfCollection *c = &list->page->collection;
  Document *d = list->d;
  Node *item = optional_field(d, spec, "CI", &c->complete);
  if (item && !collection_dict(d, item, "CollectionItem")) {
    c->complete = 0;
    item = NULL;
  }
  /* Map wide item dictionaries to the schema once. Keep the first raw
   * occurrence and resolve only fields the viewer actually requests. */
  Node *values[64];
  int indexed = list->column_index && item && item->count <= 128;
  if (indexed) {
    memset(values, 0, c->columns * sizeof *values);
    for (Node *it = item->first; it; it = it->next) {
      unsigned slot = column_slot(list, it->key);
      int index = list->column_index[slot] - 1;
      if (index >= 0 && !values[index]) {
        values[index] = it;
      }
    }
  }
  for (size_t i = 0; i < c->columns; i++) {
    PdfCollectionField *f = c->fields + i;
    PdfCollectionCell *cell = cells + i;
    *cell = (PdfCollectionCell){0};
    const char *type = f->subtype;
    if (!strcmp(type, "Size") || !strcmp(type, "CompressedSize")) {
      if (!file) {
        continue;
      }
      int size = !strcmp(type, "Size") ? file->size : file->encoded_length;
      if (size >= 0) {
        cell->numeric = 1;
        cell->number = size;
      }
      continue;
    }
    Node *v;
    if (!strcmp(type, "F")) {
      v = get(d, spec, file ? "UF" : "Name");
      if (!v && file) {
        v = get(d, spec, "F");
      }
    } else if (!strcmp(type, "Desc")) {
      v = get(d, spec, "Desc");
    } else if (!strcmp(type, "ModDate") || !strcmp(type, "CreationDate")) {
      Node *source = spec;
      if (file) {
        Node *stream = lookup(d, file->stream_number, file->stream_generation);
        source = get(d, stream, "Params");
      }
      v = get(d, source, type);
    } else {
      if (indexed) {
        v = resolve(d, values[i]);
        if (values[i] && !v) {
          c->complete = 0;
        }
      } else {
        v = optional_field(d, item, f->key, &c->complete);
      }
      if (v && v->kind == Dict) {
        if (!collection_dict(d, v, "CollectionSubitem")) {
          c->complete = 0;
          continue;
        }
        Node *prefix = optional_field(d, v, "P", &c->complete);
        if (prefix) {
          cell->prefix = collection_text(list, prefix);
        }
        v = get(d, v, "D");
        if (!v || v->kind == Null) {
          c->complete = 0;
          continue;
        }
      }
    }
    if (!v || v->kind == Null) {
      continue;
    }
    if (!strcmp(type, "N")) {
      if (numeric(v) && isfinite(v->number)) {
        cell->numeric = 1;
        cell->number = v->number;
      } else {
        c->complete = 0;
      }
    } else if (!strcmp(type, "D") || !strcmp(type, "CreationDate") ||
               !strcmp(type, "ModDate")) {
      char date[26];
      if (!metadata_date(v, date) || !(cell->text = copy_text(date))) {
        c->complete = 0;
      }
    } else {
      cell->text = collection_text(list, v);
    }
  }
}

/* Follow indirect siblings iteratively. Parent links must lead back to the
 * current owner, and the same object or ID cannot enter the tree twice. */
static int collection_folders(FileList *list, Node *ref, Node *owner, int parent,
                              int depth) {
  Document *d = list->d;
  PdfCollection *c = &list->page->collection;
  while (ref && ref->kind != Null) {
    Node *node = resolve(d, ref);
    if (node && node->kind == Null) {
      break;
    }
    if (depth >= 32 || c->folder_count >= 256 || ref->kind != Reference ||
        !collection_dict(d, node, "Folder") ||
        !matches_reference(d, node, "Parent", owner)) {
      return 0;
    }
    int id = whole(get(d, node, "ID"), -1);
    if (id < 0) {
      return 0;
    }
    for (size_t i = 0; i < c->folder_count; i++) {
      if (c->folders[i].id == id || c->folders[i].object_number == node->id) {
        return 0;
      }
    }
    if (!(c->folder_count % 16)) {
      PdfCollectionFolder *folders =
          realloc(c->folders, (c->folder_count + 16) * sizeof *folders);
      if (!folders) {
        return 0;
      }
      c->folders = folders;
    }
    char *name = collection_text(list, get(d, node, "Name"));
    if (!name) {
      return 0;
    }
    int index = (int)c->folder_count++;
    PdfCollectionFolder *folder = c->folders + index;
    *folder = (PdfCollectionFolder){
        .id = id, .parent = parent, .object_number = node->id, .name = name};
    Node *desc = optional_field(d, node, "Desc", &c->complete);
    if (desc) {
      folder->description = collection_text(list, desc);
    }
    if (!metadata_date(optional_field(d, node, "CreationDate", &c->complete),
                       folder->created)) {
      c->complete = 0;
    }
    if (!metadata_date(optional_field(d, node, "ModDate", &c->complete),
                       folder->modified)) {
      c->complete = 0;
    }
    if (c->columns) {
      folder->cells = calloc(c->columns, sizeof *folder->cells);
      if (!folder->cells) {
        c->folder_count--;
        free(folder->name);
        free(folder->description);
        return 0;
      }
    }
    collection_cells(list, node, NULL, folder->cells);
    Node *child = raw_field(d, node, "Child");
    if (child && !collection_folders(list, child, node, index, depth + 1)) {
      c->complete = 0;
    }
    ref = raw_field(d, node, "Next");
    if (!owner && ref && ref->kind != Null) {
      return 0;
    }
  }
  return 1;
}

/* The folder tag is part of the decoded name-tree key, independent of UF. */
static int collection_parent(const PdfCollection *c, const char *key) {
  if (!key || *key++ != '<' || *key < '0' || *key > '9') {
    return -1;
  }
  int id = 0;
  while (*key >= '0' && *key <= '9') {
    int digit = *key++ - '0';
    if (id > (2147483647 - digit) / 10) {
      return -1;
    }
    id = id * 10 + digit;
  }
  if (*key != '>' || !key[1]) {
    return -1;
  }
  for (size_t i = 0; i < c->folder_count; i++) {
    if (c->folders[i].id == id) {
      return (int)i;
    }
  }
  return -1;
}

static void collection_row(FileList *list, Node *key, Node *spec) {
  PdfCollection *c = &list->page->collection;
  size_t row = list->page->file_count - 1;
  PdfFile *file = list->page->files + row;
  if (list->initial && list->initial->kind == String &&
      !compare_key(list->initial, key) && c->initial_file < 0) {
    c->initial_file = (int)row;
  }
  if (row != c->rows || (row + 1) * c->columns > 16384) {
    c->complete = 0;
    return;
  }
  if (c->columns && !(row % 16)) {
    PdfCollectionCell *cells =
        realloc(c->cells, (row + 16) * c->columns * sizeof *cells);
    if (!cells) {
      c->complete = 0;
      return;
    }
    c->cells = cells;
  }
  if (c->row_folders) {
    c->row_folders[row] = collection_parent(c, file->key);
    if (c->row_folders[row] < 0) {
      c->complete = 0;
    }
  }
  c->rows++;
  collection_cells(list, spec, file, c->columns ? c->cells + row * c->columns : NULL);
}

static void named_files(FileList *list, Node *tree, unsigned depth) {
  Document *d = list->d;
  if (++list->nodes > 4096 || !tree || tree->kind != Dict || depth >= 32) {
    list->page->files_complete = 0;
    return;
  }
  for (unsigned i = 0; i < depth; i++) {
    if (tree == list->path[i]) {
      list->page->files_complete = 0;
      return;
    }
  }
  list->path[depth] = tree;
  Node *kids = get(d, tree, "Kids"), *names = get(d, tree, "Names");
  if (kids && !names && kids->kind == Array) {
    for (Node *child = kids->first; child; child = child->next) {
      if (list->nodes >= 4096 || list->attempts >= 1024) {
        list->page->files_complete = 0;
        return;
      }
      named_files(list, resolve(d, child), depth + 1);
    }
  } else if (!kids && names && names->kind == Array) {
    for (Node *item = names->first; item; item = item->next->next) {
      Node *key = resolve(d, item);
      if (!key || key->kind != String || !item->next || list->attempts >= 1024) {
        list->page->files_complete = 0;
        return;
      }
      Node *spec = resolve(d, item->next);
      size_t before = list->page->file_count;
      add_file(list, spec, "nameTree", -1, key);
      if (list->page->collection.view && before < list->page->file_count) {
        collection_row(list, key, spec);
      }
    }
  } else {
    list->page->files_complete = 0;
  }
}

static void structure_files(FileList *list, Node *node) {
  size_t start = list->page->file_count;
  associated_files(list, node,
                   node == list->root ? "structureRoot" : "structureElement", -1);
  for (size_t i = start; i < list->page->file_count; i++) {
    list->page->files[i].structure_number = node->id;
    list->page->files[i].structure_generation = node->gen;
  }
}

/* Follow only the chain reached by this page's marked content or object.
 * Require reciprocal K/P links before publishing any file or replacement. */
static int structure_chain(FileList *list, Node *element, Node **replacement,
                           int *owner) {
  Document *d = list->d;
  Node *chain[32];
  int depth = 0;
  while (element && element != list->root && depth < 32) {
    if (element->kind != Dict || element->id <= 0 || element->id >= d->size) {
      return 0;
    }
    Node *type = get(d, element, "Type"), *role = get(d, element, "S");
    if ((type && !named(type, "StructElem")) || !role || role->kind != Name) {
      return 0;
    }
    Node *parent = get(d, element, "P"), *kids = get(d, parent, "K");
    if (!kids) {
      return 0;
    }
    if (kids->kind == Array) {
      Node *k = kids->first;
      for (; k; k = k->next) {
        if (++d->work > 5000000) {
          d->error = 1;
          return 0;
        }
        if (k->kind == Reference && k->id == element->id && k->gen == element->gen) {
          break;
        }
      }
      if (!k) {
        return 0;
      }
    } else if (kids != element) {
      return 0;
    }
    chain[depth++] = element;
    element = parent;
  }
  if (!depth || !element || element != list->root) {
    return 0;
  }
  if (!list->visited) {
    list->visited = reserve(d, (d->size + 7) / 8);
  }
  if (!list->visited) {
    return 0;
  }
  while (depth) {
    Node *node = chain[--depth];
    unsigned char *byte = list->visited + node->id / 8;
    unsigned bit = 1u << (node->id % 8);
    if (!(*byte & bit)) {
      *byte |= bit;
      structure_files(list, node);
    }
    if (replacement && !*replacement) {
      Node *text = get(d, node, "ActualText");
      if (text && text->kind == String) {
        *replacement = text;
        *owner = node->id;
      }
    }
  }
  return 1;
}

static Node *structure_parent(FileList *list, Node *node, const char *field) {
  if (!list->root) {
    return NULL;
  }
  Document *d = list->d;
  int key = whole(get(d, node, field), -1), start = -1;
  if (key < 0) {
    return NULL;
  }
  Node *value =
      number_range(d, get(d, list->root, "ParentTree"), key, -1, 2147483647, &start);
  return start == key ? value : NULL;
}

/* StructParent points to one element for an entire object, unlike the
 * StructParents array used for individual marked-content sequences. */
static void object_files(FileList *list, Node *object) {
  Document *d = list->d;
  if (!list->root || !raw_field(d, object, "StructParent")) {
    return;
  }
  Node *element = structure_parent(list, object, "StructParent");
  Node *kids = get(d, element, "K");
  int array = kids && kids->kind == Array;
  for (Node *it = array ? kids->first : kids; it; it = array ? it->next : NULL) {
    if (++d->work > 5000000) {
      d->error = 1;
      return;
    }
    Node *kid = resolve(d, it);
    if (!named(get(d, kid, "Type"), "OBJR") || get(d, kid, "Obj") != object) {
      continue;
    }
    Node *pg = raw_field(d, kid, "Pg");
    if ((pg ? resolve(d, pg) : get(d, element, "Pg")) != list->page_node) {
      continue;
    }
    if (structure_chain(list, element, NULL, NULL)) {
      return;
    }
  }
  list->page->files_complete = 0;
}

/* A page may paint the same form or image thousands of times. Discover
 * associations once per invoked stream, including forms used as appearances. */
static void graphics_files(FileList *list, Node *stream) {
  Document *d = list->d;
  if (!stream || stream->kind != Stream || stream->id <= 0 || stream->id >= d->size) {
    return;
  }
  if (!list->visited) {
    list->visited = reserve(d, (d->size + 7) / 8);
    if (!list->visited) {
      return;
    }
  }
  unsigned char *byte = list->visited + stream->id / 8;
  unsigned bit = 1u << (stream->id % 8);
  if (*byte & bit) {
    return;
  }
  *byte |= bit;
  size_t start = list->page->file_count;
  associated_files(list, stream, "xobject", -1);
  for (size_t i = start; i < list->page->file_count; ++i) {
    list->page->files[i].xobject_number = stream->id;
    list->page->files[i].xobject_generation = stream->gen;
  }
  object_files(list, stream);
}

static void pdf_files(FileList *list, Document *d, Node *catalog, Node *owner,
                      Node *notes, PdfPage *page) {
  *list = (FileList){
      .d = d, .page = page, .remaining = 1048576, .input_remaining = 2100224};
  page->files_complete = 1;
  Node *names = raw_field(d, catalog, "Names");
  Node *directory = resolve(d, names);
  if (names && names->kind != Null && (!directory || directory->kind != Dict)) {
    page->files_complete = 0;
  }
  Node *collection = raw_field(d, catalog, "Collection");
  if (collection) {
    collection_start(list, collection);
    collection_index(list);
    if (list->folder_root) {
      PdfCollection *c = &page->collection;
      if (!collection_folders(list, list->folder_root, NULL, -1, 0)) {
        c->complete = 0;
      }
      if (c->folder_count &&
          !(c->row_folders = malloc(1024 * sizeof *c->row_folders))) {
        c->complete = 0;
      }
    }
  }
  Node *tree = raw_field(d, directory, "EmbeddedFiles");
  if (tree && tree->kind != Null) {
    named_files(list, resolve(d, tree), 0);
  }
  if (page->collection.view &&
      (!page->files_complete || (list->initial && page->collection.initial_file < 0))) {
    page->collection.complete = 0;
  }
  associated_files(list, catalog, "document", -1);
  associated_files(list, owner, "page", -1);
  list->page_node = owner;
  Node *root = raw_field(d, catalog, "StructTreeRoot");
  if (root && root->kind != Null) {
    root = resolve(d, root);
    if (root && root->kind == Dict && named(get(d, root, "Type"), "StructTreeRoot")) {
      list->root = root;
      structure_files(list, root);
    } else {
      page->files_complete = 0;
    }
  }
  if (notes && notes->kind != Null && (notes->kind != Array || notes->count > 1024)) {
    page->files_complete = 0;
    return;
  }
  if (notes && notes->kind == Array) {
    size_t index = 0;
    for (Node *it = notes->first; it; it = it->next) {
      Node *note = resolve(d, it);
      if (!note || note->kind != Dict || index >= page->annotation_count) {
        page->files_complete = 0;
        continue;
      }
      if (named(get(d, note, "Subtype"), "FileAttachment")) {
        add_file(list, get(d, note, "FS"), "attachment", (int)index, NULL);
      }
      associated_files(list, note, "annotation", (int)index++);
      object_files(list, note);
    }
  }
}
#endif
