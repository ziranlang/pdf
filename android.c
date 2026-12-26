#include "layout.h"
#include "android.h"
#include "zx/heap.h"
#include "../json/host.h"
#include "rules.h"
#include "art.h"
#include "viewer.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  ZxRuntime *runtime;
  Viewer viewer;
  ZxJavaService *java;
  jmethodID font, preview, measure, image, clear_images;
  unsigned char *bytes;
  size_t length;
  int base, id;
} Pdf;

static int load(void *opaque, int id, const unsigned char **bytes, size_t *length,
                const char **mime, int *edge) {
  Pdf *p = opaque;
  if (id != p->id || !p->bytes) {
    return 0;
  }
  *bytes = p->bytes;
  *length = p->length;
  *mime = "image/png";
  *edge = 0;
  return 1;
}

static void loaded(void *opaque, int id, int decoded) {
  (void)opaque;
  (void)id;
  (void)decoded;
}

static ZxValue field(ZxRuntime *r, ZxValue object, const char *name) {
  return object.type == ZX_OBJECT ? zx_get(r, object, zx_utf8(r, name)) : zx_void();
}

typedef struct {
  Pdf *pdf;
  JNIEnv *env;
  ZxValue commands;
  size_t count, budget;
  int failed;
  int image_count;
} RuleOutput;

static int emit(void *opaque, const PdfRuleCommand *cmd) {
  RuleOutput *out = opaque;
  if (out->count >= out->budget) {
    return 0;
  }
  ZxRuntime *r = out->pdf->runtime;
  ZxValue values[] = {zx_number(cmd->op),
                      zx_number(cmd->a),
                      zx_number(cmd->b),
                      zx_number(cmd->c),
                      zx_number(cmd->d),
                      zx_number(cmd->e),
                      zx_utf8(r, cmd->text ? cmd->text : ""),
                      zx_number(cmd->f)};
  zx_set(r, out->commands, zx_number(out->count++),
         zx_array(r, values, cmd->op == PDF_RULE_CURVE ? 8 : 7));
  return 1;
}

static double measure(void *opaque, const char *text, double size) {
  RuleOutput *out = opaque;
  ZxValue value = zx_utf8(out->pdf->runtime, text);
  JNIEnv *env = out->env;
  jstring string = (*env)->NewString(env, (const jchar *)value.heap->text,
                                     (jsize)value.heap->length);
  double width = string ? (*env)->CallDoubleMethod(env, out->pdf->java->object,
                                                   out->pdf->measure, string, size)
                        : NAN;
  if (string) {
    (*env)->DeleteLocalRef(env, string);
  }
  if ((*env)->ExceptionCheck(env)) {
    (*env)->ExceptionClear(env);
    out->failed = 1;
    return NAN;
  }
  if (!isfinite(width)) {
    out->failed = 1;
  }
  return width;
}

static int art_emit(void *opaque, const PdfArtCommand *cmd) {
  RuleOutput *out = opaque;
  if (out->count >= out->budget) {
    return 0;
  }
  ZxRuntime *r = out->pdf->runtime;
  ZxValue v[] = {zx_number(cmd->op),
                 zx_number(cmd->a),
                 zx_number(cmd->b),
                 zx_number(cmd->c),
                 zx_number(cmd->d),
                 zx_number(cmd->e),
                 zx_utf8(r, cmd->text ? cmd->text : ""),
                 zx_number(cmd->f)};
  zx_set(r, out->commands, zx_number(out->count++), zx_array(r, v, 8));
  return 1;
}

static int art_image(void *opaque, ZxValue value, double *width, double *height) {
  RuleOutput *out = opaque;
  Pdf *p = out->pdf;
  ZxRuntime *r = p->runtime;
  JNIEnv *env = out->env;
  ZxValue resource = field(r, value, "__ziranResource"),
          image = field(r, value, "__ziranImage");
  const unsigned char *bytes = NULL;
  size_t length = 0;
  const char *mime = NULL;
  int edge = 0;
  if (resource.type == ZX_NUMBER && isfinite(resource.number) && resource.number >= 0 &&
      resource.number < r->program.resource_count &&
      floor(resource.number) == resource.number) {
    const ZxResource *source = &r->program.resources[(uint32_t)resource.number];
    bytes = source->bytes;
    length = source->length;
    mime = source->mime;
  } else if (image.type == ZX_NUMBER && isfinite(image.number) && image.number > 0 &&
             image.number <= 2147483647 && floor(image.number) == image.number) {
    const ZxImageProvider *provider = zx_image_provider_for(r, (int)image.number);
    if (provider && !provider->load(provider->host, (int)image.number, &bytes, &length,
                                    &mime, &edge)) {
      bytes = NULL;
    }
  }
  if (!bytes || !length || length > 32u * 1024u * 1024u) {
    return -1;
  }
  jbyteArray array = (*env)->NewByteArray(env, (jsize)length);
  if (!array) {
    return -1;
  }
  (*env)->SetByteArrayRegion(env, array, 0, (jsize)length, (const jbyte *)bytes);
  jstring format = (*env)->NewStringUTF(env, mime ? mime : "");
  if (!format) {
    (*env)->DeleteLocalRef(env, array);
    return -1;
  }
  jlong packed = (*env)->CallLongMethod(env, p->java->object, p->image, array, format);
  (*env)->DeleteLocalRef(env, format);
  (*env)->DeleteLocalRef(env, array);
  if ((*env)->ExceptionCheck(env)) {
    (*env)->ExceptionClear(env);
    out->failed = 1;
    return -1;
  }
  *width = (uint64_t)packed >> 32;
  *height = (uint64_t)packed & 0xffffffffu;
  return (*width > 0 && *height > 0) ? out->image_count++ : -1;
}

