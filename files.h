#ifndef ZIRAN_PDF_FILES_H
#define ZIRAN_PDF_FILES_H
#include "annotations.h"
#include "objects.h"

/* Bound the whole read, including repeated names and cyclic name trees. */
typedef struct {
  Document *d;
  PdfPage *page;
  size_t capacity, remaining, input_remaining;
  unsigned nodes, attempts;
  Node *path[32];
  unsigned char *visited;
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
      add_file(list, resolve(d, item->next), "nameTree", -1, key);
    }
  } else {
    list->page->files_complete = 0;
  }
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
  Node *tree = raw_field(d, directory, "EmbeddedFiles");
  if (tree && tree->kind != Null) {
    named_files(list, resolve(d, tree), 0);
  }
  associated_files(list, catalog, "document", -1);
  associated_files(list, owner, "page", -1);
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
    }
  }
}
#endif
