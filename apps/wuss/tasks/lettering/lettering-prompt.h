/* wuss/tasks/lettering/lettering-prompt.h -- Lettering's one-field boxes */

#ifndef TASKS_LETTERING_PROMPT_H
#define TASKS_LETTERING_PROMPT_H

#ifdef WUSS_APP

#include <stddef.h>

#include "base/result.h"
#include "wuss/window.h"
#include "wuss/wuss.h"

#define LETTERINGPROMPT_LEN 255 /* bytes of text the field holds */

/* called as the box shows, to fill its field with up to size - 1 bytes */
typedef void (letteringprompt_fill_fn_t)(char   *text,
                                         size_t  size,
                                         void   *opaque);

/* called when the action button is clicked, after the box has been
 * dismissed (unless with ADJUST). A failure is returned to the click's
 * handler */
typedef result_t (letteringprompt_accept_fn_t)(const char *text,
                                               void       *opaque);

typedef struct letteringprompt letteringprompt_t;

/* create the box, hidden, on a task of its own, titled title, with a Cancel
 * button and an action button labelled verb. Give its window to a menu row
 * flagged wuss_MENU_ITEM_PRE_OPEN to show it as that row's leaf */
result_t letteringprompt_create(wuss_t                      *wuss,
                                const char                  *title,
                                const char                  *verb,
                                letteringprompt_fill_fn_t   *fill,
                                letteringprompt_accept_fn_t *accept,
                                void                        *opaque,
                                letteringprompt_t          **out);

/* show the box on its own at the pointer, as for a key */
result_t letteringprompt_open(letteringprompt_t *lp);

/* destroy the box and its task. Safe to pass NULL */
void letteringprompt_destroy(letteringprompt_t *doomed);

wuss_window_t *letteringprompt_window(const letteringprompt_t *lp);

#endif /* WUSS_APP */

#endif /* TASKS_LETTERING_PROMPT_H */
