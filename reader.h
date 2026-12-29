#ifndef ZIRAN_PDF_READER_H
#define ZIRAN_PDF_READER_H
#include <cairo.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  double *values;
  size_t count;
} PdfCoordinates;

typedef struct {
  const char *style, *effect;
  double horizontal_radius, vertical_radius, intensity;
  PdfCoordinates dashes;
  double short_pattern[4];
} PdfBorderDetails;

typedef struct {
  PdfBorderDetails *border_details;
  char *subtype;
  PdfCoordinates quad_points, line, vertices, callout, insets;
  PdfCoordinates *ink;
  size_t stroke_count;
  char interior_color[8];
  const char *start_ending, *end_ending, *caption_position;
  double leader_length, leader_extension, leader_offset, caption_offset[2];
  int show_caption;
  double rect[4];
  unsigned flags;
  char *name, *contents, *modified, *author, *subject;
  char color[8], *created;
  double border, opacity, fill_opacity;
  char *language, *blend_mode, *rich_contents, *intent, *reply_type;
  char *icon, *state, *state_model;
  int structure_parent, open;
  /* Zero-based indices into the returned page annotations, or -1. */
  int popup, popup_parent, in_reply_to;
} PdfAnnotation;

/* One file association. Filenames and checksums are untrusted declarations. */
typedef struct {
  const char *source;
  int annotation, object_number, generation, stream_number, stream_generation;
  int xobject_number, xobject_generation;
  int structure_number, structure_generation;
  int size, encoded_length, decoded_length, volatile_file;
  char *key, *filename, *unicode_name, *description, *relationship, *file_system;
  char *mime, *created, *modified, *checksum;
} PdfFile;

typedef struct PdfTarget {
  const char *relation;
  int page, annotation;
  char *name_hex, *page_key_hex, *annotation_name;
  struct PdfTarget *next;
} PdfTarget;

typedef struct {
  PdfTarget *target;
  int annotation, page, count, is_map, parent, new_window;
  unsigned retain;
  double args[4];
  const char *fit, *highlight, *action, *command, *key_type, *trigger;
  char *uri, *base, *filename, *key_hex;
} PdfLink;

typedef struct {
  char *title;
  char color[8];
  int parent, visible, expanded, flags, structure_number, structure_generation;
  PdfLink *actions;
  size_t action_count;
} PdfOutline;

typedef struct {
  char **items;
  size_t count;
} PdfStrings;

typedef struct {
  const char *state;
  int object_number, generation, fitted;
  size_t decoded_length;
  double bounds[4], rect[4];
} PdfWidgetIcon;

typedef struct {
  PdfWidgetIcon icons[3];
  int icon_count, fit_bounds, caption_measured;
  double caption_width, caption_height;
  const char *scale_when, *scale_type;
  double alignment[2];
  int rotation, text_position;
  char border_color[8], background_color[8];
  char *caption, *rollover_caption, *down_caption;
} PdfWidgetAppearance;

typedef struct {
  const char *highlight;
  PdfWidgetAppearance *appearance;
  int annotation, flags, max_length, alignment, top_index;
  const char *kind;
  char *name, *alternate, *mapping, *appearance_state, *default_appearance;
  PdfStrings values, defaults, exports, labels;
  int *indices;
  size_t index_count;
} PdfWidget;

typedef struct {
  int object_number, generation, page, page_order;
  double rect[4];
} PdfBead;

typedef struct {
  int object_number, generation, metadata_number, metadata_generation;
  char *title, *author;
  PdfBead *beads;
  size_t bead_count;
} PdfArticle;

typedef struct {
  const char *style;
  double duration, scale;
  int vertical, outward, direction, opaque;
} PdfTransition;

typedef struct {
  const char *box;
  double rect[4], width;
  char color[8];
  PdfCoordinates dashes;
} PdfBoxGuide;

typedef struct {
  const char *print_scaling, *duplex;
  int copies, pick_tray, enforce_scaling, print_selected;
  PdfCoordinates print_ranges;
  PdfBoxGuide *guides;
  size_t guide_count;
  double advance_after;
  PdfTransition transition;
  const char *layout, *mode, *window_mode, *side;
  int right_to_left, facing_page, hide_toolbar, hide_menubar, hide_window_ui;
  int fit_window, center_window, display_doc_title, complete;
  const char *window_title; /* Borrows metadata.title. */
  double view_area[4], view_clip[4], print_area[4], print_clip[4];
} PdfPresentation;

typedef struct {
  char *title, *author, *subject, *keywords, *creator, *producer, *pdfx_version,
      *language;
  char created[26], modified[26], page_modified[26];
  const char *trapped;
  PdfStrings apple_keywords;
  int complete;
} PdfMetadata;

typedef struct {
  char *key, *label;
  const char *subtype;
  int order, visible, editable, sort_rank, ascending;
} PdfCollectionField;

