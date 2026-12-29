#include "reader.h"
#include "annotations.h"
#include "outlines.h"
#include "objects.h"
#include "files.h"
#include "labels.h"
#include "glyphs.inc"

static void clear_article(PdfArticle *article) {
  free(article->title);
  free(article->author);
  free(article->beads);
}

static void clear_viewport(PdfViewport *v) {
  free(v->name);
  free(v->ratio);
  if (v->geo) {
    free(v->geo->source.wkt);
    free(v->geo->display.wkt);
    free(v->geo->bounds.values);
    free(v->geo->page_points.values);
    free(v->geo->ground_points.values);
    free(v->geo->matrix.values);
    free(v->geo);
  }
  for (int i = 0; i < 6; i++) {
    for (size_t j = 0; j < v->counts[i]; j++) {
      PdfNumberFormat *f = v->formats[i] + j;
      free(f->unit);
      free(f->thousands);
      free(f->decimal);
      free(f->prefix);
      free(f->suffix);
    }
    free(v->formats[i]);
  }
}

static void clear_text_list(PdfStrings *list) {
  for (size_t i = 0; i < list->count; i++) {
    free(list->items[i]);
  }
  free(list->items);
}

static void clear_output_intent(PdfOutputIntent *intent) {
  PdfProfileReference *ref = intent->reference;
  if (ref) {
    free(ref->name);
    free(ref->space);
    free(ref->version_hex);
    free(ref->checksum_hex);
    clear_text_list(&ref->colorants);
    clear_text_list(&ref->urls);
    free(ref);
  }
  free(intent->identifier);
  free(intent->condition);
  free(intent->registry);
  free(intent->info);
}

void pdf_page_clear(PdfPage *page) {
  for (size_t i = 0; i < page->requirement_count; i++) {
    PdfRequirement *req = page->requirements + i;
    free(req->version);
    free(req->filter);
    for (size_t j = 0; j < req->handler_count; j++) {
      free(req->handlers[j].script);
    }
    free(req->handlers);
    for (size_t j = 0; j < req->extension_count; j++) {
      free(req->extensions[j].prefix);
    }
    free(req->extensions);
  }
  free(page->requirements);
  for (size_t i = 0; i < page->output_intent_count; i++) {
    clear_output_intent(page->output_intents + i);
  }
  free(page->output_intents);
  free(page->presentation.print_ranges.values);
  for (size_t i = 0; i < page->presentation.guide_count; i++) {
    free(page->presentation.guides[i].dashes.values);
  }
  free(page->presentation.guides);
  for (size_t i = 0; i < page->viewport_count; i++) {
    clear_viewport(page->viewports + i);
  }
  free(page->viewports);
  PdfMetadata *m = &page->metadata;
  free(m->title);
  free(m->author);
  free(m->subject);
  free(m->keywords);
  free(m->creator);
  free(m->producer);
  free(m->pdfx_version);
  free(m->language);
  clear_text_list(&m->apple_keywords);
  for (size_t i = 0; i < page->open_action_count; i++) {
    clear_link(page->open_actions + i);
  }
  free(page->open_actions);
  for (size_t i = 0; i < page->article_count; i++) {
    clear_article(page->articles + i);
  }
  free(page->articles);
  for (size_t i = 0; i < page->annotation_count; i++) {
    PdfAnnotation *a = &page->annotations[i];
    if (a->border_details) {
      if (a->border_details->dashes.values != a->border_details->short_pattern) {
        free(a->border_details->dashes.values);
      }
      free(a->border_details);
    }
    free(a->quad_points.values);
    free(a->line.values);
    free(a->vertices.values);
    free(a->callout.values);
    free(a->insets.values);
    for (size_t j = 0; j < a->stroke_count; j++) {
      free(a->ink[j].values);
    }
    free(a->ink);
    free(a->subtype);
    free(a->name);
    free(a->contents);
    free(a->modified);
    free(a->author);
    free(a->subject);
    free(a->created);
    free(a->language);
    free(a->blend_mode);
    free(a->rich_contents);
    free(a->intent);
    free(a->reply_type);
    free(a->icon);
    free(a->state);
    free(a->state_model);
  }
  free(page->annotations);
  for (size_t i = 0; i < page->widget_count; i++) {
    clear_widget(&page->widgets[i]);
  }
  free(page->widgets);
  for (size_t i = 0; i < page->widget_action_count; i++) {
    clear_link(page->widget_actions + i);
  }
  free(page->widget_actions);
  for (size_t i = 0; i < page->page_action_count; i++) {
    clear_link(page->page_actions + i);
  }
  free(page->page_actions);
  for (size_t i = 0; i < page->link_count; i++) {
    clear_link(page->links + i);
  }
  free(page->links);
  for (size_t i = 0; i < page->outline_count; i++) {
    PdfOutline *item = page->outlines + i;
    free(item->title);
    for (size_t j = 0; j < item->action_count; j++) {
      clear_link(item->actions + j);
    }
    free(item->actions);
  }
  free(page->outlines);
  pdf_files_clear(page);
  if (page->surface) {
    cairo_surface_destroy(page->surface);
  }
  free(page->text);
  free(page->label);
  *page = (PdfPage){0};
}

typedef struct {
  Node *media, *crop, *resources, *page;
  int rotation;
} PageInfo;

/* Visit only the branch containing the requested page. Inheritable values
 * belong to that path, never to preceding siblings or their descendants. */
static int page_tree(Document *d, Node *node, int index, PageInfo *info) {
  for (int depth = 0; depth <= 48; depth++) {
    if (!node || node->kind != Dict || ++d->work > 2000000) {
      return 0;
    }
    Node *v;
    if ((v = get(d, node, "MediaBox")) && v->kind != Null) {
      info->media = v;
    }
    if ((v = get(d, node, "CropBox")) && v->kind != Null) {
      info->crop = v;
    }
    if ((v = get(d, node, "Resources")) && v->kind != Null) {
      info->resources = v;
    }
    info->rotation = whole(get(d, node, "Rotate"), info->rotation);
    Node *type = get(d, node, "Type");
    if (depth && named(type, "Page")) {
      info->page = node;
      return index == 0;
    }
    Node *kids = get(d, node, "Kids");
    if (!named(type, "Pages") || !kids || kids->kind != Array) {
      return 0;
    }
    Node *parent = node;
    node = NULL;
    for (Node *kid = kids->first; kid; kid = kid->next) {
      Node *child = resolve(d, kid);
      Node *kind = get(d, child, "Type");
      int count = named(kind, "Page")    ? 1
                  : named(kind, "Pages") ? whole(get(d, child, "Count"), 0)
                                         : 0;
      if (kid->kind != Reference || count <= 0 || ++d->work > 2000000) {
        return 0;
      }
      if (index < count) {
        if (get(d, child, "Parent") != parent) {
          return 0;
        }
        node = child;
        break;
      }
      index -= count;
    }
  }
  return 0;
}

static int page_box(Document *d, Node *value, const double *defaults, double *out) {
  if (defaults && (!value || value->kind == Null)) {
    memcpy(out, defaults, 4 * sizeof *out);
    return 1;
  }
  double rect[4];
  if (!value || value->count != 4 || !numbers(d, value, rect, 4)) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    out[i] = fmin(rect[i], rect[i + 2]);
    out[i + 2] = fmax(rect[i], rect[i + 2]);
  }
  return 1;
}

/* Explicit null is absent. A dangling reference is an incomplete field. */
static Node *optional_field(Document *d, Node *owner, const char *key, int *complete) {
  Node *raw = raw_field(d, owner, key);
  Node *value = resolve(d, raw);
  if (raw && !value) {
    *complete = 0;
  }
  return value && value->kind != Null ? value : NULL;
}

static Node *presentation_field(Document *d, Node *owner, const char *key,
                                PdfPresentation *p) {
  return optional_field(d, owner, key, &p->complete);
}

/* PDF dates can omit trailing components. Supply the specified January 1
 * and midnight defaults, preserving the distinction between local and UTC. */
static int metadata_date(Node *value, char out[26]) {
  if (!value) {
    return 1;
  }
  if (value->kind != String || value->len < 4 || value->len > 23) {
    return 0;
  }
  const char *p = value->str, *end = p + value->len;
  if (!memcmp(p, "D:", 2)) {
    p += 2;
  }
  int fields[] = {0, 1, 1, 0, 0, 0};
  char text[26] = "0000-01-01T00:00:00";
  const int starts[] = {0, 5, 8, 11, 14, 17};
  for (int i = 0; i < 6; i++) {
    if (i && (p == end || *p == 'Z' || *p == '+' || *p == '-')) {
      break;
    }
    fields[i] = 0;
    for (int j = 0; j < (i ? 2 : 4); j++) {
      if (p == end || *p < '0' || *p > '9') {
        return 0;
      }
      fields[i] = fields[i] * 10 + (*p - '0');
      text[starts[i] + j] = *p++;
    }
  }
  if (p < end && *p == 'Z') {
    text[19] = *p++;
  } else if (p < end) {
    /* Accept both the original trailing apostrophe and PDF 2.0 notation. */
    if ((end - p != 6 && end - p != 7) || (*p != '+' && *p != '-') || p[3] != '\'' ||
        (end - p == 7 && p[6] != '\'')) {
      return 0;
    }
    for (int i = 1; i < 6; i++) {
      if (i != 3 && (p[i] < '0' || p[i] > '9')) {
        return 0;
      }
    }
    if ((p[1] - '0') * 10 + (p[2] - '0') > 23 || p[4] > '5') {
      return 0;
    }
    memcpy(text + 19, p, 6);
    text[22] = ':';
    p = end;
  }
  static const int days[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  int year = fields[0], month = fields[1];
  int leap = !(year % 4) && (year % 100 || !(year % 400));
  if (p != end || !month || month > 12 || !fields[2] ||
      fields[2] > days[month] + (month == 2 && leap) || fields[3] > 23 ||
      fields[4] > 59 || fields[5] > 59) {
    return 0;
  }
  memcpy(out, text, sizeof text);
  return 1;
}

static char *metadata_text(Node *v, size_t *remaining, int *complete) {
  if (!v) {
    return NULL;
  }
  char *text = NULL;
  if (v->len <= *remaining) {
    *remaining -= v->len;
    text = decode_text(v);
  }
  if (!text) {
    *complete = 0;
  }
  return text;
}

typedef struct {
  size_t bytes, formats, coordinates;
} MeasureBudget;

static int dictionary_type(Document *d, Node *obj, const char *type) {
  if (!obj || obj->kind != Dict) {
    return 0;
  }
  int ok = 1;
  Node *value = optional_field(d, obj, "Type", &ok);
  return ok && (!value || named(value, type));
}

/* Keep the catalog declarations passive. Shared handler arrays and versions
 * count against a single page budget even when referenced repeatedly. */
typedef struct {
  size_t bytes, handlers, extensions;
  int complete;
} RequirementBudget;

static char *requirement_name(Node *v, RequirementBudget *b) {
  if (!v || v->kind != Name || !v->len || v->len > b->bytes) {
    b->complete = 0;
    return NULL;
  }
  return note_string(v, &b->bytes, &b->complete);
}

static void requirement_version(Document *d, Node *v, PdfRequirement *r,
                                RequirementBudget *b) {
  if (!v) {
    return;
  }
  if (v->kind == Name) {
    r->version = requirement_name(v, b);
    return;
  }
  if (!dictionary_type(d, v, "Extensions") || v->count > 257) {
    b->complete = 0;
    return;
  }
  size_t n = 0;
  for (Node *it = v->first; it; it = it->next) {
    if (!strcmp(it->key, "Type")) {
      continue;
    }
    n += it->kind == Array ? it->count : 1;
    if (n > b->extensions) {
      b->complete = 0;
      return;
    }
  }
  if (!n || !(r->extensions = calloc(n, sizeof *r->extensions))) {
    b->complete = 0;
    return;
  }
  b->extensions -= n;
  for (Node *it = v->first; it; it = it->next) {
    if (!strcmp(it->key, "Type")) {
      continue;
    }
    size_t len = strlen(it->key);
    for (Node *item = it->kind == Array ? it->first : it; item;
         item = it->kind == Array ? item->next : NULL) {
      if (!dictionary_type(d, item, "DeveloperExtensions")) {
        b->complete = 0;
        continue;
      }
      Node *base = raw_field(d, item, "BaseVersion"),
           *level = raw_field(d, item, "ExtensionLevel");
      const char *name = named(base, "1.7") ? "1.7" : named(base, "2.0") ? "2.0" : NULL;
      if (!name || !level || level->kind != Integer ||
          level->number != whole(level, 0) || !len || len > b->bytes) {
        b->complete = 0;
        continue;
      }
      char *prefix = copy_text(it->key);
      if (!prefix) {
        b->complete = 0;
        return;
      }
      b->bytes -= len;
      r->extensions[r->extension_count++] =
          (PdfRequirementExtension){prefix, name, whole(level, 0)};
    }
  }
}

static void requirement_handlers(Document *d, Node *v, PdfRequirement *r,
                                 RequirementBudget *b) {
  if (!v) {
    return;
  }
  size_t n = v->kind == Array ? v->count : 1;
  if (!n) {
    return;
  }
  if (n > b->handlers || !(r->handlers = calloc(n, sizeof *r->handlers))) {
    b->complete = 0;
    return;
  }
  b->handlers -= n;
  for (Node *it = v->kind == Array ? v->first : v; it;
       it = v->kind == Array ? it->next : NULL) {
    Node *h = resolve(d, it);
    if (!dictionary_type(d, h, "ReqHandler")) {
      b->complete = 0;
      continue;
    }
    Node *s = get(d, h, "S");
    const char *kind = named(s, "JS") ? "JS" : named(s, "NoOp") ? "NoOp" : NULL;
    if (!kind) {
      b->complete = 0;
      continue;
    }
    Node *script = optional_field(d, h, "Script", &b->complete);
    r->handlers[r->handler_count++] =
        (PdfRequirementHandler){kind, metadata_text(script, &b->bytes, &b->complete)};
  }
}

static void page_requirements(Document *d, Node *catalog, PdfPage *page) {
  static const char *const kinds[] = {"OCInteract",
                                      "OCAutoStates",
                                      "AcroFormInteract",
                                      "Navigation",
                                      "Markup",
                                      "3DMarkup",
                                      "Multimedia",
                                      "U3D",
                                      "PRC",
                                      "Action",
                                      "EnableJavaScripts",
                                      "Attachment",
                                      "AttachmentEditing",
                                      "Collection",
                                      "CollectionEditing",
                                      "DigSigValidation",
                                      "DigSig",
                                      "DigSigMDP",
                                      "RichMedia",
                                      "Geospatial2D",
                                      "Geospatial3D",
                                      "DPartInteract",
                                      "SeparationSimulation",
                                      "Transitions",
                                      "Encryption",
                                      "STEP",
                                      "glTF",
                                      NULL};
  int *complete = &page->requirements_complete;
  *complete = 1;
  Node *a = optional_field(d, catalog, "Requirements", complete);
  if (!a) {
    return;
  }
  if (a->kind != Array || a->count > 256 ||
      (a->count &&
       !(page->requirements = calloc(a->count, sizeof *page->requirements)))) {
    *complete = 0;
    return;
  }
  RequirementBudget b = {1024 * 1024, 1024, 256, 1};
  for (Node *it = a->first; it; it = it->next) {
    Node *obj = resolve(d, it);
    if (!dictionary_type(d, obj, "Requirement")) {
      b.complete = 0;
      continue;
    }
    Node *s = get(d, obj, "S");
    size_t k = 0;
    while (kinds[k] && !named(s, kinds[k])) {
      k++;
    }
    if (!kinds[k]) {
      b.complete = 0;
      continue;
    }
    PdfRequirement *r = page->requirements + page->requirement_count++;
    r->kind = kinds[k];
    Node *raw_penalty = raw_field(d, obj, "Penalty");
    Node *penalty = resolve(d, raw_penalty);
    r->penalty =
        !raw_penalty || (penalty && penalty->kind == Null) ? 100 : whole(penalty, -1);
    if (r->penalty < 0 || r->penalty > 100) {
      b.complete = 0;
      r->penalty = -1;
    }
    requirement_version(d, optional_field(d, obj, "V", &b.complete), r, &b);
    requirement_handlers(d, optional_field(d, obj, "RH", &b.complete), r, &b);
    int encryption = named(s, "Encryption");
    if (encryption || named(s, "DigSig") || named(s, "DigSigMDP") ||
        named(s, "DigSigValidation")) {
      const char *key = encryption ? "Encrypt" : "DigSig";
      Node *target = optional_field(d, obj, key, &b.complete);
      if (!target && !encryption) {
        continue;
      }
      if (!target || target->kind != Dict) {
        b.complete = 0;
        continue;
      }
      Node *raw = raw_field(d, obj, key);
      if (raw && raw->kind == Reference) {
        r->target_number = raw->id;
        r->target_generation = raw->gen;
      }
      r->filter = requirement_name(get(d, target, "Filter"), &b);
    }
  }
  *complete = b.complete;
}

/* Inspect the embedded ICC header without installing a transform or opening
 * external files. The PDF component count must agree with the ICC signature. */
static int output_profile(Document *d, Node *stream, PdfOutputProfile *profile) {
  if (stream->kind != Stream || !stream->id) {
    return 0;
  }
  int ok = 1;
  if (optional_field(d, stream, "F", &ok)) {
    return 0;
  }
  int n = whole(get(d, stream, "N"), 0);
  if (n != 1 && n != 3 && n != 4) {
    return 0;
  }
  const char *device = n == 1 ? "DeviceGray" : n == 3 ? "DeviceRGB" : "DeviceCMYK";
  Node *alt = optional_field(d, stream, "Alternate", &ok),
       *range = optional_field(d, stream, "Range", &ok),
       *dl = optional_field(d, stream, "DL", &ok);
  if (!ok || (alt && !named(alt, device))) {
    return 0;
  }
  profile->declared_length = dl ? whole(dl, -1) : -1;
  if (dl && profile->declared_length < 0) {
    return 0;
  }
  if (range && (range->count != 2 * n || !numbers(d, range, profile->range, 2 * n))) {
    return 0;
  }
  for (int i = 0; i < 2 * n; i += 2) {
    if (!range) {
      profile->range[i + 1] = 1;
    }
    if (profile->range[i] > profile->range[i + 1]) {
      return 0;
    }
  }
  /* A dangling filter reference must not turn encoded bytes into a raw profile. */
  optional_field(d, stream, "Filter", &ok);
  optional_field(d, stream, "DecodeParms", &ok);
  if (!ok) {
    return 0;
  }
  Cursor icc = payload(d, stream);
  const unsigned char *h = icc.p;
  if (!h || icc.end - h < 132 || memcmp(h + 36, "acsp", 4)) {
    return 0;
  }
  uint32_t length = ((uint32_t)h[0] << 24) | (h[1] << 16) | (h[2] << 8) | h[3];
  if (length != (size_t)(icc.end - h) || memcmp(h + 16,
                                                n == 1   ? "GRAY"
                                                : n == 3 ? "RGB "
                                                         : "CMYK",
                                                4)) {
    return 0;
  }
  for (int i = 12; i < 16; i++) {
    if (h[i] < 32 || h[i] > 126) {
      return 0;
    }
  }
  memcpy(profile->device_class, h + 12, 4);
  snprintf(profile->version, sizeof profile->version, "%u.%u.%u", (unsigned)h[8],
           (unsigned)h[9] >> 4, (unsigned)h[9] & 15);
  profile->number = stream->id;
  profile->generation = stream->gen;
  profile->components = n;
  profile->space = n == 1 ? "GRAY" : n == 3 ? "RGB" : "CMYK";
  profile->alternate = device;
  profile->encoded_length = stream->bytes.end - stream->bytes.p;
  profile->decoded_length = length;
  return 1;
}

static char *profile_bytes(Node *v, size_t *bytes, int *complete, unsigned type,
                           size_t length) {
  if (!v) {
    return NULL;
  }
  char *text = NULL;
  if (v->kind == String && v->len && v->len <= *bytes &&
      (!length || v->len == length)) {
    *bytes -= v->len;
    text = field_string(v, type);
  }
  if (!text) {
    *complete = 0;
  }
  return text;
}

/* Preserve colorant positions as a unit. A damaged URL may be skipped without
 * changing the order of the other candidate locations. Never open a filespec. */
static void profile_list(Document *d, Node *a, PdfStrings *list, int urls,
                         size_t *bytes, int *complete) {
  if (!a) {
    return;
  }
  if (a->kind != Array || a->count > 256 || (urls && !a->count)) {
    *complete = 0;
    return;
  }
  if (!a->count) {
    return;
  }
  list->items = calloc(a->count, sizeof *list->items);
  if (!list->items) {
    *complete = 0;
    return;
  }
  for (Node *it = a->first; it; it = it->next) {
    Node *v = resolve(d, it);
    char *text = NULL;
    if (urls) {
      if (dictionary_type(d, v, "Filespec") && named(get(d, v, "FS"), "URL")) {
        Node *f = get(d, v, "F");
        text = profile_bytes(f, bytes, complete, PT_STRING_ASCII, 0);
      }
    } else if (v && v->kind == Name && v->len <= *bytes) {
      text = note_string(v, bytes, complete);
    }
    if (text) {
      list->items[list->count++] = text;
    } else {
      *complete = 0;
      if (!urls) {
        clear_text_list(list);
        *list = (PdfStrings){0};
        return;
      }
    }
  }
}

static void profile_reference(Document *d, Node *dict, PdfOutputIntent *out,
                              size_t *bytes, int *complete) {
  if (dict->kind != Dict || !(out->reference = calloc(1, sizeof *out->reference))) {
    *complete = 0;
    return;
  }
  PdfProfileReference *ref = out->reference;
  ref->name =
      metadata_text(optional_field(d, dict, "ProfileName", complete), bytes, complete);
  ref->space = profile_bytes(optional_field(d, dict, "ProfileCS", complete), bytes,
                             complete, PT_STRING_ASCII, 0);
  ref->version_hex = profile_bytes(optional_field(d, dict, "ICCVersion", complete),
                                   bytes, complete, PT_STRING_BYTE, 0);
  ref->checksum_hex = profile_bytes(optional_field(d, dict, "CheckSum", complete),
                                    bytes, complete, PT_STRING_BYTE, 16);
  profile_list(d, optional_field(d, dict, "ColorantTable", complete), &ref->colorants,
               0, bytes, complete);
  profile_list(d, optional_field(d, dict, "URLs", complete), &ref->urls, 1, bytes,
               complete);
}

static int output_intent(Document *d, Node *dict, PdfOutputIntent *out, size_t *bytes,
                         PdfPage *page, Node **profiles) {
  int *complete = &page->output_intents_complete;
  if (!dictionary_type(d, dict, "OutputIntent")) {
    return 0;
  }
  Node *sub = get(d, dict, "S");
  out->subtype = named(sub, "GTS_PDFX")    ? "GTS_PDFX"
                 : named(sub, "GTS_PDFA1") ? "GTS_PDFA1"
                 : named(sub, "ISO_PDFE1") ? "ISO_PDFE1"
                                           : NULL;
  if (!out->subtype) {
    return 0;
  }
  out->identifier =
      metadata_text(get(d, dict, "OutputConditionIdentifier"), bytes, complete);
  if (!out->identifier) {
    return 0;
  }
  out->condition = metadata_text(optional_field(d, dict, "OutputCondition", complete),
                                 bytes, complete);
  out->registry =
      metadata_text(optional_field(d, dict, "RegistryName", complete), bytes, complete);
  out->info = metadata_text(optional_field(d, dict, "Info", complete), bytes, complete);
  Node *stream = optional_field(d, dict, "DestOutputProfile", complete);
  /* Multiple intents may share a stream. Remember failed decodes too. */
  size_t index = page->output_intent_count;
  profiles[index] = stream;
  if (stream) {
    size_t i = 0;
    while (i < index && profiles[i] != stream) {
      i++;
    }
    if (i < index) {
      out->profile = page->output_intents[i].profile;
    } else if (!output_profile(d, stream, &out->profile)) {
      *complete = 0;
    }
  }
  Node *ref = optional_field(d, dict, "DestOutputProfileRef", complete);
  if (ref) {
    profile_reference(d, ref, out, bytes, complete);
  }
  if (optional_field(d, dict, "MixingHints", complete) ||
      optional_field(d, dict, "SpectralData", complete)) {
    *complete = 0;
  }
  return 1;
}

static void page_output_intents(Document *d, Node *catalog, Node *leaf, PdfPage *page) {
  int *complete = &page->output_intents_complete;
  *complete = 1;
  Node *list = optional_field(d, leaf, "OutputIntents", complete);
  if (!*complete) {
    return;
  }
  page->page_output_intents = list != NULL;
  if (!list) {
    list = optional_field(d, catalog, "OutputIntents", complete);
  }
  if (!list) {
    return;
  }
  if (list->kind != Array || list->count > 64 ||
      (list->count &&
       !(page->output_intents = calloc(list->count, sizeof(PdfOutputIntent))))) {
    *complete = 0;
    return;
  }
  size_t bytes = 1048576;
  Node *profiles[64];
  for (Node *it = list->first; it; it = it->next) {
    PdfOutputIntent intent = {0};
    if (output_intent(d, resolve(d, it), &intent, &bytes, page, profiles)) {
      page->output_intents[page->output_intent_count++] = intent;
    } else {
      clear_output_intent(&intent);
      *complete = 0;
    }
  }
}

static int number_format(Document *d, Node *obj, PdfNumberFormat *f,
                         MeasureBudget *budget) {
  if (!dictionary_type(d, obj, "NumberFormat")) {
    return 0;
  }
  int ok = 1;
  f->unit = metadata_text(get(d, obj, "U"), &budget->bytes, &ok);
  f->factor = num(get(d, obj, "C"), 0);
  Node *mode = optional_field(d, obj, "F", &ok),
       *order = optional_field(d, obj, "O", &ok);
  Node *den = optional_field(d, obj, "D", &ok),
       *fixed = optional_field(d, obj, "FD", &ok);
  f->fraction = !mode || named(mode, "D") ? "D"
                : named(mode, "F")        ? "F"
                : named(mode, "R")        ? "R"
                : named(mode, "T")        ? "T"
                                          : NULL;
  f->denominator = den ? whole(den, 0) : 16;
  f->unit_first = named(order, "P");
  if (!ok || !f->unit || f->factor <= 0 || !f->fraction || f->denominator <= 0 ||
      (order && !f->unit_first && !named(order, "S")) ||
      (fixed && fixed->kind != Boolean)) {
    return 0;
  }
  f->fixed = fixed && fixed->number;
  const char *keys[] = {"RT", "RD", "PS", "SS"};
  char **fields[] = {&f->thousands, &f->decimal, &f->prefix, &f->suffix};
  for (int i = 0; i < 4; i++) {
    *fields[i] =
        metadata_text(optional_field(d, obj, keys[i], &ok), &budget->bytes, &ok);
  }
  return ok;
}

static int coordinate_system(Document *d, Node *dict, PdfCoordinateSystem *out,
                             MeasureBudget *budget) {
  if (!dict || dict->kind != Dict) {
    return 0;
  }
  Node *type = get(d, dict, "Type");
  out->type = named(type, "GEOGCS")   ? "GEOGCS"
              : named(type, "PROJCS") ? "PROJCS"
                                      : NULL;
  if (!out->type) {
    return 0;
  }
  int ok = 1;
  Node *code = optional_field(d, dict, "EPSG", &ok),
       *wkt = optional_field(d, dict, "WKT", &ok);
  if (!ok || (!code && !wkt)) {
    return 0;
  }
  if (code && (out->epsg = whole(code, 0)) <= 0) {
    return 0;
  }
  if (wkt) {
    if (wkt->kind != String || !wkt->len || wkt->len > budget->bytes) {
      return 0;
    }
    budget->bytes -= wkt->len;
    for (size_t i = 0; i < wkt->len; i++) {
      if (!wkt->str[i] || (unsigned char)wkt->str[i] > 127) {
        return 0;
      }
    }
    out->wkt = copy_bytes(wkt->str, wkt->len);
    if (!out->wkt) {
      return 0;
    }
  }
  return 1;
}

static int geo_units(Document *d, Node *a, PdfGeospatial *g) {
  static const char *const units[] = {"M",  "KM",   "FT",  "USFT", "MI",
                                      "NM", "SQM",  "HA",  "SQKM", "SQFT",
                                      "A",  "SQMI", "DEG", "GRD"};
  if (a->kind != Array || a->count != 3) {
    return 0;
  }
  for (int i = 0; i < 3; i++) {
    Node *v = at(d, a, i);
    for (size_t j = 0; j < sizeof units / sizeof *units; j++) {
      if (named(v, units[j])) {
        g->units[i] = units[j];
        break;
      }
    }
    if (!g->units[i]) {
      return 0;
    }
  }
  return 1;
}

/* Map the unit square to the viewport in default user space. Projected
 * matrices operate on the original local coordinates with z = 0. */
static int map_local_points(PdfViewport *v, PdfCoordinates *points, int control) {
  PdfGeospatial *g = v->geo;
  const double *m = g->matrix.values;
  for (size_t i = 0; i < points->count; i += 2) {
    double x = points->values[i], y = points->values[i + 1];
    if (x < 0 || x > 1 || y < 0 || y > 1) {
      return 0;
    }
    if (control && m) {
      g->ground_points.values[i] = x * m[0] + y * m[3] + m[9];
      g->ground_points.values[i + 1] = x * m[1] + y * m[4] + m[10];
    }
    points->values[i] = v->box[0] + x * (v->box[2] - v->box[0]);
    points->values[i + 1] = v->box[1] + y * (v->box[3] - v->box[1]);
  }
  return 1;
}

static int geospatial_measure(Document *d, Node *m, PdfViewport *v,
                              MeasureBudget *budget) {
  PdfGeospatial *g = v->geo = calloc(1, sizeof *g);
  if (!g || !coordinate_system(d, get(d, m, "GCS"), &g->source, budget)) {
    return 0;
  }
  int ok = 1;
  Node *display = optional_field(d, m, "DCS", &ok),
       *units = optional_field(d, m, "PDU", &ok),
       *bounds = optional_field(d, m, "Bounds", &ok);
  if (!ok || (display && !coordinate_system(d, display, &g->display, budget)) ||
      (units && !geo_units(d, units, g))) {
    return 0;
  }
  size_t *left = &budget->coordinates;
  if (!coordinate_array(d, get(d, m, "LPTS"), &g->page_points, 2, 8192, 2, left) ||
      !coordinate_array(d, get(d, m, "GPTS"), &g->ground_points, 2, 8192, 2, left) ||
      g->page_points.count != g->ground_points.count) {
    return 0;
  }
  if (!strcmp(g->source.type, "PROJCS")) {
    Node *matrix = optional_field(d, m, "PCSM", &ok);
    if (!ok || (matrix && !coordinate_array(d, matrix, &g->matrix, 12, 12, 1, left))) {
      return 0;
    }
  }
  if (bounds && (!coordinate_array(d, bounds, &g->bounds, 6, 8192, 2, left) ||
                 !map_local_points(v, &g->bounds, 0))) {
    return 0;
  }
  return map_local_points(v, &g->page_points, 1);
}

static int read_viewport(Document *d, Node *obj, PdfViewport *v,
                         MeasureBudget *budget) {
  if (!dictionary_type(d, obj, "Viewport") ||
      !page_box(d, get(d, obj, "BBox"), NULL, v->box)) {
    return 0;
  }
  int ok = 1;
  v->name = metadata_text(optional_field(d, obj, "Name", &ok), &budget->bytes, &ok);
  Node *m = optional_field(d, obj, "Measure", &ok);
  if (!m) {
    return ok;
  }
  if (!dictionary_type(d, m, "Measure")) {
    return 0;
  }
  Node *sub = optional_field(d, m, "Subtype", &ok);
  if (named(sub, "GEO")) {
    return ok && geospatial_measure(d, m, v, budget);
  }
  if (sub && !named(sub, "RL")) {
    return 0;
  }
  Node *origin = optional_field(d, m, "O", &ok);
  memcpy(v->origin, v->box, sizeof v->origin);
  if (origin && (origin->count != 2 || !numbers(d, origin, v->origin, 2))) {
    return 0;
  }
  v->ratio = metadata_text(get(d, m, "R"), &budget->bytes, &ok);
  if (!v->ratio || !ok) {
    return 0;
  }
  const char *keys[] = {"X", "Y", "D", "A", "T", "S"};
  for (int i = 0; i < 6; i++) {
    Node *a = optional_field(d, m, keys[i], &ok);
    if (!a && (i == 1 || i >= 4)) {
      continue;
    }
    if (!a || a->kind != Array || !a->count || a->count > 16 ||
        (size_t)a->count > budget->formats) {
      return 0;
    }
    budget->formats -= a->count;
    v->formats[i] = calloc(a->count, sizeof(PdfNumberFormat));
    if (!v->formats[i]) {
      return 0;
    }
    for (Node *it = a->first; it; it = it->next) {
      if (!number_format(d, resolve(d, it), v->formats[i] + v->counts[i]++, budget)) {
        return 0;
      }
    }
  }
  Node *cyx = optional_field(d, m, "CYX", &ok);
  if (cyx && v->counts[1] && (v->y_to_x = num(cyx, 0)) <= 0) {
    return 0;
  }
  v->width = (v->box[2] - v->box[0]) * v->formats[0]->factor;
  v->height = (v->box[3] - v->box[1]) * v->formats[v->counts[1] ? 1 : 0]->factor;
  return ok;
}

static void page_viewports(Document *d, Node *leaf, PdfPage *page) {
  page->viewports_complete = 1;
  Node *a = optional_field(d, leaf, "VP", &page->viewports_complete);
  if (!a) {
    return;
  }
  if (a->kind != Array || a->count > 256 ||
      (a->count && !(page->viewports = calloc(a->count, sizeof(PdfViewport))))) {
    page->viewports_complete = 0;
    return;
  }
  MeasureBudget budget = {1048576, 1024, 65536};
  for (Node *it = a->first; it; it = it->next) {
    PdfViewport v = {0};
    if (read_viewport(d, resolve(d, it), &v, &budget)) {
      page->viewports[page->viewport_count++] = v;
    } else {
      clear_viewport(&v);
      page->viewports_complete = 0;
    }
  }
}

static void page_metadata(Document *d, Node *catalog, Node *leaf, PdfPage *page) {
  PdfMetadata *m = &page->metadata;
  PdfPresentation *p = &page->presentation;
  size_t remaining = 1048576;
  m->complete = 1;
  m->trapped = "Unknown";
  Node *info = optional_field(d, d->trailer, "Info", &m->complete);
  if (info && info->kind != Dict) {
    m->complete = 0;
    info = NULL;
  }
  m->title = metadata_text(optional_field(d, info, "Title", &m->complete), &remaining,
                           &m->complete);
  if (p->display_doc_title) {
    p->window_title = m->title;
    if (!m->complete) {
      p->complete = 0;
    }
  }
  m->language = metadata_text(optional_field(d, catalog, "Lang", &m->complete),
                              &remaining, &m->complete);
  if (!metadata_date(optional_field(d, leaf, "LastModified", &m->complete),
                     m->page_modified)) {
    m->complete = 0;
  }
  if (!info) {
    return;
  }
  const char *keys[] = {"Author",  "Subject",  "Keywords",
                        "Creator", "Producer", "GTS_PDFXVersion"};
  char **fields[] = {&m->author,  &m->subject,  &m->keywords,
                     &m->creator, &m->producer, &m->pdfx_version};
  for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
    *fields[i] = metadata_text(optional_field(d, info, keys[i], &m->complete),
                               &remaining, &m->complete);
  }
  if (!metadata_date(optional_field(d, info, "CreationDate", &m->complete),
                     m->created)) {
    m->complete = 0;
  }
  if (!metadata_date(optional_field(d, info, "ModDate", &m->complete), m->modified)) {
    m->complete = 0;
  }
  Node *trap = optional_field(d, info, "Trapped", &m->complete);
  if (named(trap, "True")) {
    m->trapped = "True";
  } else if (named(trap, "False")) {
    m->trapped = "False";
  } else if (trap && !named(trap, "Unknown")) {
    m->complete = 0;
  }
  Node *array = optional_field(d, info, "AAPL:Keywords", &m->complete);
  if (array) {
    PdfStrings *list = &m->apple_keywords;
    if (array->kind != Array || array->count > 1024 ||
        (array->count && !(list->items = calloc(array->count, sizeof *list->items)))) {
      m->complete = 0;
      return;
    }
    for (Node *it = array->first; it; it = it->next) {
      char *text = metadata_text(resolve(d, it), &remaining, &m->complete);
      if (!text) {
        m->complete = 0;
        break;
      }
      list->items[list->count++] = text;
    }
  }
}

