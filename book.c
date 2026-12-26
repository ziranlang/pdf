#include "book.h"
#include "layout.h"
#include "rules.h"
#include "art.h"
#include "../json/host.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef __EMSCRIPTEN__
#include <avif/avif.h>
#include <cairo-ft.h>
#include <cairo-pdf.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <sys/stat.h>
#include <unistd.h>

#include "export.h"

static cairo_status_t write_pdf(void *stream, const unsigned char *data,
                                unsigned int length) {
  return fwrite(data, 1, length, stream) == length ? CAIRO_STATUS_SUCCESS
                                                   : CAIRO_STATUS_WRITE_ERROR;
}

static ZxValue field(ZxRuntime *r, ZxValue object, const char *key) {
  return object.type == ZX_OBJECT ? zx_get(r, object, zx_utf8(r, key)) : zx_void();
}

static double number(ZxRuntime *r, ZxValue object, const char *key, double initial) {
  ZxValue value = field(r, object, key);
  return value.type == ZX_NUMBER && isfinite(value.number) ? value.number : initial;
}

static const ZxResource *resource(ZxRuntime *r, ZxValue value) {
  if (value.type != ZX_OBJECT) {
    return NULL;
  }
  ZxValue index = field(r, value, "__ziranResource");
  return index.type == ZX_NUMBER && isfinite(index.number) && index.number >= 0 &&
                 index.number < r->program.resource_count &&
                 floor(index.number) == index.number
             ? &r->program.resources[(uint32_t)index.number]
             : NULL;
}

static cairo_surface_t *image(const ZxResource *source, int embed) {
  if (!source || !source->length) {
    return NULL;
  }
  GdkPixbuf *pixbuf = NULL;
  avifDecoder *decoder = NULL;
  avifRGBImage rgb = {0};
  const unsigned char *pixels = NULL;
  int width = 0, height = 0, stride = 0, channels = 4;
  if (!strcmp(source->mime, "image/avif")) {
    decoder = avifDecoderCreate();
    if (!decoder ||
        avifDecoderSetIOMemory(decoder, source->bytes, source->length) !=
            AVIF_RESULT_OK ||
        avifDecoderParse(decoder) != AVIF_RESULT_OK ||
        avifDecoderNextImage(decoder) != AVIF_RESULT_OK) {
      goto done;
    }
    avifRGBImageSetDefaults(&rgb, decoder->image);
    rgb.depth = 8;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    avifRGBImageAllocatePixels(&rgb);
    if (!rgb.pixels || avifImageYUVToRGB(decoder->image, &rgb) != AVIF_RESULT_OK) {
      goto done;
    }
    width = rgb.width;
    height = rgb.height;
    stride = rgb.rowBytes;
    pixels = rgb.pixels;
  } else {
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
    int ok = gdk_pixbuf_loader_write(loader, source->bytes, source->length, NULL);
    ok = gdk_pixbuf_loader_close(loader, NULL) && ok;
    pixbuf = ok ? gdk_pixbuf_loader_get_pixbuf(loader) : NULL;
    if (pixbuf) {
      g_object_ref(pixbuf);
      width = gdk_pixbuf_get_width(pixbuf);
      height = gdk_pixbuf_get_height(pixbuf);
      stride = gdk_pixbuf_get_rowstride(pixbuf);
      channels = gdk_pixbuf_get_n_channels(pixbuf);
      pixels = gdk_pixbuf_get_pixels(pixbuf);
    }
    g_object_unref(loader);
  }
done:;
  cairo_surface_t *surface = NULL;
  if (pixels && width > 0 && height > 0 && (size_t)width * height <= 16777216) {
    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    if (cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS) {
      unsigned char *data = cairo_image_surface_get_data(surface);
      int row = cairo_image_surface_get_stride(surface);
      int opaque = 1;
      for (int y = 0; y < height; y++) {
        uint32_t *out = (uint32_t *)(data + y * row);
        for (int x = 0; x < width; x++) {
          const unsigned char *in = pixels + y * stride + x * channels;
          unsigned alpha = channels == 4 ? in[3] : 255;
          opaque = opaque && alpha == 255;
          out[x] = alpha << 24 | ((in[0] * alpha + 127) / 255) << 16 |
                   ((in[1] * alpha + 127) / 255) << 8 | (in[2] * alpha + 127) / 255;
        }
      }
      cairo_surface_mark_dirty(surface);
      if (opaque && embed) {
        GdkPixbuf *rgb_image =
            gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, width, height);
        if (rgb_image) {
          unsigned char *target = gdk_pixbuf_get_pixels(rgb_image);
          int target_stride = gdk_pixbuf_get_rowstride(rgb_image);
          for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
              memcpy(target + y * target_stride + x * 3,
                     pixels + y * stride + x * channels, 3);
            }
          }
          gchar *jpeg = NULL;
          gsize length = 0;
          if (gdk_pixbuf_save_to_buffer(rgb_image, &jpeg, &length, "jpeg", NULL,
                                        "quality", "90", NULL)) {
            cairo_status_t status = cairo_surface_set_mime_data(
                surface, CAIRO_MIME_TYPE_JPEG, (unsigned char *)jpeg, length, g_free,
                jpeg);
            if (status != CAIRO_STATUS_SUCCESS) {
              g_free(jpeg);
            }
          }
          g_object_unref(rgb_image);
        }
      }
    } else {
      cairo_surface_destroy(surface);
      surface = NULL;
    }
  }
  if (pixbuf) {
    g_object_unref(pixbuf);
  }
  avifRGBImageFreePixels(&rgb);
  if (decoder) {
    avifDecoderDestroy(decoder);
  }
  return surface;
}