static int flag(ZxRuntime *r, ZxValue object, const char *name) {
  ZxValue value = field(r, object, name);
  return value.type == ZX_BOOLEAN && value.number;
}

static int rules(Pdf *p, JNIEnv *env, ZxValue request) {
  ZxRuntime *r = p->runtime;
  ZxValue pages = field(r, request, "pages"), layout = field(r, request, "layout");
  if (pages.type != ZX_ARRAY || !pages.heap->length || pages.heap->length > 2048) {
    return 0;
  }
  PdfLayout geometry = zx_pdf_layout(r, request);
  if (!geometry.valid) {
    return 0;
  }
  int booklet = geometry.booklet;
  double width = geometry.page_width, height = geometry.page_height;
  ZxValue keys[] = {zx_utf8(r, "width"),        zx_utf8(r, "height"),
                    zx_utf8(r, "booklet"),      zx_utf8(r, "turns"),
                    zx_utf8(r, "previewTurns"), zx_utf8(r, "previewSize")};
  ZxValue values[] = {zx_number(width * (booklet ? 2 : 1)),
                      zx_number(height),
                      zx_boolean(booklet),
                      zx_number(geometry.turns),
                      zx_number(geometry.preview_turns),
                      zx_number(geometry.preview_size)};
  zx_set(r, request, zx_utf8(r, "__sheet"), zx_object(r, keys, values, 6));
  ZxValue southern = field(r, layout, "moonSouthern");
  (*env)->CallVoidMethod(env, p->java->object, p->clear_images);
  size_t total = 0;
  int image_count = 0;
  for (size_t i = 0; i < pages.heap->length; i++) {
    ZxValue page = pages.heap->items[i], sections = field(r, page, "rules");
    if (flag(r, page, "blank")) {
      continue;
    }
    if (sections.type != ZX_VOID && sections.type != ZX_ARRAY) {
      return 0;
    }
    RuleOutput out = {.pdf = p,
                      .env = env,
                      .commands = zx_array(r, NULL, 0),
                      .budget = 250000 - total,
                      .image_count = image_count};
    int ok;
    if (sections.type == ZX_ARRAY) {
      zx_set(r, page, zx_utf8(r, "__ruleOps"), out.commands);
      PdfRulePainter painter = {&out, emit, measure, art_image};
      ok = zx_pdf_rules(r, sections, width, height,
                        !(southern.type == ZX_BOOLEAN && !southern.number), &painter);
    } else {
      zx_set(r, page, zx_utf8(r, "__artOps"), out.commands);
      PdfArtPainter painter = {&out, art_emit, measure, art_image};
      ZxValue folio = field(r, page, "folio");
      double label = folio.type == ZX_NUMBER && isfinite(folio.number) ? folio.number
                                                                       : (double)i + 1;
      if (label < 1 || label > 100000) {
        return 0;
      }
      ok = zx_pdf_art(r, page, width * 72 / 25.4, height * 72 / 25.4, (int)label,
                      layout.type != ZX_OBJECT, booklet, &painter);
    }
    if (!ok || out.failed) {
      return 0;
    }
    image_count = out.image_count;
    total += out.count;
  }
  return 1;
}

/* Replies are raw JSON data. A value with no RFC 8259 form is a defect in
 * this provider: fail with its name instead of dropping it. */
static ZxValue pdf_wire(ZxRuntime *r, ZxValue data) {
  ZiranJsonHostResult written = ziran_json_host_write(r, data);
  if (written.error) {
    zx_error("pdf JSON data: %s", written.error);
  }
  return written.value;
}