static int presentation_choice(Document *d, Node *owner, const char *key,
                               const char *const options[], PdfPresentation *p) {
  Node *value = presentation_field(d, owner, key, p);
  if (value) {
    for (int i = 0; options[i]; i++) {
      if (named(value, options[i])) {
        return i;
      }
    }
    p->complete = 0;
  }
  return 0;
}

static double presentation_seconds(Document *d, Node *owner, const char *key,
                                   double absent, PdfPresentation *p) {
  Node *value = presentation_field(d, owner, key, p);
  if (!value) {
    return absent;
  }
  if (!numeric(value) || !isfinite(value->number) || value->number < 0) {
    p->complete = 0;
    return absent;
  }
  return value->number;
}

/* Dur is the dwell time. Trans describes the effect entering this page.
 * Neither is inherited. Only interpret parameters used by the chosen style. */
static void page_transition(Document *d, Node *leaf, PdfPresentation *p) {
  static const char *const styles[] = {"R",        "Split",   "Blinds", "Box",  "Wipe",
                                       "Dissolve", "Glitter", "Fly",    "Push", "Cover",
                                       "Uncover",  "Fade",    NULL};
  static const char *const dimensions[] = {"H", "V", NULL};
  static const char *const motions[] = {"I", "O", NULL};
  p->advance_after = presentation_seconds(d, leaf, "Dur", -1, p);
  Node *dict = presentation_field(d, leaf, "Trans", p);
  if (!dict) {
    return;
  }
  Node *type = presentation_field(d, dict, "Type", p);
  if (dict->kind != Dict || (type && !named(type, "Trans"))) {
    p->complete = 0;
    return;
  }
  PdfTransition *t = &p->transition;
  t->style = styles[presentation_choice(d, dict, "S", styles, p)];
  t->duration = presentation_seconds(d, dict, "D", 1, p);
  t->scale = 1;
  int split = !strcmp(t->style, "Split"), fly = !strcmp(t->style, "Fly");
  if (split || !strcmp(t->style, "Blinds")) {
    t->vertical = presentation_choice(d, dict, "Dm", dimensions, p);
  }
  if (split || fly || !strcmp(t->style, "Box")) {
    t->outward = presentation_choice(d, dict, "M", motions, p);
  }
  if (fly) {
    Node *scale = presentation_field(d, dict, "SS", p);
    Node *opaque = presentation_field(d, dict, "B", p);
    if (scale && (!numeric(scale) || !isfinite(scale->number))) {
      p->complete = 0;
    } else {
      t->scale = num(scale, 1);
    }
    if (opaque && opaque->kind != Boolean) {
      p->complete = 0;
    } else {
      t->opaque = opaque && opaque->number;
    }
  }
  int wipe = !strcmp(t->style, "Wipe"), glitter = !strcmp(t->style, "Glitter");
  if (wipe || glitter || fly || !strcmp(t->style, "Push") ||
      !strcmp(t->style, "Cover") || !strcmp(t->style, "Uncover")) {
    Node *angle = presentation_field(d, dict, "Di", p);
    if (fly && named(angle, "None") && t->scale != 1) {
      t->direction = -1;
    } else if (angle) {
      double a = angle->number;
      if (angle->kind == Integer &&
          (a == 0 || a == 270 || (wipe && (a == 90 || a == 180)) ||
           (glitter && a == 315))) {
        t->direction = (int)a;
      } else {
        p->complete = 0;
      }
    }
  }
}

/* Validate all pairs before publishing a page selection. Print page numbers
 * start at one and include both ends, independent of page labels. */
static int print_ranges(Document *d, Node *a, PdfPresentation *p, int count,
                        int number) {
  if (a->kind != Array || !a->count || a->count > 4096 || a->count % 2) {
    return 0;
  }
  double *ranges = malloc(a->count * sizeof *ranges);
  if (!ranges) {
    return 0;
  }
  int previous = 0, selected = 0, i = 0;
  for (Node *it = a->first; it; it = it->next) {
    int n = whole(resolve(d, it), 0);
    if (n < 1 || n < previous || n > count) {
      free(ranges);
      return 0;
    }
    if (i % 2 && previous <= number && number <= n) {
      selected = 1;
    }
    ranges[i++] = previous = n;
  }
  p->print_ranges = (PdfCoordinates){ranges, (size_t)i};
  p->print_selected = selected;
  return 1;
}

static void print_preferences(Document *d, Node *prefs, PdfPage *page, int requested) {
  PdfPresentation *p = &page->presentation;
  p->print_selected = -1;
  p->print_scaling = "AppDefault";
  if (!prefs) {
    return;
  }
  static const char *const scaling[] = {"AppDefault", "None", NULL};
  p->print_scaling = scaling[presentation_choice(d, prefs, "PrintScaling", scaling, p)];
  Node *duplex = presentation_field(d, prefs, "Duplex", p);
  if (duplex) {
    const char *options[] = {"Simplex", "DuplexFlipShortEdge", "DuplexFlipLongEdge"};
    for (int i = 0; i < 3; i++) {
      if (named(duplex, options[i])) {
        p->duplex = options[i];
      }
    }
    if (!p->duplex) {
      p->complete = 0;
    }
  }
  Node *copies = presentation_field(d, prefs, "NumCopies", p);
  if (copies) {
    p->copies = whole(copies, 0);
    if (p->copies < 1) {
      p->copies = 0;
      p->complete = 0;
    }
  }
  Node *ranges = presentation_field(d, prefs, "PrintPageRange", p);
  if (ranges && !print_ranges(d, ranges, p, page->count, requested + 1)) {
    p->complete = 0;
  }
  Node *enforce = presentation_field(d, prefs, "Enforce", p);
  if (enforce) {
    if (enforce->kind != Array || enforce->count > 64) {
      p->complete = 0;
      return;
    }
    for (Node *it = enforce->first; it; it = it->next) {
      if (named(resolve(d, it), "PrintScaling") && !strcmp(p->print_scaling, "None")) {
        p->enforce_scaling = 1;
      } else {
        p->complete = 0;
      }
    }
  }
}

static int box_style(Document *d, Node *style, PdfBoxGuide *g) {
  if (style->kind != Dict) {
    return 0;
  }
  int ok = 1;
  Node *c = optional_field(d, style, "C", &ok), *w = optional_field(d, style, "W", &ok),
       *s = optional_field(d, style, "S", &ok);
  g->width = w ? num(w, -1) : 1;
  if (!ok || g->width < 0 || (s && !named(s, "S") && !named(s, "D"))) {
    return 0;
  }
  if (c) {
    double rgb[3];
    if (c->count != 3 || !numbers(d, c, rgb, 3)) {
      return 0;
    }
    for (int i = 0; i < 3; i++) {
      if (rgb[i] < 0 || rgb[i] > 1) {
        return 0;
      }
    }
    annotation_color(d, c, g->color);
  } else {
    strcpy(g->color, "#000000");
  }
  if (!named(s, "D")) {
    return 1;
  }
  Node *dash = optional_field(d, style, "D", &ok);
  if (!ok) {
    return 0;
  }
  if (!dash) {
    g->dashes.values = malloc(sizeof(double));
    if (!g->dashes.values) {
      return 0;
    }
    g->dashes.values[0] = 3;
    g->dashes.count = 1;
    return 1;
  }
  size_t remaining = 256;
  if (!coordinate_array(d, dash, &g->dashes, 1, 256, 1, &remaining)) {
    return 0;
  }
  int positive = 0;
  for (size_t i = 0; i < g->dashes.count; i++) {
    if (g->dashes.values[i] < 0) {
      return 0;
    }
    if (g->dashes.values[i] > 0) {
      positive = 1;
    }
  }
  return positive;
}

static void box_guides(Document *d, Node *leaf, PdfPage *page) {
  PdfPresentation *p = &page->presentation;
  Node *info = presentation_field(d, leaf, "BoxColorInfo", p);
  if (!info) {
    return;
  }
  if (info->kind != Dict || !(p->guides = calloc(4, sizeof *p->guides))) {
    p->complete = 0;
    return;
  }
  const char *keys[] = {"CropBox", "BleedBox", "TrimBox", "ArtBox"};
  const double *rects[] = {page->crop_box, page->bleed_box, page->trim_box,
                           page->art_box};
  for (int i = 0; i < 4; i++) {
    Node *style = presentation_field(d, info, keys[i], p);
    if (!style) {
      continue;
    }
    PdfBoxGuide g = {.box = keys[i]};
    if (!box_style(d, style, &g)) {
      free(g.dashes.values);
      p->complete = 0;
      continue;
    }
    memcpy(g.rect, rects[i], sizeof g.rect);
    p->guides[p->guide_count++] = g;
  }
}

/* Resolve a spread for this page without changing the requested raster. Odd
 * (one-based) pages occupy the declared side. Binding determines its neighbor. */
static void pdf_presentation(Document *d, Node *catalog, PdfPage *page, int requested) {
  static const char *const layouts[] = {
      "SinglePage",   "OneColumn", "TwoColumnLeft", "TwoColumnRight", "TwoPageLeft",
      "TwoPageRight", NULL};
  static const char *const modes[] = {"UseNone", "UseOutlines",    "UseThumbs",
                                      "UseOC",   "UseAttachments", "FullScreen",
                                      NULL};
  static const char *const directions[] = {"L2R", "R2L", NULL};
  PdfPresentation *p = &page->presentation;
  p->complete = 1;
  Node *prefs = presentation_field(d, catalog, "ViewerPreferences", p);
  if (prefs && prefs->kind != Dict) {
    p->complete = 0;
    prefs = NULL;
  }
  print_preferences(d, prefs, page, requested);
  int layout = presentation_choice(d, catalog, "PageLayout", layouts, p);
  p->layout = layouts[layout];
  p->mode = modes[presentation_choice(d, catalog, "PageMode", modes, p)];
  p->window_mode = p->mode;
  if (!strcmp(p->mode, "FullScreen")) {
    int mode = presentation_choice(d, prefs, "NonFullScreenPageMode", modes, p);
    if (!strcmp(modes[mode], "FullScreen")) {
      p->complete = 0;
      mode = 0;
    }
    p->window_mode = modes[mode];
  }
  p->right_to_left = presentation_choice(d, prefs, "Direction", directions, p);
  p->side = "single";
  p->facing_page = -1;
  if (layout >= 2) {
    int right = (layout & 1) ^ (requested & 1);
    p->side = right ? "right" : "left";
    int facing = requested + (right == p->right_to_left ? 1 : -1);
    if (facing >= 0 && facing < page->count) {
      p->facing_page = facing;
    }
  }
  static const char *const boxes[] = {"CropBox", "MediaBox", "BleedBox",
                                      "TrimBox", "ArtBox",   NULL};
  const double *rects[] = {page->crop_box, page->media_box, page->bleed_box,
                           page->trim_box, page->art_box};
  const char *keys[] = {"ViewArea", "ViewClip", "PrintArea", "PrintClip"};
  double *out[] = {p->view_area, p->view_clip, p->print_area, p->print_clip};
  for (int i = 0; i < 4; i++) {
    int box = prefs ? presentation_choice(d, prefs, keys[i], boxes, p) : 0;
    memcpy(out[i], rects[box], sizeof p->view_area);
  }
  if (!prefs) {
    return;
  }
  const char *flags[] = {"HideToolbar",      "HideMenubar",  "HideWindowUI",
                         "FitWindow",        "CenterWindow", "DisplayDocTitle",
                         "PickTrayByPDFSize"};
  int *results[] = {&p->hide_toolbar, &p->hide_menubar,  &p->hide_window_ui,
                    &p->fit_window,   &p->center_window, &p->display_doc_title,
                    &p->pick_tray};
  for (size_t i = 0; i < sizeof flags / sizeof *flags; i++) {
    Node *flag = presentation_field(d, prefs, flags[i], p);
    if (flag && flag->kind != Boolean) {
      p->complete = 0;
    } else {
      *results[i] = flag && flag->number;
    }
  }
}

