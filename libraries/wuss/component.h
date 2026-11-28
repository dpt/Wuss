/* wuss/component.h -- shared task components, internal */

#ifndef WUSS_COMPONENT_IMPL_H
#define WUSS_COMPONENT_IMPL_H

#include "wuss/wuss.h"

#ifdef WUSS_COMPONENTS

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
