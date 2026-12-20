#ifndef ZIRAN_PDF_EXPORT_H
#define ZIRAN_PDF_EXPORT_H
#include <glib.h>

/* The caller owns the template and releases it with g_free. */
static inline char *zx_pdf_export_template(const char *name) {
  const char *documents = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
  const char *home = g_get_home_dir();
  if (!documents && (!home || !g_path_is_absolute(home))) {
    return NULL;
  }
  char *directory = documents
                        ? g_build_filename(documents, "Ziran", "Print", NULL)
                        : g_build_filename(home, "Documents", "Ziran", "Print", NULL);
  char *path = NULL;
  if (g_path_is_absolute(directory) && g_utf8_validate(directory, -1, NULL) &&
      g_mkdir_with_parents(directory, 0700) == 0) {
    path = g_build_filename(directory, name, NULL);
  }
  g_free(directory);
  return path;
}

#endif