/* Catalog OpenAction is a destination array or an action dictionary. Its
 * starting page is the first page, independent of the caller's current page. */
static void pdf_open_actions(Document *d, Node *catalog, PdfPage *page) {
  page->open_actions_complete = 1;
  Node *raw = raw_field(d, catalog, "OpenAction");
  if (!raw || raw->kind == Null) {
    return;
  }
  Node *value = resolve(d, raw);
  if (value && value->kind == Null) {
    return;
  }
  LinkReader r = {.d = d,
                  .catalog = catalog,
                  .page = page,
                  .annotation = -1,
                  .remaining = 1048576,
                  .items = &page->open_actions,
                  .length = &page->open_action_count};
  page->open_actions_complete =
      value && (value->kind == Array || value->kind == Dict) &&
      link_sequence(&r, value->kind == Dict ? value : NULL,
                    value->kind == Array ? value : NULL, -1, 0);
}

/* Beads form a circular doubly linked list. Publish a thread only after
 * checking the closing edge, so a broken cycle never becomes a reading path. */
typedef struct {
  LinkReader links;
  size_t regions;
  PdfBead **index;
} ArticleReader;

static PdfBead **bead_slot(ArticleReader *r, int id) {
  unsigned slot = (unsigned)id % 2048;
  while (r->index[slot] && r->index[slot]->object_number != id) {
    slot = (slot + 1) % 2048;
  }
  return r->index + slot;
}

static int article_info(ArticleReader *r, Node *thread, PdfArticle *article) {
  Document *d = r->links.d;
  Node *raw = raw_field(d, thread, "I");
  if (raw && raw->kind != Null) {
    Node *info = resolve(d, raw);
    if (!info || info->kind != Dict) {
      return 0;
    }
    Node *title = raw_field(d, info, "Title"), *author = raw_field(d, info, "Author");
    if (title && !(article->title = target_string(&r->links, resolve(d, title), 0))) {
      return 0;
    }
    if (author &&
        !(article->author = target_string(&r->links, resolve(d, author), 0))) {
      return 0;
    }
  }
  raw = raw_field(d, thread, "Metadata");
  if (raw && raw->kind != Null) {
    Node *stream = resolve(d, raw);
    if (raw->kind != Reference || !stream || stream->kind != Stream ||
        !named(get(d, stream, "Type"), "Metadata") ||
        !named(get(d, stream, "Subtype"), "XML")) {
      return 0;
    }
    article->metadata_number = raw->id;
    article->metadata_generation = raw->gen;
  }
  return 1;
}

static int article_ring(ArticleReader *r, Node *ref, PdfArticle *article) {
  Document *d = r->links.d;
  Node *thread = resolve(d, ref), *type = raw_field(d, thread, "Type");
  if (!ref || ref->kind != Reference || !thread || thread->kind != Dict ||
      (type && !named(resolve(d, type), "Thread"))) {
    return 0;
  }
  article->object_number = ref->id;
  article->generation = ref->gen;
  Node *first = raw_field(d, thread, "F"), *start = resolve(d, first), *prev = NULL;
  if (!first || first->kind != Reference || !start || start->kind != Dict) {
    return 0;
  }
  size_t capacity = 0;
  for (Node *it = first;;) {
    if (!it || it->kind != Reference || *bead_slot(r, it->id)) {
      return 0;
    }
    Node *node = resolve(d, it);
    if (!node || node->kind != Dict) {
      return 0;
    }
    if (prev && node == start) {
      return matches_reference(d, start, "V", prev) && article_info(r, thread, article);
    }
    if (r->regions >= 1024) {
      return 0;
    }
    r->regions++;
    Node *owner = raw_field(d, node, "T"), *page = raw_field(d, node, "P");
    type = raw_field(d, node, "Type");
    if ((type && !named(resolve(d, type), "Bead")) ||
        ((!prev || owner) && !matches_reference(d, node, "T", thread)) ||
        (prev && !matches_reference(d, node, "V", prev)) || !page ||
        page->kind != Reference) {
      return 0;
    }
    PdfBead bead = {.object_number = it->id, .generation = it->gen, .page_order = -1};
    if (!page_box(d, get(d, node, "R"), NULL, bead.rect) ||
        bead.rect[0] == bead.rect[2] || bead.rect[1] == bead.rect[3]) {
      return 0;
    }
    bead.page = destination_page(&r->links, resolve(d, page));
    if (bead.page < 0) {
      return 0;
    }
    r->links.total++;
    if (article->bead_count == capacity) {
      capacity = capacity ? 2 * capacity : 2;
      PdfBead *items = realloc(article->beads, capacity * sizeof *items);
      if (!items) {
        return 0;
      }
      article->beads = items;
    }
    article->beads[article->bead_count++] = bead;
    prev = node;
    it = raw_field(d, node, "N");
  }
}

static int append_article(ArticleReader *r, Node *ref, Node *required, int requested) {
  PdfPage *page = r->links.page;
  PdfArticle article = {0};
  if (!article_ring(r, ref, &article)) {
    clear_article(&article);
    return 0;
  }
  if (required) {
    size_t i = 0;
    while (i < article.bead_count && article.beads[i].object_number != required->id) {
      i++;
    }
    if (i == article.bead_count || article.beads[i].generation != required->gen ||
        article.beads[i].page != requested) {
      clear_article(&article);
      return 0;
    }
  }
  for (size_t i = 0; i < article.bead_count; i++) {
    PdfBead *bead = article.beads + i;
    *bead_slot(r, bead->object_number) = bead;
  }
  page->articles[page->article_count++] = article;
  return 1;
}

static void pdf_articles(Document *d, Node *catalog, Node *owner, PdfPage *page,
                         int requested) {
  page->articles_complete = 1;
  Node *threads = raw_field(d, catalog, "Threads"), *order = raw_field(d, owner, "B");
  if (!threads && !order) {
    return;
  }
  Node *list = resolve(d, threads), *local = resolve(d, order);
  if ((threads && (!list || list->kind != Array || list->count > 1024)) ||
      (order && (!local || local->kind != Array || local->count > 1024))) {
    page->articles_complete = 0;
    return;
  }
  int count = list ? list->count : local->count;
  if (!count) {
    if (local && local->count) {
      page->articles_complete = 0;
    }
    return;
  }
  ArticleReader r = {
      .links = {.d = d, .catalog = catalog, .page = page, .remaining = 1048576}};
  r.index = reserve(d, 2048 * sizeof *r.index);
  page->articles = calloc(count, sizeof *page->articles);
  if (!page->articles || !r.index) {
    page->articles_complete = 0;
    return;
  }
  for (Node *it = list ? list->first : NULL; it; it = it->next) {
    if (!append_article(&r, it, NULL, requested)) {
      page->articles_complete = 0;
    }
  }
  int position = 0, steps = 0;
  for (Node *it = local ? local->first : NULL; it; it = it->next, position++) {
    if (it->kind != Reference) {
      page->articles_complete = 0;
      continue;
    }
    /* Without a catalog list, a later bead can identify its thread through
     * the preceding beads. Only the first must carry an explicit owner. */
    if (!list && !*bead_slot(&r, it->id)) {
      Node *node = resolve(d, it);
      while (node && node->kind == Dict && ++steps <= 1024) {
        Node *thread = raw_field(d, node, "T");
        if (thread) {
          if (!append_article(&r, thread, it, requested)) {
            page->articles_complete = 0;
          }
          break;
        }
        Node *prev = raw_field(d, node, "V");
        node = prev && prev->kind == Reference ? resolve(d, prev) : NULL;
      }
    }
    PdfBead *bead = *bead_slot(&r, it->id);
    if (!bead || bead->generation != it->gen || bead->page != requested ||
        bead->page_order >= 0) {
      page->articles_complete = 0;
    } else {
      bead->page_order = position;
    }
  }
}

typedef struct {
  double gamma[3], linear[3][3];
  int lab, gray;
  double limits[6];
} Calibration;

typedef struct {
  double offset, slope;
} Affine;

typedef struct PdfFunction PdfFunction;

struct PdfFunction {
  Calibration *cal;
  int channels, clipped;
  double domain[2], range[8], power;
  Affine output[4];
  const unsigned char *samples;
  int size, bits;
  double encode[2], decode[8], maximum;
  int parts;
  double *bounds, *mapping;
  PdfFunction **children;
  const PdfFunction *parent;
};

typedef struct {
  const unsigned char *bytes;
  int high, channels;
  Calibration *cal;
  PdfFunction *tint;
  int nonmarking;
} Palette;

typedef struct {
  Palette palette;
  double rgb[3], alpha;
  int components, pattern_space;
  struct Pattern *pattern;
} Color;

struct Pattern {
  Node *dict, *resources;
  cairo_matrix_t base;
};

typedef struct {
  PdfFunction *channels[4];
  unsigned char table[3][256];
  int ready;
} Transfer;

typedef struct SoftMask SoftMask;

struct SoftMask {
  cairo_surface_t *surface;
  SoftMask *next;
};

typedef struct {
  Color fill, stroke;
  SoftMask *mask;
  Transfer *transfer;
  double size, leading, spacing, word, rise, scale;
  int mode;
  Node *font;
} State;

typedef struct {
  Document *d;
  cairo_t *cr;
  char *text;
  size_t used, capacity;
  int depth, masking, tiles;
  Node *patterns[12];
  FileList files;
  Node *page;
  unsigned char *replaced;
  Node *mask_forms[12];
  SoftMask *masks;
  size_t pixels, mesh_work, patch_cells, patch_count;
  unsigned char *layers;
  Node *intent;
  const PdfView *view;
  Node *transfer_spec;
  Transfer *transfer;
  Node *shading, *shading_resources;
  cairo_pattern_t *gradient;
  cairo_matrix_t mesh_matrix;
} Canvas;

typedef struct {
  Canvas *canvas;
  int knockout, gray;
  cairo_surface_t *backdrop;
  Node *resources;
  State s;
  State saved[48];
  int level, clip, hidden;
  int marked, replacement, indexed;
  Node *form;
  Node **parents;
  int parent_count;
  cairo_matrix_t line, text, base;
  cairo_path_t *letters;
} Painter;

enum { LayerOn = 1, LayerOff, CheckedOn, CheckedOff, Ignored };

static int layer_work(Document *d) {
  if (++d->work > 5000000) {
    d->error = 1;
    return 0;
  }
  return 1;
}

static int accepts_intent(Document *d, Node *config, const char *name) {
  if (!config || config->kind == Null) {
    return !strcmp(name, "View");
  }
  if (config->kind != Array) {
    return named(config, "All") || named(config, name);
  }
  for (Node *it = config->first; it && layer_work(d); it = it->next) {
    Node *item = resolve(d, it);
    if (named(item, "All") || named(item, name)) {
      return 1;
    }
  }
  return 0;
}

static int matches_intent(Document *d, Node *config, Node *intent) {
  if (!intent || intent->kind == Null) {
    return accepts_intent(d, config, "View");
  }
  if (intent->kind == Name) {
    return accepts_intent(d, config, intent->str);
  }
  if (intent->kind == Array) {
    for (Node *it = intent->first; it && layer_work(d); it = it->next) {
      Node *item = resolve(d, it);
      if (item && item->kind == Name && accepts_intent(d, config, item->str)) {
        return 1;
      }
    }
  }
  return 0;
}

static Node *registered_usage(Canvas *canvas, Node *ref) {
  Document *d = canvas->d;
  if (ref->kind != Reference || ref->id <= 0 || ref->id >= d->size ||
      !canvas->layers[ref->id] || ref->gen != d->xref[ref->id].gen) {
    return NULL;
  }
  return get(d, resolve(d, ref), "Usage");
}

/* Charge repeated references to long strings against the document work limit. */
static char *usage_text(Document *d, Node *value) {
  if (!value || value->kind != String) {
    return NULL;
  }
  d->work += value->len;
  if (!layer_work(d)) {
    return NULL;
  }
  char *text = decode_text(value);
  if (!text) {
    d->error = 1;
  }
  return text;
}

static int user_state(Document *d, Node *user, const PdfView *view) {
  Node *type = get(d, user, "Type");
  const char *target = named(type, "Ind")   ? view->name
                       : named(type, "Ttl") ? view->title
                       : named(type, "Org") ? view->organization
                                            : NULL;
  if (!target || !*target) {
    return 0;
  }
  Node *names = get(d, user, "Name");
  int array = names && names->kind == Array;
  for (Node *it = array ? names->first : names; it && layer_work(d);
       it = array ? it->next : NULL) {
    char *text = usage_text(d, resolve(d, it));
    int match = text && !strcmp(text, target);
    free(text);
    if (match) {
      return LayerOn;
    }
  }
  return LayerOff;
}