static void draw_image(cairo_t *draw, cairo_surface_t *surface, double x, double y,
                       double width, double height) {
  cairo_save(draw);
  cairo_rectangle(draw, x, y, width, height);
  cairo_clip(draw);
  cairo_translate(draw, x, y);
  double scale = width / cairo_image_surface_get_width(surface);
  cairo_scale(draw, scale, scale);
  cairo_set_source_surface(draw, surface, 0, 0);
  cairo_paint(draw);
  cairo_restore(draw);
}

static int flag(ZxRuntime *r, ZxValue object, const char *name) {
  ZxValue value = field(r, object, name);
  return value.type == ZX_BOOLEAN && value.number;
}

typedef PdfLayout Layout;

static Layout layout_for(ZxRuntime *r, ZxValue request) {
  Layout result = zx_pdf_layout(r, request);
  const double mm = 72.0 / 25.4;
  result.width *= mm;
  result.height *= mm;
  result.page_width *= mm;
  result.page_height *= mm;
  return result;
}

/* Rotate the finished raster at integer pixel boundaries. */
static cairo_surface_t *preview_turn(cairo_surface_t *source, int turns) {
  if (!turns) {
    return cairo_surface_reference(source);
  }
  int width = cairo_image_surface_get_width(source);
  int height = cairo_image_surface_get_height(source);
  cairo_surface_t *target = cairo_image_surface_create(
      CAIRO_FORMAT_RGB24, turns % 2 ? height : width, turns % 2 ? width : height);
  cairo_t *draw = cairo_create(target);
  if (turns == 1) {
    cairo_translate(draw, height, 0);
  }
  if (turns == 2) {
    cairo_translate(draw, width, height);
  }
  if (turns == 3) {
    cairo_translate(draw, 0, width);
  }
  cairo_rotate(draw, turns * 1.5707963267948966);
  cairo_set_source_surface(draw, source, 0, 0);
  cairo_pattern_set_filter(cairo_get_source(draw), CAIRO_FILTER_NEAREST);
  cairo_paint(draw);
  cairo_destroy(draw);
  return target;
}

/* Use one sheet transform, so neither line breaks nor image crops change. */
static void sheet_turn(cairo_t *draw, const Layout *layout) {
  const double width = (layout->booklet ? 2 : 1) * layout->page_width;
  const double height = layout->page_height;
  for (int n = 0; n < layout->turns; n++) {
    cairo_translate(draw, (layout->turns - n) % 2 ? height : width, 0);
    cairo_rotate(draw, 1.5707963267948966);
  }
}

