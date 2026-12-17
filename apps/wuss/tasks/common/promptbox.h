/* wuss/tasks/common/promptbox.h -- shared one-field prompt boxes */

#ifndef TASKS_COMMON_PROMPTBOX_H
#define TASKS_COMMON_PROMPTBOX_H

#ifdef WUSS_APP

#include <stddef.h>

#include "base/result.h"
#include "wuss/menu.h"
#include "wuss/window.h"
#include "wuss/wuss.h"

#define PROMPTBOX_LEN 255 /* bytes of text the field holds */

/* called as the box shows, to fill its field with up to size - 1 bytes */
typedef void (promptbox_fill_fn_t)(char   *text,
                                   size_t  size,
                                   void   *opaque);

/* called when the action button is clicked, after the box has been
 * dismissed (unless with ADJUST). A failure is returned to the click's
 * handler */
typedef result_t (promptbox_accept_fn_t)(const char *text,
                                         void       *opaque);

typedef struct promptbox promptbox_t;

/* add a use of the box, titled title, with a Cancel button and an action
 * button labelled verb. Every use shares one hidden box on a task of its
 * own. Give its window to the menu row row, flagged wuss_MENU_ITEM_PRE_OPEN,
 * to show it as that row's leaf. row is only compared, so it can be filled
 * in later */
result_t promptbox_create(wuss_t                 *wuss,
                          const wuss_menu_item_t *row,
                          const char             *title,
                          const char             *verb,
                          promptbox_fill_fn_t    *fill,
                          promptbox_accept_fn_t  *accept,
                          void                   *opaque,
                          promptbox_t           **out);

/* show the box on its own at the pointer, as for a key */
result_t promptbox_open(promptbox_t *lp);

/* remove a use of the box. The last use destroys the box and its task. Safe
 * to pass NULL */
void promptbox_destroy(promptbox_t *doomed);

wuss_window_t *promptbox_window(const promptbox_t *lp);

#endif /* WUSS_APP */

#endif /* TASKS_COMMON_PROMPTBOX_H */