static int tag_letter(unsigned char c) {
  return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

enum { NoMatch, SameLanguage, ExactTag };

static int language_match(Document *d, Node *language, const char *target) {
  char *tag = usage_text(d, get(d, language, "Lang"));
  if (!tag) {
    return NoMatch;
  }
  size_t i = 0;
  int match = NoMatch;
  while (tag[i] && tag_letter(tag[i]) == tag_letter(target[i])) {
    if (tag[i] == '-' && i) {
      match = SameLanguage;
    }
    i++;
  }
  if (i && !tag[i] && !target[i]) {
    match = ExactTag;
  } else if (i && ((!tag[i] && target[i] == '-') || (!target[i] && tag[i] == '-'))) {
    match = SameLanguage;
  }
  free(tag);
  return match;
}

/* Exact matches suppress preferred partial matches only within this rule. */
static int exact_language(Canvas *canvas, Node *groups, Node *categories) {
  Document *d = canvas->d;
  if (!canvas->view || !canvas->view->language || !*canvas->view->language) {
    return 0;
  }
  for (Node *it = categories->first; it && layer_work(d); it = it->next) {
    if (!named(resolve(d, it), "Language")) {
      continue;
    }
    for (Node *ref = groups->first; ref && layer_work(d); ref = ref->next) {
      Node *language = get(d, registered_usage(canvas, ref), "Language");
      if (language_match(d, language, canvas->view->language) == ExactTag) {
        return 1;
      }
    }
    break;
  }
  return 0;
}

/* A View event may consult several categories. Only an explicit
 * recommendation changes the initial state, and OFF wins within a rule. */
static int usage_state(Document *d, Node *usage, Node *categories, double scale,
                       const PdfView *view, int exact) {
  int state = 0;
  for (Node *it = categories->first; it && layer_work(d); it = it->next) {
    Node *category = resolve(d, it);
    if (view && named(category, "User")) {
      int result = user_state(d, get(d, usage, "User"), view);
      if (result == LayerOff) {
        return LayerOff;
      }
      if (result == LayerOn) {
        state = LayerOn;
      }
      continue;
    }
    if (view && view->language && *view->language && named(category, "Language")) {
      Node *language = get(d, usage, "Language");
      if (language && language->kind == Dict) {
        int match = language_match(d, language, view->language);
        if (match != ExactTag && (exact || match != SameLanguage ||
                                  !named(get(d, language, "Preferred"), "ON"))) {
          return LayerOff;
        }
        state = LayerOn;
      }
      continue;
    }
    if (named(category, "Zoom")) {
      Node *zoom = get(d, usage, "Zoom");
      if (zoom && zoom->kind == Dict) {
        if (scale < num(get(d, zoom, "min"), 0) ||
            scale >= num(get(d, zoom, "max"), INFINITY)) {
          return LayerOff;
        }
        state = LayerOn;
      }
      continue;
    }
    const char *key = named(category, "View")     ? "ViewState"
                      : named(category, "Print")  ? "PrintState"
                      : named(category, "Export") ? "ExportState"
                                                  : NULL;
    if (key) {
      Node *value = get(d, get(d, usage, category->str), key);
      if (named(value, "OFF")) {
        return LayerOff;
      }
      if (named(value, "ON")) {
        state = LayerOn;
      }
    }
  }
  return state;
}

static void apply_usage(Canvas *canvas, Node *rules, double scale) {
  Document *d = canvas->d;
  if (!rules || rules->kind != Array) {
    return;
  }
  for (Node *it = rules->first; it && layer_work(d); it = it->next) {
    Node *rule = resolve(d, it);
    if (!named(get(d, rule, "Event"), "View")) {
      continue;
    }
    Node *groups = get(d, rule, "OCGs"), *categories = get(d, rule, "Category");
    if (!groups || groups->kind != Array || !categories || categories->kind != Array) {
      continue;
    }
    int exact = exact_language(canvas, groups, categories);
    for (Node *ref = groups->first; ref && layer_work(d); ref = ref->next) {
      Node *usage = registered_usage(canvas, ref);
      int state =
          usage ? usage_state(d, usage, categories, scale, canvas->view, exact) : 0;
      if (state) {
        canvas->layers[ref->id] = state;
      }
    }
  }
}

/* Index the catalog once by indirect object identity. Zero means the
 * group is unregistered and therefore unaffected by this configuration. */
static void index_layers(Canvas *canvas, Node *properties, double scale) {
  Document *d = canvas->d;
  Node *registered = get(d, properties, "OCGs");
  if (!registered || registered->kind != Array || !registered->count) {
    return;
  }
  Node *config = get(d, properties, "D");
  Node *lists[] = {registered, get(d, config, "ON"), get(d, config, "OFF")};
  unsigned char states[] = {named(get(d, config, "BaseState"), "OFF") ? LayerOff
                                                                      : LayerOn,
                            LayerOn, LayerOff};
  canvas->layers = reserve(d, d->size);
  if (!canvas->layers) {
    return;
  }
  for (int i = 0; i < 3; i++) {
    if (!lists[i] || lists[i]->kind != Array) {
      continue;
    }
    for (Node *it = lists[i]->first; it; it = it->next) {
      if (++d->work > 5000000) {
        d->error = 1;
        return;
      }
      if (it->kind == Reference && it->id > 0 && it->id < d->size &&
          it->gen == d->xref[it->id].gen && (!i || canvas->layers[it->id])) {
        canvas->layers[it->id] = states[i];
      }
    }
  }
  canvas->intent = get(d, config, "Intent");
  apply_usage(canvas, get(d, config, "AS"), scale);
}

/* Resolve intent once per referenced group. Ignored operands must not
 * satisfy AnyOn or become false under Not. */
static int layer_on(Canvas *canvas, Node *group) {
  if (!group || group->id < 0 || group->id >= canvas->d->size) {
    return 0;
  }
  unsigned char *state = &canvas->layers[group->id];
  if (*state == LayerOn || *state == LayerOff) {
    Node *intent = get(canvas->d, group, "Intent");
    *state = !matches_intent(canvas->d, canvas->intent, intent) ? Ignored
             : *state == LayerOn                                ? CheckedOn
                                                                : CheckedOff;
  }
  return *state == Ignored ? Ignored : *state != CheckedOff;
}

static int expression(Canvas *canvas, Node *v, int depth) {
  Document *d = canvas->d;
  if (!v || depth > 32 || ++d->work > 5000000) {
    return -1;
  }
  if (v->kind == Dict && named(get(d, v, "Type"), "OCG")) {
    return layer_on(canvas, v);
  }
  if (v->kind != Array || v->count < 2) {
    return -1;
  }
  Node *op = at(d, v, 0);
  int negate = named(op, "Not"), all = named(op, "And");
  if (negate ? v->count != 2 : !all && !named(op, "Or")) {
    return -1;
  }
  int used = 0;
  for (Node *it = v->first->next; it; it = it->next) {
    int value = expression(canvas, resolve(d, it), depth + 1);
    if (value < 0) {
      return -1;
    }
    if (value == Ignored) {
      continue;
    }
    used = 1;
    if (negate) {
      return !value;
    }
    if (value != all) {
      return value;
    }
  }
  return used ? all : Ignored;
}

static int visible(Canvas *canvas, Node *oc) {
  if (!oc || !canvas->layers) {
    return 1;
  }
  Document *d = canvas->d;
  Node *type = get(d, oc, "Type");
  if (named(type, "OCG")) {
    return layer_on(canvas, oc);
  }
  if (!named(type, "OCMD")) {
    return 1;
  }
  Node *ve = get(d, oc, "VE");
  if (ve) {
    return expression(canvas, ve, 0) > 0;
  }
  Node *groups = get(d, oc, "OCGs"), *policy = get(d, oc, "P");
  if (!groups || groups->kind == Null || (groups->kind == Array && !groups->count)) {
    return 1;
  }
  int all = named(policy, "AllOn") || named(policy, "AllOff");
  int off = named(policy, "AnyOff") || named(policy, "AllOff");
  int used = 0, array = groups->kind == Array;
  for (Node *it = array ? groups->first : groups; it; it = array ? it->next : NULL) {
    if (++d->work > 5000000) {
      d->error = 1;
      return 0;
    }
    int value = layer_on(canvas, resolve(d, it));
    if (value == Ignored) {
      continue;
    }
    used = 1;
    int match = value != off;
    if (match != all) {
      return match;
    }
  }
  return !used || all;
}

static void color(Color *c, double *v, int n) {
  c->components = n;
  for (int j = 0; j < 3; j++) {
    c->rgb[j] = unit(n == 1 ? v[0] : n == 4 ? 1 - v[j] - v[3] : v[j]);
  }
}

static int components(Node *v) {
  return named(v, "DeviceRGB") || named(v, "RGB")     ? 3
         : named(v, "DeviceCMYK") || named(v, "CMYK") ? 4
                                                      : 1;
}

static int device_channels(Document *d, Node *space) {
  if (space && space->kind == Array && space->count == 1) {
    space = at(d, space, 0);
  }
  if (named(space, "DeviceGray") || named(space, "G")) {
    return 1;
  }
  int n = components(space);
  return n == 1 ? 0 : n;
}

static int exact_numbers(Document *d, Node *array, double *out, int n) {
  return array && array->count == n && numbers(d, array, out, n);
}

/* PDF matrices list the XYZ column for each input component. Compose
 * Bradford source-white adaptation and XYZ D65 to linear sRGB once. */
static int calibration(Document *d, Node *space, Palette *palette) {
  Node *family = at(d, space, 0), *dict = at(d, space, 1);
  int lab = named(family, "Lab");
  int n = named(family, "CalGray") ? 1 : (lab || named(family, "CalRGB")) ? 3 : 0;
  if (!n || !dict || dict->kind != Dict) {
    return 0;
  }
  double white[3], black[3], gamma[3] = {1, 1, 1};
  double matrix[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  Node *bp = get(d, dict, "BlackPoint"), *g = get(d, dict, "Gamma"),
       *m = get(d, dict, "Matrix");
  if (!exact_numbers(d, get(d, dict, "WhitePoint"), white, 3) || white[0] <= 0 ||
      white[1] != 1 || white[2] <= 0 ||
      (bp && (!exact_numbers(d, bp, black, 3) || black[0] || black[1] || black[2]))) {
    return 0;
  }
  double limits[6] = {0, 100, -100, 100, -100, 100};
  if (lab) {
    Node *range = get(d, dict, "Range");
    if (range && (!exact_numbers(d, range, limits + 2, 4) || limits[2] > limits[3] ||
                  limits[4] > limits[5])) {
      return 0;
    }
    /* Inverse Lab returns XYZ relative to the declared reference white. */
    matrix[0] = white[0];
    matrix[8] = white[2];
  } else if (n == 1) {
    gamma[0] = num(g, g ? 0 : 1);
  } else if ((g && !exact_numbers(d, g, gamma, 3)) ||
             (m && !exact_numbers(d, m, matrix, 9))) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    if (gamma[i] <= 0) {
      return 0;
    }
  }
  Calibration *cal = reserve(d, sizeof *cal);
  if (!cal) {
    return 0;
  }
  cal->lab = lab;
  cal->gray = n == 1;
  memcpy(cal->limits, limits, sizeof limits);
  memcpy(cal->gamma, gamma, sizeof gamma);
  palette->cal = cal;
  if (n == 1) {
    /* A neutral scaled by the source white adapts to the same D65 level. */
    return 1;
  }
  static const double d65[3] = {.950455927052, 1, 1.089057750760};
  static const double cone[3][3] = {
      {.8951, .2664, -.1614}, {-.7502, 1.7135, .0367}, {.0389, -.0685, 1.0296}};
  static const double xyz[3][3] = {{.9869929055, -.1470542564, .1599626517},
                                   {.4323052697, .5183602715, .0492912282},
                                   {-.0085286646, .0400428217, .9684866958}};
  static const double rgb[3][3] = {{3.2409699419, -1.5373831776, -.4986107603},
                                   {-.9692436363, 1.8759675015, .0415550574},
                                   {.0556300797, -.2039769589, 1.0569715142}};
  for (int k = 0; k < 3; k++) {
    double src = 0, dst = 0;
    for (int j = 0; j < 3; j++) {
      src += cone[k][j] * white[j];
      dst += cone[k][j] * d65[j];
    }
    if (src <= 1e-12) {
      palette->cal = NULL;
      return 0;
    }
    for (int channel = 0; channel < 3; channel++) {
      double weight = 0;
      for (int j = 0; j < 3; j++) {
        weight += rgb[channel][j] * xyz[j][k];
      }
      for (int input = 0; input < 3; input++) {
        for (int j = 0; j < 3; j++) {
          cal->linear[channel][input] +=
              weight * (dst / src) * cone[k][j] * matrix[3 * input + j];
        }
      }
    }
  }
  return 3;
}

static double srgb(double linear) {
  double x = unit(linear);
  return x <= .0031308 ? 12.92 * x : 1.055 * pow(x, 1. / 2.4) - .055;
}

static double lab_inverse(double t) {
  return t > 6. / 29 ? t * t * t : (108. / 841) * (t - 4. / 29);
}

/* The calibrated space determines sample width, even when the source is
 * an index or tint. CalGray has one component. Lab and CalRGB have three. */
static void calibrated_color(Color *c, const Calibration *cal, const double *v) {
  if (cal->gray) {
    c->rgb[0] = c->rgb[1] = c->rgb[2] = srgb(pow(unit(v[0]), cal->gamma[0]));
    return;
  }
  double input[3];
  if (cal->lab) {
    const double *r = cal->limits;
    double y = (fmin(100, fmax(0, v[0])) + 16) / 116;
    double a = fmin(r[3], fmax(r[2], v[1]));
    double b = fmin(r[5], fmax(r[4], v[2]));
    input[0] = lab_inverse(y + a / 500);
    input[1] = lab_inverse(y);
    input[2] = lab_inverse(y - b / 200);
  } else {
    for (int i = 0; i < 3; i++) {
      input[i] = pow(unit(v[i]), cal->gamma[i]);
    }
  }
  for (int j = 0; j < 3; j++) {
    const double *row = cal->linear[j];
    c->rgb[j] = srgb(row[0] * input[0] + row[1] * input[1] + row[2] * input[2]);
  }
}

/* Compile the straight-line affine subset of calculator functions once.
 * Each stack entry represents offset + slope * tint. Reject operations
 * outside this subset, including products of two varying quantities. */
static int calculator(Document *d, Node *fn, PdfFunction *t) {
  Cursor c = payload(d, fn);
  if (!c.p) {
    return 0;
  }
  skip(&c);
  if (c.p == c.end || *c.p++ != '{') {
    return 0;
  }
  Affine stack[32] = {{0, 1}};
  int n = 1;
  for (int step = 0; step < 256; step++) {
    skip(&c);
    if (c.p == c.end) {
      return 0;
    }
    if (*c.p == '}') {
      c.p++;
      skip(&c);
      if (c.p != c.end || n != t->channels) {
        return 0;
      }
      memcpy(t->output, stack, n * sizeof *stack);
      return 1;
    }
    int subtract = 0;
    if (n && n < 32 && accept(&c, "dup")) {
      stack[n] = stack[n - 1];
      n++;
    } else if (n && accept(&c, "pop")) {
      n--;
    } else if (n >= 2 && accept(&c, "exch")) {
      Affine a = stack[n - 2];
      stack[n - 2] = stack[n - 1];
      stack[n - 1] = a;
    } else if (n >= 2 && accept(&c, "roll")) {
      Affine j = stack[--n], k = stack[--n];
      if (j.slope || k.slope || k.offset < 1 || k.offset > n ||
          trunc(k.offset) != k.offset || trunc(j.offset) != j.offset) {
        return 0;
      }
      int count = (int)k.offset, shift = (int)fmod(j.offset, count);
      Affine copy[32];
      memcpy(copy, stack + n - count, count * sizeof *stack);
      for (int i = 0; i < count; i++) {
        stack[n - count + (i + shift + count) % count] = copy[i];
      }
    } else if (n >= 2 && accept(&c, "mul")) {
      Affine b = stack[--n], *a = &stack[n - 1];
      if (a->slope && b.slope) {
        return 0;
      }
      a->slope = a->slope * b.offset + a->offset * b.slope;
      a->offset *= b.offset;
    } else if (n >= 2 && (accept(&c, "add") || (subtract = accept(&c, "sub")))) {
      double sign = subtract ? -1 : 1;
      Affine b = stack[--n];
      stack[n - 1].slope += sign * b.slope;
      stack[n - 1].offset += sign * b.offset;
    } else {
      if (n == 32 || !strchr("+-.0123456789", *c.p)) {
        return 0;
      }
      Node *v = parse(d, &c, 0, 1);
      if (!numeric(v)) {
        return 0;
      }
      stack[n++] = (Affine){v->number, 0};
    }
    if (n && (!isfinite(stack[n - 1].offset) || !isfinite(stack[n - 1].slope))) {
      return 0;
    }
  }
  return 0;
}

/* Type 0 with one input. Entries are contiguous across component and
 * byte boundaries, including the two 12-bit values in each three bytes. */
static int sampled_function(Document *d, Node *fn, PdfFunction *t) {
  Node *size = get(d, fn, "Size"), *order = get(d, fn, "Order"),
       *encode = get(d, fn, "Encode"), *decode = get(d, fn, "Decode");
  int bits = whole(get(d, fn, "BitsPerSample"), 0);
  int count = whole(at(d, size, 0), 0);
  if (count < 1 || count > 16777216 || size->count != 1 ||
      t->domain[0] == t->domain[1] || (order && whole(order, 0) != 1) ||
      (bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 12 && bits != 16 &&
       bits != 24 && bits != 32)) {
    return 0;
  }
  t->encode[1] = count - 1;
  memcpy(t->decode, t->range, sizeof t->decode);
  if ((encode && !exact_numbers(d, encode, t->encode, 2)) ||
      (decode && !exact_numbers(d, decode, t->decode, 2 * t->channels))) {
    return 0;
  }
  Cursor data = payload(d, fn);
  size_t required = ((size_t)count * t->channels * bits + 7) / 8;
  if (!data.p || required > (size_t)(data.end - data.p)) {
    return 0;
  }
  t->samples = data.p;
  t->size = count;
  t->bits = bits;
  t->maximum = ldexp(1., bits) - 1;
  return 1;
}

static uint32_t packed_bits(const unsigned char *data, size_t bit, int bits) {
  uint32_t value = 0;
  for (int remaining = bits; remaining;) {
    int available = 8 - bit % 8, take = remaining < available ? remaining : available;
    value =
        (value << take) | ((data[bit / 8] >> (available - take)) & ((1u << take) - 1));
    bit += take;
    remaining -= take;
  }
  return value;
}

static double table_value(const PdfFunction *t, int index, int component) {
  size_t bit = (size_t)(index * t->channels + component) * t->bits;
  return packed_bits(t->samples, bit, t->bits) / t->maximum;
}

/* A function tree can contain shared indirect objects. Bound both depth
 * and total expanded nodes so cycles and repeated references stay finite. */
static PdfFunction *function_node(Document *d, Node *fn, int n, int depth,
                                  int *remaining) {
  if (depth > 12 || *remaining <= 0) {
    return NULL;
  }
  (*remaining)--;
  int kind = whole(get(d, fn, "FunctionType"), -1);
  if (!n || (kind != 0 && kind != 2 && kind != 3 && kind != 4)) {
    return NULL;
  }
  PdfFunction *t = reserve(d, sizeof *t);
  if (!t || !exact_numbers(d, get(d, fn, "Domain"), t->domain, 2) ||
      t->domain[0] > t->domain[1]) {
    return NULL;
  }
  t->channels = n;
  Node *range = get(d, fn, "Range");
  if (range || kind == 0 || kind == 4) {
    if (!exact_numbers(d, range, t->range, 2 * n)) {
      return NULL;
    }
    for (int i = 0; i < n; i++) {
      if (t->range[2 * i] > t->range[2 * i + 1]) {
        return NULL;
      }
    }
    t->clipped = 1;
  }
  if (kind == 0) {
    return sampled_function(d, fn, t) ? t : NULL;
  }
  if (kind == 3) {
    Node *list = get(d, fn, "Functions");
    if (!list || list->kind != Array || !list->count || list->count > *remaining) {
      return NULL;
    }
    int count = list->count;
    t->parts = count;
    t->bounds = reserve(d, (count + 1) * sizeof(double));
    t->mapping = reserve(d, 2 * count * sizeof(double));
    t->children = reserve(d, count * sizeof *t->children);
    if (!t->bounds || !t->mapping || !t->children ||
        !exact_numbers(d, get(d, fn, "Bounds"), t->bounds + 1, count - 1) ||
        !exact_numbers(d, get(d, fn, "Encode"), t->mapping, 2 * count)) {
      return NULL;
    }
    t->bounds[0] = t->domain[0];
    t->bounds[count] = t->domain[1];
    Node *item = list->first;
    for (int i = 0; i < count; i++, item = item->next) {
      if (t->bounds[i] >= t->bounds[i + 1]) {
        return NULL;
      }
      t->children[i] = function_node(d, resolve(d, item), n, depth + 1, remaining);
      if (!t->children[i]) {
        return NULL;
      }
      t->children[i]->parent = t;
    }
    return t;
  }
  if (kind == 4) {
    t->power = 1;
    if (!calculator(d, fn, t)) {
      return NULL;
    }
  } else {
    double start[4] = {0}, end[4] = {1};
    Node *a = get(d, fn, "C0"), *b = get(d, fn, "C1"), *power = get(d, fn, "N");
    if (!numeric(power) || (power->number < 0 && t->domain[0] <= 0) ||
        t->domain[0] < 0 || ((a || n != 1) && !exact_numbers(d, a, start, n)) ||
        ((b || n != 1) && !exact_numbers(d, b, end, n))) {
      return NULL;
    }
    t->power = power->number;
    for (int i = 0; i < n; i++) {
      t->output[i] = (Affine){start[i], end[i] - start[i]};
    }
  }
  return t;
}

static PdfFunction *read_function(Document *d, Node *fn, int n) {
  int remaining = 1024;
  return function_node(d, fn, n, 0, &remaining);
}

static int separation(Document *d, Node *space, Palette *palette) {
  Node *name = at(d, space, 1), *base = at(d, space, 2), *fn = at(d, space, 3);
  if (!name || name->kind != Name) {
    return 0;
  }
  if (named(name, "None")) {
    palette->nonmarking = 1;
    return 1;
  }
  Palette alt = {0};
  int n = base && base->kind == Array && base->count == 2 ? calibration(d, base, &alt)
                                                          : device_channels(d, base);
  PdfFunction *t = n ? read_function(d, fn, n) : NULL;
  if (!t) {
    return 0;
  }
  t->cal = alt.cal;
  palette->tint = t;
  return 1;
}

/* Half-open intervals select the next function at an interior bound.
 * The upper endpoint belongs to the last interval. */
static int function_part(const PdfFunction *t, double x) {
  int lo = 0, hi = t->parts;
  while (hi - lo > 1) {
    int mid = (lo + hi) / 2;
    if (x < t->bounds[mid]) {
      hi = mid;
    } else {
      lo = mid;
    }
  }
  return lo;
}

static double mapped_input(const PdfFunction *t, int i, double x) {
  const double *b = t->bounds + i, *e = t->mapping + 2 * i;
  if (x <= b[0]) {
    return e[0];
  }
  if (x >= b[1]) {
    return e[1];
  }
  return e[0] + (x - b[0]) / (b[1] - b[0]) * (e[1] - e[0]);
}

static void clip_output(const PdfFunction *t, double *v) {
  if (t->clipped) {
    for (int i = 0; i < t->channels; i++) {
      v[i] = fmin(t->range[2 * i + 1], fmax(t->range[2 * i], v[i]));
    }
  }
}

static void evaluate_function(const PdfFunction *t, double sample, double *v) {
  double x = fmin(t->domain[1], fmax(t->domain[0], sample));
  if (t->parts) {
    int i = function_part(t, x);
    evaluate_function(t->children[i], mapped_input(t, i, x), v);
    clip_output(t, v);
    return;
  }
  int lo = 0, hi = 0;
  if (t->samples) {
    double fraction = (x - t->domain[0]) / (t->domain[1] - t->domain[0]);
    x = fmin(t->size - 1,
             fmax(0, t->encode[0] + fraction * (t->encode[1] - t->encode[0])));
    lo = (int)x;
    hi = lo + 1 < t->size ? lo + 1 : lo;
    x -= lo;
  } else if (t->power != 1) {
    x = pow(x, t->power);
  }
  for (int i = 0; i < t->channels; i++) {
    if (t->samples) {
      double a = table_value(t, lo, i), b = table_value(t, hi, i);
      const double *r = t->decode + 2 * i;
      v[i] = r[0] + (a + x * (b - a)) * (r[1] - r[0]);
    } else {
      v[i] = t->output[i].offset + x * t->output[i].slope;
    }
  }
  clip_output(t, v);
}

/* Transfer functions operate on device values. This reader has an RGB
 * output device, so the fourth (gray/black) entry is validated but unused. */
static void set_transfer(Painter *p, Node *dict) {
  Canvas *canvas = p->canvas;
  Document *d = canvas->d;
  Node *tr2 = raw_field(d, dict, "TR2");
  Node *spec = tr2 ? resolve(d, tr2) : get(d, dict, "TR");
  if (!spec) {
    return;
  }
  if (named(spec, "Identity") || (tr2 && named(spec, "Default"))) {
    p->s.transfer = NULL;
    return;
  }
  if (spec == canvas->transfer_spec) {
    p->s.transfer = canvas->transfer;
    return;
  }
  int array = spec->kind == Array;
  if (array && spec->count != 4) {
    return;
  }
  Transfer next = {0};
  int remaining = 1024;
  for (int i = 0; i < 4; i++) {
    PdfFunction *fn =
        !array && i ? next.channels[0]
                    : function_node(d, array ? at(d, spec, i) : spec, 1, 0, &remaining);
    if (!fn || fn->domain[0] != 0 || fn->domain[1] != 1) {
      return;
    }
    next.channels[i] = fn;
  }
  Transfer *transfer = reserve(d, sizeof *transfer);
  if (transfer) {
    *transfer = next;
    canvas->transfer_spec = spec;
    canvas->transfer = p->s.transfer = transfer;
  }
}

static unsigned transfer_byte(const Transfer *transfer, int channel, unsigned value) {
  if (transfer->ready) {
    return transfer->table[channel][value];
  }
  double result;
  evaluate_function(transfer->channels[channel], value / 255., &result);
  return (unsigned)round(255 * unit(result));
}

static void source_color(cairo_t *cr, Color c, const Transfer *transfer) {
  if (transfer) {
    for (int j = 0; j < 3; j++) {
      c.rgb[j] = transfer_byte(transfer, j, (unsigned)round(255 * c.rgb[j])) / 255.;
    }
  }
  cairo_set_source_rgba(cr, c.rgb[0], c.rgb[1], c.rgb[2],
                        c.palette.nonmarking ? 0 : c.alpha);
}

/* A surface can revisit the same device byte millions of times. Keep
 * vector-only states cheap and build each table on first raster use. */
static void prepare_transfer(Transfer *transfer) {
  if (!transfer->ready) {
    for (int j = 0; j < 3; j++) {
      for (int i = 0; i < 256; i++) {
        transfer->table[j][i] = transfer_byte(transfer, j, i);
      }
    }
    transfer->ready = 1;
  }
}

static void transfer_surface(cairo_surface_t *surface, Transfer *transfer) {
  prepare_transfer(transfer);
  cairo_surface_flush(surface);
  unsigned char *data = cairo_image_surface_get_data(surface);
  int stride = cairo_image_surface_get_stride(surface);
  int width = cairo_image_surface_get_width(surface);
  int height = cairo_image_surface_get_height(surface);
  for (int y = 0; y < height; y++) {
    uint32_t *row = (uint32_t *)(data + y * stride);
    for (int x = 0; x < width; x++) {
      uint32_t pixel = row[x];
      unsigned alpha = pixel >> 24;
      if (alpha == 255) {
        row[x] = 0xff000000u | (transfer->table[0][(pixel >> 16) & 255] << 16) |
                 (transfer->table[1][(pixel >> 8) & 255] << 8) |
                 transfer->table[2][pixel & 255];
        continue;
      }
      if (!alpha) {
        continue;
      }
      uint32_t out = alpha;
      for (int j = 0; j < 3; j++) {
        unsigned byte = (pixel >> (16 - j * 8)) & 255;
        unsigned value = transfer_byte(transfer, j, (byte * 255 + alpha / 2) / alpha);
        out = (out << 8) | ((value * alpha + 127) / 255);
      }
      row[x] = out;
    }
  }
  cairo_surface_mark_dirty(surface);
}

static void tint_color(Color *c, const PdfFunction *t, double sample) {
  double v[4];
  evaluate_function(t, unit(sample), v);
  if (t->cal) {
    calibrated_color(c, t->cal, v);
  } else {
    color(c, v, t->channels);
  }
  c->components = 1;
}

/* Return the number of source components. Indexed samples address a lookup
 * string or decoded stream, which may contain embedded zero bytes. */
static int color_space(Painter *p, Node *space, Palette *palette, int inline_image) {
  Document *d = p->canvas->d;
  *palette = (Palette){0};
  int n = device_channels(d, space);
  /* G, RGB and CMYK are abbreviations only in inline image dictionaries.
   * A page may use the same names for calibrated resources. */
  if (space && space->kind == Name &&
      (!n || (!inline_image &&
              (named(space, "G") || named(space, "RGB") || named(space, "CMYK"))))) {
    space = get(d, get(d, p->resources, "ColorSpace"), space->str);
    n = device_channels(d, space);
  }
  if (space && space->kind == Array && space->count == 2) {
    return calibration(d, space, palette);
  }
  if (n || !space || space->kind != Array || space->count != 4) {
    return n;
  }
  Node *family = at(d, space, 0);
  if (named(family, "Separation")) {
    int channels = separation(d, space, palette);
    if (!channels) {
      palette->nonmarking = 1;
    }
    return channels;
  }
  if (!named(family, "Indexed") && !named(family, "I")) {
    return 0;
  }
  Node *base = at(d, space, 1);
  int channels = base && base->kind == Array && base->count == 2
                     ? calibration(d, base, palette)
                     : device_channels(d, base);
  int high = whole(at(d, space, 2), -1);
  Node *lookup = at(d, space, 3);
  if (!channels || high < 0 || high > 255 || !lookup) {
    return 0;
  }
  size_t needed = (size_t)(high + 1) * channels;
  const unsigned char *bytes;
  if (lookup->kind == String) {
    if (lookup->len < needed) {
      return 0;
    }
    bytes = (const unsigned char *)lookup->str;
  } else {
    Cursor data = payload(d, lookup);
    if (!data.p || (size_t)(data.end - data.p) < needed) {
      return 0;
    }
    bytes = data.p;
  }
  palette->bytes = bytes;
  palette->high = high;
  palette->channels = channels;
  return 1;
}

static void indexed_color(Color *c, Palette palette, double index) {
  int entry = (int)round(fmin(palette.high, fmax(0, index)));
  const unsigned char *bytes = palette.bytes + entry * palette.channels;
  /* Only Gray, RGB, Lab and CMYK bases reach this lookup. Read exactly
   * the channels belonging to this entry, including the last palette row. */
  double samples[4] = {bytes[0] / 255.};
  if (palette.channels >= 3) {
    samples[1] = bytes[1] / 255.;
    samples[2] = bytes[2] / 255.;
    if (palette.channels == 4) {
      samples[3] = bytes[3] / 255.;
    } else if (palette.cal && palette.cal->lab) {
      for (int i = 0; i < 3; i++) {
        const double *r = palette.cal->limits + 2 * i;
        samples[i] = r[0] + samples[i] * (r[1] - r[0]);
      }
    }
  }
  if (palette.cal) {
    calibrated_color(c, palette.cal, samples);
  } else {
    color(c, samples, palette.channels);
  }
  c->components = 1;
}

static void matrix(cairo_t *cr, double *v) {
  cairo_matrix_t m = {v[0], v[1], v[2], v[3], v[4], v[5]};
  cairo_transform(cr, &m);
}

/* The mask is fixed in device space at gs time. Keep the source locked
 * to its own draw-time transform while applying the saved coverage. */
static void begin_mask(cairo_t *cr, SoftMask *mask) {
  if (mask) {
    cairo_save(cr);
    cairo_push_group_with_content(cr, CAIRO_CONTENT_COLOR_ALPHA);
    cairo_reset_clip(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
  }
}

static void end_mask(cairo_t *cr, SoftMask *mask) {
  if (mask) {
    cairo_pop_group_to_source(cr);
    cairo_identity_matrix(cr);
    cairo_mask_surface(cr, mask->surface, 0, 0);
    cairo_restore(cr);
  }
}

/* Surface device offsets include the origin of a clipped Cairo group. */
static void backdrop_source(cairo_t *cr, cairo_surface_t *backdrop) {
  if (backdrop) {
    cairo_matrix_t ctm;
    cairo_get_matrix(cr, &ctm);
    cairo_identity_matrix(cr);
    cairo_set_source_surface(cr, backdrop, 0, 0);
    cairo_set_matrix(cr, &ctm);
  } else {
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
  }
}

/* The source pattern carries shape (including color keys and unextended
 * shading edges). Constant opacity and soft masks act after knockout. */
static void knockout_pattern(Painter *p, cairo_pattern_t *pattern) {
  if (p->knockout) {
    cairo_t *cr = p->canvas->cr;
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    backdrop_source(cr, p->backdrop);
    cairo_mask(cr, pattern);
    cairo_restore(cr);
  }
}

static void shape(cairo_t *cr, int stroke) {
  if (stroke) {
    cairo_stroke_preserve(cr);
  } else {
    cairo_fill_preserve(cr);
  }
}

static void pattern_source(Painter *p, Color ink);

static void paint_mark(Painter *p, int stroke) {
  if (p->hidden) {
    return;
  }
  State *s = &p->s;
  cairo_t *cr = p->canvas->cr;
  Color ink = stroke ? s->stroke : s->fill;
  if (ink.pattern_space && !ink.pattern) {
    return;
  }
  /* A small path should not allocate and composite a page-sized group.
   * Clip to whole device pixels so the path is still antialiased once. */
  if ((s->mask || ink.pattern) && !stroke) {
    cairo_save(cr);
    cairo_matrix_t ctm;
    cairo_get_matrix(cr, &ctm);
    cairo_identity_matrix(cr);
    double x0, y0, x1, y1;
    cairo_fill_extents(cr, &x0, &y0, &x1, &y1);
    cairo_path_t *path = cairo_copy_path(cr);
    cairo_new_path(cr);
    cairo_rectangle(cr, floor(x0), floor(y0), ceil(x1) - floor(x0),
                    ceil(y1) - floor(y0));
    cairo_clip(cr);
    cairo_append_path(cr, path);
    cairo_path_destroy(path);
    cairo_set_matrix(cr, &ctm);
  }
  if (p->gray) {
    double gray = .30 * ink.rgb[0] + .59 * ink.rgb[1] + .11 * ink.rgb[2];
    ink.rgb[0] = ink.rgb[1] = ink.rgb[2] = round(255 * gray) / 255.;
  }
  int replace = p->knockout && !p->backdrop && !s->mask && !ink.palette.nonmarking;
  if (replace) {
    /* On transparent black every supported blend yields the source.
     * Replace it in one pass to keep antialiasing on the shape boundary. */
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  } else if (p->knockout && !ink.palette.nonmarking) {
    /* A new object's shape replaces earlier siblings, even when its
     * opacity is fractional. Its blend sees the initial group backdrop. */
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    backdrop_source(cr, p->backdrop);
    shape(cr, stroke);
    cairo_restore(cr);
  }
  begin_mask(cr, s->mask);
  if (ink.pattern) {
    pattern_source(p, ink);
  } else {
    source_color(cr, ink, s->transfer);
  }
  shape(cr, stroke);
  end_mask(cr, s->mask);
  if (replace) {
    cairo_restore(cr);
  }
  if ((s->mask || ink.pattern) && !stroke) {
    cairo_restore(cr);
  }
}

static void paint_path(Painter *p, int fill, int stroke, int even) {
  cairo_t *cr = p->canvas->cr;
  if (fill) {
    cairo_set_fill_rule(cr, even ? CAIRO_FILL_RULE_EVEN_ODD : CAIRO_FILL_RULE_WINDING);
    paint_mark(p, 0);
  }
  if (stroke) {
    paint_mark(p, 1);
  }
  if (p->clip) {
    cairo_set_fill_rule(cr, p->clip == 2 ? CAIRO_FILL_RULE_EVEN_ODD
                                         : CAIRO_FILL_RULE_WINDING);
    cairo_clip(cr);
    p->clip = 0;
  }
  cairo_new_path(cr);
}

static void dash(Document *d, cairo_t *cr, Node *list, double phase) {
  if (!list || list->kind != Array || list->count > 128) {
    return;
  }
  double v[128];
  if (!numbers(d, list, v, list->count)) {
    return;
  }
  double sum = 0;
  for (int i = 0; i < list->count; i++) {
    if (v[i] < 0) {
      return;
    }
    sum += v[i];
  }
  if (!list->count || sum > 0) {
    cairo_set_dash(cr, v, list->count, phase);
  }
}

static void set_soft_mask(Painter *p, Node *spec);

static void graphics_state(Painter *p, Node *dict) {
  set_soft_mask(p, get(p->canvas->d, dict, "SMask"));
  set_transfer(p, dict);
  Document *d = p->canvas->d;
  cairo_t *cr = p->canvas->cr;
  Node *v;
  if ((v = get(d, dict, "LW"))) {
    cairo_set_line_width(cr, num(v, 1));
  }
  if ((v = get(d, dict, "LC"))) {
    int n = whole(v, 0);
    if (n >= 0 && n <= 2) {
      cairo_set_line_cap(cr, n);
    }
  }
  if ((v = get(d, dict, "LJ"))) {
    int n = whole(v, 0);
    if (n >= 0 && n <= 2) {
      cairo_set_line_join(cr, n);
    }
  }
  if ((v = get(d, dict, "ML"))) {
    cairo_set_miter_limit(cr, num(v, 10));
  }
  if ((v = get(d, dict, "D"))) {
    dash(d, cr, at(d, v, 0), num(at(d, v, 1), 0));
  }
  if ((v = get(d, dict, "BM"))) {
    cairo_set_operator(cr, named(v, "Multiply") ? CAIRO_OPERATOR_MULTIPLY
                                                : CAIRO_OPERATOR_OVER);
  }
  p->s.fill.alpha = unit(num(get(d, dict, "ca"), p->s.fill.alpha));
  p->s.stroke.alpha = unit(num(get(d, dict, "CA"), p->s.stroke.alpha));
}

static int compare_position(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

/* Keep every change of slope in the sampled table, even if a sample
 * lies between the regular stops used for nonlinear color conversion. */
static int gradient_positions(const PdfFunction *fn, const double *domain,
                              double *points, PdfFunction **tables, int n) {
  int count = 0;
  for (int i = 0; i <= 64; i++) {
    points[count++] = i / 64.;
  }
  double span = domain[1] - domain[0];
  if (!span || !fn->samples) {
    return count;
  }
  for (int i = 0; i < 2; i++) {
    double x = (fn->domain[i] - domain[0]) / span;
    if (x > 0 && x < 1) {
      points[count++] = x;
    }
  }
  double scale = fn->encode[1] - fn->encode[0];
  if (scale) {
    for (int i = 0; i < fn->size; i++) {
      /* Inside a flat run only its endpoints matter. Check every channel
       * so a knot in one table cannot be lost to a plateau in another. */
      if (tables && i && i + 1 < fn->size) {
        int j = 0;
        for (; j < n; j++) {
          const unsigned char *v = tables[j]->samples + i;
          if (v[-1] != v[0] || v[0] != v[1]) {
            break;
          }
        }
        if (j == n) {
          continue;
        }
      }
      double u = (i - fn->encode[0]) / scale;
      double x =
          (fn->domain[0] + u * (fn->domain[1] - fn->domain[0]) - domain[0]) / span;
      if (u > 0 && u < 1 && x > 0 && x < 1) {
        points[count++] = x;
      }
    }
  }
  qsort(points, count, sizeof *points, compare_position);
  return count;
}

typedef struct ComponentStop ComponentStop;

struct ComponentStop {
  double position, value;
  ComponentStop *next;
};

typedef struct {
  Document *d;
  cairo_pattern_t *pattern;
  Palette space;
  int remaining;
  ComponentStop **tail;
} Gradient;

static Color shading_color(const Palette *space, double *values, int channels) {
  Color stop = {0};
  if (space->tint) {
    tint_color(&stop, space->tint, values[0]);
  } else if (space->cal) {
    calibrated_color(&stop, space->cal, values);
  } else {
    color(&stop, values, channels);
  }
  return stop;
}

static void gradient_color(Gradient *g, double pos, double *values, int channels) {
  Color stop = shading_color(&g->space, values, channels);
  cairo_pattern_add_color_stop_rgb(g->pattern, pos, stop.rgb[0], stop.rgb[1],
                                   stop.rgb[2]);
}

static void gradient_stop(Gradient *g, const PdfFunction *fn, double pos,
                          double input) {
  double values[4];
  evaluate_function(fn, input, values);
  for (const PdfFunction *p = fn->parent; p; p = p->parent) {
    clip_output(p, values);
  }
  if (!g->tail) {
    gradient_color(g, pos, values, fn->channels);
    return;
  }
  ComponentStop *point = reserve(g->d, sizeof *point);
  if (point) {
    *point = (ComponentStop){pos, values[0], NULL};
    *g->tail = point;
    g->tail = &point->next;
  }
}

/* Equal endpoints alone cannot prove that a sampled or stitched function
 * is constant. For affine outputs every channel must have zero slope. */
static int constant_output(const PdfFunction *fn) {
  if (fn->parts || fn->samples) {
    return 0;
  }
  for (int i = 0; i < fn->channels; i++) {
    if (fn->output[i].slope != 0) {
      return 0;
    }
  }
  return 1;
}

/* Emit adjacent intervals separately. Two stops at the same position
 * preserve a discontinuity instead of blending across the join. */
static int gradient_interval(Gradient *g, const PdfFunction *fn, double start,
                             double end, double a, double b) {
  if (g->remaining < 2 || fn->size > 4096) {
    return 0;
  }
  if (a == b || start == end || constant_output(fn)) {
    gradient_stop(g, fn, start, a);
    gradient_stop(g, fn, end, b);
    g->remaining -= 2;
    return 1;
  }
  if (fn->parts) {
    double low = fmin(fn->domain[1], fmax(fn->domain[0], a));
    double high = fmin(fn->domain[1], fmax(fn->domain[0], b));
    if (low == high) {
      return gradient_interval(g, fn, start, end, low, low);
    }
    if (low != a || high != b) {
      double x = start + (low - a) / (b - a) * (end - start),
             y = start + (high - a) / (b - a) * (end - start);
      if (low != a) {
        gradient_stop(g, fn, start, low);
        g->remaining--;
      }
      if (!gradient_interval(g, fn, x, y, low, high)) {
        return 0;
      }
      if (high != b) {
        if (!g->remaining) {
          return 0;
        }
        gradient_stop(g, fn, end, high);
        g->remaining--;
      }
      return 1;
    }
    int first = function_part(fn, a), last = function_part(fn, b),
        step = b > a ? 1 : -1;
    double from = a, x = start;
    for (int i = first;; i += step) {
      double to = i == last ? b : fn->bounds[step > 0 ? i + 1 : i];
      double y = i == last ? end : start + (to - a) / (b - a) * (end - start);
      /* Cairo's raster gradient coordinates have 16 fractional bits.
       * In a descending interval the preceding stop owns the join, so
       * begin the next color at the first representable point past it. */
      if (step < 0 && i != last) {
        y = fmin(end, (floor(y * 65536. + 1e-9) + 1) / 65536.);
      }
      if (!gradient_interval(g, fn->children[i], x, y, mapped_input(fn, i, from),
                             mapped_input(fn, i, to))) {
        return 0;
      }
      if (i == last) {
        break;
      }
      from = to;
      x = y;
    }
    return 1;
  }
  double regular[65], domain[2] = {a, b};
  double *positions =
      fn->samples ? reserve(g->d, (67 + fn->size) * sizeof(double)) : regular;
  if (!positions) {
    return 0;
  }
  int count = gradient_positions(fn, domain, positions, NULL, 0);
  if (count > g->remaining) {
    return 0;
  }
  g->remaining -= count;
  for (int i = 0; i < count; i++) {
    double x = positions[i];
    if (i && x == positions[i - 1]) {
      continue;
    }
    gradient_stop(g, fn, x == 1 ? end : start + x * (end - start),
                  x == 1 ? b : a + x * (b - a));
  }
  return 1;
}

/* Matching sample grids need one sort and no intermediate stop lists. */
static int same_grid(PdfFunction **tables, int n) {
  const PdfFunction *first = tables[0];
  for (int i = 0; i < n; i++) {
    const PdfFunction *t = tables[i];
    if (!t->samples || t->bits != 8 || t->size != first->size ||
        t->domain[0] != first->domain[0] || t->domain[1] != first->domain[1] ||
        t->encode[0] != first->encode[0] || t->encode[1] != first->encode[1]) {
      return 0;
    }
  }
  return 1;
}

static int sampled_components(Gradient *g, PdfFunction **tables, int n,
                              const double *domain) {
  int size = tables[0]->size;
  if (size > 4096) {
    return 0;
  }
  double *points = reserve(g->d, (67 + size) * sizeof(double));
  if (!points) {
    return 0;
  }
  int count = gradient_positions(tables[0], domain, points, tables, n);
  for (int i = 0; i < count; i++) {
    double x = points[i], values[4];
    if (i && x == points[i - 1]) {
      continue;
    }
    double input = x == 1 ? domain[1] : domain[0] + x * (domain[1] - domain[0]);
    for (int j = 0; j < n; j++) {
      evaluate_function(tables[j], input, values + j);
    }
    gradient_color(g, x, values, n);
  }
  return 1;
}

/* Merge the component grids before color conversion. At a hard join, emit
 * both sides at the same position, changing all affected channels together. */
static int gradient_functions(Gradient *g, Node *spec, int n, const double *domain) {
  if (!spec || spec->kind != Array) {
    PdfFunction *fn = read_function(g->d, spec, n);
    return fn && gradient_interval(g, fn, 0, 1, domain[0], domain[1]);
  }
  if (spec->count != n) {
    return 0;
  }
  int remaining = 1024;
  ComponentStop *next[4] = {0};
  Gradient collector = *g;
  PdfFunction *functions[4];
  for (int i = 0; i < n; i++) {
    functions[i] = function_node(g->d, at(g->d, spec, i), 1, 0, &remaining);
    if (!functions[i]) {
      return 0;
    }
  }
  if (same_grid(functions, n)) {
    return sampled_components(g, functions, n, domain);
  }
  for (int i = 0; i < n; i++) {
    collector.tail = &next[i];
    if (!gradient_interval(&collector, functions[i], 0, 1, domain[0], domain[1]) ||
        g->d->error) {
      return 0;
    }
  }
  for (;;) {
    double pos = 2;
    for (int i = 0; i < n; i++) {
      if (next[i] && next[i]->position < pos) {
        pos = next[i]->position;
      }
    }
    if (pos > 1) {
      return 1;
    }
    double left[4], right[4];
    int jump = 0;
    for (int i = 0; i < n; i++) {
      if (next[i] && next[i]->position == pos) {
        left[i] = next[i]->value;
        do {
          right[i] = next[i]->value;
          next[i] = next[i]->next;
        } while (next[i] && next[i]->position == pos);
        jump |= left[i] != right[i];
      } else {
        evaluate_function(functions[i], domain[0] + pos * (domain[1] - domain[0]),
                          left + i);
        right[i] = left[i];
      }
    }
    gradient_color(g, pos, left, n);
    if (jump) {
      gradient_color(g, pos, right, n);
    }
  }
}

static cairo_pattern_t *build_gradient(Painter *p, Node *v, int kind) {
  Document *d = p->canvas->d;
  double xy[6], domain[2] = {0, 1};
  Node *interval = get(d, v, "Domain");
  if ((kind != 2 && kind != 3) ||
      !exact_numbers(d, get(d, v, "Coords"), xy, kind == 2 ? 4 : 6) ||
      (kind == 3 && (xy[2] < 0 || xy[5] < 0)) ||
      (interval && !exact_numbers(d, interval, domain, 2))) {
    return NULL;
  }
  Palette space;
  int n = color_space(p, get(d, v, "ColorSpace"), &space, 0);
  if (!n || space.bytes || space.nonmarking) {
    return NULL;
  }
  cairo_pattern_t *gradient =
      kind == 2 ? cairo_pattern_create_linear(xy[0], xy[1], xy[2], xy[3])
                : cairo_pattern_create_radial(xy[0], xy[1], xy[2], xy[3], xy[4], xy[5]);
  Node *ext = get(d, v, "Extend"), *left = at(d, ext, 0), *right = at(d, ext, 1);
  int start = left && left->kind == Boolean && left->number;
  int end = right && right->kind == Boolean && right->number;
  /* Cairo pads both ends. A coincident transparent stop on the outside
   * of an unextended endpoint keeps the color ramp itself opaque. */
  cairo_pattern_set_extend(gradient,
                           start || end ? CAIRO_EXTEND_PAD : CAIRO_EXTEND_NONE);
  if (!start && end) {
    cairo_pattern_add_color_stop_rgba(gradient, 0, 0, 0, 0, 0);
  }
  Gradient g = {d, gradient, space, 65536, NULL};
  if (!gradient_functions(&g, get(d, v, "Function"), n, domain)) {
    cairo_pattern_destroy(gradient);
    return NULL;
  }
  if (start && !end) {
    cairo_pattern_add_color_stop_rgba(gradient, 1, 0, 0, 0, 0);
  }
  return gradient;
}

static uint32_t opaque_pixel(const Color *c) {
  uint32_t pixel = 255;
  for (int j = 0; j < 3; j++) {
    pixel = (pixel << 8) | (unsigned)round(255 * c->rgb[j]);
  }
  return pixel;
}

typedef struct {
  double x, y, value[4];
} MeshVertex;

typedef struct {
  Canvas *canvas;
  int width, height, stride, channels, inputs, functions;
  uint32_t *pixels;
  Palette space;
  PdfFunction *fn[4];
} TriangleMesh;

/* Interpolate in the declared space. For a function-based mesh the vertex
 * holds a scalar, and the function acts on the interpolated sample. */
static uint32_t mesh_color(const TriangleMesh *m, double *v) {
  if (m->functions) {
    double t = v[0];
    for (int i = 0; i < m->functions; i++) {
      evaluate_function(m->fn[i], t, v + i);
    }
  }
  Color c = shading_color(&m->space, v, m->channels);
  return opaque_pixel(&c);
}

/* Clip a scanline to the half-plane weight(x) >= 0. Only the covered
 * interval needs interpolation. Include ties on both sides of a shared edge. */
static int mesh_span(double weight, double slope, double *lo, double *hi) {
  weight += 1e-12;
  if (slope > 0) {
    *lo = fmax(*lo, -weight / slope);
  } else if (slope < 0) {
    *hi = fmin(*hi, -weight / slope);
  } else if (weight < 0) {
    return 0;
  }
  return *lo <= *hi;
}

/* Render a whole mesh into one transparent source. Shared edges are written
 * once in the final composite, even under opacity or a soft mask. */
static int mesh_triangle(TriangleMesh *m, const MeshVertex *a, const MeshVertex *b,
                         const MeshVertex *c) {
  double bx = b->x - a->x, by = b->y - a->y, cx = c->x - a->x, cy = c->y - a->y;
  double det = bx * cy - by * cx;
  if (!isfinite(det)) {
    return 0;
  }
  if (!det) {
    return 1;
  }
  double left = fmin(a->x, fmin(b->x, c->x)), right = fmax(a->x, fmax(b->x, c->x));
  double top = fmin(a->y, fmin(b->y, c->y)), bottom = fmax(a->y, fmax(b->y, c->y));
  if (right <= 0 || bottom <= 0 || left >= m->width || top >= m->height) {
    return 1;
  }
  int x0 = fmax(0, left), y0 = fmax(0, top), x1 = ceil(fmin(m->width, right)),
      y1 = ceil(fmin(m->height, bottom));
  m->canvas->mesh_work += (size_t)(x1 - x0) * (y1 - y0);
  if (m->canvas->mesh_work > 134217728) {
    return 0;
  }
  double du = cy / det, dv = -by / det;
  if (!isfinite(du) || !isfinite(dv)) {
    return 0;
  }
  int rgb = m->channels == 3 && !m->functions && !m->space.cal;
  double db[4], dc[4], step[4];
  for (int i = 0; i < m->inputs; i++) {
    db[i] = b->value[i] - a->value[i];
    dc[i] = c->value[i] - a->value[i];
    step[i] = du * db[i] + dv * dc[i];
    if (!isfinite(step[i])) {
      return 0;
    }
    if (a->value[i] < 0 || a->value[i] > 1 || b->value[i] < 0 || b->value[i] > 1 ||
        c->value[i] < 0 || c->value[i] > 1) {
      rgb = 0;
    }
  }
  for (int y = y0; y < y1; y++) {
    uint32_t *row = m->pixels + y * m->stride;
    double dx = x0 + .5 - a->x, dy = y + .5 - a->y;
    double u = (dx * cy - dy * cx) / det, v = (dy * bx - dx * by) / det;
    double lo = 0, hi = x1 - x0 - 1;
    if (!isfinite(u) || !isfinite(v) || !mesh_span(u, du, &lo, &hi) ||
        !mesh_span(v, dv, &lo, &hi) || !mesh_span(1 - u - v, -du - dv, &lo, &hi)) {
      continue;
    }
    int first = ceil(lo), last = floor(hi);
    if (first > last) {
      continue;
    }
    double start[4];
    for (int i = 0; i < m->inputs; i++) {
      start[i] = a->value[i] + (u + first * du) * db[i] + (v + first * dv) * dc[i];
    }
    row += x0 + first;
    if (rgb) {
      /* Guard against cancellation in nearly singular transforms. */
      for (int i = 0; i < 3; i++) {
        double end = start[i] + (last - first) * step[i];
        if (!(start[i] >= -.001 && start[i] <= 1.001 && end >= -.001 && end <= 1.001)) {
          return 0;
        }
      }
      /* Each channel is affine across the span. The three vertex colors
       * bound the result, so in-gamut RGB needs no per-pixel conversion. */
      for (int x = 0; x <= last - first; x++) {
        unsigned r = 255 * (start[0] + x * step[0]) + .5;
        unsigned g = 255 * (start[1] + x * step[1]) + .5;
        unsigned blue = 255 * (start[2] + x * step[2]) + .5;
        row[x] = 0xff000000u | (r << 16) | (g << 8) | blue;
      }
    } else {
      for (int x = 0; x <= last - first; x++) {
        double values[4];
        for (int i = 0; i < m->inputs; i++) {
          values[i] = start[i] + x * step[i];
        }
        row[x] = mesh_color(m, values);
      }
    }
  }
  return 1;
}

static int mesh_width(int bits) {
  return bits == 1 || bits == 2 || bits == 4 || bits == 8 || bits == 12 || bits == 16;
}

typedef struct {
  double xy[2][16], color[4][4];
} MeshPatch;

typedef struct {
  int points, coord, comp, flags, inputs;
  const double *decode, *scale;
  const cairo_matrix_t *matrix;
} PatchFormat;

/* PDF walks the perimeter first, then the four interior poles. Store
 * columns consecutively so the low index is the vertical parameter v. */
static int read_patch(Cursor *data, const PatchFormat *f, MeshPatch *out,
                      const MeshPatch *prev) {
  static const int order[] = {0, 1, 2, 3, 7, 11, 15, 14, 13, 12, 8, 4, 5, 6, 10, 9};
  int flag = packed_bits(data->p, 0, f->flags) & 3;
  if (flag && !prev) {
    return 0;
  }
  int first = flag ? 4 : 0, corner = flag ? 2 : 0;
  int bytes = (f->flags + 2 * f->coord * (f->points - first) +
               f->comp * f->inputs * (4 - corner) + 7) /
              8;
  if (data->end - data->p < bytes) {
    return 0;
  }
  if (flag) {
    for (int j = 0; j < 4; j++) {
      int source = order[(3 * flag + j) % 12];
      for (int k = 0; k < 2; k++) {
        out->xy[k][j] = prev->xy[k][source];
      }
    }
    for (int j = 0; j < 2; j++) {
      memcpy(out->color[j], prev->color[(flag + j) % 4], sizeof out->color[j]);
    }
  }
  int bit = f->flags;
  for (int i = first; i < f->points; i++) {
    int j = order[i];
    for (int k = 0; k < 2; k++) {
      out->xy[k][j] =
          f->decode[2 * k] + f->scale[k] * packed_bits(data->p, bit, f->coord);
      bit += f->coord;
    }
    cairo_matrix_transform_point(f->matrix, &out->xy[0][j], &out->xy[1][j]);
    if (!isfinite(out->xy[0][j]) || !isfinite(out->xy[1][j])) {
      return 0;
    }
  }
  for (int i = corner; i < 4; i++) {
    for (int k = 0; k < f->inputs; k++) {
      out->color[i][k] =
          f->decode[4 + 2 * k] + f->scale[k + 2] * packed_bits(data->p, bit, f->comp);
      if (!isfinite(out->color[i][k])) {
        return 0;
      }
      bit += f->comp;
    }
  }
  data->p += bytes;
  /* Elevate the two ruled surfaces and subtract their bilinear corner
   * blend. This gives the Coons surface in the same bicubic basis as Type 7. */
  if (f->points == 12) {
    for (int k = 0; k < 2; k++) {
      double *p = out->xy[k];
      for (int i = 1; i <= 2; i++) {
        for (int j = 1; j <= 2; j++) {
          double u = i / 3., v = j / 3.;
          double bottom = (1 - u) * p[0] + u * p[12], top = (1 - u) * p[3] + u * p[15];
          p[4 * i + j] = (1 - u) * p[j] + u * p[12 + j] +
                         (1 - v) * (p[4 * i] - bottom) + v * (p[4 * i + 3] - top);
        }
      }
    }
  }
  return 1;
}

/* Second differences bound the curvature in device space. A common dyadic
 * grid keeps the subdivision points identical on adjacent curved edges. */
static int patch_steps(const MeshPatch *patch, int inputs) {
  double change = 0;
  for (int k = 0; k < 2; k++) {
    const double *p = patch->xy[k];
    for (int i = 0; i < 16; i++) {
      if (i % 4 < 2) {
        change = fmax(change, fabs(p[i] - 2 * p[i + 1] + p[i + 2]));
      }
      if (i < 8) {
        change = fmax(change, fabs(p[i] - 2 * p[i + 4] + p[i + 8]));
      }
      if (i % 4 < 3 && i < 12) {
        change = fmax(change, fabs(p[i] - p[i + 1] - p[i + 4] + p[i + 5]));
      }
    }
  }
  double cost = 32 * change;
  for (int k = 0; k < inputs; k++) {
    cost = fmax(cost, 512 * fabs(patch->color[0][k] - patch->color[1][k] +
                                 patch->color[2][k] - patch->color[3][k]));
  }
  int n = 1;
  while (n < 256 && n * n < cost) {
    n *= 2;
  }
  return n;
}

static void cubic_basis(double t, double b[4]) {
  double s = 1 - t;
  b[0] = s * s * s;
  b[1] = 3 * s * s * t;
  b[2] = 3 * s * t * t;
  b[3] = t * t * t;
}

static double cubic_value(const double *p, const double *b) {
  return (p[0] * b[0] + p[3] * b[3]) + (p[1] * b[1] + p[2] * b[2]);
}

static int draw_patch(TriangleMesh *m, const MeshPatch *patch, int n,
                      MeshVertex *rows) {
  /* Later v rows and then later u columns cover earlier folds. */
  for (int j = 0; j <= n; j++) {
    MeshVertex *curr = rows + (j % 2) * (n + 1), *prev = rows + ((j + 1) % 2) * (n + 1);
    double v = (double)j / n, b[4], p[2][4], left[4], right[4];
    cubic_basis(v, b);
    for (int k = 0; k < 2; k++) {
      for (int i = 0; i < 4; i++) {
        p[k][i] = cubic_value(patch->xy[k] + 4 * i, b);
      }
    }
    for (int k = 0; k < m->inputs; k++) {
      left[k] = (1 - v) * patch->color[0][k] + v * patch->color[1][k];
      right[k] = (1 - v) * patch->color[3][k] + v * patch->color[2][k];
    }
    for (int i = 0; i <= n; i++) {
      double u = (double)i / n;
      cubic_basis(u, b);
      curr[i].x = cubic_value(p[0], b);
      curr[i].y = cubic_value(p[1], b);
      for (int k = 0; k < m->inputs; k++) {
        curr[i].value[k] = (1 - u) * left[k] + u * right[k];
      }
      if (i && j &&
          (!mesh_triangle(m, prev + i - 1, prev + i, curr + i - 1) ||
           !mesh_triangle(m, curr + i - 1, prev + i, curr + i))) {
        return 0;
      }
    }
  }
  return 1;
}

static int patch_mesh(TriangleMesh *m, Cursor data, const PatchFormat *f) {
  Canvas *canvas = m->canvas;
  MeshPatch pair[2] = {0};
  int count = 0, steps = 1;
  Cursor scan = data;
  while (scan.p < scan.end) {
    MeshPatch *patch = pair + count % 2;
    if (++canvas->patch_count > 16384 ||
        !read_patch(&scan, f, patch, count ? pair + (count + 1) % 2 : NULL)) {
      return 0;
    }
    int n = patch_steps(patch, m->inputs);
    if (n > steps) {
      steps = n;
    }
    count++;
  }
  size_t cells = (size_t)steps * steps * count;
  if (!count || cells > 2097152 - canvas->patch_cells) {
    return 0;
  }
  canvas->patch_cells += cells;
  MeshVertex *rows = reserve(canvas->d, 2 * (steps + 1) * sizeof *rows);
  if (!rows) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    MeshPatch *patch = pair + i % 2;
    if (!read_patch(&data, f, patch, i ? pair + (i + 1) % 2 : NULL) ||
        !draw_patch(m, patch, steps, rows)) {
      return 0;
    }
  }
  return 1;
}

static cairo_pattern_t *mesh_pattern(Painter *p, Node *s, int kind,
                                     const cairo_matrix_t *matrix) {
  Canvas *canvas = p->canvas;
  Document *d = canvas->d;
  TriangleMesh m = {.canvas = canvas};
  int coord = whole(get(d, s, "BitsPerCoordinate"), 0),
      comp = whole(get(d, s, "BitsPerComponent"), 0);
  int flags = kind != 5 ? whole(get(d, s, "BitsPerFlag"), 0) : 0;
  int cols = kind == 5 ? whole(get(d, s, "VerticesPerRow"), 0) : 0;
  if (s->kind != Stream || raw_field(d, s, "F") ||
      (!mesh_width(coord) && coord != 24 && coord != 32) || !mesh_width(comp) ||
      (kind != 5 && flags != 2 && flags != 4 && flags != 8) ||
      (kind == 5 && (cols < 2 || cols > 65536))) {
    return NULL;
  }
  m.channels = color_space(p, get(d, s, "ColorSpace"), &m.space, 0);
  if (!m.channels || m.space.bytes || m.space.nonmarking) {
    return NULL;
  }
  int ok = 1;
  Node *spec = optional_field(d, s, "Function", &ok);
  if (!ok) {
    return NULL;
  }
  if (spec) {
    int array = spec->kind == Array;
    if (array && spec->count != m.channels) {
      return NULL;
    }
    m.functions = array ? m.channels : 1;
    for (int i = 0; i < m.functions; i++) {
      m.fn[i] = read_function(d, array ? at(d, spec, i) : spec, array ? 1 : m.channels);
      if (!m.fn[i]) {
        return NULL;
      }
    }
  }
  m.inputs = spec ? 1 : m.channels;
  double decode[12], scale[6];
  if (!exact_numbers(d, get(d, s, "Decode"), decode, 4 + 2 * m.inputs)) {
    return NULL;
  }
  for (int i = 0; i < m.inputs + 2; i++) {
    scale[i] =
        (decode[2 * i + 1] - decode[2 * i]) / (ldexp(1., i < 2 ? coord : comp) - 1);
  }
  int bytes = (flags + 2 * coord + m.inputs * comp + 7) / 8;
  Cursor data = payload(d, s);
  if (!data.p || (kind < 6 && (data.end - data.p) % bytes)) {
    return NULL;
  }
  size_t count = kind < 6 ? (data.end - data.p) / bytes : 0;
  if (kind < 6 &&
      (count < 3 || count > 1048576 || (cols && (count < 2u * cols || count % cols)))) {
    return NULL;
  }
  cairo_surface_t *target = cairo_get_target(canvas->cr);
  m.width = cairo_image_surface_get_width(target);
  m.height = cairo_image_surface_get_height(target);
  size_t pixels = (size_t)m.width * m.height;
  if (!pixels || canvas->pixels + pixels > 67108864 || (d->work += count) > 5000000) {
    return NULL;
  }
  canvas->pixels += pixels;
  MeshVertex *rows = cols ? reserve(d, 2 * cols * sizeof *rows) : NULL;
  if (cols && !rows) {
    return NULL;
  }
  cairo_surface_t *surface =
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, m.width, m.height);
  cairo_pattern_t *pattern = NULL;
  if (cairo_surface_status(surface)) {
    goto done;
  }
  cairo_surface_flush(surface);
  m.pixels = (uint32_t *)cairo_image_surface_get_data(surface);
  m.stride = cairo_image_surface_get_stride(surface) / 4;
  if (kind >= 6) {
    PatchFormat format = {
        kind == 6 ? 12 : 16, coord, comp, flags, m.inputs, decode, scale, matrix};
    if (!patch_mesh(&m, data, &format)) {
      goto done;
    }
  }
  MeshVertex tri[3];
  int used = 0;
  for (size_t j = 0; j < count; j++, data.p += bytes) {
    int flag = packed_bits(data.p, 0, flags), bit = flags;
    MeshVertex point = {0};
    for (int i = 0; i < 2 + m.inputs; i++) {
      int width = i < 2 ? coord : comp;
      double value = decode[2 * i] + scale[i] * packed_bits(data.p, bit, width);
      bit += width;
      if (!isfinite(value)) {
        goto done;
      }
      if (i == 0) {
        point.x = value;
      } else if (i == 1) {
        point.y = value;
      } else {
        point.value[i - 2] = value;
      }
    }
    cairo_matrix_transform_point(matrix, &point.x, &point.y);
    if (!isfinite(point.x) || !isfinite(point.y)) {
      goto done;
    }
    if (cols) {
      MeshVertex *curr = rows + ((j / cols) % 2) * cols,
                 *prev = rows + ((j / cols + 1) % 2) * cols;
      int x = j % cols;
      curr[x] = point;
      if (j >= (size_t)cols && x &&
          (!mesh_triangle(&m, prev + x - 1, prev + x, curr + x - 1) ||
           !mesh_triangle(&m, curr + x - 1, prev + x, curr + x))) {
        goto done;
      }
    } else {
      /* Flag zero starts three fresh vertices. The next two flags are ignored. */
      if (used == 0 && flag) {
        goto done;
      }
      if (used == 3) {
        if (flag > 2) {
          goto done;
        }
        if (!flag) {
          used = 0;
        } else {
          if (flag == 1) {
            tri[0] = tri[1];
          }
          tri[1] = tri[2];
          used = 2;
        }
      }
      tri[used++] = point;
      if (used == 3 && !mesh_triangle(&m, tri, tri + 1, tri + 2)) {
        goto done;
      }
    }
  }
  if (kind == 4 && used != 3) {
    goto done;
  }
  cairo_surface_mark_dirty(surface);
  pattern = cairo_pattern_create_for_surface(surface);
  cairo_pattern_set_matrix(pattern, matrix);
  cairo_pattern_set_filter(pattern, CAIRO_FILTER_NEAREST);
done:
  cairo_surface_destroy(surface);
  return pattern;
}

static void shading(Painter *p, Node *v) {
  Canvas *canvas = p->canvas;
  cairo_t *cr = canvas->cr;
  Document *d = canvas->d;
  double box[4];
  Node *bounds = get(d, v, "BBox");
  if (bounds && !exact_numbers(d, bounds, box, 4)) {
    return;
  }
  int mesh = v && v->kind == Stream;
  cairo_matrix_t matrix;
  if (mesh) {
    cairo_get_matrix(cr, &matrix);
  }
  /* Reuse only the immutable pattern. The current transform, clip and
   * opacity apply at paint time. Forms may rebind a named color space. */
  if (!canvas->gradient || canvas->shading != v ||
      canvas->shading_resources != p->resources ||
      (mesh && memcmp(&canvas->mesh_matrix, &matrix, sizeof matrix))) {
    int kind = whole(get(d, v, "ShadingType"), 0);
    cairo_pattern_t *gradient = mesh && kind >= 4 && kind <= 7
                                    ? mesh_pattern(p, v, kind, &matrix)
                                    : build_gradient(p, v, kind);
    if (!gradient) {
      return;
    }
    if (canvas->gradient) {
      cairo_pattern_destroy(canvas->gradient);
    }
    canvas->gradient = gradient;
    if (mesh) {
      canvas->mesh_matrix = matrix;
    }
    canvas->shading = v;
    canvas->shading_resources = p->resources;
  }
  cairo_save(cr);
  if (bounds) {
    /* The current path is not part of Cairo's saved graphics state. */
    cairo_path_t *path = cairo_copy_path(cr);
    cairo_new_path(cr);
    cairo_rectangle(cr, box[0], box[1], box[2] - box[0], box[3] - box[1]);
    cairo_clip(cr);
    cairo_append_path(cr, path);
    cairo_path_destroy(path);
  }
  knockout_pattern(p, canvas->gradient);
  begin_mask(cr, p->s.mask);
  cairo_set_source(cr, canvas->gradient);
  if (p->s.transfer) {
    /* Apply transfer after interpolation, keeping the cached pattern raw. */
    cairo_push_group_with_content(cr, CAIRO_CONTENT_COLOR_ALPHA);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_reset_clip(cr);
    cairo_paint(cr);
    transfer_surface(cairo_get_group_target(cr), p->s.transfer);
    cairo_pop_group_to_source(cr);
  }
  cairo_paint_with_alpha(cr, p->s.fill.alpha);
  end_mask(cr, p->s.mask);
  cairo_restore(cr);
}

static size_t image_size(int w, int h, int n, int bits) {
  return w > 0 && w <= 16384 && h > 0 && h <= 16384 &&
                 (bits == 1 || bits == 2 || bits == 4 || bits == 8)
             ? (size_t)((w * n * bits + 7) / 8) * h
             : 0;
}

static int image_flag(Node *v) {
  return v && v->kind == Boolean && v->number;
}

static void gray_row(uint32_t *dest, const unsigned char *row, int width) {
  for (int x = 0; x < width; x++) {
    dest[x] = 0xff000000u | row[x] * 0x010101u;
  }
}

/* An opaque, pixel-aligned scan covering the page needs no temporary surface.
 * Require a rectangular, full-page clip, not just matching clip extents. */
static int gray_page(cairo_t *cr, const unsigned char *data, int w, int h, int bits) {
  cairo_surface_t *page = cairo_get_target(cr);
  cairo_matrix_t m;
  cairo_get_matrix(cr, &m);
  if (cairo_get_group_target(cr) != page || cairo_status(cr) ||
      cairo_get_operator(cr) != CAIRO_OPERATOR_OVER || m.xx != w || m.yy != -h ||
      m.xy || m.yx || m.x0 || m.y0 != h || cairo_image_surface_get_width(page) != w ||
      cairo_image_surface_get_height(page) != h ||
      cairo_image_surface_get_format(page) != CAIRO_FORMAT_RGB24) {
    return 0;
  }
  cairo_rectangle_list_t *clip = cairo_copy_clip_rectangle_list(cr);
  int full = !clip->status && clip->num_rectangles == 1 && clip->rectangles[0].x == 0 &&
             clip->rectangles[0].y == 0 && clip->rectangles[0].width == 1 &&
             clip->rectangles[0].height == 1;
  cairo_rectangle_list_destroy(clip);
  if (!full) {
    return 0;
  }
  cairo_surface_flush(page);
  unsigned char *pixels = cairo_image_surface_get_data(page);
  int stride = cairo_image_surface_get_stride(page);
  if (bits == 8) {
    for (int y = 0; y < h; y++) {
      gray_row((uint32_t *)(pixels + y * stride), data + y * w, w);
    }
  } else {
    /* Expand a source byte at a time. The final byte of each row may
     * contain unused low bits which must never reach the next row. */
    uint32_t table[256][8];
    int group = 8 / bits, mask = (1 << bits) - 1, row_bytes = (w + group - 1) / group;
    for (int i = 0; i < 256; i++) {
      for (int j = 0; j < group; j++) {
        unsigned level = (i >> (8 - bits * (j + 1))) & mask;
        table[i][j] = 0xff000000u | (level * (255 / mask) * 0x010101u);
      }
    }
    for (int y = 0; y < h; y++) {
      const unsigned char *src = data + y * row_bytes;
      uint32_t *dest = (uint32_t *)(pixels + y * stride);
      int x = 0;
      for (; x + group <= w; x += group) {
        const uint32_t *entry = table[*src++];
        if (group == 8) {
          memcpy(dest + x, entry, 8 * sizeof *dest);
        } else if (group == 4) {
          memcpy(dest + x, entry, 4 * sizeof *dest);
        } else {
          memcpy(dest + x, entry, 2 * sizeof *dest);
        }
      }
      if (x < w) {
        memcpy(dest + x, table[*src], (w - x) * sizeof *dest);
      }
    }
  }
  cairo_surface_mark_dirty(page);
  return 1;
}

/* Explicit and soft masks live in their own image coordinate system. Keep them
 * separate so Cairo can filter opacity independently of the color plane. */
static cairo_surface_t *image_opacity(Painter *p, Node *s, int binary, int w, int h,
                                      int n, double *matte, int *matted) {
  Document *d = p->canvas->d;
  int width = whole(get(d, s, "Width"), 0), height = whole(get(d, s, "Height"), 0);
  Node *depth = get(d, s, "BitsPerComponent");
  int bits = depth ? whole(depth, 0) : (binary ? 1 : 0);
  size_t size = image_size(width, height, 1, bits);
  Node *background = get(d, s, "Matte"), *decode = get(d, s, "Decode");
  double range[2] = {0, 1};
  if (!size || (size_t)width * height > 16777216 ||
      p->canvas->pixels + (size_t)width * height > 67108864 ||
      !named(get(d, s, "Subtype"), "Image") ||
      image_flag(get(d, s, "ImageMask")) != binary ||
      (decode && (decode->count != 2 || !numbers(d, decode, range, 2)))) {
    return NULL;
  }
  if (binary) {
    if (bits != 1 || background || get(d, s, "ColorSpace") ||
        !((range[0] == 0 && range[1] == 1) || (range[0] == 1 && range[1] == 0))) {
      return NULL;
    }
    /* A decoded stencil zero paints the source, while soft-mask zero hides it. */
    range[0] = 1 - range[0];
    range[1] = 1 - range[1];
  } else if (!named(get(d, s, "ColorSpace"), "DeviceGray")) {
    return NULL;
  }
  if (background) {
    if (width != w || height != h || background->count != n ||
        !numbers(d, background, matte, n)) {
      return NULL;
    }
    *matted = 1;
  }
  Cursor data = payload(d, s);
  if (!data.p || size > (size_t)(data.end - data.p)) {
    return NULL;
  }
  p->canvas->pixels += (size_t)width * height;
  cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_A8, width, height);
  if (cairo_surface_status(surface)) {
    cairo_surface_destroy(surface);
    return NULL;
  }
  int max = (1 << bits) - 1;
  double opacity = *matted ? 1 : p->s.fill.alpha;
  int direct = bits == 8 && range[0] == 0 && range[1] == 1 && opacity == 1;
  unsigned char table[256];
  if (!direct) {
    for (int sample = 0; sample <= max; sample++) {
      double alpha = unit(range[0] + sample * (range[1] - range[0]) / max);
      table[sample] = (unsigned char)round(255 * alpha * opacity);
    }
  }
  /* Expand complete packed bytes in one copy. Handle row padding separately. */
  unsigned char expanded[256][8];
  int packed = bits == 1 && width >= 8 && size >= 256;
  if (packed) {
    for (int byte = 0; byte < 256; byte++) {
      for (int bit = 0; bit < 8; bit++) {
        expanded[byte][bit] = table[(byte >> (7 - bit)) & 1];
      }
    }
  }
  for (int y = 0; y < height; y++) {
    const unsigned char *row = data.p + y * (size / height);
    unsigned char *out = cairo_image_surface_get_data(surface) +
                         y * cairo_image_surface_get_stride(surface);
    if (direct) {
      memcpy(out, row, width);
      continue;
    }
    int x = 0;
    if (packed) {
      for (; x + 8 <= width; x += 8) {
        memcpy(out + x, expanded[row[x / 8]], 8);
      }
    }
    for (; x < width; x++) {
      int bit = x * bits;
      int sample = (row[bit / 8] >> (8 - bits - bit % 8)) & max;
      out[x] = table[sample];
    }
  }
  cairo_surface_mark_dirty(surface);
  return surface;
}