static void guides(cairo_t *draw, const Layout *layout) {
  double half = layout->page_width, length = layout->page_height;
  cairo_save(draw);
  if (layout->fold_line) {
    double pattern[] = {3, 4};
    cairo_set_dash(draw, pattern, 2, 0);
    cairo_set_source_rgba(draw, 0.25, 0.28, 0.23, .55);
    cairo_set_line_width(draw, .55);
    cairo_move_to(draw, half, 0);
    cairo_line_to(draw, half, length);
    cairo_stroke(draw);
    cairo_set_dash(draw, NULL, 0, 0);
  }
  if (layout->staples) {
    for (int i = 0; i < 2; i++) {
      cairo_set_source_rgb(draw, 1 - i, 1 - i, 1 - i);
      cairo_set_line_width(draw, i ? .9 : 2);
      for (int n = 1; n <= 3; n += 2) {
        double y = length * n / 4;
        cairo_move_to(draw, half - 5, y);
        cairo_line_to(draw, half + 5, y);
        cairo_move_to(draw, half, y - 6);
        cairo_line_to(draw, half, y + 6);
      }
      cairo_stroke(draw);
    }
  } else if (layout->staple_lines) {
    // 10 mm long and 0.4 mm thick: a staple of 12 mm hides its line. The thin
    // white edge below it shows the line on a dark picture.
    for (int i = 0; i < 2; i++) {
      double ink = i ? .3 : 1, reach = (i ? 5 : 5.15) * 72 / 25.4;
      cairo_set_source_rgb(draw, ink, ink, ink);
      cairo_set_line_width(draw, (i ? .4 : .7) * 72 / 25.4);
      for (int n = 1; n <= 3; n += 2) {
        double y = length * n / 4;
        cairo_move_to(draw, half, y - reach);
        cairo_line_to(draw, half, y + reach);
      }
      cairo_stroke(draw);
    }
  }
  cairo_restore(draw);
}

/* The shared C99 core owns all ruled-page layout and moon geometry. */
static double rule_measure(void *host, const char *text, double size) {
  cairo_t *draw = host;
  cairo_set_font_size(draw, size);
  cairo_text_extents_t extents;
  cairo_text_extents(draw, text, &extents);
  return extents.x_advance;
}

static int rule_emit(void *host, const PdfRuleCommand *c) {
  cairo_t *draw = host;
  switch (c->op) {
  case PDF_RULE_SAVE:
    cairo_save(draw);
    break;
  case PDF_RULE_RESTORE:
    cairo_restore(draw);
    break;
  case PDF_RULE_CLIP:
    cairo_rectangle(draw, c->a, c->b, c->c, c->d);
    cairo_clip(draw);
    break;
  case PDF_RULE_COLOR:
    cairo_set_source_rgb(draw, c->a, c->b, c->c);
    break;
  case PDF_RULE_WIDTH:
    cairo_set_line_width(draw, c->a);
    break;
  case PDF_RULE_MOVE:
    cairo_move_to(draw, c->a, c->b);
    break;
  case PDF_RULE_LINE:
    cairo_line_to(draw, c->a, c->b);
    break;
  case PDF_RULE_CURVE:
    cairo_curve_to(draw, c->a, c->b, c->c, c->d, c->e, c->f);
    break;
  case PDF_RULE_ARC:
    cairo_new_sub_path(draw);
    cairo_arc(draw, c->a, c->b, c->c, c->d, c->e);
    break;
  case PDF_RULE_CLOSE:
    cairo_close_path(draw);
    break;
  case PDF_RULE_FILL:
    cairo_fill(draw);
    break;
  case PDF_RULE_STROKE:
    cairo_stroke(draw);
    break;
  case PDF_RULE_TRANSLATE:
    cairo_translate(draw, c->a, c->b);
    break;
  case PDF_RULE_SCALE:
    cairo_scale(draw, c->a, c->b);
    break;
  case PDF_RULE_IMAGE: /* Needs a picture host; section_emit draws it. */
    return 0;
  case PDF_RULE_TEXT:
    cairo_set_font_size(draw, c->c);
    cairo_move_to(draw, c->a, c->b);
    cairo_show_text(draw, c->text);
    break;
  }
  return cairo_status(draw) == CAIRO_STATUS_SUCCESS;
}

