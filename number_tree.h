#ifndef ZIRAN_PDF_NUMBER_TREE_H
#define ZIRAN_PDF_NUMBER_TREE_H
#include "dictionary.h"

/* A label range continues until the next key, even across gaps between
 * child Limits. Descend only into the last subtree starting at or before
 * the requested key. A negative low permits any first key. Check that its actual
 * boundaries match its parent. */
static Node *number_range(Document *d, Node *tree, int index, int low, int high,
                          int *start) {
  for (int depth = 0; depth < 32 && tree && tree->kind == Dict; depth++) {
    Node *kids = get(d, tree, "Kids"), *nums = get(d, tree, "Nums");
    if (kids && nums) {
      return NULL;
    }
    int previous = -1;
    Node *selected = NULL;
    if (nums && nums->kind == Array) {
      for (Node *key = nums->first; key; key = key->next->next) {
        if (++d->work > 5000000) {
          d->error = 1;
          return NULL;
        }
        int n = whole(resolve(d, key), -1);
        if (!key->next || n <= previous || n > high ||
            (previous == -1 && low >= 0 && n != low)) {
          return NULL;
        }
        if (n <= index) {
          *start = n;
          selected = key->next;
        }
        previous = n;
      }
      return depth && previous != high ? NULL : resolve(d, selected);
    }
    if (!kids || kids->kind != Array || kids->count > 4096) {
      return NULL;
    }
    int first = -1, last = -1;
    for (Node *entry = kids->first; entry; entry = entry->next) {
      Node *child = resolve(d, entry), *limits = get(d, child, "Limits");
      if (!limits || limits->kind != Array || limits->count != 2) {
        return NULL;
      }
      int a = whole(at(d, limits, 0), -1), b = whole(at(d, limits, 1), -1);
      if (a <= previous || b < a || b > high ||
          (previous == -1 && low >= 0 && a != low)) {
        return NULL;
      }
      if (a <= index) {
        selected = child;
        first = a;
        last = b;
      }
      previous = b;
    }
    if (depth && previous != high) {
      return NULL;
    }
    tree = selected;
    low = first;
    high = last;
  }
  return NULL;
}

#endif
