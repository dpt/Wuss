/* wuss/pointer.c -- software pointer for the Wuss app */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "wuss/icon.h"
#include "wuss/wuss.h"

#include "frontend.h"
#include "tasks/tasks.h"

#include "pointer.h"

/* ----------------------------------------------------------------------- */

/* icon pool names, indexed by wuss_pointer_shape_t; each has one entry per
 * size, e.g. "ptr_caret14" */
static const char *const g_pointer_shapes[] =
{
  "arrow", "caret", "menu", "grab", "resize", "cross", "point", "noentry",
  "dropper", "hresize", "copy"
};

static const int g_pointer_sizes[POINTER_NSIZES] = { 11, 14, 17, 20, 23 };

/* the menu pointer's hotspot is the left end of its arrow's shaft, this far
 * down, per size */
static const int g_pointer_menu_y[POINTER_NSIZES] = { 2, 2, 2, 3, 3 };

/* the pointing hand's hotspot is its fingertip, at the top and this far
 * across, per size */
static const int g_pointer_point_x[POINTER_NSIZES] = { 3, 4, 4, 4, 4 };

/* g_pointer::flags bits */
enum
{
  pointer_FLAG_BUSY      = 1u << 0, /* see pointer_set_busy */
  pointer_FLAG_LOADED    = 1u << 1,
  pointer_FLAG_IS_DRAWN  = 1u << 2,
  pointer_FLAG_IN_WINDOW = 1u << 3  /* clear until a mouse event, or after a
                                     * leave */
};

static struct
{
  wuss_t         *wuss;     /* asked for the shape each frame */
  const bitmap_t *images[NELEMS(g_pointer_shapes)][POINTER_NSIZES];
                            /* from the icon pool; an arrow if the pool
                             * lacks one */
  const bitmap_t *hourglass; /* shown instead while busy; hotspot at its
                              * centre; NULL if the pool lacks it */
  unsigned int   flags;     /* pointer_FLAG_* */
  unsigned char *under;     /* framebuffer bytes beneath the drawn arrow */
  box_t          drawn;     /* where it was drawn, if pointer_FLAG_IS_DRAWN */
  point_t        pos;       /* last reported mouse position */
}
g_pointer;

/* ----------------------------------------------------------------------- */

void pointer_load(wuss_t *wuss)
{
  size2d_t        most;
  int             s;
  int             z;
  char            name[16];
  const bitmap_t *image;

  g_pointer.wuss      = wuss;
  g_pointer.hourglass = wuss_iconpool_bitmap(wuss,
                          wuss_iconpool_lookup(wuss, "hourglass"));
  most = g_pointer.hourglass ? g_pointer.hourglass->size : SIZE2D(0, 0);

  /* arrows first: every other shape falls back to one */
  for (s = 0; s < (int) NELEMS(g_pointer_shapes); s++)
  {
    for (z = 0; z < POINTER_NSIZES; z++)
    {
      snprintf(name, sizeof(name), "ptr_%s%d", g_pointer_shapes[s],
               g_pointer_sizes[z]);
      image = wuss_iconpool_bitmap(wuss, wuss_iconpool_lookup(wuss, name));
      if (image == NULL)
      {
        if (s == 0)
        {
          logf_error("wuss: icon '%s' unavailable -- "
                     "software pointer unavailable", name);
          return;
        }
        logf_warning("wuss: icon '%s' unavailable -- arrow instead", name);
        image = g_pointer.images[0][z];
      }
      g_pointer.images[s][z] = image;
      most.w = MAX(most.w, image->size.w);
      most.h = MAX(most.h, image->size.h);
    }
  }

  if (g_pointer.hourglass == NULL)
    logf_warning("wuss: icon 'hourglass' unavailable -- "
                 "software pointer stays an arrow while busy");

  /* under holds the bytes beneath any image at any depth: at most 4 per
   * pixel, which also covers a sub-byte format's extra partial byte */
  g_pointer.under = malloc((size_t) most.w * 4 * most.h);
  if (g_pointer.under != NULL)
    g_pointer.flags |= pointer_FLAG_LOADED;
  else
    g_pointer.flags &= ~pointer_FLAG_LOADED;
}

void pointer_free(void)
{
  free(g_pointer.under);
}

void pointer_moved(point_t pos)
{
  g_pointer.pos    = pos;
  g_pointer.flags |= pointer_FLAG_IN_WINDOW;
}

void pointer_left(void)
{
  g_pointer.flags &= ~pointer_FLAG_IN_WINDOW;
}

/* ----------------------------------------------------------------------- */

/* Copy the framebuffer bytes spanning box to (save) or from g_pointer.under.
 * Whole bytes, so a sub-byte format needs no masking: the stray pixels
 * either side go back exactly as they were saved. */
static void pointer_copy_under(bitmap_t *bm, const box_t *box, bool save)
{
  int            log2bpp;
  int            bx0, nbytes;
  unsigned char *under;
  int            y;
  unsigned char *row;

  log2bpp = pixelfmt_log2bpp(bm->format);
  bx0     = (box->x0 << log2bpp) >> 3;
  nbytes  = (((box->x1 << log2bpp) + 7) >> 3) - bx0;
  under   = g_pointer.under;
  for (y = box->y0; y < box->y1; y++)
  {
    row = (unsigned char *) bm->base + y * bm->rowbytes + bx0;
    if (save)
      memcpy(under, row, nbytes);
    else
      memcpy(row, under, nbytes);
    under += nbytes;
  }
}

bool pointer_undraw(bitmap_t *bm, box_t *box)
{
  if ((g_pointer.flags & pointer_FLAG_IS_DRAWN) == 0)
    return false;

  pointer_copy_under(bm, &g_pointer.drawn, false);
  g_pointer.flags &= ~pointer_FLAG_IS_DRAWN;
  *box = g_pointer.drawn;
  return true;
}

