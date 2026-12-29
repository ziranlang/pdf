#ifndef ZIRAN_PDF_VIEWER_H
#define ZIRAN_PDF_VIEWER_H
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "reader.h"
#include <math.h>

typedef struct {
  unsigned char *data;
  size_t len, cap;
} PdfBuffer;

#ifdef __EMSCRIPTEN__
#define PDF_IMAGE_MIME "image/x-ziran-rgba"
#else
#define PDF_IMAGE_MIME "image/png"
#endif

typedef struct {
  ZxRuntime *runtime;
  PdfBuffer image;
  int base, id;
} Viewer;

static int load_page(void *state, int id, const unsigned char **bytes, size_t *length,
                     const char **mime, int *edge) {
  Viewer *viewer = state;
  if (!viewer->image.data || viewer->id != id) {
    return 0;
  }
  *bytes = viewer->image.data;
  *length = viewer->image.len;
  *mime = PDF_IMAGE_MIME;
  *edge = 0;
  return 1;
}

static void viewer_clear(void *state) {
  Viewer *viewer = state;
  if (viewer->image.data) {
    zx_image_provider_close(viewer->runtime, viewer);
    free(viewer->image.data);
  }
}

#ifdef __EMSCRIPTEN__
/* The web runtime reads a live provider synchronously as straight RGBA. */
static int page_image(cairo_surface_t *surface, PdfBuffer *image) {
  unsigned width = cairo_image_surface_get_width(surface),
           height = cairo_image_surface_get_height(surface);
  image->len = 8 + (size_t)width * height * 4;
  image->data = malloc(image->len);
  if (!image->data) {
    return 0;
  }
  for (int i = 0; i < 4; i++) {
    image->data[i] = width >> (8 * i);
    image->data[4 + i] = height >> (8 * i);
  }
  cairo_surface_flush(surface);
  unsigned char *out = image->data + 8;
  for (unsigned y = 0; y < height; y++) {
    const uint32_t *row =
        (const uint32_t *)(cairo_image_surface_get_data(surface) +
                           y * cairo_image_surface_get_stride(surface));
    for (unsigned x = 0; x < width; x++) {
      uint32_t pixel = row[x];
      *out++ = pixel >> 16;
      *out++ = pixel >> 8;
      *out++ = pixel;
      *out++ = 255;
    }
  }
  return 1;
}
#else
static cairo_status_t append(void *state, const unsigned char *bytes, unsigned length) {
  PdfBuffer *b = state;
  if (length > 100663296 - b->len) {
    return CAIRO_STATUS_WRITE_ERROR;
  }
  if (b->len + length > b->cap) {
    size_t cap = (b->len + length) * 3 / 2 + 128;
    unsigned char *data = realloc(b->data, cap);
    if (!data) {
      return CAIRO_STATUS_NO_MEMORY;
    }
    b->data = data;
    b->cap = cap;
  }
  memcpy(b->data + b->len, bytes, length);
  b->len += length;
  return CAIRO_STATUS_SUCCESS;
}

static int page_image(cairo_surface_t *surface, PdfBuffer *image) {
  return cairo_surface_write_to_png_stream(surface, append, image) ==
         CAIRO_STATUS_SUCCESS;
}
#endif

static int integer(ZxRuntime *r, ZxValue object, const char *key) {
  if (object.type != ZX_OBJECT) {
    return -1;
  }
  ZxValue n = zx_get(r, object, zx_utf8(r, key));
  return n.type == ZX_NUMBER && n.number >= 0 && n.number <= INT_MAX &&
                 floor(n.number) == n.number
             ? (int)n.number
             : -1;
}

static ZxValue collection_values_row(ZxRuntime *r, const PdfCollectionCell *cells,
                                     size_t count, ZxValue *keys) {
  ZxValue row = zx_array(r, NULL, 0);
  for (size_t j = 0; j < count; j++) {
    const PdfCollectionCell *cell = cells + j;
    ZxValue values[] = {cell->numeric ? zx_number(cell->number)
                        : cell->text  ? zx_utf8(r, cell->text)
                                      : zx_null(),
                        cell->prefix ? zx_utf8(r, cell->prefix) : zx_null()};
    zx_set(r, row, zx_number(j), zx_object(r, keys, values, 2));
  }
  return row;
}

static ZxValue collection_optional_text(ZxRuntime *r, const char *s) {
  return s && *s ? zx_utf8(r, s) : zx_null();
}

static ZxValue collection_values(ZxRuntime *r, const PdfCollection *c) {
  if (!c->view) {
    return zx_null();
  }
  ZxValue fields = zx_array(r, NULL, 0), rows = zx_array(r, NULL, 0);
  ZxValue names[] = {zx_utf8(r, "key"),      zx_utf8(r, "label"),
                     zx_utf8(r, "subtype"),  zx_utf8(r, "visible"),
                     zx_utf8(r, "editable"), zx_utf8(r, "sortRank"),
                     zx_utf8(r, "ascending")};
  for (size_t i = 0; i < c->columns; i++) {
    const PdfCollectionField *f = c->fields + i;
    ZxValue values[] = {zx_utf8(r, f->key),      zx_utf8(r, f->label),
                        zx_utf8(r, f->subtype),  zx_boolean(f->visible),
                        zx_boolean(f->editable), zx_number(f->sort_rank),
                        zx_boolean(f->ascending)};
    zx_set(r, fields, zx_number(i),
           zx_object(r, names, values, sizeof names / sizeof *names));
  }
  ZxValue keys[] = {zx_utf8(r, "value"), zx_utf8(r, "prefix")};
  ZxValue parents = zx_array(r, NULL, 0), folders = zx_array(r, NULL, 0);
  for (size_t i = 0; i < c->rows; i++) {
    const PdfCollectionCell *cells = c->columns ? c->cells + i * c->columns : NULL;
    zx_set(r, rows, zx_number(i), collection_values_row(r, cells, c->columns, keys));
    zx_set(r, parents, zx_number(i),
           zx_number(c->row_folders ? c->row_folders[i] : -1));
  }
  ZxValue folder_keys[] = {zx_utf8(r, "id"),      zx_utf8(r, "parent"),
                           zx_utf8(r, "name"),    zx_utf8(r, "description"),
                           zx_utf8(r, "created"), zx_utf8(r, "modified"),
                           zx_utf8(r, "cells")};
  for (size_t i = 0; i < c->folder_count; i++) {
    const PdfCollectionFolder *f = c->folders + i;
    ZxValue data[] = {zx_number(f->id),
                      zx_number(f->parent),
                      zx_utf8(r, f->name),
                      f->description ? zx_utf8(r, f->description) : zx_null(),
                      collection_optional_text(r, f->created),
                      collection_optional_text(r, f->modified),
                      collection_values_row(r, f->cells, c->columns, keys)};
    zx_set(r, folders, zx_number(i),
           zx_object(r, folder_keys, data, sizeof data / sizeof *data));
  }
  ZxValue color_keys[] = {zx_utf8(r, "background"), zx_utf8(r, "cardBackground"),
                          zx_utf8(r, "cardBorder"), zx_utf8(r, "primaryText"),
                          zx_utf8(r, "secondaryText")};
  ZxValue colors[5];
  for (int i = 0; i < 5; i++) {
    colors[i] = collection_optional_text(r, c->colors[i]);
  }
  ZxValue top[] = {zx_utf8(r, "view"),           zx_utf8(r, "initialFile"),
                   zx_utf8(r, "fields"),         zx_utf8(r, "rows"),
                   zx_utf8(r, "complete"),       zx_utf8(r, "folders"),
                   zx_utf8(r, "rowFolders"),     zx_utf8(r, "colors"),
                   zx_utf8(r, "splitDirection"), zx_utf8(r, "splitPosition")};
  ZxValue values[] = {zx_utf8(r, c->view),
                      zx_number(c->initial_file),
                      fields,
                      rows,
                      zx_boolean(c->complete),
                      folders,
                      parents,
                      zx_object(r, color_keys, colors, 5),
                      collection_optional_text(r, c->direction),
                      c->position < 0 ? zx_null() : zx_number(c->position)};
  return zx_object(r, top, values, sizeof top / sizeof *top);
}

