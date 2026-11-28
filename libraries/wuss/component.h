/* wuss/component.h -- shared task components, internal */

#ifndef WUSS_COMPONENT_IMPL_H
#define WUSS_COMPONENT_IMPL_H

#include "wuss/wuss.h"

#ifdef WUSS_COMPONENTS

#include "wuss/component/dialogue.h"
#include "wuss/component/proginfo.h"

/* Per-wuss state of the program information dialogue (proginfo.c). Zeroed
 * by wuss_create. The home task frees it from its QUIT handler with
 * wuss_proginfo_destroy, while its windows are still alive. pending is the
 * desc last passed to wuss_proginfo_window, applied on show. */
struct wuss__proginfo
{
  wuss_task_t         *task; /* home task the dialogue was built on */
  wuss_info_t         *info;
  wuss_dialogue_t     *dialogue;
  wuss_proginfo_desc_t pending;
};

/* Per-wuss state of the colour and font menus. Opaque; defined in
 * component/colourmenu.c and component/fontmenu.c. Built lazily on first use
 * and freed by wuss_destroy. */
struct wuss__colourmenu;
struct wuss__fontmenu;

void wuss__colourmenu_free(wuss_t *wuss);
void wuss__fontmenu_free(wuss_t *wuss);

#else

static inline void wuss__colourmenu_free(wuss_t *wuss)
{
  (void) wuss;
}

static inline void wuss__fontmenu_free(wuss_t *wuss)
{
  (void) wuss;
}

#endif /* WUSS_COMPONENTS */

#endif /* WUSS_COMPONENT_IMPL_H */
