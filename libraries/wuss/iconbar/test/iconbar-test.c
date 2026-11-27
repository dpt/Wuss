/* iconbar/test/iconbar-test.c -- wuss icon bar tests */

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "geom/box.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "io/path.h"
#include "wuss/wuss.h"
#include "wuss/task.h"
#include "wuss/window.h"
#include "wuss/icon-spec.h"
#include "../../iconbar.h"

#include "wuss/test/all-tests.h"

#if defined(WUSS_FURNITURE) && defined(WUSS_ICONBAR)

#include "../../core/impl.h"
#include "../../test/harness.h"

/* ----------------------------------------------------------------------- */

/* left edge of icon's slot, or INT_MIN if it is not on the bar */
static int slot_x0(const wuss_t *wuss, const wuss_iconbar_icon_t *icon)
{
  int   i;
  box_t slot;

  for (i = 0; i < wuss->iconbar.n; i++)
  {
    if (wuss->iconbar.icons[i] == icon)
    {
      wuss__iconbar_slot_box(wuss, i, &slot);
      return slot.x0;
    }
  }

  return INT_MIN;
}

/* ----------------------------------------------------------------------- */

result_t wuss_iconbar_test(const char *resources)
{
  result_t       rc;
  wuss_fixture_t fixture;
  wuss_t        *wuss;

  rc = wuss_fixture_open(&fixture, 200, 200);
  if (rc != result_OK)
    goto Failure;
  wuss = fixture.wuss;

  printf("test: icon bar is a real, occludable, pinned window\n");

  {
    wuss_iconbar_icon_spec_t spec;
    wuss_iconbar_icon_t     *icon;
    wuss_task_t             *owner;
    test_task_t              tc_bar;
    box_t                    box_over, bar_before;
    wuss_window_t           *win_over;
    result_t                 mrc;

    memset(&tc_bar, 0, sizeof(tc_bar));
    owner = mk_task(wuss, test_handle, &tc_bar);
    if (owner == NULL) goto Failure;

    memset(&spec, 0, sizeof(spec));
    spec.text = "T";

    rc = wuss_iconbar_icon_create(wuss, owner, &spec, &icon);
    if (rc != result_OK || icon == NULL)
      goto Failure;

    /* first icon creates the bar's window lazily, pinned to the bottom of
     * the 200x200 test screen and full width */
    if (wuss->iconbar.window == NULL)
      goto Failure;
    if (wuss->iconbar.window->visible.x0 != 0 ||
        wuss->iconbar.window->visible.x1 != 200 ||
        wuss->iconbar.window->visible.y1 != 200 ||
        wuss->iconbar.window->visible.y0 != 200 - wuss__iconbar_height(wuss))
      goto Failure;

    /* icons are as wide as their label, WUSS_ICONBAR_GAP apart, and pack
     * from the edge of their side */
    {
      box_t                b0, b1, b2;
      wuss_iconbar_icon_t *ic;

      spec.text = "Left";
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &ic);
      if (rc != result_OK)
        goto Failure;
      spec.text = "Right";
      spec.side = wuss_ICONBAR_RIGHT;
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &ic);
      if (rc != result_OK)
        goto Failure;
      spec.side = wuss_ICONBAR_LEFT;

      if (wuss_iconbar_icon_count(wuss) != 3)
        goto Failure;

      wuss__iconbar_slot_box(wuss, 0, &b0);
      wuss__iconbar_slot_box(wuss, 1, &b1);
      wuss__iconbar_slot_box(wuss, 2, &b2);
      if (b0.x0 != WUSS_ICONBAR_GAP || b0.x1 - b0.x0 < 1 ||
          b1.x0 != b0.x1 + WUSS_ICONBAR_GAP ||
          b2.x1 != 200 - WUSS_ICONBAR_GAP)
        goto Failure;

      wuss_iconbar_icon_destroy(wuss, wuss->iconbar.icons[2]);
      wuss_iconbar_icon_destroy(wuss, wuss->iconbar.icons[1]);

      if (wuss_iconbar_icon_count(wuss) != 1)
        goto Failure;
    }

    /* priorities sit further outward; ties go inside from the edge and
     * outside from the middle; an anchor places beside it as a peer */
    {
      wuss_iconbar_icon_t *p0a, *hi, *p0b, *mid, *p0c, *x, *y, *z;
      wuss_iconbar_icon_t *bogus;

      printf("test: icon bar priorities and associations\n");

      spec.side     = wuss_ICONBAR_RIGHT;
      spec.text     = "a";
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &p0a);
      if (rc != result_OK) goto Failure;
      spec.text     = "h";
      spec.priority = 10;
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &hi);
      if (rc != result_OK) goto Failure;
      spec.text     = "b";
      spec.priority = 0;
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &p0b);
      if (rc != result_OK) goto Failure;
      spec.text     = "m";
      spec.priority = 5;
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &mid);
      if (rc != result_OK) goto Failure;
      spec.text     = "c";
      spec.priority = 0;
      spec.scan     = wuss_ICONBAR_SCAN_FROM_MIDDLE;
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &p0c);
      if (rc != result_OK) goto Failure;
      spec.scan     = wuss_ICONBAR_SCAN_FROM_EDGE;

      /* right to left: h m c a b */
      if (!(slot_x0(wuss, hi) > slot_x0(wuss, mid) &&
            slot_x0(wuss, mid) > slot_x0(wuss, p0c) &&
            slot_x0(wuss, p0c) > slot_x0(wuss, p0a) &&
            slot_x0(wuss, p0a) > slot_x0(wuss, p0b)))
        goto Failure;

      spec.text   = "x";
      spec.side   = wuss_ICONBAR_LEFT; /* overridden by the anchor's */
      spec.anchor = hi;
      spec.beside = wuss_ICONBAR_LEFT_OF;
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &x);
      if (rc != result_OK) goto Failure;
      spec.text   = "y";
      spec.beside = wuss_ICONBAR_RIGHT_OF;
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &y);
      if (rc != result_OK) goto Failure;
      spec.text   = "z";
      spec.anchor = icon; /* "T", on the left */
      rc = wuss_iconbar_icon_create(wuss, owner, &spec, &z);
      if (rc != result_OK) goto Failure;

      if (!(slot_x0(wuss, y) > slot_x0(wuss, hi) &&
            slot_x0(wuss, hi) > slot_x0(wuss, x) &&
            slot_x0(wuss, x) > slot_x0(wuss, mid) &&
            slot_x0(wuss, z) > slot_x0(wuss, icon) &&
            y->spec.side == wuss_ICONBAR_RIGHT && y->spec.priority == 10 &&
            z->spec.side == wuss_ICONBAR_LEFT))
        goto Failure;

      /* an anchor not on the bar; compared, never dereferenced */
      bogus       = (wuss_iconbar_icon_t *) &tc_bar;
      spec.anchor = bogus;
      if (wuss_iconbar_icon_create(wuss, owner, &spec, &x) != result_BAD_ARG)
        goto Failure;

      memset(&spec, 0, sizeof(spec));
      wuss_iconbar_icon_destroy(wuss, p0a);
      wuss_iconbar_icon_destroy(wuss, hi);
      wuss_iconbar_icon_destroy(wuss, p0b);
      wuss_iconbar_icon_destroy(wuss, mid);
      wuss_iconbar_icon_destroy(wuss, p0c);
      wuss_iconbar_icon_destroy(wuss, x);
      wuss_iconbar_icon_destroy(wuss, y);
      wuss_iconbar_icon_destroy(wuss, z);
      if (wuss->iconbar.n != 1)
        goto Failure;
    }

    /* an overfull bar scrolls while the pointer hovers near an end */
    {
      box_t                bar, s0;
      wuss_iconbar_icon_t *ic;
      int                  i, y, x0;
      box_t                cover_box;
      wuss_window_t       *cover;

      spec.text = "Wide label";
      for (i = 0; i < 6; i++)
      {
        rc = wuss_iconbar_icon_create(wuss, owner, &spec, &ic);
        if (rc != result_OK)
          goto Failure;
      }

      wuss__iconbar_box(wuss, &bar);
      y = bar.y0 + 5;
      wuss__iconbar_slot_box(wuss, 0, &s0);
      x0 = s0.x0;

      /* pointer mid-bar: no scroll */
      wuss->pointer = POINT(100, y);
      (void) wuss_idle(wuss);
      if (wuss->iconbar.scroll != 0)
        goto Failure;

      /* right end, but under another window: no scroll */
      cover_box.x0 = bar.x1 - 60;
      cover_box.y0 = bar.y0 - 20;
      cover_box.x1 = bar.x1 - 10;
      cover_box.y1 = bar.y0 + 20;
      rc = wuss_window_create(owner, &cover_box, "Cover", wuss_WINDOW_DEFAULT,
                              wuss_NO_BACKDROP, box_size(&cover_box),
                              SIZE2D(0, 0), &cover);
      if (rc != result_OK)
        goto Failure;
      wuss->pointer = POINT(bar.x1 - 20, y);
      if (wuss__window_at(wuss, wuss->pointer) != cover)
        goto Failure;
      (void) wuss_idle(wuss);
      if (wuss->iconbar.scroll != 0)
        goto Failure;
      wuss_window_destroy(cover);

      /* right end: scrolls left, icon 0 moves left of where it was */
      wuss->pointer = POINT(bar.x1 - 1, y);
      (void) wuss_idle(wuss);
      wuss__iconbar_slot_box(wuss, 0, &s0);
      if (wuss->iconbar.scroll != WUSS_ICONBAR_SCROLL_STEP ||
          s0.x0 != x0 - WUSS_ICONBAR_SCROLL_STEP)
        goto Failure;

      /* held long enough, it clamps at the strip's end */
      for (i = 0; i < 200; i++)
        (void) wuss_idle(wuss);
      i = wuss->iconbar.scroll;
      (void) wuss_idle(wuss);
      if (i <= WUSS_ICONBAR_SCROLL_STEP || wuss->iconbar.scroll != i)
        goto Failure;

      /* left end: scrolls back to 0 */
      wuss->pointer = POINT(0, y);
      for (i = 0; i < 200; i++)
        (void) wuss_idle(wuss);
      if (wuss->iconbar.scroll != 0)
        goto Failure;

      for (i = 0; i < 6; i++)
        wuss_iconbar_icon_destroy(wuss, wuss->iconbar.icons[1]);
      (void) wuss_idle(wuss);
      if (wuss->iconbar.n != 1 || wuss->iconbar.scroll != 0)
        goto Failure;
    }

    /* a covered bar pops to front when the pointer is held at the bottom of
     * the screen and drops back when the pointer leaves it */
    {
      wuss_window_t *bar;
      wuss_window_t *cover;
      wuss_window_t *dialogue;
      box_t          cover_box;

      printf("test: icon bar pops to front\n");

      bar = wuss->iconbar.window;

      cover_box.x0 = 0;
      cover_box.y0 = 100;
      cover_box.x1 = 200;
      cover_box.y1 = 200;
      rc = wuss_window_create(owner, &cover_box, "Cover",
                              wuss_WINDOW_NO_TITLEBAR, wuss_NO_BACKDROP,
                              box_size(&cover_box), SIZE2D(0, 0), &cover);
      if (rc != result_OK)
        goto Failure;

      /* an uncovered part of the screen, or a short dwell: no pop */
      wuss->pointer = POINT(100, 200 - 1 - WUSS_ICONBAR_POP_ZONE);
      wuss_set_time(wuss, 1000);
      (void) wuss_idle(wuss);
      wuss_set_time(wuss, 1000 + WUSS_ICONBAR_POP_DELAY_MS);
      (void) wuss_idle(wuss);
      if (bar->stack != wuss_STACK_BACK)
        goto Failure;

      wuss->pointer = POINT(100, 199);
      (void) wuss_idle(wuss);
      wuss_set_time(wuss, 1000 + 2 * WUSS_ICONBAR_POP_DELAY_MS - 1);
      (void) wuss_idle(wuss);
      if (bar->stack != wuss_STACK_BACK)
        goto Failure;

      /* a press owns the pointer: the dwell restarts after it */
      wuss->capture = cover;
      (void) wuss_idle(wuss);
      wuss->capture = NULL;
      wuss_set_time(wuss, 1000 + 3 * WUSS_ICONBAR_POP_DELAY_MS);
      (void) wuss_idle(wuss);
      if (bar->stack != wuss_STACK_BACK)
        goto Failure;

      /* a top stack window under the pointer, such as a menu, would stay in
       * front of the popped bar: no pop, or it would flicker */
      rc = wuss_window_create(owner, &cover_box, "Dialogue",
                              wuss_WINDOW_NO_TITLEBAR | wuss_WINDOW_STACK_TOP,
                              wuss_NO_BACKDROP, box_size(&cover_box),
                              SIZE2D(0, 0), &dialogue);
      if (rc != result_OK)
        goto Failure;
      wuss_set_time(wuss, 1000 + 4 * WUSS_ICONBAR_POP_DELAY_MS);
      (void) wuss_idle(wuss);
      if (bar->stack != wuss_STACK_BACK)
        goto Failure;
      wuss_set_time(wuss, 1000 + 5 * WUSS_ICONBAR_POP_DELAY_MS);
      (void) wuss_idle(wuss);
      if (bar->stack != wuss_STACK_BACK)
        goto Failure;
      wuss_window_destroy(dialogue);

      /* a full dwell pops it: over regular windows, behind the top stack */
      cover_box.y1 = 150;
      rc = wuss_window_create(owner, &cover_box, "Dialogue",
                              wuss_WINDOW_NO_TITLEBAR | wuss_WINDOW_STACK_TOP,
                              wuss_NO_BACKDROP, box_size(&cover_box),
                              SIZE2D(0, 0), &dialogue);
      if (rc != result_OK)
        goto Failure;
      wuss_set_time(wuss, 3000);
      (void) wuss_idle(wuss);
      wuss_set_time(wuss, 3000 + WUSS_ICONBAR_POP_DELAY_MS);
      (void) wuss_idle(wuss);
      if (bar->stack != wuss_STACK_TOP ||
          wuss__z_first(wuss) != dialogue ||
          wuss__window_at(wuss, wuss->pointer) != bar)
        goto Failure;
      wuss_window_destroy(dialogue);

      /* stays up while the pointer is over it, and survives hiding */
      (void) wuss_idle(wuss);
      (void) wuss_task_set_hidden(wuss, bar->task, 1);
      if (bar->stack != wuss_STACK_TOP || (bar->flags & wuss_WINDOW_HIDDEN))
        goto Failure;

      wuss->pointer = POINT(100, 50);
      (void) wuss_idle(wuss);
      if (bar->stack != wuss_STACK_BACK ||
          wuss__window_at(wuss, POINT(100, 199)) != cover)
        goto Failure;

      wuss_window_destroy(cover);
      wuss_set_time(wuss, 0);
    }

    /* a real z-order member can be moved/resized like any other window --
     * except this one is pinned, so both must refuse */
    wuss_window_move(wuss->iconbar.window, POINT(5, 5));
    if (wuss->iconbar.window->visible.x0 != 0 ||
        wuss->iconbar.window->visible.y0 != 200 - wuss__iconbar_height(wuss))
      goto Failure; /* move silently ignored on a pinned window */

    mrc = wuss_window_resize(wuss->iconbar.window, SIZE2D(50, 50));
    if (mrc != result_WUSS_PINNED)
      goto Failure;

    /* a window created after the bar, overlapping its strip, must occlude
     * it in z-order -- covered by the general occlusion machinery now that
     * the bar is a normal window, not a special-cased always-on-top draw */
    box_over.x0 = 0;   box_over.y0 = 100;
    box_over.x1 = 200; box_over.y1 = 200 - wuss__iconbar_height(wuss) + 10;
    rc = wuss_window_create(mk_task(wuss, paint_handle, NULL), &box_over,
                            "OVER", wuss_WINDOW_DEFAULT, wuss_NO_BACKDROP,
                            SIZE2D(200, 50), SIZE2D(20, 20), &win_over);
    if (rc != result_OK)
      goto Failure;

    rc = wuss_redraw_dirty(wuss);
    if (rc != result_OK)
      goto Failure;

    /* a click on the strip of the bar covered by win_over must reach
     * win_over, not the icon underneath it */
    {
      wuss_window_t *hit;

      rc = wuss_mouse_click(wuss, POINT(10, 200 - wuss__iconbar_height(wuss) + 5),
                            wuss_BUTTON_SELECT, wuss_MOUSE_DOWN, &hit);
      if (rc != result_OK || hit != win_over)
        goto Failure;
      rc = wuss_mouse_click(wuss, POINT(10, 200 - wuss__iconbar_height(wuss) + 5),
                            wuss_BUTTON_SELECT, wuss_MOUSE_UP, &hit);
      if (rc != result_OK)
        goto Failure;
    }

    /* a click on the icon itself (below win_over's strip) reaches it --
     * past the bar's WUSS_ICONBAR_GAP leading gap */
    tc_bar.icon_count = 0;
    rc = wuss_mouse_click(wuss, POINT(WUSS_ICONBAR_GAP + 1, 199),
                          wuss_BUTTON_SELECT, wuss_MOUSE_DOWN, NULL);
    if (rc != result_OK)
      goto Failure;
    rc = wuss_mouse_click(wuss, POINT(WUSS_ICONBAR_GAP + 1, 199),
                          wuss_BUTTON_SELECT, wuss_MOUSE_UP, NULL);
    if (rc != result_OK || tc_bar.icon_count == 0)
      goto Failure;

    wuss_window_destroy(win_over);

    /* a screen resize keeps the bar pinned to the new bottom edge rather
     * than nudging/shrinking it like an ordinary window */
    bar_before = wuss->iconbar.window->visible;
    rc = wuss_resize(wuss, &fixture.scr);
    if (rc != result_OK)
      goto Failure;
    if (!box_equal(&wuss->iconbar.window->visible, &bar_before))
      goto Failure; /* same screen size in -> same pinned box out */

    wuss_iconbar_icon_destroy(wuss, icon);
    reap_test_tasks();
  }

  printf("test: icon bar draws images and labels with a font\n");

  /* needs its own font-equipped wuss so label widths and text are real */
  {
    /* the copy sets the unused x byte, so match it set */
    static const unsigned int IMGCOL = 0xFF123456;

    const char              *fontfile;
    bmfont_t                *font;
    void                    *pixels;
    bitmap_t                 bm;
    screen_t                 scr;
    wuss_font_desc_t         fdesc;
    wuss_t                  *fw;
    unsigned int             imgpx[8 * 8];
    bitmap_t                 img;
    test_task_t              tc;
    wuss_task_desc_t         desc;
    wuss_task_t             *owner;
    box_t                    bar, b1, b2, ib, piece;
    wuss_iconbar_icon_spec_t spec;
    wuss_iconbar_icon_t     *ic;
    unsigned int            *px;
    int                      i, x, y, found;

    fw     = NULL;
    pixels = NULL;
    font   = NULL;

    fontfile = pathf("%s/resources/bmfonts/Tiny/Regular.png", resources);
    rc = bmfont_create(NULL, fontfile, &font);
    if (rc != result_OK)
      goto DrawFail;

    pixels = malloc(200 * 4 * 200);
    if (pixels == NULL)
    {
      rc = result_OOM;
      goto DrawFail;
    }
    rc = bitmap_init(NULL, &bm, SIZE2D(200, 200), pixelfmt_bgrx8888, 200 * 4,
                     NULL, pixels);
    if (rc != result_OK)
      goto DrawFail;
    screen_for_bitmap(&scr, &bm);

    fdesc.font       = font;
    fdesc.font_class = wuss_FONT_CLASS_NONE;
    fdesc.name       = NULL;
    rc = wuss_create(&scr, &fdesc, 1, NULL, 0, NULL, NULL, NULL, &fw);
    if (rc != result_OK)
      goto DrawFail;

    for (i = 0; i < 8 * 8; i++)
      imgpx[i] = IMGCOL;
    rc = bitmap_init(NULL, &img, SIZE2D(8, 8), pixelfmt_bgrx8888, 8 * 4, NULL,
                     imgpx);
    if (rc != result_OK)
      goto DrawFail;

    memset(&tc, 0, sizeof(tc));
    desc.handle    = test_handle;
    desc.task_data = &tc;
    desc.name      = "Wuss-Test";
    rc = wuss_task_create(fw, &desc, &owner);
    if (rc != result_OK)
      goto DrawFail;

    /* no icons yet, so no bar window and an empty bar box */
    wuss__iconbar_box(fw, &bar);
    if (!box_is_empty(&bar))
      goto DrawFail;

    memset(&spec, 0, sizeof(spec));
    spec.text  = "Img";
    spec.image = &img;
    rc = wuss_iconbar_icon_create(fw, owner, &spec, &ic);
    if (rc != result_OK)
      goto DrawFail;

    /* a second right icon packs to the left of the first */
    spec.image = NULL;
    spec.side  = wuss_ICONBAR_RIGHT;
    spec.text  = "R1";
    rc = wuss_iconbar_icon_create(fw, owner, &spec, &ic);
    if (rc != result_OK)
      goto DrawFail;
    spec.text = "R2";
    rc = wuss_iconbar_icon_create(fw, owner, &spec, &ic);
    if (rc != result_OK)
      goto DrawFail;
    wuss__iconbar_slot_box(fw, 1, &b1);
    wuss__iconbar_slot_box(fw, 2, &b2);
    if (b1.x1 != 200 - WUSS_ICONBAR_GAP || b2.x1 + WUSS_ICONBAR_GAP != b1.x0)
      goto DrawFail;

    rc = wuss_redraw_dirty(fw);
    if (rc != result_OK)
      goto DrawFail;

    /* the image is drawn somewhere inside its icon box */
    wuss__iconbar_icon_box(fw, 0, &ib);
    px    = pixels;
    found = 0;
    for (y = ib.y0; y < ib.y1; y++)
      for (x = ib.x0; x < ib.x1; x++)
        if (px[y * 200 + x] == IMGCOL)
        {
          px[y * 200 + x] = 0;
          found++;
        }
    if (found != 8 * 8)
      goto DrawFail;

    /* a piece covering only the label clips the image away entirely */
    wuss__iconbar_slot_box(fw, 0, &piece);
    piece.y0 = ib.y1;
    wuss__iconbar_draw_icons(fw, &piece);
    for (y = ib.y0; y < ib.y1; y++)
      for (x = ib.x0; x < ib.x1; x++)
        if (px[y * 200 + x] == IMGCOL)
          goto DrawFail;

    /* a piece covering one slot skips the others */
    wuss__iconbar_draw_icons(fw, &b1);
    for (y = ib.y0; y < ib.y1; y++)
      for (x = ib.x0; x < ib.x1; x++)
        if (px[y * 200 + x] == IMGCOL)
          goto DrawFail;

    /* an overfull bar leaves the last left icons off screen */
    spec.side = wuss_ICONBAR_LEFT;
    spec.text = NULL;
    for (i = 0; i < 8; i++)
    {
      rc = wuss_iconbar_icon_create(fw, owner, &spec, &ic);
      if (rc != result_OK)
        goto DrawFail;
    }
    wuss__iconbar_slot_box(fw, fw->iconbar.n - 1, &piece);
    if (piece.x0 < 200)
      goto DrawFail;
    wuss__iconbar_box(fw, &bar);
    wuss__iconbar_draw_icons(fw, &bar);

    while (fw->iconbar.n > 0)
      wuss_iconbar_icon_destroy(fw, fw->iconbar.icons[0]);
    wuss_task_destroy(owner);
    wuss_destroy(fw);
    free(pixels);
    bmfont_destroy(font);
    goto DrawOK;

DrawFail:
    printf("wuss_iconbar_test: draw check failed\n");
    wuss_destroy(fw);
    free(pixels);
    bmfont_destroy(font);
    goto Failure;
DrawOK: ;
  }

  wuss_fixture_close(&fixture);

  return result_TEST_PASSED;

Failure:
  printf("wuss_iconbar_test: failed (rc=0x%X)\n", rc);
  wuss_fixture_close(&fixture);

  return result_TEST_FAILED;
}

#else

result_t wuss_iconbar_test(const char *resources)
{
  NOT_USED(resources);
  return result_TEST_PASSED;
}

#endif