/* Host operations for the shared C99 book painter. Only one decoded surface is
 * needed: the painter emits each image immediately after requesting it. */
typedef struct {
  ZxRuntime *runtime;
  cairo_t *draw;
  cairo_surface_t *image;
  int embed;
} ArtHost;

static int art_image(void *opaque, ZxValue value, double *w, double *h) {
  ArtHost *host = opaque;
  if (host->image) {
    cairo_surface_destroy(host->image);
  }
  host->image = image(resource(host->runtime, value), host->embed);
  if (!host->image) {
    return -1;
  }
  *w = cairo_image_surface_get_width(host->image);
  *h = cairo_image_surface_get_height(host->image);
  return 0;
}

static double art_measure(void *opaque, const char *text, double size) {
  return rule_measure(((ArtHost *)opaque)->draw, text, size);
}

static int section_emit(void *opaque, const PdfRuleCommand *c) {
  ArtHost *host = opaque;
  if (c->op != PDF_RULE_IMAGE) {
    return rule_emit(host->draw, c);
  }
  if (!host->image) {
    return 0;
  }
  draw_image(host->draw, host->image, c->a, c->b, c->c, c->d);
  return cairo_status(host->draw) == CAIRO_STATUS_SUCCESS;
}

static int render_rules(ZxRuntime *r, cairo_t *draw, ZxValue rules,
                        const Layout *layout) {
  const double mm = 72.0 / 25.4;
  ArtHost host = {r, draw, NULL, !layout->preview};
  PdfRulePainter painter = {&host, section_emit, art_measure, art_image};
  cairo_save(draw);
  cairo_scale(draw, mm, mm);
  int ok = zx_pdf_rules(r, rules, layout->page_width / mm, layout->page_height / mm,
                        layout->moon_southern, &painter);
  cairo_restore(draw);
  if (host.image) {
    cairo_surface_destroy(host.image);
  }
  return ok;
}

static int art_emit(void *opaque, const PdfArtCommand *cmd) {
  ArtHost *host = opaque;
  cairo_t *draw = host->draw;
  if (cmd->op <= 13 || cmd->op == PDF_RULE_CURVE) {
    if (cmd->op == 7) {
      cairo_arc(draw, cmd->a, cmd->b, cmd->c, cmd->d, cmd->e);
      return cairo_status(draw) == CAIRO_STATUS_SUCCESS;
    }
    PdfRuleCommand rule = {cmd->op, cmd->a, cmd->b, cmd->c,
                           cmd->d,  cmd->e, cmd->f, cmd->text};
    return rule_emit(draw, &rule);
  }
  switch (cmd->op) {
  case 14:
    if (!host->image) {
      return 0;
    }
    draw_image(draw, host->image, cmd->a, cmd->b, cmd->c, cmd->d);
    break;
  case 16:
    cairo_set_source_rgba(draw, cmd->a, cmd->b, cmd->c, cmd->d);
    break;
  case 17:
    cairo_rotate(draw, cmd->a);
    break;
  case 18:
    cairo_new_sub_path(draw);
    break;
  default:
    return 0;
  }
  return cairo_status(draw) == CAIRO_STATUS_SUCCESS;
}

static int render_page(ZxRuntime *r, cairo_t *draw, ZxValue page, int folio,
                       const Layout *layout) {
  if (flag(r, page, "blank")) {
    return 1;
  }
  ZxValue rules = field(r, page, "rules");
  if (rules.type == ZX_ARRAY) {
    return render_rules(r, draw, rules, layout);
  }
  ArtHost host = {r, draw, NULL, !layout->preview};
  PdfArtPainter painter = {&host, art_emit, art_measure, art_image};
  int ok = zx_pdf_art(r, page, layout->page_width, layout->page_height, folio,
                      layout->bound, layout->booklet, &painter);
  if (host.image) {
    cairo_surface_destroy(host.image);
  }
  return ok;
}