static ZxValue call(ZxRuntime *r, void *opaque, ZxValue input) {
  Pdf *p = opaque;
  if (input.type != ZX_STRING || input.heap->length > 4u * 1024u * 1024u) {
    return zx_utf8(r, "{\"error\":\"request\"}");
  }
  ZxValue request = ziran_json_host_read(r, input).value;
  ZxValue op = field(r, request, "op");
  ZxValue viewed = viewer_call(r, &p->viewer, request, op);
  if (viewed.type != ZX_VOID) {
    return viewed;
  }
  int book = op.type == ZX_STRING && op.heap->length == 4 && op.heap->text[0] == 'b' &&
             op.heap->text[1] == 'o' && op.heap->text[2] == 'o' &&
             op.heap->text[3] == 'k';
  if (!book) {
    return zx_utf8(r, "{\"error\":\"request\"}");
  }
  ZxValue font = field(r, request, "font"), index = field(r, font, "__ziranResource");
  JNIEnv *env = NULL;
  if ((*p->java->vm)->GetEnv(p->java->vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
    return zx_utf8(r, "{\"error\":\"thread\"}");
  }
  if (font.type != ZX_VOID) {
    if (index.type != ZX_NUMBER || !isfinite(index.number) || index.number < 0 ||
        index.number >= r->program.resource_count ||
        floor(index.number) != index.number) {
      return zx_utf8(r, "{\"error\":\"font\"}");
    }
    const ZxResource *resource = &r->program.resources[(uint32_t)index.number];
    if (!resource->length || resource->length > 32u * 1024u * 1024u) {
      return zx_utf8(r, "{\"error\":\"font\"}");
    }
    jbyteArray bytes = (*env)->NewByteArray(env, (jsize)resource->length);
    if (bytes) {
      (*env)->SetByteArrayRegion(env, bytes, 0, (jsize)resource->length,
                                 (const jbyte *)resource->bytes);
      (*env)->CallVoidMethod(env, p->java->object, p->font, bytes);
      (*env)->DeleteLocalRef(env, bytes);
    }
    if (!bytes || (*env)->ExceptionCheck(env)) {
      (*env)->ExceptionClear(env);
      return zx_utf8(r, "{\"error\":\"font\"}");
    }
  }
  if (font.type == ZX_VOID || !rules(p, env, request)) {
    if ((*env)->ExceptionCheck(env)) {
      (*env)->ExceptionClear(env);
    }
    (*env)->CallVoidMethod(env, p->java->object, p->clear_images);
    return zx_utf8(r, "{\"error\":\"render\"}");
  }
  input = pdf_wire(r, request);
  ZxValue reply = zx_java_call(r, p->java, input);
  (*env)->CallVoidMethod(env, p->java->object, p->clear_images);
  ZxValue result = ziran_json_host_read(r, reply).value;
  ZxValue preview = field(r, result, "previewReady");
  if (preview.type == ZX_BOOLEAN && preview.number) {
    jbyteArray array = (*env)->CallObjectMethod(env, p->java->object, p->preview);
    if ((*env)->ExceptionCheck(env)) {
      (*env)->ExceptionClear(env);
      array = NULL;
    }
    if (!array) {
      return zx_utf8(r, "{\"error\":\"preview\"}");
    }
    jsize size = (*env)->GetArrayLength(env, array);
    unsigned char *bytes =
        size > 0 && size <= 8 * 1024 * 1024 ? malloc((size_t)size) : NULL;
    if (bytes) {
      (*env)->GetByteArrayRegion(env, array, 0, size, (jbyte *)bytes);
    }
    (*env)->DeleteLocalRef(env, array);
    if ((*env)->ExceptionCheck(env)) {
      (*env)->ExceptionClear(env);
      free(bytes);
      bytes = NULL;
    }
    if (!bytes) {
      return zx_utf8(r, "{\"error\":\"preview\"}");
    }
    free(p->bytes);
    p->bytes = bytes;
    p->length = (size_t)size;
    p->id = p->base + ((p->id - p->base + 1) % (ZX_IMAGE_SPAN - 1)) + 1;
    ZxValue image_keys[] = {zx_utf8(r, "__ziranImage"), zx_utf8(r, "mime")};
    ZxValue image_values[] = {zx_number(p->id), zx_utf8(r, "image/png")};
    ZxValue key = zx_utf8(r, "image"),
            value = zx_object(r, image_keys, image_values, 2);
    return pdf_wire(r, zx_object(r, &key, &value, 1));
  }
  return reply;
}

static void dispose(void *opaque) {
  Pdf *p = opaque;
  zx_image_provider_close(p->runtime, p);
  viewer_clear(&p->viewer);
  zx_java_dispose(p->java);
  free(p->bytes);
  free(p);
}

void zx_pdf_prepare(ZxRuntime *r, void *platform) {
  Pdf *p = calloc(1, sizeof *p);
  if (!p) {
    zx_error("cannot allocate pdf service");
  }
  p->runtime = r;
  p->viewer.runtime = r;
  p->java = zx_java_window_service(platform, "com/ziran/modules/Pdf");
  JNIEnv *env = ((ZxAndroidContext *)platform)->env;
  jclass type = (*env)->GetObjectClass(env, p->java->object);
  p->font = (*env)->GetMethodID(env, type, "setFont", "([B)V");
  p->preview = (*env)->GetMethodID(env, type, "takePreview", "()[B");
  p->image = (*env)->GetMethodID(env, type, "setImage", "([BLjava/lang/String;)J");
  p->clear_images = (*env)->GetMethodID(env, type, "clearImages", "()V");
  p->measure = (*env)->GetMethodID(env, type, "measure", "(Ljava/lang/String;D)D");
  (*env)->DeleteLocalRef(env, type);
  if (!p->font || !p->preview || !p->measure || !p->image || !p->clear_images) {
    zx_error("invalid Android pdf service");
  }
  p->base = zx_image_provider(r, load, loaded, p);
  p->id = p->base;
  zx_register_service(r, "pdf", call, p, dispose);
}