/* A calibrated matrix can mix channels. Use independent byte tables only
 * when both extrema of the other channels round to the same sRGB byte for
 * every input. This also handles rounding in published primary matrices. */
static int channel_tables(const Calibration *cal, const double *range,
                          unsigned char table[3][256]) {
  for (int j = 0; j < 3; j++) {
    const double *row = cal->linear[j];
    for (int s = 0; s < 256; s++) {
      double value = range[2 * j] + s * (range[2 * j + 1] - range[2 * j]) / 255;
      double own = row[j] * pow(unit(value), cal->gamma[j]);
      double low = 0, high = 0;
      for (int k = 0; k < 3; k++) {
        low += k == j ? own : fmin(0, row[k]);
        high += k == j ? own : fmax(0, row[k]);
      }
      double first = round(255 * srgb(low));
      if (first != round(255 * srgb(high))) {
        return 0;
      }
      table[j][s] = (unsigned char)first;
    }
  }
  return 1;
}

static void image(Painter *p, Cursor data, int w, int h, int n, int bits, Node *decode,
                  Node *mask, int stencil, int interpolate, Node *soft,
                  Palette palette) {
  if (p->hidden || palette.nonmarking ||
      (stencil && (p->s.fill.palette.nonmarking || bits != 1 || n != 1))) {
    return;
  }
  size_t size = image_size(w, h, n, bits);
  if (!size || !data.p || size > (size_t)(data.end - data.p) ||
      (size_t)w * h > 16777216 || p->canvas->pixels + (size_t)w * h > 67108864) {
    return;
  }
  p->canvas->pixels += (size_t)w * h;
  Document *d = p->canvas->d;
  double range[8] = {0, 1, 0, 1, 0, 1, 0, 1}, bounds[8];
  if (palette.bytes) {
    /* The default Decode spans the sample depth, not the palette size. */
    range[1] = (1 << bits) - 1;
  } else if (palette.cal && palette.cal->lab) {
    memcpy(range, palette.cal->limits, sizeof palette.cal->limits);
  }
  numbers(d, decode, range, 2 * n);
  double matte[4];
  int matted = 0;
  cairo_surface_t *opacity = NULL;
  int has_soft = soft && soft->kind != Null;
  Node *plane = has_soft ? soft : (mask && mask->kind == Stream ? mask : NULL);
  if (plane) {
    graphics_files(&p->canvas->files, plane);
    opacity = image_opacity(p, plane, !has_soft, w, h, n, matte, &matted);
    if (!opacity) {
      return;
    }
  }
  int masked = !opacity && numbers(d, mask, bounds, 2 * n);
  int gray = !palette.tint && !palette.cal && !palette.bytes && !matted && n == 1 &&
             !stencil && !masked && range[0] == 0 && range[1] == 1;
  if (!p->canvas->masking && !p->s.mask && !p->s.transfer && !opacity && gray &&
      p->s.fill.alpha == 1 && gray_page(p->canvas->cr, data.p, w, h, bits)) {
    return;
  }
  int rgb = !palette.cal && !matted && n == 3 && bits == 8 && range[0] == 0 &&
            range[1] == 1 && range[2] == 0 && range[3] == 1 && range[4] == 0 &&
            range[5] == 1;
  unsigned char converted[3][256];
  int separate = palette.cal && !palette.cal->lab && n == 3 && bits == 8 && !matted &&
                 (size_t)w * h >= 2048 && channel_tables(palette.cal, range, converted);
  /* Fold transfer into direct RGB conversion. Keys still test raw samples. */
  int mapped = rgb && p->s.transfer;
  if (mapped) {
    prepare_transfer(p->s.transfer);
    memcpy(converted, p->s.transfer->table, sizeof converted);
    separate = 1;
  }
  /* Color keys compare raw samples, including both endpoints. */
  unsigned char keyed[3][256];
  if ((rgb || separate) && masked) {
    for (int i = 0; i < 3; i++) {
      for (int s = 0; s < 256; s++) {
        keyed[i][s] = s >= bounds[2 * i] && s <= bounds[2 * i + 1];
      }
    }
  }
  uint32_t ink = 255;
  if (stencil) {
    ink = opaque_pixel(&p->s.fill);
  }
  cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
  if (cairo_surface_status(surface)) {
    if (opacity) {
      cairo_surface_destroy(opacity);
    }
    cairo_surface_destroy(surface);
    return;
  }
  int max = (1 << bits) - 1;
  /* Decode each possible raw index or tint once. Matte removal depends on each
   * pixel's opacity, so it must still precede the palette lookup below. */
  uint32_t pixels[256];
  /* Direct Lab diagrams often reuse colors across scanlines. Cache by the
   * complete raw triple, including any color-key result. Matte depends on
   * per-pixel alpha and indexed images already have their own table. */
  int cache_lab = palette.cal && palette.cal->lab && n == 3 && bits == 8 && !matted;
  uint32_t tags[256];
  if (cache_lab) {
    memset(tags, 0, sizeof tags);
  }
  int indexed = (palette.bytes || palette.tint || (palette.cal && n == 1)) && !matted &&
                (size_t)w * h > (size_t)max;
  if (indexed) {
    for (int s = 0; s <= max; s++) {
      Color c = {0};
      double decoded = range[0] + s * (range[1] - range[0]) / max;
      if (palette.bytes) {
        indexed_color(&c, palette, decoded);
      } else if (palette.tint) {
        tint_color(&c, palette.tint, decoded);
      } else {
        calibrated_color(&c, palette.cal, &decoded);
      }
      int hidden = masked && s >= bounds[0] && s <= bounds[1];
      pixels[s] = hidden ? 0 : opaque_pixel(&c);
    }
  }
  for (int y = 0; y < h; y++) {
    const unsigned char *row = data.p + y * (size / h);
    uint32_t *dest = (uint32_t *)(cairo_image_surface_get_data(surface) +
                                  y * cairo_image_surface_get_stride(surface));
    if (indexed) {
      if (bits == 8) {
        for (int x = 0; x < w; x++) {
          dest[x] = pixels[row[x]];
        }
      } else {
        for (int x = 0; x < w; x++) {
          int bit = x * bits;
          dest[x] = pixels[(row[bit / 8] >> (8 - bits - bit % 8)) & max];
        }
      }
      continue;
    }
    if (gray && bits == 8) {
      gray_row(dest, row, w);
      continue;
    }
    if (rgb || separate) {
      for (int x = 0; x < w; x++) {
        unsigned r = row[3 * x], g = row[3 * x + 1], b = row[3 * x + 2];
        int hidden = masked && (keyed[0][r] & keyed[1][g] & keyed[2][b]);
        if (separate) {
          r = converted[0][r];
          g = converted[1][g];
          b = converted[2][b];
        }
        dest[x] = hidden ? 0 : 0xff000000u | (r << 16) | (g << 8) | b;
      }
      continue;
    }
    if (stencil) {
      for (int x = 0; x < w; x++) {
        int bit = (row[x / 8] >> (7 - x % 8)) & 1;
        dest[x] = range[bit] == 0 ? ink : 0;
      }
      continue;
    }
    unsigned char *alpha = matted ? cairo_image_surface_get_data(opacity) +
                                        y * cairo_image_surface_get_stride(opacity)
                                  : NULL;
    for (int x = 0; x < w; x++) {
      unsigned slot = 0;
      if (cache_lab) {
        const unsigned char *v = row + 3 * x;
        uint32_t tag = 0x1000000u | (v[0] << 16) | (v[1] << 8) | v[2];
        slot = (tag * 2654435761u) >> 24;
        if (tags[slot] == tag) {
          dest[x] = pixels[slot];
          continue;
        }
        tags[slot] = tag;
      }
      int hidden = masked;
      double samples[4];
      for (int i = 0; i < n; i++) {
        int bit = (x * n + i) * bits, s = (row[bit / 8] >> (8 - bits - bit % 8)) & max;
        if (hidden && (s < bounds[2 * i] || s > bounds[2 * i + 1])) {
          hidden = 0;
        }
        samples[i] = range[2 * i] + s * (range[2 * i + 1] - range[2 * i]) / max;
      }
      if (alpha) {
        /* Undo preblending in the source color space before conversion. */
        double a = alpha[x] / 255.;
        for (int i = 0; i < n; i++) {
          double value = a ? matte[i] + (samples[i] - matte[i]) / a : 0;
          samples[i] =
              palette.bytes || (palette.cal && palette.cal->lab) ? value : unit(value);
        }
        alpha[x] = (unsigned char)round(alpha[x] * p->s.fill.alpha);
      }
      Color c = {0};
      if (palette.bytes) {
        indexed_color(&c, palette, samples[0]);
      } else if (palette.tint) {
        tint_color(&c, palette.tint, samples[0]);
      } else if (palette.cal) {
        calibrated_color(&c, palette.cal, samples);
      } else {
        color(&c, samples, n);
      }
      dest[x] = hidden ? 0 : opaque_pixel(&c);
      if (cache_lab) {
        pixels[slot] = dest[x];
      }
    }
  }
  cairo_surface_mark_dirty(surface);
  if (p->s.transfer && !mapped) {
    transfer_surface(surface, p->s.transfer);
  }
  cairo_t *cr = p->canvas->cr;
  cairo_save(cr);
  /* An image's own soft mask supersedes the graphics-state mask. */
  SoftMask *active = has_soft ? NULL : p->s.mask;
  cairo_translate(cr, 0, 1);
  cairo_scale(cr, 1. / w, -1. / h);
  cairo_set_source_surface(cr, surface, 0, 0);
  cairo_pattern_t *pattern = cairo_get_source(cr);
  int smooth_mask = opacity && image_flag(get(d, plane, "Interpolate"));
  if (interpolate || smooth_mask) {
    /* Clamp the filter at edge texels without painting outside the image.
     * Cairo save/restore does not preserve the current path. */
    cairo_path_t *path = cairo_copy_path(cr);
    cairo_new_path(cr);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_clip(cr);
    cairo_append_path(cr, path);
    cairo_path_destroy(path);
  }
  if (interpolate) {
    cairo_pattern_set_extend(pattern, CAIRO_EXTEND_PAD);
    cairo_pattern_set_filter(pattern, CAIRO_FILTER_BILINEAR);
  } else {
    cairo_pattern_set_filter(pattern, CAIRO_FILTER_NEAREST);
  }
  knockout_pattern(p, pattern);
  begin_mask(cr, active);
  if (opacity) {
    cairo_surface_mark_dirty(opacity);
    cairo_pattern_t *coverage = cairo_pattern_create_for_surface(opacity);
    cairo_matrix_t scale;
    cairo_matrix_init_scale(&scale, (double)cairo_image_surface_get_width(opacity) / w,
                            (double)cairo_image_surface_get_height(opacity) / h);
    cairo_pattern_set_matrix(coverage, &scale);
    cairo_pattern_set_extend(coverage, CAIRO_EXTEND_PAD);
    cairo_pattern_set_filter(coverage, smooth_mask ? CAIRO_FILTER_BILINEAR
                                                   : CAIRO_FILTER_NEAREST);
    cairo_mask(cr, coverage);
    cairo_pattern_destroy(coverage);
    cairo_surface_destroy(opacity);
  } else {
    cairo_paint_with_alpha(cr, p->s.fill.alpha);
  }
  end_mask(cr, active);
  cairo_restore(cr);
  cairo_surface_destroy(surface);
}