typedef struct {
  char *text, *prefix;
  double number;
  int numeric;
} PdfCollectionCell;

typedef struct {
  int id, parent, object_number;
  char *name, *description;
  char created[26], modified[26];
  PdfCollectionCell *cells;
} PdfCollectionFolder;

typedef struct {
  PdfCollectionFolder *folders;
  size_t folder_count;
  int *row_folders;
  char colors[5][8];
  const char *direction;
  double position;
  const char *view;
  int initial_file, complete;
  PdfCollectionField *fields;
  PdfCollectionCell *cells;
  size_t columns, rows;
} PdfCollection;

typedef struct {
  char *unit, *thousands, *decimal, *prefix, *suffix;
  const char *fraction;
  double factor;
  int denominator, fixed, unit_first;
} PdfNumberFormat;

typedef struct {
  const char *type;
  int epsg;
  char *wkt;
} PdfCoordinateSystem;

typedef struct {
  PdfCoordinateSystem source, display;
  const char *units[3];
  PdfCoordinates bounds, page_points, ground_points, matrix;
} PdfGeospatial;

typedef struct {
  PdfGeospatial *geo;
  char *name, *ratio;
  double box[4], origin[2], width, height, y_to_x;
  /* X, Y, distance, area, angle and slope. Absent Y borrows X on read. */
  PdfNumberFormat *formats[6];
  size_t counts[6];
} PdfViewport;

typedef struct {
  int number, generation, components, encoded_length, decoded_length, declared_length;
  const char *space, *alternate;
  char version[16], device_class[5];
  double range[8];
} PdfOutputProfile;

typedef struct {
  char *name, *space, *version_hex, *checksum_hex;
  PdfStrings colorants, urls;
} PdfProfileReference;

typedef struct {
  PdfProfileReference *reference;
  const char *subtype;
  char *identifier, *condition, *registry, *info;
  PdfOutputProfile profile;
} PdfOutputIntent;

typedef struct {
  const char *kind;
  char *script;
} PdfRequirementHandler;

typedef struct {
  char *prefix;
  const char *base;
  int level;
} PdfRequirementExtension;

typedef struct {
  const char *kind;
  int penalty;
  char *version;
  PdfRequirementExtension *extensions;
  size_t extension_count;
  PdfRequirementHandler *handlers;
  size_t handler_count;
  /* Declared DigSig or Encrypt dictionary, never a verification result. */
  char *filter;
  int target_number, target_generation;
} PdfRequirement;

typedef struct {
  PdfRequirement *requirements;
  size_t requirement_count;
  int requirements_complete;
  PdfOutputIntent *output_intents;
  size_t output_intent_count;
  int output_intents_complete, page_output_intents;
  PdfViewport *viewports;
  size_t viewport_count;
  int viewports_complete;
  PdfMetadata metadata;
  PdfCollection collection;
  PdfPresentation presentation;
  PdfLink *open_actions;
  size_t open_action_count;
  int open_actions_complete;
  PdfArticle *articles;
  size_t article_count;
  int articles_complete;
  PdfOutline *outlines;
  size_t outline_count;
  int outlines_complete;
  PdfWidget *widgets;
  size_t widget_count;
  int widgets_complete;
  PdfLink *widget_actions;
  size_t widget_action_count;
  int widget_actions_complete;
  PdfLink *page_actions;
  size_t page_action_count;
  int page_actions_complete;
  PdfLink *links;
  size_t link_count;
  int links_complete;
  int count;
  double width, height, user_unit;
  int rotation;
  double media_box[4], crop_box[4], bleed_box[4], trim_box[4], art_box[4];
  char *text, *label;
  cairo_surface_t *surface;
  PdfAnnotation *annotations;
  size_t annotation_count;
  int annotations_complete;
  PdfFile *files;
  size_t file_count;
  int files_complete;
} PdfPage;

/* Borrowed UTF-8 viewer attributes for optional content. NULL fields are
 * unspecified. Language is a hyphen-separated language tag. */
typedef struct {
  const char *language, *name, *title, *organization;
} PdfView;

int pdf_read_page_view(const unsigned char *bytes, size_t length, int index, int edge,
                       const PdfView *view, PdfPage *out);

/* Zero-based page. On success the caller owns the result until pdf_page_clear. */
int pdf_read_page(const unsigned char *bytes, size_t length, int index, int edge,
                  PdfPage *out);
void pdf_page_clear(PdfPage *page);

/* A declared key or array slot with a decoded value and original reference.
 * A model describes one container, not the entire document. */
typedef struct {
  char *key, *value;
  const char *declaration, *type, *status;
  int object_number, generation;
} PdfField;

typedef struct {
  PdfField *fields;
  size_t count;
} PdfFields;

int pdf_read_object(const unsigned char *bytes, size_t length, int number,
                    int generation, const char *model, PdfFields *out);
void pdf_fields_clear(PdfFields *fields);
#endif