static cairo_status_t append_png(void *data, const unsigned char *bytes,
                                 unsigned length) {
  g_byte_array_append(data, bytes, length);
  return CAIRO_STATUS_SUCCESS;
}

static ZxValue snapshot(ZxRuntime *r, cairo_surface_t *surface) {
  GByteArray *png = g_byte_array_new();
  if (cairo_surface_write_to_png_stream(surface, append_png, png) !=
      CAIRO_STATUS_SUCCESS) {
    g_byte_array_free(png, TRUE);
    return zx_void();
  }
  size_t size = png->len;
  unsigned char *bytes = g_byte_array_free(png, FALSE);
  uint32_t id = zx_resource_append(r, "image/png", bytes, size);
  ZxValue keys[] = {zx_utf8(r, "__ziranResource"), zx_utf8(r, "mime")};
  ZxValue values[] = {zx_number(id), zx_utf8(r, "image/png")};
  return zx_object(r, keys, values, 2);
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

#endif

ZxValue zx_pdf_book(ZxRuntime *r, ZxValue request) {
#ifdef __EMSCRIPTEN__
  (void)request;
  return zx_utf8(r, "{\"error\":\"book-export-unavailable\"}");
#else
  ZxValue pages = field(r, request, "pages");
  const ZxResource *font = resource(r, field(r, request, "font"));
  if (pages.type != ZX_ARRAY || !pages.heap->length || pages.heap->length > 2048 ||
      !font) {
    return zx_utf8(r, "{\"error\":\"book\"}");
  }
  Layout layout = layout_for(r, request);
  int slots = layout.booklet ? 2 : 1;
  if (!layout.valid || (layout.preview && pages.heap->length != (size_t)slots) ||
      (layout.booklet && pages.heap->length % 2 != 0)) {
    return zx_utf8(r, "{}");
  }
  FT_Library library = NULL;
  FT_Face face = NULL;
  if (FT_Init_FreeType(&library) ||
      FT_New_Memory_Face(library, font->bytes, font->length, 0, &face)) {
    if (library) {
      FT_Done_FreeType(library);
    }
    return zx_utf8(r, "{\"error\":\"font\"}");
  }
  char *path = NULL;
  FILE *output = NULL;
  if (!layout.preview) {
    path = zx_pdf_export_template("ziran-book-XXXXXX.pdf");
    int file = path ? mkstemps(path, 4) : -1;
    if (file >= 0) {
      output = fdopen(file, "wb");
      if (!output) {
        close(file);
        unlink(path);
      }
    }
    if (!output) {
      g_free(path);
      FT_Done_Face(face);
      FT_Done_FreeType(library);
      return zx_utf8(r, "{\"error\":\"file\"}");
    }
  }
  cairo_font_face_t *typeface = cairo_ft_font_face_create_for_ft_face(face, 0);
  /* A3 is twice the length of A5. Preserve fine strokes at A5 density. */
  double edge = fmax(layout.width, layout.height);
  double pixels = layout.preview_size > 0    ? layout.preview_size
                  : edge > 300 * 72.0 / 25.4 ? 2048
                                             : 1024;
  double zoom = pixels / edge;
  cairo_surface_t *pdf =
      layout.preview ? cairo_image_surface_create(CAIRO_FORMAT_RGB24,
                                                  (int)ceil(layout.width * zoom),
                                                  (int)ceil(layout.height * zoom))
                     : cairo_pdf_surface_create_for_stream(write_pdf, output,
                                                           layout.width, layout.height);
  cairo_t *draw = cairo_create(pdf);
  cairo_set_font_face(draw, typeface);
  ZxValue title = field(r, request, "title");
  char *name = title.type == ZX_STRING ? zx_to_utf8(r, title) : NULL;
  if (name && !layout.preview) {
    cairo_pdf_surface_set_metadata(pdf, CAIRO_PDF_METADATA_TITLE, name);
  }
  free(name);
  cairo_font_options_t *options = cairo_font_options_create();
  cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
  cairo_set_font_options(draw, options);
  cairo_font_options_destroy(options);
  if (layout.preview) {
    cairo_scale(draw, zoom, zoom);
  }
  int ok = 1, folio = 1;
  for (size_t i = 0; ok && i < pages.heap->length; i += slots) {
    if (layout.bound && flag(r, pages.heap->items[i], "rightHand") && folio % 2 == 0) {
      cairo_show_page(draw);
      folio++;
    }
    cairo_set_source_rgb(draw, 1, 1, 1);
    cairo_paint(draw);
    if (layout.preview) {
      ZxValue settings = field(r, request, "layout");
      ZxValue stock = field(r, settings, "previewPaperColor");
      if (stock.type == ZX_STRING) {
        char *color = zx_to_utf8(r, stock);
        unsigned red, green, blue;
        if (color && strlen(color) == 7 && color[0] == '#' &&
            strspn(color + 1, "0123456789abcdefABCDEF") == 6 &&
            sscanf(color + 1, "%2x%2x%2x", &red, &green, &blue) == 3) {
          cairo_set_source_rgb(draw, red / 255.0, green / 255.0, blue / 255.0);
          cairo_paint(draw);
        } else {
          ok = 0;
        }
        free(color);
      }
    }
    cairo_save(draw);
    sheet_turn(draw, &layout);
    for (int j = 0; ok && j < slots; j++) {
      ZxValue page = pages.heap->items[i + j];
      cairo_save(draw);
      cairo_translate(draw, j * layout.page_width, 0);
      if (layout.booklet && !layout.preview && flag(r, page, "rightHand")) {
        ZxValue caption_value = field(r, page, "caption");
        if (caption_value.type == ZX_STRING) {
          char *heading = zx_to_utf8(r, caption_value);
          if (heading) {
            heading[strcspn(heading, "\n")] = 0;
            char destination[48];
            snprintf(destination, sizeof destination, "page=%zu", i / slots + 1);
            cairo_pdf_surface_add_outline(pdf, CAIRO_PDF_OUTLINE_ROOT, heading,
                                          destination, 0);
            free(heading);
          }
        }
      }
      cairo_rectangle(draw, 0, 0, layout.page_width, layout.page_height);
      cairo_clip(draw);
      double label = number(r, page, "folio", folio);
      ok = label >= 1 && label <= 100000 &&
           render_page(r, draw, page, (int)label, &layout);
      cairo_restore(draw);
      folio++;
    }
    if (layout.booklet) {
      guides(draw, &layout);
    }
    cairo_restore(draw);
    if (!layout.preview) {
      cairo_show_page(draw);
    }
  }
  ok = ok && cairo_status(draw) == CAIRO_STATUS_SUCCESS;
  cairo_destroy(draw);
  ZxValue result = zx_void();
  if (ok && layout.preview) {
    cairo_surface_t *view = preview_turn(pdf, layout.preview_turns);
    ok = cairo_surface_status(view) == CAIRO_STATUS_SUCCESS;
    if (ok) {
      result = snapshot(r, view);
    }
    cairo_surface_destroy(view);
  }
  cairo_surface_finish(pdf);
  ok = ok && cairo_surface_status(pdf) == CAIRO_STATUS_SUCCESS;
  cairo_surface_destroy(pdf);
  cairo_font_face_destroy(typeface);
  FT_Done_Face(face);
  FT_Done_FreeType(library);
  if (output && fclose(output) != 0) {
    ok = 0;
  }
  if (!ok) {
    if (path) {
      unlink(path);
      g_free(path);
    }
    return zx_utf8(r, "{\"error\":\"render\"}");
  }
  ZxValue key = zx_utf8(r, layout.preview ? "image" : "path"),
          value = layout.preview ? result : zx_utf8(r, path);
  g_free(path);
  return pdf_wire(r, zx_object(r, &key, &value, 1));
#endif
}