static void inline_image(Painter *p, Cursor *c) {
  Document *d = p->canvas->d;
  int w = 0, h = 0, n = 1, stencil = 0, interpolate = 0;
  Node *depth = NULL, *decode = NULL;
  Palette palette = {0};
  for (int i = 0; i < 64; i++) {
    if (accept(c, "ID")) {
      if (c->p == c->end || !space(*c->p)) {
        break;
      }
      if (*c->p++ == '\r' && c->p < c->end && *c->p == '\n') {
        c->p++;
      }
      int bits = whole(depth, stencil ? 1 : 8);
      size_t size = image_size(w, h, n, bits);
      if (!size || size > (size_t)(c->end - c->p)) {
        break;
      }
      Cursor data = *c;
      c->p += size;
      if (!accept(c, "EI")) {
        break;
      }
      image(p, data, w, h, n, bits, decode, NULL, stencil, interpolate, NULL, palette);
      return;
    }
    Node *key = parse(d, c, 0, 1), *v = parse(d, c, 0, 1);
    if (!key || !v) {
      break;
    }
    if (named(key, "Width") || named(key, "W")) {
      w = whole(v, 0);
    } else if (named(key, "Height") || named(key, "H")) {
      h = whole(v, 0);
    } else if (named(key, "BitsPerComponent") || named(key, "BPC")) {
      depth = v;
    } else if (named(key, "IM") || named(key, "ImageMask")) {
      stencil = image_flag(v);
    } else if (named(key, "I") || named(key, "Interpolate")) {
      interpolate = image_flag(v);
    } else if (named(key, "D") || named(key, "Decode")) {
      decode = v;
    } else if (named(key, "CS") || named(key, "ColorSpace")) {
      n = color_space(p, v, &palette, 1);
    }
  }
  d->error = 1;
}