const bitmap_t *pointer_image(bool busy, point_t *hotspot)
{
  wuss_pointer_shape_t shape;
  int                  z;
  const bitmap_t      *image;

  hotspot->x = 0;
  hotspot->y = 0;
  if ((g_pointer.flags & pointer_FLAG_LOADED) == 0)
    return NULL;

  shape = wuss_get_pointer_shape(g_pointer.wuss);
  if ((int) shape < 0 || (int) shape >= (int) NELEMS(g_pointer.images))
    shape = 0;
  /* the size is a stringset index from Configuring */
  z = CLAMP(g_tasks.pointer_size, 0, POINTER_NSIZES - 1);
  image = g_pointer.images[shape][z];
  if (busy && g_pointer.hourglass != NULL)
  {
    image      = g_pointer.hourglass;
    hotspot->x = image->size.w / 2;
    hotspot->y = image->size.h / 2;
  }
  else if (shape == wuss_POINTER_SHAPE_MENU)
  {
    hotspot->y = g_pointer_menu_y[z];
  }
  else if (shape == wuss_POINTER_SHAPE_POINT)
  {
    hotspot->x = g_pointer_point_x[z];
  }
  else if (shape == wuss_POINTER_SHAPE_EYEDROPPER)
  {
    hotspot->y = image->size.h - 1; /* clear, just off the tip */
  }
  else if (shape != wuss_POINTER_SHAPE_ARROW)
  {
    hotspot->x = image->size.w / 2;
    hotspot->y = image->size.h / 2;
  }
  return image;
}

bool pointer_draw(bitmap_t *bm, box_t *box)
{
  const bitmap_t *image;
  point_t         at;
  box_t           whole;
  box_t           screen;
  screen_t        scr;

  if ((g_tasks.flags & tasks_FLAG_POINTER) == 0 ||
      (g_pointer.flags & pointer_FLAG_IN_WINDOW) == 0)
    return false;

  image = pointer_image((g_pointer.flags & pointer_FLAG_BUSY) != 0, &at);
  if (image == NULL)
    return false;
  at.x = g_pointer.pos.x - at.x;
  at.y = g_pointer.pos.y - at.y;

  whole.x0  = at.x;
  whole.y0  = at.y;
  whole.x1  = at.x + image->size.w;
  whole.y1  = at.y + image->size.h;
  screen.x0 = 0;
  screen.y0 = 0;
  screen.x1 = bm->size.w;
  screen.y1 = bm->size.h;
  if (box_intersection(&whole, &screen, box))
    return false;

  pointer_copy_under(bm, box, true);

  /* a private screen_t: wuss's own may be left clipped to its last redraw */
  screen_for_bitmap(&scr, bm);
  (void) screen_copy_bitmap(&scr, at.x, at.y, image);

  g_pointer.drawn  = *box;
  g_pointer.flags |= pointer_FLAG_IS_DRAWN;
  return true;
}

/* The main loop is about to block (or has just unblocked), so the pointer
 * must change on screen now rather than at the end of the frame. The frame
 * undraws the pointer before wuss runs, which is when a task turns the
 * hourglass on, so this leaves it as undrawn as it found it: the frame's own
 * pointer_draw then saves the right pixels. */
void pointer_set_busy(bool busy)
{
  bool  was_drawn;
  box_t dirty;
  bool  have_dirty;
  box_t box;

  if (busy)
    g_pointer.flags |= pointer_FLAG_BUSY;
  else
    g_pointer.flags &= ~pointer_FLAG_BUSY;
  if ((g_tasks.flags & tasks_FLAG_POINTER) == 0 ||
      (g_pointer.flags & pointer_FLAG_LOADED) == 0 ||
      g_pointer.hourglass == NULL)
    return;

  /* where the screen last showed the pointer, drawn now or not */
  was_drawn  = pointer_undraw(g_tasks.bm, &dirty);
  have_dirty = was_drawn || !box_is_empty(&g_pointer.drawn);
  if (!was_drawn)
    dirty = g_pointer.drawn;

  if (pointer_draw(g_tasks.bm, &box))
  {
    if (have_dirty)
      box_union(&dirty, &box, &dirty);
    else
      dirty = box;
    have_dirty = true;
  }

  if (have_dirty)
    wuss_frontend_present(g_tasks.frontend, g_tasks.bm, &dirty);

  if (!was_drawn)
    (void) pointer_undraw(g_tasks.bm, &box);
}

bool app_set_pointer(bool on)
{
  return wuss_frontend_hide_pointer(g_tasks.frontend,
                                    on && (g_pointer.flags & pointer_FLAG_LOADED));
}

/* Only the software pointer can be held: the hardware one goes where the
 * mouse does. So the hidden hardware pointer is warped back to the edge with
 * it, leaving no dead zone to cross before a reversal moves the arrow --
 * except under a script, whose input is not the mouse's. */
point_t pointer_clamp(wuss_t *wuss, point_t p, bool scripted)
{
  box_t   bounds;
  point_t clamped;

  if ((g_tasks.flags & tasks_FLAG_POINTER) == 0 ||
      !wuss_get_pointer_bounds(wuss, &bounds))
    return p;

  clamped.x = CLAMP(p.x, bounds.x0, bounds.x1 - 1);
  clamped.y = CLAMP(p.y, bounds.y0, bounds.y1 - 1);
  if (!scripted && (clamped.x != p.x || clamped.y != p.y))
    wuss_frontend_warp_pointer(g_tasks.frontend, clamped);
  return clamped;
}