static ZxValue file_values(ZxRuntime *r, const PdfPage *page) {
  ZxValue files = zx_array(r, NULL, 0);
  if (!page->file_count) {
    return files;
  }
  ZxValue keys[] = {zx_utf8(r, "source"),
                    zx_utf8(r, "key"),
                    zx_utf8(r, "filename"),
                    zx_utf8(r, "unicodeName"),
                    zx_utf8(r, "description"),
                    zx_utf8(r, "relationship"),
                    zx_utf8(r, "fileSystem"),
                    zx_utf8(r, "mime"),
                    zx_utf8(r, "created"),
                    zx_utf8(r, "modified"),
                    zx_utf8(r, "checksum"),
                    zx_utf8(r, "annotation"),
                    zx_utf8(r, "objectNumber"),
                    zx_utf8(r, "generation"),
                    zx_utf8(r, "streamNumber"),
                    zx_utf8(r, "streamGeneration"),
                    zx_utf8(r, "size"),
                    zx_utf8(r, "encodedLength"),
                    zx_utf8(r, "decodedLength"),
                    zx_utf8(r, "volatile"),
                    zx_utf8(r, "xobjectNumber"),
                    zx_utf8(r, "xobjectGeneration"),
                    zx_utf8(r, "structureNumber"),
                    zx_utf8(r, "structureGeneration")};
  for (size_t i = 0; i < page->file_count; ++i) {
    const PdfFile *file = &page->files[i];
    ZxValue values[] = {zx_utf8(r, file->source ? file->source : ""),
                        zx_utf8(r, file->key ? file->key : ""),
                        zx_utf8(r, file->filename ? file->filename : ""),
                        zx_utf8(r, file->unicode_name ? file->unicode_name : ""),
                        zx_utf8(r, file->description ? file->description : ""),
                        zx_utf8(r, file->relationship ? file->relationship : ""),
                        zx_utf8(r, file->file_system ? file->file_system : ""),
                        zx_utf8(r, file->mime ? file->mime : ""),
                        zx_utf8(r, file->created ? file->created : ""),
                        zx_utf8(r, file->modified ? file->modified : ""),
                        zx_utf8(r, file->checksum ? file->checksum : ""),
                        zx_number(file->annotation),
                        zx_number(file->object_number),
                        zx_number(file->generation),
                        zx_number(file->stream_number),
                        zx_number(file->stream_generation),
                        zx_number(file->size),
                        zx_number(file->encoded_length),
                        zx_number(file->decoded_length),
                        zx_boolean(file->volatile_file),
                        zx_number(file->xobject_number),
                        zx_number(file->xobject_generation),
                        zx_number(file->structure_number),
                        zx_number(file->structure_generation)};
    zx_set(r, files, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return files;
}

static ZxValue target_steps(ZxRuntime *r, const PdfTarget *step) {
  ZxValue steps = zx_array(r, NULL, 0);
  for (int i = 0; step; i++, step = step->next) {
    ZxValue keys[] = {zx_utf8(r, "relation"),   zx_utf8(r, "nameHex"),
                      zx_utf8(r, "page"),       zx_utf8(r, "pageKeyHex"),
                      zx_utf8(r, "annotation"), zx_utf8(r, "annotationName")};
    ZxValue values[] = {zx_utf8(r, step->relation),
                        step->name_hex ? zx_utf8(r, step->name_hex) : zx_null(),
                        zx_number(step->page),
                        step->page_key_hex ? zx_utf8(r, step->page_key_hex) : zx_null(),
                        zx_number(step->annotation),
                        step->annotation_name ? zx_utf8(r, step->annotation_name)
                                              : zx_null()};
    zx_set(r, steps, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return steps;
}

static ZxValue link_values(ZxRuntime *r, const PdfLink *items, size_t count) {
  ZxValue links = zx_array(r, NULL, 0);
  if (!count) {
    return links;
  }
  ZxValue keys[] = {
      zx_utf8(r, "annotation"), zx_utf8(r, "page"),
      zx_utf8(r, "fit"),        zx_utf8(r, "args"),
      zx_utf8(r, "uri"),        zx_utf8(r, "base"),
      zx_utf8(r, "isMap"),      zx_utf8(r, "action"),
      zx_utf8(r, "parent"),     zx_utf8(r, "command"),
      zx_utf8(r, "filename"),   zx_utf8(r, "keyType"),
      zx_utf8(r, "keyHex"),     zx_utf8(r, "newWindow"),
      zx_utf8(r, "targetPath"), zx_utf8(r, items->trigger ? "trigger" : "highlight")};
  for (size_t i = 0; i < count; i++) {
    const PdfLink *link = items + i;
    ZxValue args[4];
    for (int j = 0; j < link->count; j++) {
      args[j] = (link->retain & (1u << j)) ? zx_null() : zx_number(link->args[j]);
    }
    ZxValue values[] = {
        zx_number(link->annotation),
        zx_number(link->page),
        zx_utf8(r, link->fit ? link->fit : ""),
        zx_array(r, args, link->count),
        zx_utf8(r, link->uri ? link->uri : ""),
        zx_utf8(r, link->base ? link->base : ""),
        zx_boolean(link->is_map),
        zx_utf8(r, link->action),
        zx_number(link->parent),
        zx_utf8(r, link->command ? link->command : ""),
        zx_utf8(r, link->filename ? link->filename : ""),
        zx_utf8(r, link->key_type ? link->key_type : ""),
        zx_utf8(r, link->key_hex ? link->key_hex : ""),
        link->new_window < 0 ? zx_null() : zx_boolean(link->new_window),
        target_steps(r, link->target),
        link->trigger || link->highlight
            ? zx_utf8(r, link->trigger ? link->trigger : link->highlight)
            : zx_null()};
    zx_set(
        r, links, zx_number(i),
        zx_object(r, keys, values,
                  sizeof keys / sizeof *keys - (!link->trigger && !link->highlight)));
  }
  return links;
}

static ZxValue outline_values(ZxRuntime *r, const PdfPage *page) {
  ZxValue list = zx_array(r, NULL, 0);
  for (size_t i = 0; i < page->outline_count; i++) {
    const PdfOutline *item = page->outlines + i;
    ZxValue keys[] = {zx_utf8(r, "title"),
                      zx_utf8(r, "parent"),
                      zx_utf8(r, "visible"),
                      zx_utf8(r, "expanded"),
                      zx_utf8(r, "color"),
                      zx_utf8(r, "italic"),
                      zx_utf8(r, "bold"),
                      zx_utf8(r, "structureNumber"),
                      zx_utf8(r, "structureGeneration"),
                      zx_utf8(r, "actions")};
    ZxValue values[] = {zx_utf8(r, item->title),
                        zx_number(item->parent),
                        zx_boolean(item->visible),
                        zx_boolean(item->expanded),
                        zx_utf8(r, item->color),
                        zx_boolean(item->flags & 1),
                        zx_boolean((item->flags & 2) != 0),
                        zx_number(item->structure_number),
                        zx_number(item->structure_generation),
                        link_values(r, item->actions, item->action_count)};
    zx_set(r, list, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return list;
}

static ZxValue string_values(ZxRuntime *r, const PdfStrings *list) {
  ZxValue values = zx_array(r, NULL, 0);
  for (size_t i = 0; i < list->count; i++) {
    zx_set(r, values, zx_number(i), zx_utf8(r, list->items[i]));
  }
  return values;
}

static ZxValue box_values(ZxRuntime *r, const double *box);

static ZxValue widget_icons_zx(ZxRuntime *r, const PdfWidgetAppearance *a) {
  ZxValue icons = zx_array(r, NULL, 0);
  for (int i = 0; i < a->icon_count; i++) {
    const PdfWidgetIcon *icon = &a->icons[i];
    ZxValue keys[] = {zx_utf8(r, "state"),      zx_utf8(r, "objectNumber"),
                      zx_utf8(r, "generation"), zx_utf8(r, "decodedLength"),
                      zx_utf8(r, "bounds"),     zx_utf8(r, "fittedRect")};
    ZxValue values[] = {zx_utf8(r, icon->state),
                        zx_number(icon->object_number),
                        zx_number(icon->generation),
                        zx_number(icon->decoded_length),
                        box_values(r, icon->bounds),
                        icon->fitted ? box_values(r, icon->rect) : zx_null()};
    zx_set(r, icons, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return icons;
}

static ZxValue widget_appearance_zx(ZxRuntime *r, const PdfWidgetAppearance *a) {
  if (!a) {
    return zx_null();
  }
  ZxValue keys[] = {zx_utf8(r, "rotation"),        zx_utf8(r, "borderColor"),
                    zx_utf8(r, "backgroundColor"), zx_utf8(r, "caption"),
                    zx_utf8(r, "rolloverCaption"), zx_utf8(r, "downCaption"),
                    zx_utf8(r, "textPosition"),    zx_utf8(r, "icons"),
                    zx_utf8(r, "scaleWhen"),       zx_utf8(r, "scaleType"),
                    zx_utf8(r, "iconAlignment"),   zx_utf8(r, "fitBounds"),
                    zx_utf8(r, "captionSize")};
  ZxValue values[] = {
      zx_number(a->rotation),
      zx_utf8(r, a->border_color),
      zx_utf8(r, a->background_color),
      zx_utf8(r, a->caption ? a->caption : ""),
      zx_utf8(r, a->rollover_caption ? a->rollover_caption : ""),
      zx_utf8(r, a->down_caption ? a->down_caption : ""),
      zx_number(a->text_position),
      widget_icons_zx(r, a),
      zx_utf8(r, a->scale_when),
      zx_utf8(r, a->scale_type),
      zx_array(r, (ZxValue[]){zx_number(a->alignment[0]), zx_number(a->alignment[1])},
               2),
      zx_boolean(a->fit_bounds),
      a->caption_measured ? zx_array(r,
                                     (ZxValue[]){zx_number(a->caption_width),
                                                 zx_number(a->caption_height)},
                                     2)
                          : zx_null()};
  return zx_object(r, keys, values, sizeof keys / sizeof *keys);
}

static ZxValue widget_values_zx(ZxRuntime *r, const PdfPage *page) {
  ZxValue widgets = zx_array(r, NULL, 0);
  if (!page->widget_count) {
    return widgets;
  }
  ZxValue keys[] = {zx_utf8(r, "annotation"),
                    zx_utf8(r, "kind"),
                    zx_utf8(r, "name"),
                    zx_utf8(r, "alternate"),
                    zx_utf8(r, "mapping"),
                    zx_utf8(r, "flags"),
                    zx_utf8(r, "values"),
                    zx_utf8(r, "defaults"),
                    zx_utf8(r, "appearanceState"),
                    zx_utf8(r, "defaultAppearance"),
                    zx_utf8(r, "maxLength"),
                    zx_utf8(r, "alignment"),
                    zx_utf8(r, "exports"),
                    zx_utf8(r, "labels"),
                    zx_utf8(r, "indices"),
                    zx_utf8(r, "topIndex"),
                    zx_utf8(r, "highlight"),
                    zx_utf8(r, "appearance")};
  for (size_t i = 0; i < page->widget_count; i++) {
    const PdfWidget *w = &page->widgets[i];
    ZxValue indices = zx_array(r, NULL, 0);
    for (size_t j = 0; j < w->index_count; j++) {
      zx_set(r, indices, zx_number(j), zx_number(w->indices[j]));
    }
    ZxValue values[] = {zx_number(w->annotation),
                        zx_utf8(r, w->kind),
                        zx_utf8(r, w->name ? w->name : ""),
                        zx_utf8(r, w->alternate ? w->alternate : ""),
                        zx_utf8(r, w->mapping ? w->mapping : ""),
                        zx_number(w->flags),
                        string_values(r, &w->values),
                        string_values(r, &w->defaults),
                        zx_utf8(r, w->appearance_state ? w->appearance_state : ""),
                        zx_utf8(r, w->default_appearance ? w->default_appearance : ""),
                        zx_number(w->max_length),
                        zx_number(w->alignment),
                        string_values(r, &w->exports),
                        string_values(r, &w->labels),
                        indices,
                        zx_number(w->top_index),
                        zx_utf8(r, w->highlight),
                        widget_appearance_zx(r, w->appearance)};
    zx_set(r, widgets, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return widgets;
}

static ZxValue box_values(ZxRuntime *r, const double *box) {
  ZxValue values[] = {zx_number(box[0]), zx_number(box[1]), zx_number(box[2]),
                      zx_number(box[3])};
  return zx_array(r, values, 4);
}

static ZxValue transition_values(ZxRuntime *r, const PdfTransition *t) {
  if (!t->style) {
    return zx_null();
  }
  ZxValue keys[] = {zx_utf8(r, "style"),     zx_utf8(r, "duration"),
                    zx_utf8(r, "vertical"),  zx_utf8(r, "outward"),
                    zx_utf8(r, "direction"), zx_utf8(r, "scale"),
                    zx_utf8(r, "opaque")};
  ZxValue values[] = {zx_utf8(r, t->style),
                      zx_number(t->duration),
                      zx_boolean(t->vertical),
                      zx_boolean(t->outward),
                      t->direction < 0 ? zx_null() : zx_number(t->direction),
                      zx_number(t->scale),
                      zx_boolean(t->opaque)};
  return zx_object(r, keys, values, sizeof keys / sizeof *keys);
}

static ZxValue measure_values(ZxRuntime *r, const PdfViewport *v) {
  if (!v->ratio) {
    return zx_null();
  }
  ZxValue keys[] = {zx_utf8(r, "ratio"),  zx_utf8(r, "origin"),   zx_utf8(r, "width"),
                    zx_utf8(r, "height"), zx_utf8(r, "yToX"),     zx_utf8(r, "x"),
                    zx_utf8(r, "y"),      zx_utf8(r, "distance"), zx_utf8(r, "area"),
                    zx_utf8(r, "angle"),  zx_utf8(r, "slope")};
  ZxValue origin[] = {zx_number(v->origin[0]), zx_number(v->origin[1])};
  ZxValue values[11] = {zx_utf8(r, v->ratio), zx_array(r, origin, 2),
                        zx_number(v->width), zx_number(v->height),
                        v->y_to_x ? zx_number(v->y_to_x) : zx_null()};
  ZxValue fields[] = {zx_utf8(r, "unit"),     zx_utf8(r, "factor"),
                      zx_utf8(r, "fraction"), zx_utf8(r, "denominator"),
                      zx_utf8(r, "fixed"),    zx_utf8(r, "thousands"),
                      zx_utf8(r, "decimal"),  zx_utf8(r, "prefix"),
                      zx_utf8(r, "suffix"),   zx_utf8(r, "unitFirst")};
  for (int i = 0; i < 6; i++) {
    if (i == 1 && !v->counts[i]) {
      values[6] = values[5];
      continue;
    }
    ZxValue list = values[5 + i] = zx_array(r, NULL, 0);
    for (size_t j = 0; j < v->counts[i]; j++) {
      const PdfNumberFormat *f = v->formats[i] + j;
      ZxValue item[] = {zx_utf8(r, f->unit),
                        zx_number(f->factor),
                        zx_utf8(r, f->fraction),
                        zx_number(f->denominator),
                        zx_boolean(f->fixed),
                        zx_utf8(r, f->thousands ? f->thousands : ","),
                        zx_utf8(r, f->decimal ? f->decimal : "."),
                        zx_utf8(r, f->prefix ? f->prefix : " "),
                        zx_utf8(r, f->suffix ? f->suffix : " "),
                        zx_boolean(f->unit_first)};
      zx_set(r, list, zx_number(j),
             zx_object(r, fields, item, sizeof fields / sizeof *fields));
    }
  }
  return zx_object(r, keys, values, sizeof keys / sizeof *keys);
}

static ZxValue coordinate_values(ZxRuntime *r, const PdfCoordinates *c);

static ZxValue system_values(ZxRuntime *r, const PdfCoordinateSystem *s) {
  if (!s->type) {
    return zx_null();
  }
  ZxValue keys[] = {zx_utf8(r, "type"), zx_utf8(r, "epsg"), zx_utf8(r, "wkt")};
  ZxValue values[] = {zx_utf8(r, s->type), s->epsg ? zx_number(s->epsg) : zx_null(),
                      s->wkt ? zx_utf8(r, s->wkt) : zx_null()};
  return zx_object(r, keys, values, 3);
}

static ZxValue geospatial_values(ZxRuntime *r, const PdfGeospatial *g) {
  if (!g) {
    return zx_null();
  }
  ZxValue keys[] = {zx_utf8(r, "source"),     zx_utf8(r, "display"),
                    zx_utf8(r, "units"),      zx_utf8(r, "bounds"),
                    zx_utf8(r, "pagePoints"), zx_utf8(r, "groundPoints"),
                    zx_utf8(r, "matrix")};
  ZxValue units = zx_array(r, NULL, 0);
  for (int i = 0; i < 3 && g->units[i]; i++) {
    zx_set(r, units, zx_number(i), zx_utf8(r, g->units[i]));
  }
  ZxValue values[] = {system_values(r, &g->source),
                      system_values(r, &g->display),
                      units,
                      coordinate_values(r, &g->bounds),
                      coordinate_values(r, &g->page_points),
                      coordinate_values(r, &g->ground_points),
                      coordinate_values(r, &g->matrix)};
  return zx_object(r, keys, values, sizeof keys / sizeof *keys);
}

static ZxValue viewport_values(ZxRuntime *r, const PdfPage *page) {
  ZxValue list = zx_array(r, NULL, 0);
  if (!page->viewport_count) {
    return list;
  }
  ZxValue keys[] = {zx_utf8(r, "name"), zx_utf8(r, "box"), zx_utf8(r, "measure"),
                    zx_utf8(r, "geospatial")};
  for (size_t i = 0; i < page->viewport_count; i++) {
    const PdfViewport *v = page->viewports + i;
    ZxValue values[] = {v->name ? zx_utf8(r, v->name) : zx_null(),
                        box_values(r, v->box), measure_values(r, v),
                        geospatial_values(r, v->geo)};
    zx_set(r, list, zx_number(i), zx_object(r, keys, values, 4));
  }
  return list;
}

static ZxValue output_profile_values(ZxRuntime *r, const PdfOutputProfile *p) {
  if (!p->number) {
    return zx_null();
  }
  ZxValue keys[] = {zx_utf8(r, "objectNumber"),  zx_utf8(r, "generation"),
                    zx_utf8(r, "components"),    zx_utf8(r, "colorSpace"),
                    zx_utf8(r, "deviceClass"),   zx_utf8(r, "version"),
                    zx_utf8(r, "alternate"),     zx_utf8(r, "range"),
                    zx_utf8(r, "encodedLength"), zx_utf8(r, "decodedLength"),
                    zx_utf8(r, "declaredLength")};
  ZxValue ranges[8];
  for (int i = 0; i < 2 * p->components; i++) {
    ranges[i] = zx_number(p->range[i]);
  }
  ZxValue values[] = {zx_number(p->number),
                      zx_number(p->generation),
                      zx_number(p->components),
                      zx_utf8(r, p->space),
                      zx_utf8(r, p->device_class),
                      zx_utf8(r, p->version),
                      zx_utf8(r, p->alternate),
                      zx_array(r, ranges, 2 * p->components),
                      zx_number(p->encoded_length),
                      zx_number(p->decoded_length),
                      p->declared_length < 0 ? zx_null()
                                             : zx_number(p->declared_length)};
  return zx_object(r, keys, values, sizeof keys / sizeof *keys);
}

static ZxValue profile_reference_values(ZxRuntime *r, const PdfProfileReference *ref) {
  if (!ref) {
    return zx_null();
  }
  ZxValue keys[] = {zx_utf8(r, "name"),       zx_utf8(r, "colorSpace"),
                    zx_utf8(r, "versionHex"), zx_utf8(r, "checksumHex"),
                    zx_utf8(r, "colorants"),  zx_utf8(r, "urls")};
  ZxValue values[] = {ref->name ? zx_utf8(r, ref->name) : zx_null(),
                      ref->space ? zx_utf8(r, ref->space) : zx_null(),
                      ref->version_hex ? zx_utf8(r, ref->version_hex) : zx_null(),
                      ref->checksum_hex ? zx_utf8(r, ref->checksum_hex) : zx_null(),
                      string_values(r, &ref->colorants),
                      string_values(r, &ref->urls)};
  return zx_object(r, keys, values, sizeof keys / sizeof *keys);
}

static ZxValue output_intent_values(ZxRuntime *r, const PdfPage *page) {
  ZxValue result = zx_array(r, NULL, 0);
  if (!page->output_intent_count) {
    return result;
  }
  ZxValue keys[] = {
      zx_utf8(r, "subtype"),         zx_utf8(r, "identifier"), zx_utf8(r, "condition"),
      zx_utf8(r, "registry"),        zx_utf8(r, "info"),       zx_utf8(r, "profile"),
      zx_utf8(r, "profileReference")};
  for (size_t i = 0; i < page->output_intent_count; i++) {
    const PdfOutputIntent *o = page->output_intents + i;
    ZxValue values[] = {zx_utf8(r, o->subtype),
                        zx_utf8(r, o->identifier),
                        o->condition ? zx_utf8(r, o->condition) : zx_null(),
                        o->registry ? zx_utf8(r, o->registry) : zx_null(),
                        o->info ? zx_utf8(r, o->info) : zx_null(),
                        output_profile_values(r, &o->profile),
                        profile_reference_values(r, o->reference)};
    zx_set(r, result, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return result;
}

static ZxValue requirement_values(ZxRuntime *r, const PdfPage *page) {
  ZxValue out = zx_array(r, NULL, 0);
  if (!page->requirement_count) {
    return out;
  }
  ZxValue keys[] = {zx_utf8(r, "kind"),         zx_utf8(r, "penalty"),
                    zx_utf8(r, "version"),      zx_utf8(r, "extensions"),
                    zx_utf8(r, "handlers"),     zx_utf8(r, "filter"),
                    zx_utf8(r, "targetNumber"), zx_utf8(r, "targetGeneration")};
  ZxValue hk[] = {keys[0], zx_utf8(r, "script")};
  ZxValue ek[] = {zx_utf8(r, "prefix"), zx_utf8(r, "base"), zx_utf8(r, "level")};
  for (size_t i = 0; i < page->requirement_count; i++) {
    const PdfRequirement *req = page->requirements + i;
    ZxValue handlers = zx_array(r, NULL, 0), extensions = zx_array(r, NULL, 0);
    for (size_t j = 0; j < req->handler_count; j++) {
      const PdfRequirementHandler *h = req->handlers + j;
      ZxValue hv[] = {zx_utf8(r, h->kind),
                      h->script ? zx_utf8(r, h->script) : zx_null()};
      zx_set(r, handlers, zx_number(j), zx_object(r, hk, hv, 2));
    }
    for (size_t j = 0; j < req->extension_count; j++) {
      const PdfRequirementExtension *e = req->extensions + j;
      ZxValue ev[] = {zx_utf8(r, e->prefix), zx_utf8(r, e->base), zx_number(e->level)};
      zx_set(r, extensions, zx_number(j), zx_object(r, ek, ev, 3));
    }
    ZxValue values[] = {zx_utf8(r, req->kind),
                        req->penalty < 0 ? zx_null() : zx_number(req->penalty),
                        req->version ? zx_utf8(r, req->version) : zx_null(),
                        extensions,
                        handlers,
                        req->filter ? zx_utf8(r, req->filter) : zx_null(),
                        zx_number(req->target_number),
                        zx_number(req->target_generation)};
    zx_set(r, out, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return out;
}

static ZxValue metadata_values(ZxRuntime *r, const PdfMetadata *m) {
  ZxValue keys[] = {
      zx_utf8(r, "title"),         zx_utf8(r, "author"),       zx_utf8(r, "subject"),
      zx_utf8(r, "keywords"),      zx_utf8(r, "creator"),      zx_utf8(r, "producer"),
      zx_utf8(r, "pdfxVersion"),   zx_utf8(r, "language"),     zx_utf8(r, "created"),
      zx_utf8(r, "modified"),      zx_utf8(r, "pageModified"), zx_utf8(r, "trapped"),
      zx_utf8(r, "appleKeywords"), zx_utf8(r, "complete")};
  const char *text[] = {m->title,
                        m->author,
                        m->subject,
                        m->keywords,
                        m->creator,
                        m->producer,
                        m->pdfx_version,
                        m->language,
                        *m->created ? m->created : NULL,
                        *m->modified ? m->modified : NULL,
                        *m->page_modified ? m->page_modified : NULL,
                        m->trapped};
  ZxValue values[sizeof keys / sizeof *keys];
  size_t n = sizeof text / sizeof *text;
  for (size_t i = 0; i < n; i++) {
    values[i] = text[i] ? zx_utf8(r, text[i]) : zx_null();
  }
  values[n] = string_values(r, &m->apple_keywords);
  values[n + 1] = zx_boolean(m->complete);
  return zx_object(r, keys, values, sizeof keys / sizeof *keys);
}

static ZxValue guide_values(ZxRuntime *r, const PdfPresentation *p) {
  ZxValue result = zx_array(r, NULL, 0);
  if (!p->guide_count) {
    return result;
  }
  ZxValue keys[] = {zx_utf8(r, "box"), zx_utf8(r, "rect"), zx_utf8(r, "color"),
                    zx_utf8(r, "width"), zx_utf8(r, "dashes")};
  for (size_t i = 0; i < p->guide_count; i++) {
    const PdfBoxGuide *g = p->guides + i;
    ZxValue values[] = {zx_utf8(r, g->box), box_values(r, g->rect),
                        zx_utf8(r, g->color), zx_number(g->width),
                        coordinate_values(r, &g->dashes)};
    zx_set(r, result, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return result;
}

static ZxValue presentation_values(ZxRuntime *r, const PdfPresentation *p) {
  ZxValue keys[] = {zx_utf8(r, "layout"),        zx_utf8(r, "mode"),
                    zx_utf8(r, "windowMode"),    zx_utf8(r, "rightToLeft"),
                    zx_utf8(r, "side"),          zx_utf8(r, "facingPage"),
                    zx_utf8(r, "hideToolbar"),   zx_utf8(r, "hideMenubar"),
                    zx_utf8(r, "hideWindowUI"),  zx_utf8(r, "fitWindow"),
                    zx_utf8(r, "centerWindow"),  zx_utf8(r, "displayDocTitle"),
                    zx_utf8(r, "windowTitle"),   zx_utf8(r, "viewArea"),
                    zx_utf8(r, "viewClip"),      zx_utf8(r, "printArea"),
                    zx_utf8(r, "printClip"),     zx_utf8(r, "boxGuides"),
                    zx_utf8(r, "printScaling"),  zx_utf8(r, "enforcePrintScaling"),
                    zx_utf8(r, "duplex"),        zx_utf8(r, "pickTrayByPDFSize"),
                    zx_utf8(r, "numCopies"),     zx_utf8(r, "printPageRange"),
                    zx_utf8(r, "printSelected"), zx_utf8(r, "advanceAfter"),
                    zx_utf8(r, "transition"),    zx_utf8(r, "complete")};
  ZxValue values[] = {zx_utf8(r, p->layout),
                      zx_utf8(r, p->mode),
                      zx_utf8(r, p->window_mode),
                      zx_boolean(p->right_to_left),
                      zx_utf8(r, p->side),
                      zx_number(p->facing_page),
                      zx_boolean(p->hide_toolbar),
                      zx_boolean(p->hide_menubar),
                      zx_boolean(p->hide_window_ui),
                      zx_boolean(p->fit_window),
                      zx_boolean(p->center_window),
                      zx_boolean(p->display_doc_title),
                      p->window_title ? zx_utf8(r, p->window_title) : zx_null(),
                      box_values(r, p->view_area),
                      box_values(r, p->view_clip),
                      box_values(r, p->print_area),
                      box_values(r, p->print_clip),
                      guide_values(r, p),
                      zx_utf8(r, p->print_scaling),
                      zx_boolean(p->enforce_scaling),
                      p->duplex ? zx_utf8(r, p->duplex) : zx_null(),
                      zx_boolean(p->pick_tray),
                      p->copies ? zx_number(p->copies) : zx_null(),
                      coordinate_values(r, &p->print_ranges),
                      p->print_selected < 0 ? zx_null() : zx_boolean(p->print_selected),
                      p->advance_after < 0 ? zx_null() : zx_number(p->advance_after),
                      transition_values(r, &p->transition),
                      zx_boolean(p->complete)};
  return zx_object(r, keys, values, sizeof keys / sizeof *keys);
}

static ZxValue article_values(ZxRuntime *r, const PdfPage *page) {
  ZxValue articles = zx_array(r, NULL, 0);
  if (!page->article_count) {
    return articles;
  }
  ZxValue keys[] = {zx_utf8(r, "objectNumber"),   zx_utf8(r, "generation"),
                    zx_utf8(r, "title"),          zx_utf8(r, "author"),
                    zx_utf8(r, "metadataNumber"), zx_utf8(r, "metadataGeneration"),
                    zx_utf8(r, "beads")};
  ZxValue region_keys[] = {zx_utf8(r, "objectNumber"), zx_utf8(r, "generation"),
                           zx_utf8(r, "page"), zx_utf8(r, "pageOrder"),
                           zx_utf8(r, "rect")};
  for (size_t i = 0; i < page->article_count; i++) {
    const PdfArticle *a = page->articles + i;
    ZxValue beads = zx_array(r, NULL, 0);
    for (size_t j = 0; j < a->bead_count; j++) {
      const PdfBead *b = a->beads + j;
      ZxValue region[] = {zx_number(b->object_number), zx_number(b->generation),
                          zx_number(b->page), zx_number(b->page_order),
                          box_values(r, b->rect)};
      zx_set(
          r, beads, zx_number(j),
          zx_object(r, region_keys, region, sizeof region_keys / sizeof *region_keys));
    }
    ZxValue values[] = {zx_number(a->object_number),
                        zx_number(a->generation),
                        zx_utf8(r, a->title ? a->title : ""),
                        zx_utf8(r, a->author ? a->author : ""),
                        zx_number(a->metadata_number),
                        zx_number(a->metadata_generation),
                        beads};
    zx_set(r, articles, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return articles;
}

static ZxValue coordinate_values(ZxRuntime *r, const PdfCoordinates *c) {
  ZxValue result = zx_array(r, NULL, 0);
  for (size_t i = 0; i < c->count; ++i) {
    zx_set(r, result, zx_number(i), zx_number(c->values[i]));
  }
  return result;
}

static ZxValue border_values(ZxRuntime *r, const PdfBorderDetails *b) {
  if (!b) {
    return zx_null();
  }
  ZxValue keys[] = {zx_utf8(r, "style"),          zx_utf8(r, "horizontalRadius"),
                    zx_utf8(r, "verticalRadius"), zx_utf8(r, "dashes"),
                    zx_utf8(r, "effect"),         zx_utf8(r, "intensity")};
  ZxValue values[] = {zx_utf8(r, b->style),          zx_number(b->horizontal_radius),
                      zx_number(b->vertical_radius), coordinate_values(r, &b->dashes),
                      zx_utf8(r, b->effect),         zx_number(b->intensity)};
  return zx_object(r, keys, values, sizeof keys / sizeof *keys);
}

static ZxValue annotation_values(ZxRuntime *r, const PdfPage *page) {
  ZxValue notes = zx_array(r, NULL, 0);
  ZxValue keys[] = {zx_utf8(r, "subtype"),         zx_utf8(r, "rect"),
                    zx_utf8(r, "flags"),           zx_utf8(r, "name"),
                    zx_utf8(r, "contents"),        zx_utf8(r, "modified"),
                    zx_utf8(r, "color"),           zx_utf8(r, "borderWidth"),
                    zx_utf8(r, "author"),          zx_utf8(r, "subject"),
                    zx_utf8(r, "created"),         zx_utf8(r, "opacity"),
                    zx_utf8(r, "language"),        zx_utf8(r, "blendMode"),
                    zx_utf8(r, "richContents"),    zx_utf8(r, "intent"),
                    zx_utf8(r, "replyType"),       zx_utf8(r, "icon"),
                    zx_utf8(r, "state"),           zx_utf8(r, "stateModel"),
                    zx_utf8(r, "structureParent"), zx_utf8(r, "fillOpacity"),
                    zx_utf8(r, "popup"),           zx_utf8(r, "popupParent"),
                    zx_utf8(r, "inReplyTo"),       zx_utf8(r, "open"),
                    zx_utf8(r, "quadPoints"),      zx_utf8(r, "line"),
                    zx_utf8(r, "vertices"),        zx_utf8(r, "callout"),
                    zx_utf8(r, "insets"),          zx_utf8(r, "inkList"),
                    zx_utf8(r, "interiorColor"),   zx_utf8(r, "startEnding"),
                    zx_utf8(r, "endEnding"),       zx_utf8(r, "leaderLength"),
                    zx_utf8(r, "leaderExtension"), zx_utf8(r, "leaderOffset"),
                    zx_utf8(r, "showCaption"),     zx_utf8(r, "captionPosition"),
                    zx_utf8(r, "captionOffset"),   zx_utf8(r, "borderDetails")};
  for (size_t i = 0; i < page->annotation_count; ++i) {
    const PdfAnnotation *a = &page->annotations[i];
    ZxValue ink = zx_array(r, NULL, 0);
    for (size_t j = 0; j < a->stroke_count; ++j) {
      zx_set(r, ink, zx_number(j), coordinate_values(r, &a->ink[j]));
    }
    ZxValue rect[] = {zx_number(a->rect[0]), zx_number(a->rect[1]),
                      zx_number(a->rect[2]), zx_number(a->rect[3])};
    ZxValue values[] = {zx_utf8(r, a->subtype ? a->subtype : ""),
                        zx_array(r, rect, 4),
                        zx_number(a->flags),
                        zx_utf8(r, a->name ? a->name : ""),
                        zx_utf8(r, a->contents ? a->contents : ""),
                        zx_utf8(r, a->modified ? a->modified : ""),
                        zx_utf8(r, a->color),
                        zx_number(a->border),
                        zx_utf8(r, a->author ? a->author : ""),
                        zx_utf8(r, a->subject ? a->subject : ""),
                        zx_utf8(r, a->created ? a->created : ""),
                        zx_number(a->opacity),
                        zx_utf8(r, a->language ? a->language : ""),
                        zx_utf8(r, a->blend_mode ? a->blend_mode : ""),
                        zx_utf8(r, a->rich_contents ? a->rich_contents : ""),
                        zx_utf8(r, a->intent ? a->intent : ""),
                        zx_utf8(r, a->reply_type ? a->reply_type : ""),
                        zx_utf8(r, a->icon ? a->icon : ""),
                        zx_utf8(r, a->state ? a->state : ""),
                        zx_utf8(r, a->state_model ? a->state_model : ""),
                        zx_number(a->structure_parent),
                        zx_number(a->fill_opacity),
                        zx_number(a->popup),
                        zx_number(a->popup_parent),
                        zx_number(a->in_reply_to),
                        zx_boolean(a->open),
                        coordinate_values(r, &a->quad_points),
                        coordinate_values(r, &a->line),
                        coordinate_values(r, &a->vertices),
                        coordinate_values(r, &a->callout),
                        coordinate_values(r, &a->insets),
                        ink,
                        zx_utf8(r, a->interior_color),
                        zx_utf8(r, a->start_ending ? a->start_ending : ""),
                        zx_utf8(r, a->end_ending ? a->end_ending : ""),
                        zx_number(a->leader_length),
                        zx_number(a->leader_extension),
                        zx_number(a->leader_offset),
                        zx_boolean(a->show_caption),
                        zx_utf8(r, a->caption_position ? a->caption_position : ""),
                        zx_array(r,
                                 (ZxValue[]){zx_number(a->caption_offset[0]),
                                             zx_number(a->caption_offset[1])},
                                 a->caption_position ? 2 : 0),
                        border_values(r, a->border_details)};
    zx_set(r, notes, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  return notes;
}

static ZxValue read_fields(ZxRuntime *r, ZxValue request) {
  int index = integer(r, zx_get(r, request, zx_utf8(r, "source")), "__ziranResource");
  ZxValue model = zx_get(r, request, zx_utf8(r, "model"));
  char name[128];
#ifdef __EMSCRIPTEN__
  if (index >= 0) {
    index = zx_web_service_resource(index);
  }
#endif
  if (index < 0 || (unsigned)index >= r->program.resource_count ||
      model.type != ZX_STRING || !model.heap->length ||
      model.heap->length >= sizeof name) {
    return zx_utf8(r, "{}");
  }
  for (size_t i = 0; i < model.heap->length; ++i) {
    if (!model.heap->text[i] || model.heap->text[i] > 127) {
      return zx_utf8(r, "{}");
    }
    name[i] = (char)model.heap->text[i];
  }
  name[model.heap->length] = 0;
  const ZxResource *source = &r->program.resources[index];
  PdfFields fields = {0};
  if (!pdf_read_object(source->bytes, source->length, integer(r, request, "number"),
                       integer(r, request, "generation"), name, &fields)) {
    return zx_utf8(r, "{}");
  }
  ZxValue items = zx_array(r, NULL, 0);
  ZxValue keys[] = {zx_utf8(r, "key"),       zx_utf8(r, "declaration"),
                    zx_utf8(r, "type"),      zx_utf8(r, "status"),
                    zx_utf8(r, "value"),     zx_utf8(r, "objectNumber"),
                    zx_utf8(r, "generation")};
  for (size_t i = 0; i < fields.count; ++i) {
    const PdfField *f = &fields.fields[i];
    ZxValue values[] = {zx_utf8(r, f->key),
                        zx_utf8(r, f->declaration),
                        zx_utf8(r, f->type),
                        zx_utf8(r, f->status),
                        zx_utf8(r, f->value ? f->value : ""),
                        zx_number(f->object_number),
                        zx_number(f->generation)};
    zx_set(r, items, zx_number(i),
           zx_object(r, keys, values, sizeof keys / sizeof *keys));
  }
  pdf_fields_clear(&fields);
  ZxValue key = zx_utf8(r, "fields");
  ZiranJsonHostResult result = ziran_json_host_write(r, zx_object(r, &key, &items, 1));
  return result.error ? zx_utf8(r, "{}") : result.value;
}

static ZxValue read_page(ZxRuntime *r, Viewer *viewer, ZxValue request) {
  int index = integer(r, zx_get(r, request, zx_utf8(r, "source")), "__ziranResource");
#ifdef __EMSCRIPTEN__
  if (index >= 0) {
    index = zx_web_service_resource(index);
  }
#endif
  if (index < 0 || (unsigned)index >= r->program.resource_count) {
    return zx_utf8(r, "{}");
  }
  const ZxResource *source = &r->program.resources[index];
  PdfPage page = {0};
  ZxValue options = zx_get(r, request, zx_utf8(r, "view"));
  char *attributes[4] = {0};
  int valid = options.type == ZX_VOID || options.type == ZX_OBJECT;
  if (options.type == ZX_OBJECT) {
    const char *keys[] = {"language", "name", "title", "organization"};
    for (int i = 0; i < 4 && valid; ++i) {
      ZxValue value = zx_get(r, options, zx_utf8(r, keys[i]));
      if (value.type != ZX_VOID) {
        valid =
            value.type == ZX_STRING && (attributes[i] = zx_to_utf8(r, value)) != NULL;
      }
    }
  }
  PdfView view = {attributes[0], attributes[1], attributes[2], attributes[3]};
  int ok = valid &&
           pdf_read_page_view(source->bytes, source->length,
                              integer(r, request, "page"), integer(r, request, "edge"),
                              options.type == ZX_OBJECT ? &view : NULL, &page);
  for (int i = 0; i < 4; ++i) {
    free(attributes[i]);
  }
  if (!ok) {
    return zx_utf8(r, "{}");
  }
  PdfBuffer image = {0};
  if (!page_image(page.surface, &image)) {
    free(image.data);
    pdf_page_clear(&page);
    return zx_utf8(r, "{}");
  }
  if (!viewer->image.data) {
    viewer->base = zx_image_provider(r, load_page, NULL, viewer);
    viewer->id = viewer->base;
  } else {
    free(viewer->image.data);
  }
  viewer->image = image;
  viewer->id = viewer->base + (viewer->id - viewer->base) % (ZX_IMAGE_SPAN - 1) + 1;
  ZxValue image_keys[] = {zx_utf8(r, "__ziranImage"), zx_utf8(r, "mime")};
  ZxValue image_values[] = {zx_number(viewer->id), zx_utf8(r, PDF_IMAGE_MIME)};
  ZxValue keys[] = {zx_utf8(r, "count"),
                    zx_utf8(r, "width"),
                    zx_utf8(r, "height"),
                    zx_utf8(r, "text"),
                    zx_utf8(r, "image"),
                    zx_utf8(r, "annotations"),
                    zx_utf8(r, "annotationsComplete"),
                    zx_utf8(r, "files"),
                    zx_utf8(r, "filesComplete"),
                    zx_utf8(r, "collection"),
                    zx_utf8(r, "label"),
                    zx_utf8(r, "labelComplete"),
                    zx_utf8(r, "links"),
                    zx_utf8(r, "linksComplete"),
                    zx_utf8(r, "userUnit"),
                    zx_utf8(r, "rotation"),
                    zx_utf8(r, "mediaBox"),
                    zx_utf8(r, "cropBox"),
                    zx_utf8(r, "bleedBox"),
                    zx_utf8(r, "trimBox"),
                    zx_utf8(r, "artBox"),
                    zx_utf8(r, "widgets"),
                    zx_utf8(r, "widgetsComplete"),
                    zx_utf8(r, "widgetActions"),
                    zx_utf8(r, "widgetActionsComplete"),
                    zx_utf8(r, "pageActions"),
                    zx_utf8(r, "pageActionsComplete"),
                    zx_utf8(r, "outlines"),
                    zx_utf8(r, "outlinesComplete"),
                    zx_utf8(r, "articles"),
                    zx_utf8(r, "articlesComplete"),
                    zx_utf8(r, "viewports"),
                    zx_utf8(r, "viewportsComplete"),
                    zx_utf8(r, "outputIntents"),
                    zx_utf8(r, "outputIntentsComplete"),
                    zx_utf8(r, "pageOutputIntents"),
                    zx_utf8(r, "requirements"),
                    zx_utf8(r, "requirementsComplete"),
                    zx_utf8(r, "metadata"),
                    zx_utf8(r, "presentation"),
                    zx_utf8(r, "openActions"),
                    zx_utf8(r, "openActionsComplete")};
  ZxValue values[] = {zx_number(page.count),
                      zx_number(page.width),
                      zx_number(page.height),
                      zx_utf8(r, page.text),
                      zx_object(r, image_keys, image_values, 2),
                      annotation_values(r, &page),
                      zx_boolean(page.annotations_complete),
                      file_values(r, &page),
                      zx_boolean(page.files_complete),
                      collection_values(r, &page.collection),
                      zx_utf8(r, page.label ? page.label : ""),
                      zx_boolean(page.label != NULL),
                      link_values(r, page.links, page.link_count),
                      zx_boolean(page.links_complete),
                      zx_number(page.user_unit),
                      zx_number(page.rotation),
                      box_values(r, page.media_box),
                      box_values(r, page.crop_box),
                      box_values(r, page.bleed_box),
                      box_values(r, page.trim_box),
                      box_values(r, page.art_box),
                      widget_values_zx(r, &page),
                      zx_boolean(page.widgets_complete),
                      link_values(r, page.widget_actions, page.widget_action_count),
                      zx_boolean(page.widget_actions_complete),
                      link_values(r, page.page_actions, page.page_action_count),
                      zx_boolean(page.page_actions_complete),
                      outline_values(r, &page),
                      zx_boolean(page.outlines_complete),
                      article_values(r, &page),
                      zx_boolean(page.articles_complete),
                      viewport_values(r, &page),
                      zx_boolean(page.viewports_complete),
                      output_intent_values(r, &page),
                      zx_boolean(page.output_intents_complete),
                      zx_boolean(page.page_output_intents),
                      requirement_values(r, &page),
                      zx_boolean(page.requirements_complete),
                      metadata_values(r, &page.metadata),
                      presentation_values(r, &page.presentation),
                      link_values(r, page.open_actions, page.open_action_count),
                      zx_boolean(page.open_actions_complete)};
  pdf_page_clear(&page);
  ZxValue key = zx_utf8(r, "page"),
          value = zx_object(r, keys, values, sizeof keys / sizeof *keys);
  ZiranJsonHostResult result = ziran_json_host_write(r, zx_object(r, &key, &value, 1));
  return result.error ? zx_utf8(r, "{}") : result.value;
}

static ZxValue viewer_call(ZxRuntime *r, Viewer *state, ZxValue request, ZxValue op) {
  if (op.type == ZX_STRING && op.heap->length == 4 && op.heap->text[0] == 'r' &&
      op.heap->text[1] == 'e' && op.heap->text[2] == 'a' && op.heap->text[3] == 'd') {
    return read_page(r, state, request);
  }
  if (op.type == ZX_STRING && op.heap->length == 4 && op.heap->text[0] == 'i' &&
      op.heap->text[1] == 'n' && op.heap->text[2] == 'f' && op.heap->text[3] == 'o') {
    return read_fields(r, request);
  }
  return zx_void();
}
#endif