static void commands(Painter *, Cursor);

static int group_attributes(Document *d, Node *group, Painter *child, int *isolated) {
  Node *type = get(d, group, "Type"), *space = get(d, group, "CS");
  Node *i = get(d, group, "I"), *k = get(d, group, "K");
  int n = space ? device_channels(d, space) : 0;
  if (!group || group->kind != Dict || (type && !named(type, "Group")) ||
      !named(get(d, group, "S"), "Transparency") || (space && !n) ||
      (i && i->kind != Boolean) || (k && k->kind != Boolean)) {
    return 0;
  }
  *isolated = image_flag(i);
  child->knockout = image_flag(k);
  if (*isolated && space) {
    child->gray = n == 1;
  }
  return 1;
}

static void composite_group(Painter *p, int isolated) {
  cairo_t *cr = p->canvas->cr;
  cairo_pop_group_to_source(cr);
  /* Non-isolated pixels already include the original backdrop. Interpolate
   * with it exactly once, including when the parent itself is translucent. */
  if (!isolated && cairo_get_operator(cr) == CAIRO_OPERATOR_OVER) {
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  }
  if (p->s.mask) {
    cairo_identity_matrix(cr);
    cairo_push_group_with_content(cr, CAIRO_CONTENT_ALPHA);
    cairo_reset_clip(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(cr, p->s.mask->surface, 0, 0);
    cairo_paint_with_alpha(cr, p->s.fill.alpha);
    cairo_pattern_t *coverage = cairo_pop_group(cr);
    cairo_mask(cr, coverage);
    cairo_pattern_destroy(coverage);
  } else {
    cairo_paint_with_alpha(cr, p->s.fill.alpha);
  }
}

/* With an opaque group constant and normal composition, a non-isolated
 * group can paint directly into its backdrop. A fractional clip would
 * instead apply coverage once per child, so keep those groups buffered. */
static int direct_group(Painter *p, Painter *child, int isolated) {
  cairo_t *cr = p->canvas->cr;
  if (isolated || child->knockout || p->knockout || p->s.mask || p->s.fill.alpha != 1 ||
      cairo_get_operator(cr) != CAIRO_OPERATOR_OVER) {
    return 0;
  }
  cairo_save(cr);
  cairo_identity_matrix(cr);
  cairo_rectangle_list_t *clip = cairo_copy_clip_rectangle_list(cr);
  int direct = !clip->status;
  for (int i = 0; i < clip->num_rectangles && direct; i++) {
    cairo_rectangle_t r = clip->rectangles[i];
    direct = r.x == floor(r.x) && r.y == floor(r.y) && r.width == floor(r.width) &&
             r.height == floor(r.height);
  }
  cairo_rectangle_list_destroy(clip);
  cairo_restore(cr);
  return direct;
}

static void nested(Painter *p, Node *s, Node *resources, int clip) {
  Canvas *canvas = p->canvas;
  Document *d = canvas->d;
  cairo_t *cr = canvas->cr;
  if (canvas->depth >= 12 || !s || s->kind != Stream) {
    return;
  }
  Cursor c = payload(d, s);
  if (!c.p) {
    return;
  }
  Painter *child = calloc(1, sizeof *child);
  if (!child) {
    d->error = 1;
    return;
  }
  if (clip) {
    graphics_files(&canvas->files, s);
  }
  child->canvas = canvas;
  child->form = s;
  child->replacement = p->replacement ? -1 : 0;
  child->s = p->s;
  child->gray = p->gray;
  child->knockout = p->knockout;
  child->backdrop = p->backdrop;
  Node *group = clip ? raw_field(d, s, "Group") : NULL;
  int isolated = 0;
  if (group && !group_attributes(d, resolve(d, group), child, &isolated)) {
    free(child);
    return;
  }
  /* A mask's root form already has its own offscreen surface and BC. */
  int root_mask = canvas->masking && canvas->mask_forms[canvas->masking - 1] == s;
  int grouped = group && !root_mask;
  child->resources = resources ? resources : p->resources;
  cairo_path_t *path = cairo_copy_path(cr);
  cairo_new_path(cr);
  cairo_save(cr);
  double a[6];
  if (numbers(d, get(d, s, "Matrix"), a, 6)) {
    matrix(cr, a);
  }
  if (clip && numbers(d, get(d, s, "BBox"), a, 4)) {
    cairo_rectangle(cr, a[0], a[1], a[2] - a[0], a[3] - a[1]);
    cairo_clip(cr);
  }
  int layer = grouped && !direct_group(p, child, isolated);
  if (grouped) {
    child->s.mask = NULL;
    child->s.fill.alpha = child->s.stroke.alpha = 1;
  }
  if (layer) {
    child->backdrop = isolated ? NULL : cairo_get_group_target(cr);
    cairo_push_group_with_content(cr, CAIRO_CONTENT_COLOR_ALPHA);
    cairo_reset_clip(cr);
    if (!isolated) {
      backdrop_source(cr, child->backdrop);
      cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
      cairo_paint(cr);
    }
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
  }
  canvas->depth++;
  cairo_get_matrix(cr, &child->base);
  commands(child, c);
  canvas->depth--;
  while (child->level > 0) {
    child->level--;
    cairo_restore(cr);
  }
  if (child->letters) {
    cairo_path_destroy(child->letters);
  }
  if (layer) {
    composite_group(p, isolated);
  }
  free(child);
  cairo_restore(cr);
  cairo_new_path(cr);
  cairo_append_path(cr, path);
  cairo_path_destroy(path);
}

/* Enumerate only cells whose transformed BBox intersects the mark. A negative
 * step describes the same infinite lattice in the opposite direction. */
static void paint_tiles(Painter *child, Node *dict, Color ink) {
  Canvas *canvas = child->canvas;
  Document *d = canvas->d;
  cairo_t *cr = canvas->cr;
  double box[4], clip[4];
  double dx = fabs(num(get(d, dict, "XStep"), 0)),
         dy = fabs(num(get(d, dict, "YStep"), 0));
  int tiling = whole(get(d, dict, "TilingType"), 0);
  Node *resources = get(d, dict, "Resources");
  if (dict->kind != Stream || !resources || resources->kind != Dict ||
      whole(get(d, dict, "PaintType"), 0) != (ink.components ? 2 : 1) || tiling < 1 ||
      tiling > 3 || !dx || !dy || !exact_numbers(d, get(d, dict, "BBox"), box, 4) ||
      box[2] <= box[0] || box[3] <= box[1]) {
    return;
  }
  cairo_clip_extents(cr, clip, clip + 1, clip + 2, clip + 3);
  double x = floor((clip[0] - box[2]) / dx) + 1, y = floor((clip[1] - box[3]) / dy) + 1;
  double cols = ceil((clip[2] - box[0]) / dx) - x,
         rows = ceil((clip[3] - box[1]) / dy) - y;
  if (!(cols >= 1 && rows >= 1 && cols * rows <= 16384 - canvas->tiles)) {
    return;
  }
  Cursor content = payload(d, dict);
  if (!content.p) {
    return;
  }
  canvas->tiles += (int)(cols * rows);
  State initial = child->s;
  if (ink.components) {
    ink.pattern = NULL;
    ink.pattern_space = 0;
    ink.alpha = 1;
    initial.fill = initial.stroke = ink;
  }
  int gray = child->gray;
  for (int j = 0; j < rows && !d->error; j++) {
    for (int i = 0; i < cols && !d->error; i++) {
      *child = (Painter){.canvas = canvas,
                         .resources = resources,
                         .s = initial,
                         .gray = gray,
                         .replacement = -1};
      cairo_save(cr);
      cairo_translate(cr, (x + i) * dx, (y + j) * dy);
      cairo_get_matrix(cr, &child->base);
      cairo_rectangle(cr, box[0], box[1], box[2] - box[0], box[3] - box[1]);
      cairo_clip(cr);
      commands(child, content);
      while (child->level > 0) {
        child->level--;
        cairo_restore(cr);
      }
      if (child->letters) {
        cairo_path_destroy(child->letters);
      }
      cairo_new_path(cr);
      cairo_restore(cr);
    }
  }
}

/* Pattern space starts at the enclosing stream's default user space. Build
 * the source separately so the caller's stroke, path and opacity apply once. */
static void pattern_source(Painter *p, Color ink) {
  Canvas *canvas = p->canvas;
  Document *d = canvas->d;
  cairo_t *cr = canvas->cr;
  Node *dict = ink.pattern->dict, *type = get(d, dict, "Type"),
       *m = get(d, dict, "Matrix");
  int kind = whole(get(d, dict, "PatternType"), 0);
  double a[6] = {1, 0, 0, 1, 0, 0};
  cairo_set_source_rgba(cr, 0, 0, 0, 0);
  if (canvas->depth >= 12 || (kind != 1 && kind != 2) ||
      (type && !named(type, "Pattern")) || (m && !exact_numbers(d, m, a, 6)) ||
      a[0] * a[3] == a[1] * a[2]) {
    return;
  }
  for (int i = 0; i < canvas->depth; i++) {
    if (canvas->patterns[i] == dict) {
      return;
    }
  }
  /* Bound nested group storage before allocating the pattern surface. */
  double left, top, right, bottom;
  cairo_save(cr);
  cairo_identity_matrix(cr);
  cairo_clip_extents(cr, &left, &top, &right, &bottom);
  cairo_restore(cr);
  size_t pixels =
      (size_t)(ceil(right) - floor(left)) * (size_t)(ceil(bottom) - floor(top));
  if (!pixels || pixels + canvas->pixels > 67108864) {
    return;
  }
  canvas->pixels += pixels;
  Painter *child = calloc(1, sizeof *child);
  if (!child) {
    d->error = 1;
    return;
  }
  child->canvas = canvas;
  child->resources = ink.pattern->resources;
  child->gray = p->gray;
  child->s.fill.alpha = child->s.stroke.alpha = child->s.scale = 1;
  child->s.fill.components = child->s.stroke.components = 1;
  child->s.transfer = p->s.transfer;
  cairo_path_t *path = cairo_copy_path(cr);
  cairo_new_path(cr);
  cairo_push_group_with_content(cr, CAIRO_CONTENT_COLOR_ALPHA);
  cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
  cairo_reset_clip(cr);
  cairo_set_matrix(cr, &ink.pattern->base);
  matrix(cr, a);
  cairo_get_matrix(cr, &child->base);
  canvas->patterns[canvas->depth++] = dict;
  if (kind == 1) {
    paint_tiles(child, dict, ink);
  } else if (kind == 2 && !ink.components) {
    graphics_state(child, get(d, dict, "ExtGState"));
    shading(child, get(d, dict, "Shading"));
  }
  canvas->patterns[--canvas->depth] = NULL;
  free(child);
  canvas->pixels -= pixels;
  cairo_pop_group_to_source(cr);
  if (ink.alpha < 1) {
    cairo_push_group_with_content(cr, CAIRO_CONTENT_COLOR_ALPHA);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_reset_clip(cr);
    cairo_paint_with_alpha(cr, ink.alpha);
    cairo_pop_group_to_source(cr);
  }
  cairo_new_path(cr);
  cairo_append_path(cr, path);
  cairo_path_destroy(path);
}

static void set_soft_mask(Painter *p, Node *spec) {
  if (!spec) {
    return;
  }
  if (named(spec, "None")) {
    p->s.mask = NULL;
    return;
  }
  Canvas *canvas = p->canvas;
  Document *d = canvas->d;
  Node *type = get(d, spec, "Type"), *kind = get(d, spec, "S");
  Node *form = get(d, spec, "G"), *group = get(d, form, "Group");
  int light = named(kind, "Luminosity");
  double box[4];
  if (spec->kind != Dict || (type && !named(type, "Mask")) ||
      (!light && !named(kind, "Alpha")) || !form || form->kind != Stream ||
      !named(get(d, form, "Subtype"), "Form") ||
      !named(get(d, group, "S"), "Transparency") ||
      !exact_numbers(d, get(d, form, "BBox"), box, 4) || canvas->depth >= 12) {
    return;
  }
  for (int i = 0; i < canvas->masking; i++) {
    if (canvas->mask_forms[i] == form) {
      d->error = 1;
      return;
    }
  }
  Color backdrop = {0};
  if (light) {
    int n = device_channels(d, get(d, group, "CS"));
    Node *bc = get(d, spec, "BC");
    double values[4] = {0, 0, 0, 1};
    if (!n || (bc && !exact_numbers(d, bc, values, n))) {
      return;
    }
    color(&backdrop, values, n);
  }
  Node *tr = get(d, spec, "TR");
  PdfFunction *fn = NULL;
  if (raw_field(d, spec, "TR") && !named(tr, "Identity")) {
    fn = read_function(d, tr, 1);
    if (!fn || fn->domain[0] != 0 || fn->domain[1] != 1) {
      return;
    }
  }
  cairo_t *cr = canvas->cr;
  cairo_surface_t *page = cairo_get_target(cr);
  int w = cairo_image_surface_get_width(page), h = cairo_image_surface_get_height(page);
  size_t pixels = (size_t)w * h;
  if (canvas->pixels + pixels > 67108864) {
    d->error = 1;
    return;
  }
  canvas->pixels += pixels;
  SoftMask *mask = reserve(d, sizeof *mask);
  if (!mask) {
    return;
  }
  mask->surface = cairo_image_surface_create(CAIRO_FORMAT_A8, w, h);
  mask->next = canvas->masks;
  canvas->masks = mask;
  /* Inherit line styles and the current transform, but isolate group
   * compositing from the caller's alpha, clip and transfer state. */
  cairo_save(cr);
  cairo_reset_clip(cr);
  cairo_push_group_with_content(cr, CAIRO_CONTENT_COLOR_ALPHA);
  cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
  if (light) {
    cairo_set_source_rgb(cr, backdrop.rgb[0], backdrop.rgb[1], backdrop.rgb[2]);
    cairo_paint(cr);
  }
  State saved = p->s;
  p->s.mask = NULL;
  p->s.transfer = NULL;
  p->s.fill.alpha = p->s.stroke.alpha = 1;
  canvas->mask_forms[canvas->masking++] = form;
  nested(p, form, get(d, form, "Resources"), 1);
  canvas->masking--;
  p->s = saved;
  cairo_surface_t *layer = cairo_surface_reference(cairo_get_group_target(cr));
  cairo_pattern_destroy(cairo_pop_group(cr));
  cairo_restore(cr);
  if (cairo_status(cr) || cairo_surface_status(mask->surface) ||
      cairo_image_surface_get_width(layer) != w ||
      cairo_image_surface_get_height(layer) != h) {
    d->error = 1;
  }
  /* Coverage is already quantized. Each input has one transfer result. */
  unsigned char table[256];
  for (int i = 0; i < 256; i++) {
    double mapped = i / 255.;
    if (fn) {
      evaluate_function(fn, mapped, &mapped);
    }
    table[i] = (unsigned char)round(255 * unit(mapped));
  }
  cairo_surface_flush(layer);
  for (int y = 0; y < h && !d->error; y++) {
    const uint32_t *row = (const uint32_t *)(cairo_image_surface_get_data(layer) +
                                             y * cairo_image_surface_get_stride(layer));
    unsigned char *out = cairo_image_surface_get_data(mask->surface) +
                         y * cairo_image_surface_get_stride(mask->surface);
    for (int x = 0; x < w; x++) {
      uint32_t v = row[x];
      unsigned a =
          light
              ? (30 * ((v >> 16) & 255) + 59 * ((v >> 8) & 255) + 11 * (v & 255) + 50) /
                    100
              : v >> 24;
      out[x] = table[a];
    }
  }
  cairo_surface_destroy(layer);
  cairo_surface_mark_dirty(mask->surface);
  p->s.mask = mask;
}

static void xobject(Painter *p, Node *s) {
  Document *d = p->canvas->d;
  if (p->hidden || !visible(p->canvas, get(d, s, "OC"))) {
    return;
  }
  Node *type = get(d, s, "Subtype");
  if (named(type, "Form")) {
    nested(p, s, get(d, s, "Resources"), 1);
  } else if (named(type, "Image")) {
    graphics_files(&p->canvas->files, s);
    int stencil = image_flag(get(d, s, "ImageMask"));
    Palette palette = {0};
    int n = stencil ? 1 : color_space(p, get(d, s, "ColorSpace"), &palette, 0);
    if (!n) {
      return;
    }
    image(p, payload(d, s), whole(get(d, s, "Width"), 0), whole(get(d, s, "Height"), 0),
          n, whole(get(d, s, "BitsPerComponent"), stencil ? 1 : 8), get(d, s, "Decode"),
          get(d, s, "Mask"), stencil, image_flag(get(d, s, "Interpolate")),
          get(d, s, "SMask"), palette);
  }
}

static void append_text(Canvas *canvas, const char *s) {
  size_t n = strlen(s);
  if (canvas->used + n > 1048576) {
    canvas->d->error = 1;
    return;
  }
  if (canvas->used + n + 1 > canvas->capacity) {
    size_t cap = 2 * (canvas->used + n + 1) + 64;
    char *next = realloc(canvas->text, cap);
    if (!next) {
      canvas->d->error = 1;
      return;
    }
    canvas->text = next;
    canvas->capacity = cap;
  }
  memcpy(canvas->text + canvas->used, s, n + 1);
  canvas->used += n;
}

#include "marked.h"

static void move_text(Painter *p, double x, double y) {
  cairo_matrix_translate(&p->line, x, y);
  p->text = p->line;
}

static Node *char_proc(Document *d, Node *font, int ch) {
  Node *diff = get(d, get(d, font, "Encoding"), "Differences");
  int code = -1;
  for (Node *i = diff ? diff->first : NULL; i; i = i->next) {
    if (i->kind == Integer) {
      code = whole(i, -1);
    } else if (i->kind == Name && code >= 0 && code <= 255) {
      if (code++ == ch) {
        return get(d, get(d, font, "CharProcs"), i->str);
      }
    }
  }
  return NULL;
}

static void glyph_path(cairo_t *cr, const short *g) {
  while (*g) {
    int op = *g++;
    if (op == 1) {
      cairo_move_to(cr, g[0], g[1]);
      g += 2;
    } else if (op == 2) {
      cairo_line_to(cr, g[0], g[1]);
      g += 2;
    } else if (op == 3) {
      cairo_curve_to(cr, g[0], g[1], g[2], g[3], g[4], g[5]);
      g += 6;
    } else {
      cairo_close_path(cr);
    }
  }
}

static void show_text(Painter *p, Node *v) {
  if (!v || v->kind != String) {
    return;
  }
  Canvas *canvas = p->canvas;
  Document *d = canvas->d;
  cairo_t *cr = canvas->cr;
  State *s = &p->s;
  char *str = decode_text(v);
  if (!str) {
    d->error = 1;
    return;
  }
  if (!canvas->masking && !p->hidden && !p->replacement) {
    append_text(canvas, str);
  }
  free(str);
  Node *font = s->font, *base = get(d, font, "BaseFont"),
       *widths = get(d, font, "Widths");
  int first = whole(get(d, font, "FirstChar"), 0);
  int mono = base && base->kind == Name && strstr(base->str, "Courier");
  int type3 = named(get(d, font, "Subtype"), "Type3");
  cairo_path_t *old = cairo_copy_path(cr);
  cairo_new_path(cr);
  for (size_t i = 0; i < v->len && !d->error; i++) {
    if ((d->work += 32) > 5000000) {
      d->error = 1;
      break;
    }
    int ch = (unsigned char)v->str[i];
    const short *glyph =
        mono ? Mono_paths + Mono_offsets[ch] : Sans_paths + Sans_offsets[ch];
    double advance = glyph[0] / 2048.;
    if (first >= 0 && first <= ch) {
      advance = num(at(d, widths, ch - first), advance * 1000) / 1000;
    }
    if (!p->hidden && s->size && s->scale && s->mode != 3) {
      cairo_save(cr);
      cairo_transform(cr, &p->text);
      cairo_translate(cr, 0, s->rise);
      cairo_scale(cr, s->size * s->scale, s->size);
      if (type3) {
        double m[6] = {.001, 0, 0, .001, 0, 0};
        numbers(d, get(d, font, "FontMatrix"), m, 6);
        matrix(cr, m);
        nested(p, char_proc(d, font, ch), get(d, font, "Resources"), 0);
      } else {
        cairo_scale(cr, 1. / 2048, 1. / 2048);
        glyph_path(cr, glyph + 1);
      }
      cairo_restore(cr);
    }
    cairo_matrix_translate(
        &p->text,
        (s->size * advance + s->spacing + (ch == 32 ? s->word : 0)) * s->scale, 0);
  }
  if ((s->mode & 3) == 0 || (s->mode & 3) == 2) {
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
    paint_mark(p, 0);
  }
  if ((s->mode & 3) == 1 || (s->mode & 3) == 2) {
    paint_mark(p, 1);
  }
  if (s->mode >= 4) {
    if (p->letters) {
      cairo_append_path(cr, p->letters);
      cairo_path_destroy(p->letters);
    }
    p->letters = cairo_copy_path(cr);
  }
  cairo_new_path(cr);
  cairo_append_path(cr, old);
  cairo_path_destroy(old);
}

static void commands(Painter *p, Cursor c) {
  Document *d = p->canvas->d;
  cairo_t *cr = p->canvas->cr;
  State *s = &p->s;
  Node *args[64] = {0};
  double a[64] = {0};
  int n = 0;
  while (c.p < c.end && !d->error) {
    skip(&c);
    if (c.p == c.end) {
      break;
    }
    Node *v = parse(d, &c, 0, 1);
    if (!v) {
      d->error = 1;
      break;
    }
    if (v->kind != Operator) {
      if (n >= 64) {
        d->error = 1;
        break;
      }
      args[n] = v;
      a[n++] = num(v, 0);
      continue;
    }
    const char *op = v->str;
    Node *arg = n ? args[0] : NULL;
    const char *name = arg && arg->kind == Name ? arg->str : NULL;
#define IS(x) (!strcmp(op, x))
    /* Hidden sequences still update paths, graphics state and text advance.
     * Count nested tags until the matching EMC, independently of q/Q. */
    if (IS("BDC") || IS("BMC")) {
      begin_marked(p, arg, IS("BDC") && n == 2 ? args[1] : NULL);
    } else if (IS("EMC") && p->marked) {
      if (p->hidden) {
        p->hidden--;
      }
      if (p->replacement == p->marked) {
        p->replacement = 0;
      }
      p->marked--;
    } else if (IS("q")) {
      if (p->level == 48) {
        d->error = 1;
        break;
      }
      p->saved[p->level++] = *s;
      cairo_save(cr);
    } else if (IS("Q") && p->level) {
      *s = p->saved[--p->level];
      cairo_restore(cr);
    } else if (IS("cm") && n == 6) {
      matrix(cr, a);
    } else if (IS("m") && n == 2) {
      cairo_move_to(cr, a[0], a[1]);
    } else if (IS("l") && n == 2) {
      cairo_line_to(cr, a[0], a[1]);
    } else if (IS("c") && n == 6) {
      cairo_curve_to(cr, a[0], a[1], a[2], a[3], a[4], a[5]);
    } else if (IS("v") && n == 4) {
      double x, y;
      cairo_get_current_point(cr, &x, &y);
      cairo_curve_to(cr, x, y, a[0], a[1], a[2], a[3]);
    } else if (IS("y") && n == 4) {
      cairo_curve_to(cr, a[0], a[1], a[2], a[3], a[2], a[3]);
    } else if (IS("re") && n == 4) {
      cairo_rectangle(cr, a[0], a[1], a[2], a[3]);
    } else if (IS("h")) {
      cairo_close_path(cr);
    } else if (IS("W") || IS("W*")) {
      p->clip = IS("W") ? 1 : 2;
    } else if (IS("n") || IS("s") || IS("S") || IS("f") || IS("F") || IS("f*") ||
               IS("B") || IS("B*") || IS("b") || IS("b*")) {
      if (*op == 's' || *op == 'b') {
        cairo_close_path(cr);
      }
      paint_path(p, strchr("fFbB", *op) != NULL, strchr("sSbB", *op) != NULL,
                 op[1] == '*');
    } else if (IS("w") && n) {
      cairo_set_line_width(cr, a[0] > 0 ? a[0] : .5);
    } else if (IS("M") && n) {
      cairo_set_miter_limit(cr, a[0]);
    } else if (IS("j") && n && a[0] >= 0 && a[0] <= 2) {
      cairo_set_line_join(cr, (int)a[0]);
    } else if (IS("J") && n && a[0] >= 0 && a[0] <= 2) {
      cairo_set_line_cap(cr, (int)a[0]);
    } else if (IS("d") && n == 2) {
      dash(d, cr, arg, a[1]);
    } else if (IS("gs")) {
      graphics_state(p, get(d, get(d, p->resources, "ExtGState"), name));
    } else if (IS("cs") || IS("CS")) {
      Color *col = IS("cs") ? &s->fill : &s->stroke;
      Node *space = named(arg, "Pattern") || device_channels(d, arg)
                        ? arg
                        : get(d, get(d, p->resources, "ColorSpace"), name);
      col->pattern = NULL;
      col->pattern_space = named(space, "Pattern") || named(at(d, space, 0), "Pattern");
      if (col->pattern_space) {
        col->palette = (Palette){0};
        col->components = device_channels(d, at(d, space, 1));
      } else {
        col->components = color_space(p, arg, &col->palette, 0);
      }
      if (col->palette.bytes) {
        indexed_color(col, col->palette, 0);
      } else if (col->palette.tint) {
        tint_color(col, col->palette.tint, 1);
      } else {
        memset(col->rgb, 0, sizeof col->rgb);
      }
    } else if (IS("g") || IS("G") || IS("rg") || IS("RG") || IS("k") || IS("K") ||
               IS("sc") || IS("SC") || IS("scn") || IS("SCN")) {
      Color *col = *op >= 'a' ? &s->fill : &s->stroke;
      int count = (*op == 's' || *op == 'S')
                      ? (col->palette.nonmarking ? 0 : col->components)
                      : n;
      if (col->pattern_space && (*op == 's' || *op == 'S')) {
        col->pattern = NULL;
        if ((IS("scn") || IS("SCN")) && n == count + 1 && args[count]->kind == Name) {
          Node *dict = get(d, get(d, p->resources, "Pattern"), args[count]->str);
          if (dict && (col->pattern = reserve(d, sizeof *col->pattern))) {
            *col->pattern = (struct Pattern){dict, p->resources, p->base};
            if (count) {
              color(col, a, count);
            }
          }
        }
      } else if (n == count && (n == 1 || n == 3 || n == 4)) {
        col->pattern_space = 0;
        col->pattern = NULL;
        if ((*op == 's' || *op == 'S') && col->palette.bytes) {
          indexed_color(col, col->palette, a[0]);
        } else if ((*op == 's' || *op == 'S') && col->palette.tint) {
          tint_color(col, col->palette.tint, a[0]);
        } else if ((*op == 's' || *op == 'S') && col->palette.cal) {
          calibrated_color(col, col->palette.cal, a);
        } else {
          col->palette = (Palette){0};
          color(col, a, n);
        }
      }
    } else if (IS("Do")) {
      xobject(p, get(d, get(d, p->resources, "XObject"), name));
    } else if (IS("BI")) {
      inline_image(p, &c);
    } else if (IS("sh") && !p->hidden) {
      shading(p, get(d, get(d, p->resources, "Shading"), name));
    } else if (IS("BT")) {
      cairo_matrix_init_identity(&p->line);
      p->text = p->line;
    } else if (IS("ET") && p->letters) {
      cairo_append_path(cr, p->letters);
      cairo_path_destroy(p->letters);
      p->letters = NULL;
      cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
      cairo_clip(cr);
    } else if (IS("Tf") && n == 2) {
      s->font = get(d, get(d, p->resources, "Font"), name);
      s->size = a[1];
    } else if (IS("Tm") && n == 6) {
      cairo_matrix_init(&p->line, a[0], a[1], a[2], a[3], a[4], a[5]);
      p->text = p->line;
    } else if ((IS("Td") || IS("TD")) && n == 2) {
      if (IS("TD")) {
        s->leading = -a[1];
      }
      move_text(p, a[0], a[1]);
    } else if (IS("Ts") && n) {
      s->rise = a[0];
    } else if (IS("TL") && n) {
      s->leading = a[0];
    } else if (IS("T*")) {
      move_text(p, 0, -s->leading);
    } else if (IS("Tc") && n) {
      s->spacing = a[0];
    } else if (IS("Tw") && n) {
      s->word = a[0];
    } else if (IS("Tz") && n) {
      s->scale = a[0] / 100;
    } else if (IS("Tr") && n) {
      s->mode = whole(arg, 0);
    } else if ((IS("Tj") || IS("'") || IS("\"")) && n) {
      if (IS("\"") && n == 3) {
        s->word = a[0];
        s->spacing = a[1];
      }
      if (!IS("Tj")) {
        move_text(p, 0, -s->leading);
      }
      show_text(p, args[n - 1]);
    } else if (IS("TJ") && arg && arg->kind == Array) {
      for (Node *item = arg->first; item; item = item->next) {
        if (numeric(item)) {
          cairo_matrix_translate(&p->text, -item->number * s->size * s->scale / 1000,
                                 0);
        } else {
          show_text(p, item);
        }
      }
    }
#undef IS
    n = 0;
  }
}

/* PDF 1.7 algorithm 8.1 fits the upright bounds of the transformed
 * appearance to Rect. nested() subsequently applies the form matrix once. */
static int appearance_bounds(Document *d, Node *form, double *bounds) {
  double box[4], m[6] = {1, 0, 0, 1, 0, 0};
  Node *transform = get(d, form, "Matrix");
  if (!numbers(d, get(d, form, "BBox"), box, 4) ||
      (transform && transform->kind != Null && !numbers(d, transform, m, 6)) ||
      m[0] * m[3] == m[1] * m[2] || box[0] == box[2] || box[1] == box[3]) {
    return 0;
  }
  for (int axis = 0; axis < 2; ++axis) {
    double x0 = m[axis] * box[0], x1 = m[axis] * box[2];
    double y0 = m[axis + 2] * box[1], y1 = m[axis + 2] * box[3];
    bounds[axis] = fmin(x0, x1) + fmin(y0, y1) + m[axis + 4];
    bounds[axis + 2] = fmax(x0, x1) + fmax(y0, y1) + m[axis + 4];
  }
  return bounds[2] > bounds[0] && bounds[3] > bounds[1];
}

static void appearances(Painter *p, Node *list) {
  if (!list || list->kind != Array) {
    return;
  }
  Document *d = p->canvas->d;
  cairo_t *cr = p->canvas->cr;
  for (Node *it = list->first; it && !d->error; it = it->next) {
    Node *note = resolve(d, it);
    if (whole(get(d, note, "F"), 0) & 35) {
      continue;
    }
    if (!visible(p->canvas, get(d, note, "OC"))) {
      continue;
    }
    Node *s = get(d, get(d, note, "AP"), "N");
    if (!s) {
      continue;
    }
    Node *state = get(d, note, "AS");
    if (s->kind == Dict && state && state->kind == Name) {
      s = get(d, s, state->str);
    }
    /* The selected appearance is itself a Form XObject. Its layer can
     * suppress painting even when the annotation's layer is visible. */
    if (!visible(p->canvas, get(d, s, "OC"))) {
      continue;
    }
    double r[4], box[4];
    if (!numbers(d, get(d, note, "Rect"), r, 4) || !appearance_bounds(d, s, box) ||
        r[2] == r[0] || r[3] == r[1]) {
      continue;
    }
    cairo_save(cr);
    cairo_translate(cr, fmin(r[0], r[2]), fmin(r[1], r[3]));
    cairo_scale(cr, fabs(r[2] - r[0]) / (box[2] - box[0]),
                fabs(r[3] - r[1]) / (box[3] - box[1]));
    cairo_translate(cr, -box[0], -box[1]);
    nested(p, s, get(d, s, "Resources"), 1);
    cairo_restore(cr);
  }
}

static int render_page(Document *d, int index, int edge, const PdfView *view,
                       PdfPage *page) {
  Node *catalog = get(d, d->trailer, "Root"), *tree = get(d, catalog, "Pages");
  page->count = whole(get(d, tree, "Count"), 0);
  int requested = index;
  PageInfo info = {0};
  if (index >= page->count || !page_tree(d, tree, index, &info)) {
    return 0;
  }
  page->label = page_label(d, catalog, requested, page->count);
  double *box = page->crop_box;
  if (!page_box(d, info.media, NULL, page->media_box) ||
      !page_box(d, info.crop, page->media_box, box)) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    box[i] = fmax(box[i], page->media_box[i]);
    box[i + 2] = fmin(box[i + 2], page->media_box[i + 2]);
  }
  if (!page_box(d, get(d, info.page, "BleedBox"), box, page->bleed_box) ||
      !page_box(d, get(d, info.page, "TrimBox"), box, page->trim_box) ||
      !page_box(d, get(d, info.page, "ArtBox"), box, page->art_box)) {
    return 0;
  }
  Node *unit = get(d, info.page, "UserUnit");
  page->user_unit = !unit || unit->kind == Null ? 1 : num(unit, 0);
  if (!(page->user_unit > 0)) {
    return 0;
  }
  double w = box[2] - box[0], h = box[3] - box[1];
  if (!(w > 0 && h > 0)) {
    return 0;
  }
  int rotation = (info.rotation % 360 + 360) % 360;
  if (rotation % 90) {
    return 0;
  }
  page->rotation = rotation;
  double width = rotation % 180 ? h : w, height = rotation % 180 ? w : h;
  page->width = width * page->user_unit;
  page->height = height * page->user_unit;
  double scale = edge / fmax(w, h);
  if (!isfinite(scale / page->user_unit) || !(page->width > 0 && page->height > 0)) {
    return 0;
  }
  page->surface =
      cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)fmax(1, round(width * scale)),
                                 (int)fmax(1, round(height * scale)));
  cairo_t *cr = cairo_create(page->surface);
  cairo_set_source_rgb(cr, 1, 1, 1);
  cairo_paint(cr);
  cairo_scale(cr, scale, scale);
  if (rotation == 90) {
    cairo_matrix_t m = {0, 1, 1, 0, 0, 0};
    cairo_transform(cr, &m);
  } else if (rotation == 180) {
    cairo_translate(cr, w, 0);
    cairo_scale(cr, -1, 1);
  } else if (rotation == 270) {
    cairo_matrix_t m = {0, -1, -1, 0, h, w};
    cairo_transform(cr, &m);
  } else {
    cairo_translate(cr, 0, h);
    cairo_scale(cr, 1, -1);
  }
  cairo_translate(cr, -box[0], -box[1]);
  cairo_set_line_width(cr, 1);
  Canvas canvas = {.d = d, .cr = cr, .view = view, .page = info.page};
  Node *notes = get(d, info.page, "Annots");
  pdf_annotations(d, catalog, info.page, notes, page, requested);
  pdf_presentation(d, catalog, page, requested);
  box_guides(d, info.page, page);
  page_transition(d, info.page, &page->presentation);
  page_requirements(d, catalog, page);
  page_output_intents(d, catalog, info.page, page);
  page_viewports(d, info.page, page);
  page_metadata(d, catalog, info.page, page);
  pdf_open_actions(d, catalog, page);
  pdf_outlines(d, catalog, page, requested);
  pdf_articles(d, catalog, info.page, page, requested);
  pdf_files(&canvas.files, d, catalog, info.page, notes, page);
  index_layers(&canvas, get(d, catalog, "OCProperties"), scale / page->user_unit);
  Painter p = {.canvas = &canvas, .resources = info.resources};
  cairo_get_matrix(cr, &p.base);
  p.s.fill.alpha = p.s.stroke.alpha = p.s.scale = 1;
  p.s.fill.components = p.s.stroke.components = 1;
  Node *entry = raw_field(d, info.page, "Contents");
  Node *contents = resolve(d, entry);
  /* An omitted Contents describes a blank page. A referenced stream that
   * could not be parsed must not silently erase the page artwork. */
  if (entry && !contents) {
    d->error = 1;
  }
  if (contents && contents->kind == Null) {
    contents = NULL;
  }
  cairo_save(cr);
  State initial = p.s;
  for (Node *i = contents && contents->kind == Array ? contents->first : contents;
       i && !d->error; i = contents->kind == Array ? i->next : NULL) {
    Cursor c = payload(d, resolve(d, i));
    if (!c.p) {
      d->error = 1;
      break;
    }
    commands(&p, c);
  }
  while (p.level > 0) {
    p.level--;
    cairo_restore(cr);
  }
  if (p.letters) {
    cairo_path_destroy(p.letters);
  }
  cairo_restore(cr);
  p.s = initial;
  p.replacement = p.marked = p.hidden = 0;
  cairo_new_path(cr);
  appearances(&p, notes);
  if (canvas.gradient) {
    cairo_pattern_destroy(canvas.gradient);
  }
  for (SoftMask *mask = canvas.masks; mask; mask = mask->next) {
    cairo_surface_destroy(mask->surface);
  }
  page->text = canvas.text ? canvas.text : copy_text("");
  int ok = page->text && !d->error && !cairo_status(cr) &&
           !cairo_surface_status(page->surface);
  cairo_destroy(cr);
  return ok;
}

int pdf_read_page(const unsigned char *bytes, size_t length, int index, int edge,
                  PdfPage *out) {
  return pdf_read_page_view(bytes, length, index, edge, NULL, out);
}

int pdf_read_page_view(const unsigned char *bytes, size_t length, int index, int edge,
                       const PdfView *view, PdfPage *out) {
  if (!out || index < 0 || edge <= 0 || edge > 4096) {
    return 0;
  }
  Document d = {0};
  PdfPage page = {0};
  int ok = open_doc(&d, bytes, length) && render_page(&d, index, edge, view, &page);
  release_doc(&d);
  if (!ok) {
    pdf_page_clear(&page);
    return 0;
  }
  *out = page;
  return 1;
}
