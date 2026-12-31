/* component/test/component-test.c -- wuss component tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "wuss/wuss.h"
#include "wuss/task.h"
#include "wuss/window.h"
#include "base/utils.h"
#include "framebuf/bmfont.h"
#include "framebuf/bmfontfamily.h"
#include "framebuf/colour.h"
#include "framebuf/palettes.h"
#include "io/filetype.h"
#include "io/path.h"
#include "wuss/menu.h"
#include "wuss/icon-spec.h"
#include "wuss/component/dialogue.h"
#include "wuss/component/fontmenu.h"
#include "wuss/component/colourmenu.h"
#include "wuss/component/saveas.h"
#include "wuss/gadget/colourset.h"
#include "test/tmpdir.h"

#include "wuss/test/all-tests.h"

#if defined(WUSS_FURNITURE) && defined(WUSS_COMPONENTS)

#include "../../core/impl.h"
#include "../../test/harness.h"

/* ----------------------------------------------------------------------- */

#ifdef WUSS_COMPONENTS
/* colourset changed callback: counts calls into the int at opaque */
static result_t colourset_test_changed(wuss_colourset_t *colourset,
                                       wuss_colour_t     colour,
                                       void             *opaque)
{
  NOT_USED(colourset);
  NOT_USED(colour);

  (*(int *) opaque)++;
  return result_OK;
}

/* dialogue callbacks: record what was called into a dialogue_test_t */
typedef struct dialogue_test
{
  int           fillouts;
  result_t      fillout_rc;
  int           which;       /* 1 OK, 2 Cancel */
  wuss_button_t button;
}
dialogue_test_t;

static result_t dialogue_test_fillout(void *opaque)
{
  dialogue_test_t *dt = opaque;

  dt->fillouts++;
  return dt->fillout_rc;
}

static result_t dialogue_test_ok(wuss_button_t button, void *opaque)
{
  dialogue_test_t *dt = opaque;

  dt->which  = 1;
  dt->button = button;
  return result_OK;
}

static result_t dialogue_test_cancel(wuss_button_t button, void *opaque)
{
  dialogue_test_t *dt = opaque;

  dt->which  = 2;
  dt->button = button;
  return result_BAD_ARG; /* distinctive, to check it is passed back */
}
#endif

/* Task owning a colour list's menu: answers PRE_SUBMENU_OPEN through
 * wuss_colourlist_pre_open, recording whether it claimed the event and the
 * result it gave. */
typedef struct colourlist_task
{
  wuss_colourlist_t *list;
  const wuss_t      *wuss;
  int                claimed;
  result_t           rc;
}
colourlist_task_t;

static result_t colourlist_test_handle(wuss_window_t      *window,
                                       const wuss_event_t *event,
                                       void               *task_data)
{
  colourlist_task_t *tc;

  NOT_USED(window);

  tc = task_data;
  if (wuss_colourlist_pre_open(tc->list, tc->wuss, event, &tc->rc))
    tc->claimed++;

  return result_OK;
}

/* wuss_saveas end-to-end test: a scratch directory plus a minimal fake
 * receiver task standing in for the real Filer (BUILD_APPS only), driving
 * the core DataSave protocol via wuss_saveas_handle_event. POSIX only, as
 * for the dirlist scratch-dir tests. */
#if defined(WUSS_COMPONENTS) && !defined(_WIN32) && !defined(__riscos)

#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static int make_scratch_dir(char *path, size_t cap)
{
  if (snprintf(path, cap, "%s/wuss-saveas-XXXXXX", test_tmpdir()) >= (int) cap)
    return 0;

  return mkdtemp(path) != NULL;
}

static void saveas_test_remove_scratch_dir(const char *dir)
{
  char path[DPTLIB_MAXPATH];

  snprintf(path, sizeof(path), "%s/saved.txt", dir);
  remove(path);
  rmdir(dir);
}

static int saveas_test_file_exists(const char *path)
{
  struct stat st;

  return stat(path, &st) == 0;
}

/* when set, saveas_test_save asks it whether the save is to a scrap path */
static const wuss_saveas_t *saveas_test_sa;
static int                  saveas_test_unsafe;

/* save_fn passed to wuss_saveas_create: opaque is an int* counter, bumped
 * on every call (as colourset_test_changed does for its own callback) --
 * also writes the file so the test can confirm it landed. */
static result_t saveas_test_save(const char *path, void *opaque)
{
  FILE *fp;

  (*(int *) opaque)++;
  if (saveas_test_sa != NULL)
    saveas_test_unsafe = wuss_saveas_is_unsafe(saveas_test_sa);

  fp = fopen(path, "wb");
  if (fp == NULL)
    return result_BAD_ARG;
  fputs("saveas test\n", fp);
  fclose(fp);

  return result_OK;
}

static int saveas_test_bitmap_calls;

/* bitmap_fn for a RAM transfer: a 3x2 bgrx8888 image, converted as a task
 * would convert its document */
static result_t saveas_test_bitmap(bitmap_t **out, void *opaque)
{
  unsigned int px[6];
  bitmap_t     bm;

  NOT_USED(opaque);

  saveas_test_bitmap_calls++;
  memset(px, 0, sizeof(px));
  bitmap_init(NULL, &bm, SIZE2D(3, 2), pixelfmt_bgrx8888, 3 * 4, NULL, px);

  return bitmap_convert(NULL, &bm, pixelfmt_rgba8888, out);
}

/* drop shape functions: every window takes a save, or none does */
static wuss_pointer_shape_t saveas_test_takes(const wuss_window_t       *window,
                                              const wuss_iconbar_icon_t *icon,
                                              filetype_t                 filetype)
{
  NOT_USED(window);
  NOT_USED(icon);
  NOT_USED(filetype);

  return wuss_POINTER_SHAPE_COPY;
}

static wuss_pointer_shape_t saveas_test_refuses(const wuss_window_t       *window,
                                                const wuss_iconbar_icon_t *icon,
                                                filetype_t                 filetype)
{
  NOT_USED(window);
  NOT_USED(icon);
  NOT_USED(filetype);

  return wuss_POINTER_SHAPE_NO_ENTRY;
}

#ifdef WUSS_ICONBAR
/* a drop shape function that takes a save only over an icon bar icon */
static wuss_pointer_shape_t saveas_test_icon(const wuss_window_t       *window,
                                             const wuss_iconbar_icon_t *icon,
                                             filetype_t                 filetype)
{
  NOT_USED(window);
  NOT_USED(filetype);

  return icon != NULL ? wuss_POINTER_SHAPE_COPY : wuss_POINTER_SHAPE_ARROW;
}
#endif

typedef struct saveas_recv
{
  wuss_t        *wuss;
  wuss_task_t   *self;
  const char    *dir;
  int            suppress_ack;
  int            unsafe;     /* ack with a scrap path, as a loading task does */
  int            ram;        /* answer a DataSave offering RAM with RamFetch */
  int            refuse_ram; /* leave the RamTransmit unacknowledged */
  size2d_t       received;   /* size of the last bitmap taken */
}
saveas_recv_t;

/* fake Filer stand-in: on a DataSave, replies with a scratch-dir path; on
 * the DataLoad that follows, just acks -- the file's presence is checked by
 * the test itself, not by this task. */
static result_t saveas_recv_handle(wuss_window_t      *window,
                                   const wuss_event_t *event,
                                   void               *task_data)
{
  saveas_recv_t *tc;

  NOT_USED(window);

  tc = task_data;
  if (event->kind != wuss_EVENT_MESSAGE || tc->suppress_ack)
    return result_OK;

  if (event->data.message->action == wuss_MESSAGE_DATA_SAVE)
  {
    const wuss_data_save_t *payload;
    wuss_data_save_ack_t    ack;

    payload = (const wuss_data_save_t *) event->data.message->data;
    if (tc->ram && payload->ram)
    {
      (void) wuss_send(tc->self, payload->reply_window,
                       wuss_MESSAGE_RAM_FETCH, NULL, 0,
                       event->data.message->my_ref);
      return result_OK;
    }

    ack.unsafe = tc->unsafe;
    snprintf(ack.path, sizeof(ack.path), "%s/saved.txt", tc->dir);
    (void) wuss_send(tc->self, payload->reply_window,
                     wuss_MESSAGE_DATA_SAVE_ACK, &ack, sizeof(ack),
                     event->data.message->my_ref);
  }
  else if (event->data.message->action == wuss_MESSAGE_DATA_LOAD)
  {
    (void) wuss_acknowledge(tc->self, event->data.message);
  }
  else if (event->data.message->action == wuss_MESSAGE_RAM_TRANSMIT &&
           !tc->refuse_ram)
  {
    const wuss_ram_transmit_t *payload;

    payload = (const wuss_ram_transmit_t *) event->data.message->data;
    if (payload->bitmap->format == pixelfmt_rgba8888)
      tc->received = payload->bitmap->size;
    bitmap_destroy(NULL, payload->bitmap);
    (void) wuss_acknowledge(tc->self, event->data.message);
  }

  return result_OK;
}
#endif /* WUSS_COMPONENTS && !_WIN32 && !__riscos */

/* ----------------------------------------------------------------------- */

result_t wuss_component_test(const char *resources)
{
  result_t       rc;
  wuss_fixture_t fixture;
  wuss_t        *wuss;
  int            rowbytes;

  rowbytes = 200 * 4;

  rc = wuss_fixture_open(&fixture, 200, 200);
  if (rc != result_OK)
    goto Failure;
  wuss = fixture.wuss;

  printf("test: wuss_dialogue dispatches clicks, keys, close and show\n");
  {
    static test_task_t     dtc;
    wuss_task_t           *dtask;
    wuss_dialogue_t       *dlg;
    wuss_dialogue_t       *borrow;
    wuss_window_t         *dwin;
    wuss_icon_spec_t       spec;
    wuss_icon_t           *ok;
    wuss_icon_t           *cancel;
    wuss_icon_t           *other;
    wuss_dialogue_action_t actions[2];
    dialogue_test_t        dt;
    wuss_event_t           ev;
    result_t               out;

    memset(&dt, 0, sizeof(dt));

    memset(&dtc, 0, sizeof(dtc));
    dtask = mk_task(wuss, test_handle, &dtc);
    if (dtask == NULL)                                   goto DialogueFail;

    if (wuss_dialogue_create(dtask, SIZE2D(100, 60), "D", NULL, NULL,
                             NULL) != result_NULL_ARG)
      goto DialogueFail;
    rc = wuss_dialogue_create(dtask, SIZE2D(100, 60), "D",
                              dialogue_test_fillout, NULL, &dlg);
    if (rc != result_OK)                                 goto DialogueFail;
    wuss_dialogue_set_opaque(dlg, &dt);

    dwin = wuss_dialogue_window(dlg);
    if (dwin == NULL || wuss_dialogue_window(NULL) != NULL)
      goto DialogueFail;

    wuss_icon_spec_action(&spec, (box_t) BOX_POS_SIZE(0, 0, 40, 40), "OK",
                          1);
    rc = wuss_icon_create(dwin, &spec, &ok);
    if (rc != result_OK)                                 goto DialogueFail;
    wuss_icon_spec_action(&spec, (box_t) BOX_POS_SIZE(40, 0, 40, 40),
                          "Cancel", 0);
    rc = wuss_icon_create(dwin, &spec, &cancel);
    if (rc != result_OK)                                 goto DialogueFail;
    rc = wuss_icon_create(dwin, &spec, &other);
    if (rc != result_OK)                                 goto DialogueFail;

    actions[0].icon = ok;
    actions[0].fn   = dialogue_test_ok;
    actions[1].icon = cancel;
    actions[1].fn   = dialogue_test_cancel;
    if (wuss_dialogue_set_actions(dlg, actions, -1) != result_BAD_ARG ||
        wuss_dialogue_set_actions(dlg, actions,
                                  WUSS_DIALOGUE_MAX_ACTIONS + 1) !=
        result_BAD_ARG)
      goto DialogueFail;
    rc = wuss_dialogue_set_actions(dlg, actions, 2);
    if (rc != result_OK)                                 goto DialogueFail;

    /* only a release over a registered icon is consumed */
    memset(&ev, 0, sizeof(ev));
    ev.kind               = wuss_EVENT_ICON;
    ev.data.icon.icon     = ok;
    ev.data.icon.action   = wuss_MOUSE_DOWN;
    ev.data.icon.button   = wuss_BUTTON_ADJUST;
    if (wuss_dialogue_handle_icon(dlg, &ev, &out))       goto DialogueFail;
    ev.data.icon.action   = wuss_MOUSE_UP;
    ev.data.icon.icon     = other;
    if (wuss_dialogue_handle_icon(dlg, &ev, &out))       goto DialogueFail;
    if (wuss_dialogue_handle_icon(NULL, &ev, &out))      goto DialogueFail;
    ev.data.icon.icon     = cancel;
    out = result_OK;
    if (!wuss_dialogue_handle_icon(dlg, &ev, &out))      goto DialogueFail;
    if (dt.which != 2 || dt.button != wuss_BUTTON_ADJUST ||
        out != result_BAD_ARG)
      goto DialogueFail;

    /* RETURN runs the default action; ESCAPE needs a cancel icon */
    memset(&ev, 0, sizeof(ev));
    ev.kind = wuss_EVENT_IDLE;
    if (wuss_dialogue_handle_key(dlg, &ev, &out))        goto DialogueFail;
    ev.kind          = wuss_EVENT_KEY;
    ev.data.key.code = 'a';
    if (wuss_dialogue_handle_key(dlg, &ev, &out))        goto DialogueFail;
    ev.data.key.code = wuss_KEY_RETURN;
    if (!wuss_dialogue_handle_key(dlg, &ev, &out))       goto DialogueFail;
    if (dt.which != 1 || dt.button != wuss_BUTTON_SELECT || out != result_OK)
      goto DialogueFail;
    ev.data.key.code = wuss_KEY_ESCAPE;
    if (wuss_dialogue_handle_key(dlg, &ev, &out))        goto DialogueFail;
    wuss_dialogue_set_cancel(dlg, cancel);
    if (!wuss_dialogue_handle_key(dlg, &ev, &out))       goto DialogueFail;
    if (dt.which != 2)                                   goto DialogueFail;

    /* a close request runs Cancel, or hides the window if there is none */
    dt.which = 0;
    if (wuss_dialogue_handle_pre_close(dlg) != result_STOP_WALK ||
        dt.which != 2)
      goto DialogueFail;
    wuss_dialogue_set_cancel(dlg, NULL);
    rc = wuss_window_set_hidden(dwin, 0);
    if (rc != result_OK)                                 goto DialogueFail;
    dt.which = 0;
    if (wuss_dialogue_handle_pre_close(dlg) != result_STOP_WALK ||
        dt.which != 0 || (dwin->flags & wuss_WINDOW_HIDDEN) == 0)
      goto DialogueFail;

    /* fillout runs on every show and can veto it */
    if (wuss_dialogue_handle_pre_show(dlg) != result_OK || dt.fillouts != 1)
      goto DialogueFail;
    dt.fillout_rc = result_BAD_ARG;
    if (wuss_dialogue_handle_pre_show(dlg) != result_BAD_ARG ||
        dt.fillouts != 2)
      goto DialogueFail;

    wuss_dialogue_set_focusable(dlg, 0);
    if (dwin->flags & wuss_WINDOW_FOCUSABLE)             goto DialogueFail;
    wuss_dialogue_set_focusable(dlg, 1);
    if ((dwin->flags & wuss_WINDOW_FOCUSABLE) == 0)      goto DialogueFail;

    /* a dialogue on a borrowed window leaves it alone when destroyed */
    if (wuss_dialogue_create_on_window(NULL, NULL, NULL, &borrow) !=
        result_NULL_ARG)
      goto DialogueFail;
    rc = wuss_dialogue_create_on_window(dwin, NULL, NULL, &borrow);
    if (rc != result_OK)                                 goto DialogueFail;
    if (wuss_dialogue_window(borrow) != dwin ||
        wuss_dialogue_handle_pre_show(borrow) != result_OK)
      goto DialogueFail;
    wuss_dialogue_handle_close(borrow, NULL);
    wuss_dialogue_handle_close(NULL, dwin);
    wuss_dialogue_handle_close(borrow, dwin);
    if (wuss_dialogue_window(borrow) != NULL)            goto DialogueFail;
    wuss_dialogue_destroy(borrow);
    wuss_dialogue_destroy(NULL);

    wuss_dialogue_destroy(dlg);
    reap_test_tasks();
    goto DialogueOK;

DialogueFail:
    printf("wuss_test: dialogue check failed\n");
    goto Failure;
DialogueOK: ;
  }

  printf("test: wuss_fontmenu lists the bmfonts dir and resolves a pick\n");
  {
    const char        *dir;
    const wuss_menu_t *fmm;
    wuss_event_t       ev;
    const char        *name;
    int                i;

    dir = pathf("%s/resources/bmfonts", resources);

    fmm = wuss_fontmenu_menu(wuss, dir, "Font", wuss_FONTMENU_NONE);
    if (fmm == NULL)                                     goto FontMenuFail;
    if (fmm->title == NULL || strcmp(fmm->title, "Font") != 0)
      goto FontMenuFail;
    if (fmm->nitems < 2)                                 goto FontMenuFail;

    /* items sorted by family, then by weight and slant, every row a plain
     * leaf */
    for (i = 0; i < fmm->nitems; i++)
    {
      char        fam[2][64];
      const char *style[2];
      int         c;

      if (fmm->items[i].text == NULL)                    goto FontMenuFail;
      if (fmm->items[i].submenu != NULL)                 goto FontMenuFail;
      if (i == 0)
        continue;
      if (bmfontfamily_split_label(fmm->items[i - 1].text, fam[0],
                                   sizeof(fam[0]), &style[0]) != result_OK ||
          bmfontfamily_split_label(fmm->items[i].text, fam[1],
                                   sizeof(fam[1]), &style[1]) != result_OK)
        goto FontMenuFail;
      c = strcmp(fam[0], fam[1]);
      if (c > 0 || (c == 0 && bmfontfamily_style_cmp(style[0], style[1]) >= 0))
        goto FontMenuFail;
    }

    /* a family's faces go Regular, Italic, Bold, Bold-Italic */
    {
      static const char *const digits[] =
      {
        "DPT-Digits/10 Regular", "DPT-Digits/10 Italic",
        "DPT-Digits/10 Bold", "DPT-Digits/10 Bold-Italic"
      };

      int first;

      first = -1;
      for (i = 0; first < 0 && i < fmm->nitems; i++)
        if (strcmp(fmm->items[i].text, digits[0]) == 0)
          first = i;
      if (first < 0 || first + (int) NELEMS(digits) > fmm->nitems)
        goto FontMenuFail;
      for (i = 0; i < (int) NELEMS(digits); i++)
        if (strcmp(fmm->items[first + i].text, digits[i]) != 0)
          goto FontMenuFail;
    }

    /* a MENU_SELECT for this menu resolves to the row's label */
    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = fmm;
    ev.data.menu_select.index  = 1;
    ev.data.menu_select.button = wuss_BUTTON_SELECT;
    name = wuss_fontmenu_selected(wuss, &ev);
    if (name == NULL || strcmp(name, fmm->items[1].text) != 0)
      goto FontMenuFail;

    /* wrong event kind, foreign menu and out-of-range index all decline */
    ev.kind = wuss_EVENT_IDLE;
    if (wuss_fontmenu_selected(wuss, &ev) != NULL)       goto FontMenuFail;
    ev.kind                   = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu  = NULL;
    if (wuss_fontmenu_selected(wuss, &ev) != NULL)       goto FontMenuFail;
    ev.data.menu_select.menu  = fmm;
    ev.data.menu_select.index = fmm->nitems;
    if (wuss_fontmenu_selected(wuss, &ev) != NULL)       goto FontMenuFail;

    if (wuss_fontmenu_menu(NULL, dir, "Font", wuss_FONTMENU_NONE) != NULL)
      goto FontMenuFail;
    if (wuss_fontmenu_menu(wuss, NULL, "Font", wuss_FONTMENU_NONE) != NULL)
      goto FontMenuFail;

    /* a SYSTEM-class wuss font is dropped from the menu; NONE-class and
     * unnamed slots are not -- syswuss builds a menu of its own */
    {
      const char      *sysfontfile;
      bmfont_t        *sysfont;
      wuss_font_desc_t sysdescs[2];
      wuss_t          *syswuss;
      int              sysok;

      sysfontfile = pathf("%s/resources/bmfonts/Symbols/Regular.png",
                          resources);
      rc = bmfont_create(NULL, sysfontfile, &sysfont);
      if (rc != result_OK)                               goto FontMenuFail;

      sysdescs[0].font       = sysfont;
      sysdescs[0].font_class = wuss_FONT_CLASS_SYSTEM;
      sysdescs[0].name       = "Symbols";
      sysdescs[1].font       = sysfont;
      sysdescs[1].font_class = wuss_FONT_CLASS_NONE;
      sysdescs[1].name       = "Tiny"; /* NONE class: not skipped though named */

      rc = wuss_create(&fixture.scr, sysdescs, 2, NULL, 0, NULL, NULL, NULL, &syswuss);
      if (rc != result_OK)
      {
        bmfont_destroy(sysfont);
        goto FontMenuFail;
      }

      /* dir points into pathf's shared scratch buffer, which sysfontfile's
       * pathf call above just overwrote -- re-derive it rather than reuse
       * the now-stale pointer */
      dir = pathf("%s/resources/bmfonts", resources);

      /* syswuss owns the menu, so check it before wuss_destroy frees it */
      fmm = wuss_fontmenu_menu(syswuss, dir, "Font", wuss_FONTMENU_NONE);
      sysok = fmm != NULL;
      for (i = 0; sysok && i < fmm->nitems; i++)
        if (strcmp(fmm->items[i].text, "Symbols Regular") == 0)
          sysok = 0;
      for (i = 0; sysok && i < fmm->nitems; i++)
        if (strcmp(fmm->items[i].text, "Tiny Regular") == 0)
          break;
      if (sysok && i == fmm->nitems)
        sysok = 0;

      /* wuss_FONTMENU_SYSTEM keeps the SYSTEM-class font */
      dir = pathf("%s/resources/bmfonts", resources);
      fmm = wuss_fontmenu_menu(syswuss, dir, "Font", wuss_FONTMENU_SYSTEM);
      if (fmm == NULL)
        sysok = 0;
      for (i = 0; sysok && i < fmm->nitems; i++)
        if (strcmp(fmm->items[i].text, "Symbols Regular") == 0)
          break;
      if (sysok && i == fmm->nitems)
        sysok = 0;
      wuss_destroy(syswuss);
      bmfont_destroy(sysfont);
      if (!sysok)                                         goto FontMenuFail;
    }

    /* wuss_FONTMENU_FAMILIES lists each family once, by family name alone --
     * including one whose name has spaces in it -- and resolves picks to it.
     * A family with size folders gets a submenu of its sizes. */
    {
      const wuss_menu_t *sizes;
      int                found;
      int                digits;

      dir = pathf("%s/resources/bmfonts", resources);
      fmm = wuss_fontmenu_menu(wuss, dir, "Font", wuss_FONTMENU_FAMILIES);
      if (fmm == NULL)                                    goto FontMenuFail;

      found  = 0;
      digits = -1;
      for (i = 0; i < fmm->nitems; i++)
      {
        if (i > 0 && strcmp(fmm->items[i - 1].text, fmm->items[i].text) >= 0)
          goto FontMenuFail;
        if (strcmp(fmm->items[i].text, "GrongyUI") == 0 ||
            strcmp(fmm->items[i].text, "MS Sans Serif") == 0)
          found++;
        if (strcmp(fmm->items[i].text, "DPT-Digits") == 0)
          digits = i;
      }
      if (found != 2 || digits < 0)                       goto FontMenuFail;

      /* DPT-Digits comes in sizes 10 and 20: picking 20 gives
       * "DPT-Digits/20", and ticking it ticks the size and the family row */
      sizes = fmm->items[digits].submenu;
      if (sizes == NULL || sizes->nitems != 2 ||
          strcmp(sizes->items[0].text, "10") != 0 ||
          strcmp(sizes->items[1].text, "20") != 0)
        goto FontMenuFail;
      ev.kind                    = wuss_EVENT_MENU_SELECT;
      ev.data.menu_select.menu   = sizes;
      ev.data.menu_select.index  = 1;
      ev.data.menu_select.button = wuss_BUTTON_SELECT;
      name = wuss_fontmenu_selected(wuss, &ev);
      if (name == NULL || strcmp(name, "DPT-Digits/20") != 0)
        goto FontMenuFail;
      for (i = 0; i < wuss_fontmenu_count(wuss); i++)
        if (strcmp(wuss_fontmenu_name(wuss, i), "DPT-Digits/20") == 0)
          wuss_fontmenu_set_ticked(wuss, i);
      if ((sizes->items[1].flags & wuss_MENU_ITEM_TICKED) == 0 ||
          (sizes->items[0].flags & wuss_MENU_ITEM_TICKED) != 0 ||
          (fmm->items[digits].flags & wuss_MENU_ITEM_TICKED) == 0)
        goto FontMenuFail;

      ev.kind                    = wuss_EVENT_MENU_SELECT;
      ev.data.menu_select.menu   = fmm;
      ev.data.menu_select.index  = 0;
      ev.data.menu_select.button = wuss_BUTTON_SELECT;
      name = wuss_fontmenu_selected(wuss, &ev);
      if (name == NULL || strcmp(name, fmm->items[0].text) != 0)
        goto FontMenuFail;

      /* changing flags alone rebuilds back to faces (the build's own pathf
       * calls clobbered dir, so re-derive it) */
      dir = pathf("%s/resources/bmfonts", resources);
      fmm = wuss_fontmenu_menu(wuss, dir, "Font", wuss_FONTMENU_NONE);
      if (fmm == NULL || strchr(fmm->items[0].text, ' ') == NULL)
        goto FontMenuFail;
    }

    /* wuss_FONTMENU_NESTED lists families, each with a submenu of styles; a
     * pick resolves to the whole "Family Style" name and ticks both rows */
    {
      const wuss_menu_t *sub;
      int                fam;
      int                index;

      dir = pathf("%s/resources/bmfonts", resources);
      fmm = wuss_fontmenu_menu(wuss, dir, "Face", wuss_FONTMENU_NESTED);
      if (fmm == NULL)                                    goto FontMenuFail;

      fam = -1;
      for (i = 0; i < fmm->nitems; i++)
        if (strcmp(fmm->items[i].text, "MS Sans Serif") == 0)
          fam = i;
      if (fam < 0 || fmm->items[fam].submenu == NULL)    goto FontMenuFail;
      if (wuss_fontmenu_count(wuss) < fmm->nitems)       goto FontMenuFail;

      sub                        = fmm->items[fam].submenu;
      ev.kind                    = wuss_EVENT_MENU_SELECT;
      ev.data.menu_select.menu   = sub;
      ev.data.menu_select.index  = 0;
      ev.data.menu_select.button = wuss_BUTTON_SELECT;
      name = wuss_fontmenu_selected(wuss, &ev);
      if (name == NULL || strncmp(name, "MS Sans Serif ", 14) != 0 ||
          strcmp(name + 14, sub->items[0].text) != 0)
        goto FontMenuFail;

      index = -1;
      for (i = 0; i < wuss_fontmenu_count(wuss); i++)
        if (wuss_fontmenu_name(wuss, i) == name)
          index = i;
      if (index < 0)                                      goto FontMenuFail;

      wuss_fontmenu_set_ticked(wuss, index);
      if ((fmm->items[fam].flags & wuss_MENU_ITEM_TICKED) == 0 ||
          (sub->items[0].flags & wuss_MENU_ITEM_TICKED) == 0)
        goto FontMenuFail;
      wuss_fontmenu_set_ticked(wuss, -1);
      if ((fmm->items[fam].flags & wuss_MENU_ITEM_TICKED) != 0 ||
          (sub->items[0].flags & wuss_MENU_ITEM_TICKED) != 0)
        goto FontMenuFail;

      /* the top-level family row is not a pick */
      ev.data.menu_select.menu  = fmm;
      ev.data.menu_select.index = fam;
      if (wuss_fontmenu_selected(wuss, &ev) != NULL)      goto FontMenuFail;
    }

    /* wuss_FONTMENU_MONOSPACE leaves out the proportional fonts, and combines
     * with the flags that group the rows */
    {
      int mono;

      dir = pathf("%s/resources/bmfonts", resources);
      fmm = wuss_fontmenu_menu(wuss, dir, "Font",
                               wuss_FONTMENU_FAMILIES |
                               wuss_FONTMENU_MONOSPACE);
      if (fmm == NULL)                                    goto FontMenuFail;

      mono = 0;
      for (i = 0; i < fmm->nitems; i++)
      {
        if (strcmp(fmm->items[i].text, "RISC-OS-System") == 0 ||
            strcmp(fmm->items[i].text, "ZX-Spectrum") == 0)
          mono++;
        if (strcmp(fmm->items[i].text, "GrongyUI") == 0 ||
            strcmp(fmm->items[i].text, "ZX-SpectrumProp") == 0)
          goto FontMenuFail;
      }
      if (mono != 2)                                      goto FontMenuFail;
    }

    /* missing directory is surfaced by leaving the menu unbuilt, not
     * swallowed */
    if (wuss_fontmenu_menu(wuss, "no/such/dir/here", NULL,
                           wuss_FONTMENU_NONE) != NULL)
      goto FontMenuFail;

    rc = result_OK;
    goto FontMenuOK;

FontMenuFail:
    printf("wuss_test: fontmenu check failed\n");
    return result_TEST_FAILED;
FontMenuOK: ;
  }

  printf("test: wuss_colourmenu covers the palette and resolves a pick\n");
  {
    const wuss_menu_t *cmm;
    wuss_event_t       ev;
    wuss_colour_t      picked;
    int                i;

    wuss_colourmenu_set_none(wuss, 0);
    cmm = wuss_colourmenu_menu(wuss);
    if (cmm == NULL)                                     goto ColourMenuFail;
    rc = wuss_colourmenu_set_title(wuss, "Colour");
    if (rc != result_OK)                                 goto ColourMenuFail;
    if (cmm->title == NULL || strcmp(cmm->title, "Colour") != 0)
      goto ColourMenuFail;
    if (cmm->nitems < 2)                                 goto ColourMenuFail;

    /* one swatch row per palette index, in order */
    for (i = 0; i < cmm->nitems; i++)
    {
      if (cmm->items[i].text == NULL)                    goto ColourMenuFail;
      if ((cmm->items[i].flags & wuss_MENU_ITEM_SWATCH) == 0)
        goto ColourMenuFail;
      if (cmm->items[i].swatch != (wuss_colour_t) i)     goto ColourMenuFail;
    }

    /* a MENU_SELECT for this menu resolves to the row's palette index */
    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = cmm;
    ev.data.menu_select.index  = 1;
    ev.data.menu_select.button = wuss_BUTTON_SELECT;
    picked = (wuss_colour_t) 99;
    if (!wuss_colourmenu_selected(wuss, &ev, &picked))   goto ColourMenuFail;
    if (picked != (wuss_colour_t) 1)                     goto ColourMenuFail;

    /* wrong event kind, foreign menu and out-of-range index all decline and
     * leave the out-param alone */
    picked = (wuss_colour_t) 99;
    ev.kind = wuss_EVENT_IDLE;
    if (wuss_colourmenu_selected(wuss, &ev, &picked))    goto ColourMenuFail;
    ev.kind                   = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu  = NULL;
    if (wuss_colourmenu_selected(wuss, &ev, &picked))    goto ColourMenuFail;
    ev.data.menu_select.menu  = cmm;
    ev.data.menu_select.index = cmm->nitems;
    if (wuss_colourmenu_selected(wuss, &ev, &picked))    goto ColourMenuFail;
    if (picked != (wuss_colour_t) 99)                    goto ColourMenuFail;

    if (wuss_colourmenu_menu(NULL) != NULL)              goto ColourMenuFail;

    /* with_none (the default) appends a dashed-off "None" row resolving to
     * wuss_NO_BACKGROUND */
    wuss_colourmenu_set_none(wuss, 1);
    cmm = wuss_colourmenu_menu(wuss);
    if (cmm == NULL)                                     goto ColourMenuFail;
    if (cmm->items[0].swatch != (wuss_colour_t) 0)       goto ColourMenuFail;
    if ((cmm->items[cmm->nitems - 1].flags &
         (wuss_MENU_ITEM_SWATCH | wuss_MENU_ITEM_DASHED)) !=
        (wuss_MENU_ITEM_SWATCH | wuss_MENU_ITEM_DASHED))
      goto ColourMenuFail;
    if (cmm->items[cmm->nitems - 1].swatch != wuss_NO_BACKGROUND)
      goto ColourMenuFail;

    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = cmm;
    ev.data.menu_select.index  = cmm->nitems - 1;
    ev.data.menu_select.button = wuss_BUTTON_SELECT;
    if (!wuss_colourmenu_selected(wuss, &ev, &picked))   goto ColourMenuFail;
    if (picked != wuss_NO_BACKGROUND)                   goto ColourMenuFail;

    /* set_ticked marks exactly one row (swatch and tick together); the RGB
     * form finds it by exact palette match; an unmatched value clears all */
    {
      const colour_t *pal;
      int             npal;
      int             t;

#define CM_TICKED(i) ((cmm->items[i].flags & wuss_MENU_ITEM_TICKED) != 0)

      pal = wuss_get_palette(wuss, &npal);
      if (pal == NULL || npal < 2)                       goto ColourMenuFail;

      wuss_colourmenu_set_ticked(wuss, (wuss_colour_t) 1);
      for (t = 0; t < cmm->nitems; t++)
        if (CM_TICKED(t) != (t == 1))                    goto ColourMenuFail;

      wuss_colourmenu_set_ticked_rgb(wuss, pal[0]);
      for (t = 0; t < cmm->nitems; t++)
        if (CM_TICKED(t) != (t == 0))                    goto ColourMenuFail;

      wuss_colourmenu_set_ticked(wuss, wuss_NO_BACKGROUND);
      for (t = 0; t < cmm->nitems; t++)
        if (CM_TICKED(t) != (t == cmm->nitems - 1))      goto ColourMenuFail;

      wuss_colourmenu_set_ticked_rgb(wuss, colour_rgba(1, 2, 3, 4));
      for (t = 0; t < cmm->nitems; t++)
        if (CM_TICKED(t))                                goto ColourMenuFail;

      /* prepare does title, None row and tick in one call */
      if (wuss_colourmenu_prepare(wuss, "Ink", 0, (wuss_colour_t) 1) != cmm)
        goto ColourMenuFail;
      if (strcmp(cmm->title, "Ink") != 0 || cmm->nitems != npal)
        goto ColourMenuFail;
      for (t = 0; t < cmm->nitems; t++)
        if (CM_TICKED(t) != (t == 1))                    goto ColourMenuFail;

      if (wuss_colourmenu_prepare_rgb(wuss, "Paper", pal[0]) != cmm)
        goto ColourMenuFail;
      if (strcmp(cmm->title, "Paper") != 0 || cmm->nitems != npal)
        goto ColourMenuFail;
      for (t = 0; t < cmm->nitems; t++)
        if (CM_TICKED(t) != (t == 0))                    goto ColourMenuFail;
      wuss_colourmenu_set_none(wuss, 1); /* back to the default */

#undef CM_TICKED
    }

    /* actually open and redraw it, so the "None" row's hatched chip gets
     * rasterised for real, not just checked as data -- needs its own
     * font-equipped wuss, unlike the shared fontless "wuss" above, which
     * builds a colour menu of its own */
    {
      const char        *cmfontfile;
      bmfont_t          *cmfont;
      screen_t           cmscr;
      bitmap_t           cmbm;
      void              *cmpixels;
      wuss_t            *cmwuss;
      wuss_font_desc_t   cmfdesc;
      wuss_task_desc_t   cmdesc;
      static test_task_t cmtc;
      wuss_task_t       *cmowner;
      const wuss_menu_t *cmrealm;
      int                cmrowbytes;

      cmfontfile = pathf("%s/resources/bmfonts/Tiny/Regular.png", resources);
      rc = bmfont_create(NULL, cmfontfile, &cmfont);
      if (rc != result_OK) goto ColourMenuFail;

      cmrowbytes = 200 * 4;
      cmpixels = malloc((size_t) cmrowbytes * 200);
      if (cmpixels == NULL) { rc = result_OOM; goto ColourMenuFail; }
      rc = bitmap_init(NULL, &cmbm, SIZE2D(200, 200), pixelfmt_bgrx8888,
                       cmrowbytes, NULL, cmpixels);
      if (rc != result_OK) { free(cmpixels); goto ColourMenuFail; }
      screen_for_bitmap(&cmscr, &cmbm);

      cmfdesc.font       = cmfont;
      cmfdesc.font_class = wuss_FONT_CLASS_NONE;
      cmfdesc.name       = NULL;
      rc = wuss_create(&cmscr, &cmfdesc, 1, NULL, 0, NULL, NULL, NULL,
                       &cmwuss);
      if (rc != result_OK) { free(cmpixels); goto ColourMenuFail; }

      memset(&cmtc, 0, sizeof(cmtc));
      cmdesc.handle    = test_handle;
      cmdesc.task_data = &cmtc;
      cmdesc.name      = "Wuss-Test";
      rc = wuss_task_create(cmwuss, &cmdesc, &cmowner);
      if (rc != result_OK) { free(cmpixels); goto ColourMenuFail; }

      cmrealm = wuss_colourmenu_menu(cmwuss);
      if (cmrealm == NULL) { free(cmpixels); goto ColourMenuFail; }

      rc = wuss_menu_open(cmowner, cmrealm, POINT(40, 40), NULL);
      if (rc != result_OK) goto ColourMenuFail;

      rc = wuss_redraw_dirty(cmwuss);
      if (rc != result_OK) goto ColourMenuFail;

      wuss_menu_close(wuss__menu_chain(cmwuss));

      /* a colour list opens the colour menu as a real submenu of its row,
       * titled after it, with None hidden and the field's colour ticked;
       * a pick lands in the field, but None has no RGB to give */
      {
        wuss_colourlist_t  cl;
        colour_t           fg, bg;
        wuss_menu_handle_t clh;
        wuss_event_t       ev;
        result_t           clrc;
        colourlist_task_t  cltc;
        wuss_task_desc_t   cldesc;
        wuss_task_t       *clowner;
        const colour_t    *pal;
        int                npal;

        pal = wuss_get_palette(cmwuss, &npal);
        fg  = pal[1];
        bg  = pal[0];
        wuss_colourlist_init_pair(&cl, cmwuss, &fg, &bg);

        memset(&cltc, 0, sizeof(cltc));
        cltc.list = &cl;
        cltc.wuss = cmwuss;
        cldesc.handle    = colourlist_test_handle;
        cldesc.task_data = &cltc;
        cldesc.name      = "ColourList";
        rc = wuss_task_create(cmwuss, &cldesc, &clowner);
        if (rc != result_OK) goto ColourMenuFail;

        rc = wuss_menu_open(clowner, &cl.menu, POINT(40, 40), &clh);
        if (rc != result_OK) goto ColourMenuFail;

        ev.kind                         = wuss_EVENT_PRE_SUBMENU_OPEN;
        ev.data.pre_submenu_open.handle = clh;
        ev.data.pre_submenu_open.index  = 2;
        clrc = result_OK;
        if (wuss_colourlist_pre_open(&cl, cmwuss, &ev, &clrc))
          goto ColourMenuFail; /* row out of range */

        /* hovering row 0's arrow fires the real PRE_SUBMENU_OPEN */
        menu_move_over_row(cmwuss, clh, 0, 1);
        clrc = cltc.rc;
        if (cltc.claimed != 1)                           goto ColourMenuFail;
        if (clrc != result_OK || cl.target != &fg)       goto ColourMenuFail;
        cmrealm = wuss_colourmenu_menu(cmwuss);
        if (strcmp(cmrealm->title, "Foreground") != 0)   goto ColourMenuFail;
        if (cmrealm->nitems != npal)                     goto ColourMenuFail;
        if ((cmrealm->items[1].flags & wuss_MENU_ITEM_TICKED) == 0)
          goto ColourMenuFail;

        ev.kind                    = wuss_EVENT_MENU_SELECT;
        ev.data.menu_select.menu   = cmrealm;
        ev.data.menu_select.index  = 0;
        ev.data.menu_select.button = wuss_BUTTON_ADJUST;
        if (!wuss_colourlist_selected(&cl, cmwuss, &ev)) goto ColourMenuFail;
        if (fg.primary != pal[0].primary)                goto ColourMenuFail;

        /* close first: an open menu's row count must not change */
        wuss_menu_close(wuss__menu_chain(cmwuss));
        wuss_colourmenu_set_none(cmwuss, 1);
        ev.data.menu_select.index = npal;
        if (wuss_colourlist_selected(&cl, cmwuss, &ev))  goto ColourMenuFail;
        if (fg.primary != pal[0].primary)                goto ColourMenuFail;

        wuss_task_destroy(clowner); /* before cltc goes out of scope */
      }

      wuss_destroy(cmwuss);
      free(cmpixels);
      bmfont_destroy(cmfont);
    }

    rc = result_OK;
    goto ColourMenuOK;

ColourMenuFail:
    printf("wuss_test: colourmenu check failed\n");
    return result_TEST_FAILED;
ColourMenuOK: ;
  }

  printf("test: wuss_colourlist names its rows and applies a pick to its target\n");
  {
    wuss_colourlist_t  pair;
    colour_t           fg, bg;
    wuss_event_t       ev;
    const wuss_menu_t *cpm;
    result_t           cprc;

    fg = colour_rgb(1, 2, 3);
    bg = colour_rgb(4, 5, 6);

    wuss_colourlist_init_pair(&pair, wuss, &fg, &bg);
    if (pair.menu.nitems != 2)                           goto ColourPairFail;
    if (strcmp(pair.items[0].text, "Foreground") != 0)   goto ColourPairFail;
    if (strcmp(pair.items[1].text, "Background") != 0)   goto ColourPairFail;
    if (pair.items[0].submenu == NULL)                   goto ColourPairFail;
    if (pair.target != NULL)                             goto ColourPairFail;

    /* a pick before any row has been hovered changes nothing */
    wuss_colourmenu_set_none(wuss, 0);
    cpm = wuss_colourmenu_menu(wuss);
    if (cpm == NULL)                                     goto ColourPairFail;
    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = cpm;
    ev.data.menu_select.index  = 1;
    ev.data.menu_select.button = wuss_BUTTON_SELECT;
    if (wuss_colourlist_selected(&pair, wuss, &ev))      goto ColourPairFail;

    /* a PRE_SUBMENU_OPEN for some other menu is declined */
    ev.kind                          = wuss_EVENT_PRE_SUBMENU_OPEN;
    ev.data.pre_submenu_open.handle  = NULL;
    ev.data.pre_submenu_open.index   = 0;
    cprc = result_OK;
    if (wuss_colourlist_pre_open(&pair, wuss, &ev, &cprc))
      goto ColourPairFail;

    /* once targeted, a pick lands in that field only */
    pair.target                = &bg;
    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = cpm;
    ev.data.menu_select.index  = 1;
    if (!wuss_colourlist_selected(&pair, wuss, &ev))     goto ColourPairFail;
    if (bg.primary != wuss_get_palette(wuss, NULL)[1].primary)
      goto ColourPairFail;
    if (fg.primary != colour_rgb(1, 2, 3).primary)       goto ColourPairFail;

    /* a foreign menu is not a colour pick */
    ev.data.menu_select.menu = NULL;
    if (wuss_colourlist_selected(&pair, wuss, &ev))      goto ColourPairFail;

    /* N named rows: labels carried through, bad counts refused */
    {
      static const char *const names3[3] = { "Sphere", "Light", "Sky" };
      colour_t          c3[3], *f3[3];
      wuss_colourlist_t list3;
      int               k;

      for (k = 0; k < 3; k++)
        f3[k] = &c3[k];

      if (wuss_colourlist_init(&list3, wuss, 3, f3, names3) != result_OK)
        goto ColourPairFail;
      if (list3.menu.nitems != 3)                        goto ColourPairFail;
      if (strcmp(list3.items[2].text, "Sky") != 0)       goto ColourPairFail;
      if (list3.items[2].submenu == NULL)                goto ColourPairFail;

      if (wuss_colourlist_init(&list3, wuss, 3, f3, NULL) == result_OK)
        goto ColourPairFail; /* default names only cover two rows */
      if (wuss_colourlist_init(&list3, wuss, 0, f3, names3) == result_OK)
        goto ColourPairFail;
      if (wuss_colourlist_init(&list3, wuss, WUSS_COLOURLIST_MAX + 1, f3,
                               names3) == result_OK)
        goto ColourPairFail;
    }

    goto ColourPairOK;

ColourPairFail:
    printf("wuss_test: colourlist check failed\n");
    return result_TEST_FAILED;
ColourPairOK: ;
  }

  printf("test: wuss_colourset fills its field and tracks colour picks\n");
  {
    const char         *csfontfile;
    bmfont_t           *csfont;
    screen_t            csscr;
    bitmap_t            csbm;
    void               *cspixels;
    wuss_t             *cswuss;
    wuss_font_desc_t    csfdesc;
    test_task_t         cstc;
    wuss_task_t        *csowner;
    wuss_window_t      *cswin;
    wuss_colourset_t   *cs;
    wuss_icon_t        *button, *field;
    const unsigned int *fpx;
    wuss_event_t        ev;
    box_t               cscontent;
    result_t            csrc;
    int                 calls;

    /* the menu needs a font, and the button the icon set; the default
     * palette is just black (0) and white (1) */
    csfontfile = pathf("%s/resources/bmfonts/Tiny/Regular.png", resources);
    rc = bmfont_create(NULL, csfontfile, &csfont);
    if (rc != result_OK) goto ColourSetFail;

    cspixels = malloc((size_t) rowbytes * 200);
    if (cspixels == NULL) { rc = result_OOM; goto ColourSetFail; }
    rc = bitmap_init(NULL, &csbm, SIZE2D(200, 200), pixelfmt_bgrx8888, rowbytes,
                     NULL, cspixels);
    if (rc != result_OK) goto ColourSetFail;
    screen_for_bitmap(&csscr, &csbm);

    csfdesc.font       = csfont;
    csfdesc.font_class = wuss_FONT_CLASS_NONE;
    csfdesc.name       = NULL;
    rc = wuss_create(&csscr, &csfdesc, 1, NULL, 0, NULL, NULL, resources,
                     &cswuss);
    if (rc != result_OK) goto ColourSetFail;

    memset(&cstc, 0, sizeof(cstc));
    csowner = mk_task(cswuss, test_handle, &cstc);
    if (csowner == NULL) { rc = result_OOM; goto ColourSetFail; }

    cscontent = (box_t) BOX_POS_SIZE(10, 10, 150, 100);
    rc = wuss_window_create(csowner, &cscontent, "CS", wuss_WINDOW_DEFAULT,
                            wuss_NO_BACKDROP, SIZE2D(150, 100), SIZE2D(0, 0),
                            &cswin);
    if (rc != result_OK) goto ColourSetFail;

    /* an out-of-range colour is refused */
    if (wuss_colourset_create(cswin, (box_t) BOX_POS_SIZE(4, 4, 120, 22),
                              "Fill", 0, wuss_NO_BACKGROUND, NULL, NULL,
                              &cs) != result_WUSS_BAD_COLOUR)
      goto ColourSetFail;

    calls = 0;
    rc = wuss_colourset_create(cswin, (box_t) BOX_POS_SIZE(4, 4, 120, 22),
                               "Fill", 40, 0, colourset_test_changed, &calls,
                               &cs);
    if (rc != result_OK) goto ColourSetFail;
    if (wuss_colourset_get_colour(cs) != 0) goto ColourSetFail;

    /* the button sits at the right edge, drawn from the icon set; the field
     * just left of it is a bitmap filled with the colour */
    button = wuss__icon_hit_test(cswin, POINT(4 + 120 - 2, 4 + 11));
    if (button == NULL || wuss_icon_get_type(button) != wuss_ICON_TYPE_BITMAP)
      goto ColourSetFail;
    field = cswin->icons[0];
    if (field->spec.type != wuss_ICON_TYPE_BITMAP) goto ColourSetFail;
    fpx = field->spec.u.bitmap.image->base;
    if ((*fpx & 0xFFFFFF) != 0) goto ColourSetFail;
    if (field->spec.bbox.x0 != 4 + 40 + wuss_STD_GAP) /* the title width */
      goto ColourSetFail;
    /* the field ends where button_width says */
    if (field->spec.bbox.x1 != 4 + 120 - wuss_STD_GAP -
                               wuss_colourset_button_width(cswuss, 22))
      goto ColourSetFail;

    /* moving it into a taller box resizes the field's image to match,
     * still showing the colour */
    if (wuss_colourset_set_bbox(cs, &(box_t) BOX_POS_SIZE(4, 30, 140, 30)) !=
        result_OK)
      goto ColourSetFail;
    if (field->spec.bbox.y0 != 30 || field->spec.bbox.y1 != 60 ||
        field->spec.u.bitmap.image->size.h != 30 - 2 * WUSS_BEVEL_WIDTH ||
        field->spec.u.bitmap.image->size.w !=
          field->spec.bbox.x1 - field->spec.bbox.x0 - 2 * WUSS_BEVEL_WIDTH)
      goto ColourSetFail;
    fpx = field->spec.u.bitmap.image->base;
    if ((*fpx & 0xFFFFFF) != 0) goto ColourSetFail;
    if (wuss__icon_hit_test(cswin, POINT(4 + 140 - 2, 30 + 15)) != button)
      goto ColourSetFail;
    if (wuss_colourset_set_bbox(cs, &(box_t) BOX_POS_SIZE(4, 4, 120, 22)) !=
        result_OK)
      goto ColourSetFail;
    fpx = field->spec.u.bitmap.image->base; /* the image was reallocated */

    /* a colour menu pick while the gadget has not opened it is declined */
    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = wuss_colourmenu_menu(cswuss);
    ev.data.menu_select.index  = 1;
    ev.data.menu_select.button = wuss_BUTTON_SELECT;
    if (wuss_colourset_handle_event(cs, &ev, &csrc)) goto ColourSetFail;

    /* a SELECT press on the button opens the colour menu */
    ev.kind              = wuss_EVENT_ICON;
    ev.data.icon.icon    = button;
    ev.data.icon.action  = wuss_MOUSE_DOWN;
    ev.data.icon.button  = wuss_BUTTON_SELECT;
    ev.data.icon.value   = 0;
    if (!wuss_colourset_handle_event(cs, &ev, &csrc) || csrc != result_OK)
      goto ColourSetFail;
    if (wuss__menu_chain(cswuss) == NULL) goto ColourSetFail;

    /* an ADJUST pick of another colour refills the field and fires the
     * callback, keeping the menu open */
    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = wuss_menu_handle_menu(wuss__menu_chain(cswuss));
    ev.data.menu_select.index  = 1;
    ev.data.menu_select.button = wuss_BUTTON_ADJUST;
    if (!wuss_colourset_handle_event(cs, &ev, &csrc) || csrc != result_OK)
      goto ColourSetFail;
    if (wuss_colourset_get_colour(cs) != 1 || (*fpx & 0xFFFFFF) != 0xFFFFFF ||
        calls != 1)
      goto ColourSetFail;

    /* re-picking the current colour does not fire it */
    if (!wuss_colourset_handle_event(cs, &ev, &csrc) || calls != 1)
      goto ColourSetFail;

    /* the programmatic path is range-checked and silent */
    if (wuss_colourset_set_colour(cs, wuss_NO_BACKGROUND) !=
        result_WUSS_BAD_COLOUR)
      goto ColourSetFail;
    if (wuss_colourset_set_colour(cs, 0) != result_OK) goto ColourSetFail;
    if (wuss_colourset_get_colour(cs) != 0 || calls != 1) goto ColourSetFail;

    /* an RGB shows exactly, not snapped to the palette, and its nearest
     * entry stands as the colour; picking that entry is still a change */
    wuss_colourset_set_rgb(cs, colour_rgb(0x12, 0x34, 0x56));
    if ((*fpx & 0xFFFFFF) != 0x123456 || wuss_colourset_get_colour(cs) != 0 ||
        calls != 1)
      goto ColourSetFail;
    ev.data.menu_select.index = 0;
    if (!wuss_colourset_handle_event(cs, &ev, &csrc) || csrc != result_OK ||
        (*fpx & 0xFFFFFF) != 0 || calls != 2)
      goto ColourSetFail;

    /* a SELECT pick: wuss closes the chain and delivers MENU_CLOSED (picked)
     * before MENU_SELECT, which is still the gadget's */
    wuss_menu_close(wuss__menu_chain(cswuss));
    ev.kind                    = wuss_EVENT_MENU_CLOSED;
    ev.data.menu_closed.picked = 1;
    if (wuss_colourset_handle_event(cs, &ev, &csrc)) goto ColourSetFail;
    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = wuss_colourmenu_menu(cswuss);
    ev.data.menu_select.index  = 1;
    ev.data.menu_select.button = wuss_BUTTON_SELECT;
    if (!wuss_colourset_handle_event(cs, &ev, &csrc) || csrc != result_OK)
      goto ColourSetFail;
    if (wuss_colourset_get_colour(cs) != 1 || calls != 3) goto ColourSetFail;

    /* ... but once that pick is spent, a later one is not */
    if (wuss_colourset_handle_event(cs, &ev, &csrc)) goto ColourSetFail;

    /* an abandoned chain leaves no pick in flight either */
    ev.kind              = wuss_EVENT_ICON;
    ev.data.icon.icon    = button;
    ev.data.icon.action  = wuss_MOUSE_DOWN;
    ev.data.icon.button  = wuss_BUTTON_SELECT;
    ev.data.icon.value   = 0;
    if (!wuss_colourset_handle_event(cs, &ev, &csrc) || csrc != result_OK)
      goto ColourSetFail;
    wuss_menu_close(wuss__menu_chain(cswuss)); /* as a click outside does */
    ev.kind                    = wuss_EVENT_MENU_CLOSED;
    ev.data.menu_closed.picked = 0;
    if (wuss_colourset_handle_event(cs, &ev, &csrc)) goto ColourSetFail;
    ev.kind                    = wuss_EVENT_MENU_SELECT;
    ev.data.menu_select.menu   = wuss_colourmenu_menu(cswuss);
    ev.data.menu_select.index  = 0;
    ev.data.menu_select.button = wuss_BUTTON_SELECT;
    if (wuss_colourset_handle_event(cs, &ev, &csrc)) goto ColourSetFail;

    /* destroying it closes the menu */
    ev.kind              = wuss_EVENT_ICON;
    ev.data.icon.icon    = button;
    ev.data.icon.action  = wuss_MOUSE_DOWN;
    ev.data.icon.button  = wuss_BUTTON_SELECT;
    ev.data.icon.value   = 0;
    if (!wuss_colourset_handle_event(cs, &ev, &csrc) || csrc != result_OK)
      goto ColourSetFail;
    wuss_colourset_destroy(cs);
    if (wuss__menu_chain(cswuss) != NULL) goto ColourSetFail;

    reap_test_tasks();
    wuss_destroy(cswuss);
    free(cspixels);
    bmfont_destroy(csfont);
    goto ColourSetOK;

ColourSetFail:
    printf("wuss_test: colourset check failed\n");
    return result_TEST_FAILED;
ColourSetOK: ;
  }

#if defined(WUSS_COMPONENTS) && !defined(_WIN32) && !defined(__riscos)
  printf("test: wuss_saveas drives the core DataSave protocol end to end\n");
  {
    static char      sa_scratch[64];

    const char      *safontfile;
    bmfont_t        *safont;
    screen_t         sascr;
    bitmap_t         sabm;
    void            *sapixels;
    wuss_t          *sawuss;
    wuss_font_desc_t safdesc;
    saveas_recv_t    sarecv_tc;
    wuss_task_t     *sarecv;
    wuss_window_t   *sawin, *sarecvwin;
    wuss_saveas_t   *sa;
    filetype_t       sa_ft;
    box_t            sarecvbox;
    box_t            sa_before, sa_after;
    wuss_event_t     ev;
    wuss_icon_t     *sa_leaf, *sa_cancel, *sa_save;
    char             sa_path[DPTLIB_MAXPATH];
    int              sa_save_calls;
    result_t         sa_rc;

    if (!make_scratch_dir(sa_scratch, sizeof(sa_scratch))) goto SaveAsFail;

    safontfile = pathf("%s/resources/bmfonts/Tiny/Regular.png", resources);
    rc = bmfont_create(NULL, safontfile, &safont);
    if (rc != result_OK) goto SaveAsFail;

    sapixels = malloc((size_t) rowbytes * 200);
    if (sapixels == NULL) { rc = result_OOM; goto SaveAsFail; }
    rc = bitmap_init(NULL, &sabm, SIZE2D(200, 200), pixelfmt_bgrx8888, rowbytes,
                     NULL, sapixels);
    if (rc != result_OK) goto SaveAsFail;
    screen_for_bitmap(&sascr, &sabm);

    safdesc.font       = safont;
    safdesc.font_class = wuss_FONT_CLASS_NONE;
    safdesc.name       = NULL;
    rc = wuss_create(&sascr, &safdesc, 1, NULL, 0, NULL, NULL, resources,
                     &sawuss);
    if (rc != result_OK) goto SaveAsFail;

    memset(&sarecv_tc, 0, sizeof(sarecv_tc));
    sarecv_tc.wuss = sawuss;
    sarecv_tc.dir  = sa_scratch;
    sarecv = mk_task(sawuss, saveas_recv_handle, &sarecv_tc);
    if (sarecv == NULL) { rc = result_OOM; goto SaveAsFail; }
    sarecv_tc.self = sarecv;

    sarecvbox = (box_t) BOX_POS_SIZE(10, 10, 100, 100);
    rc = wuss_window_create(sarecv, &sarecvbox, "Dir", wuss_WINDOW_DEFAULT,
                            wuss_NO_BACKDROP, SIZE2D(0, 0), SIZE2D(0, 0),
                            &sarecvwin);
    if (rc != result_OK) goto SaveAsFail;

    sa_ft.riscos = 0xfff;
    sa_ft.ext    = "txt";
    sa_save_calls = 0;
    rc = wuss_saveas_create(sawuss, &sa_ft, "Untitled", saveas_test_save,
                            &sa_save_calls, &sa);
    if (rc != result_OK) goto SaveAsFail;
    sawin = wuss_saveas_window(sa);

    sa_leaf   = sawin->icons[1];
    sa_cancel = sawin->icons[2];
    sa_save   = sawin->icons[3];

    /* an option grows the dialogue to fit, between the writable and the
     * buttons, and starts off */
    wuss_window_get_content_bounds(sawin, &sa_before);
    if (wuss_saveas_get_option(sa)) goto SaveAsFail;
    rc = wuss_saveas_set_option(sa, "Transparent");
    if (rc != result_OK) goto SaveAsFail;
    wuss_window_get_content_bounds(sawin, &sa_after);
    if (sa_after.y1 - sa_after.y0 <= sa_before.y1 - sa_before.y0)
      goto SaveAsFail;
    if (sawin->icons[4]->spec.bbox.y0 < sa_leaf->spec.bbox.y1 ||
        sawin->icons[4]->spec.bbox.y1 > sa_save->spec.bbox.y0)
      goto SaveAsFail;
    if (wuss_saveas_get_option(sa)) goto SaveAsFail;
    wuss_icon_set_selected(sawin, sawin->icons[4], 1);
    if (!wuss_saveas_get_option(sa)) goto SaveAsFail;

    /* Save with no full path yet reports where to drag, does not call
     * save_fn and keeps the dialogue open */
    (void) wuss_window_set_hidden(sawin, 0);
    ev.kind             = wuss_EVENT_ICON;
    ev.data.icon.icon   = sa_save;
    ev.data.icon.action = wuss_MOUSE_UP;
    ev.data.icon.button = wuss_BUTTON_SELECT;
    ev.data.icon.value  = 0;
    if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
    if (sa_save_calls != 0 || sa_rc != result_OK) goto SaveAsFail;
    if ((sawin->flags & wuss_WINDOW_HIDDEN) != 0) goto SaveAsFail;

    /* dragging the file icon onto the receiver's window starts the DataSave
     * protocol; the receiver picks a scratch path and acks it, saveas
     * writes the file and sends DataLoad, the receiver acks that too and
     * saveas hides itself */
    ev.kind                    = wuss_EVENT_DRAG_END;
    ev.data.drag_end.drop      = sarecvwin;
    ev.data.drag_end.point     = POINT(50, 50);
    ev.data.drag_end.cancelled = 0;
    ev.data.drag_end.button    = wuss_BUTTON_SELECT;
    if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;

    rc = wuss_idle(sawuss);
    if (rc != result_OK) goto SaveAsFail;

    /* the DataLoadAck closes a SELECT drag-save */
    if (sa_save_calls != 1) goto SaveAsFail;
    if ((sawin->flags & wuss_WINDOW_HIDDEN) == 0) goto SaveAsFail;
    if (!path_is_full(wuss_saveas_get_path(sa))) goto SaveAsFail;
    strncpy(sa_path, wuss_saveas_get_path(sa), sizeof(sa_path) - 1);
    sa_path[sizeof(sa_path) - 1] = '\0';
    if (!saveas_test_file_exists(sa_path)) goto SaveAsFail;

    /* reveal the dialogue again and try the direct-save shortcut, now the
     * writable already holds a full path -- no drag needed */
    (void) wuss_window_set_hidden(sawin, 0);
    sa_save_calls = 0;
    ev.kind             = wuss_EVENT_ICON;
    ev.data.icon.icon   = sa_save;
    ev.data.icon.action = wuss_MOUSE_UP;
    ev.data.icon.button = wuss_BUTTON_SELECT;
    ev.data.icon.value  = 0;
    if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
    if (sa_save_calls != 1 || sa_rc != result_OK) goto SaveAsFail;

    /* a failed direct save is returned and keeps the dialogue open */
    (void) wuss_window_set_hidden(sawin, 0);
    (void) wuss_icon_set_text(sawin, sa_leaf, "/nonexistent-wuss-saveas/x");
    if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
    if (sa_save_calls != 2 || sa_rc == result_OK) goto SaveAsFail;
    if ((sawin->flags & wuss_WINDOW_HIDDEN) != 0) goto SaveAsFail;
    (void) wuss_icon_set_text(sawin, sa_leaf, sa_path);
    sa_save_calls = 1;

    /* Cancel hides the dialogue */
    (void) wuss_window_set_hidden(sawin, 0);
    ev.kind             = wuss_EVENT_ICON;
    ev.data.icon.icon   = sa_cancel;
    ev.data.icon.action = wuss_MOUSE_UP;
    ev.data.icon.button = wuss_BUTTON_SELECT;
    ev.data.icon.value  = 0;
    if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
    if ((sawin->flags & wuss_WINDOW_HIDDEN) == 0) goto SaveAsFail;

    /* an ADJUST drag-save completes but leaves the dialogue open */
    (void) wuss_window_set_hidden(sawin, 0);
    (void) wuss_icon_set_text(sawin, sa_leaf, "adjust");
    ev.kind                    = wuss_EVENT_DRAG_END;
    ev.data.drag_end.drop      = sarecvwin;
    ev.data.drag_end.point     = POINT(50, 50);
    ev.data.drag_end.cancelled = 0;
    ev.data.drag_end.button    = wuss_BUTTON_ADJUST;
    if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
    rc = wuss_idle(sawuss);
    if (rc != result_OK) goto SaveAsFail;
    if (sa_save_calls != 2) goto SaveAsFail;
    if ((sawin->flags & wuss_WINDOW_HIDDEN) != 0) goto SaveAsFail;
    ev.data.drag_end.button    = wuss_BUTTON_SELECT;

    /* a drag while a transfer is already running is ignored: start one (the
     * receiver held back from replying), then drag again before it does */
    (void) wuss_icon_set_text(sawin, sa_leaf, "second");
    sarecv_tc.suppress_ack     = 1;
    ev.kind                    = wuss_EVENT_DRAG_END;
    ev.data.drag_end.drop      = sarecvwin;
    ev.data.drag_end.point     = POINT(50, 50);
    ev.data.drag_end.cancelled = 0;
    if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
    if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail; /* 2nd, ignored */
    rc = wuss_idle(sawuss);
    if (rc != result_OK) goto SaveAsFail;
    sarecv_tc.suppress_ack = 0;

    /* an unacknowledged DataSave (dropped on a window whose task never
     * replies) bounces to the saver and is absorbed silently, no crash */
    {
      wuss_task_t   *silent;
      wuss_window_t *silentwin;
      box_t          silentbox;

      silent = mk_task(sawuss, NULL, NULL);
      if (silent == NULL) { rc = result_OOM; goto SaveAsFail; }

      silentbox = (box_t) BOX_POS_SIZE(10, 120, 100, 60);
      rc = wuss_window_create(silent, &silentbox, "Silent",
                              wuss_WINDOW_DEFAULT, wuss_NO_BACKDROP,
                              SIZE2D(0, 0), SIZE2D(0, 0), &silentwin);
      if (rc != result_OK) goto SaveAsFail;

      (void) wuss_icon_set_text(sawin, sa_leaf, "third");
      ev.kind                    = wuss_EVENT_DRAG_END;
      ev.data.drag_end.drop      = silentwin;
      ev.data.drag_end.point     = POINT(50, 50);
      ev.data.drag_end.cancelled = 0;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;

      rc = wuss_idle(sawuss);
      if (rc != result_OK) goto SaveAsFail;

      /* the transfer was abandoned silently: a fresh drag is accepted, not
       * ignored as "already running" */
      (void) wuss_icon_set_text(sawin, sa_leaf, "fourth");
      ev.data.drag_end.drop = sarecvwin;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      rc = wuss_idle(sawuss);
      if (rc != result_OK) goto SaveAsFail;
      if (sa_save_calls != 3) goto SaveAsFail;
    }

    /* NULL handles, other windows and stray messages are not consumed */
    {
      wuss_message_t msg;

      if (wuss_saveas_window(NULL) != NULL) goto SaveAsFail;
      if (wuss_saveas_handle_event(NULL, sawin, &ev, &sa_rc)) goto SaveAsFail;
      if (wuss_saveas_create(sawuss, NULL, "x", saveas_test_save, NULL,
                             NULL) != result_NULL_ARG) goto SaveAsFail;
      wuss_saveas_destroy(NULL);

      /* a cancelled drag is consumed but starts no transfer */
      ev.kind                    = wuss_EVENT_DRAG_END;
      ev.data.drag_end.drop      = sarecvwin;
      ev.data.drag_end.point     = POINT(50, 50);
      ev.data.drag_end.cancelled = 1;
      ev.data.drag_end.button    = wuss_BUTTON_SELECT;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      rc = wuss_idle(sawuss);
      if (rc != result_OK) goto SaveAsFail;
      if (sa_save_calls != 3) goto SaveAsFail;

      ev.kind             = wuss_EVENT_ICON;
      ev.data.icon.icon   = sa_save;
      ev.data.icon.action = wuss_MOUSE_UP;
      ev.data.icon.button = wuss_BUTTON_SELECT;
      ev.data.icon.value  = 0;
      if (wuss_saveas_handle_event(sa, sarecvwin, &ev, &sa_rc)) goto SaveAsFail;

      memset(&msg, 0, sizeof(msg));
      msg.action        = wuss_MESSAGE_DATA_SAVE_ACK;
      ev.kind           = wuss_EVENT_MESSAGE;
      ev.data.message   = &msg;
      if (wuss_saveas_handle_event(sa, NULL, &ev, &sa_rc)) goto SaveAsFail;
      ev.kind           = wuss_EVENT_MESSAGE_BOUNCED;
      if (wuss_saveas_handle_event(sa, NULL, &ev, &sa_rc)) goto SaveAsFail;

      /* the leafname can be set, but not while a transfer is running; a
       * bounce of someone else's message leaves the transfer running */
      wuss_saveas_set_leafname(sa, "renamed");
      if (strcmp(wuss_saveas_get_path(sa), "renamed") != 0) goto SaveAsFail;

      sarecv_tc.suppress_ack     = 1;
      ev.kind                    = wuss_EVENT_DRAG_END;
      ev.data.drag_end.drop      = sarecvwin;
      ev.data.drag_end.point     = POINT(50, 50);
      ev.data.drag_end.cancelled = 0;
      ev.data.drag_end.button    = wuss_BUTTON_SELECT;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      wuss_saveas_set_leafname(sa, "ignored");
      if (strcmp(wuss_saveas_get_path(sa), "renamed") != 0) goto SaveAsFail;
      ev.kind         = wuss_EVENT_MESSAGE_BOUNCED;
      ev.data.message = &msg;
      if (wuss_saveas_handle_event(sa, NULL, &ev, &sa_rc)) goto SaveAsFail;
      rc = wuss_idle(sawuss); /* the unanswered DataSave bounces */
      if (rc != result_OK) goto SaveAsFail;
      sarecv_tc.suppress_ack = 0;

      /* a save_fn failure on the DataSaveAck abandons the transfer and
       * keeps the leafname */
      sarecv_tc.dir              = "/nonexistent-wuss-saveas";
      ev.kind                    = wuss_EVENT_DRAG_END;
      ev.data.drag_end.drop      = sarecvwin;
      ev.data.drag_end.point     = POINT(50, 50);
      ev.data.drag_end.cancelled = 0;
      ev.data.drag_end.button    = wuss_BUTTON_SELECT;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      rc = wuss_idle(sawuss);
      if (rc != result_OK) goto SaveAsFail;
      sarecv_tc.dir = sa_scratch;
      if (sa_save_calls != 4) goto SaveAsFail;
      if (strcmp(wuss_saveas_get_path(sa), "renamed") != 0) goto SaveAsFail;

      /* a scrap (unsafe) DataSaveAck saves but keeps the leafname, and the
       * save_fn can tell */
      saveas_test_sa   = sa;
      sarecv_tc.unsafe = 1;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      rc = wuss_idle(sawuss);
      if (rc != result_OK) goto SaveAsFail;
      sarecv_tc.unsafe = 0;
      if (sa_save_calls != 5 || !saveas_test_unsafe) goto SaveAsFail;
      if (wuss_saveas_is_unsafe(sa)) goto SaveAsFail;
      if (strcmp(wuss_saveas_get_path(sa), "renamed") != 0) goto SaveAsFail;

      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      rc = wuss_idle(sawuss);
      if (rc != result_OK) goto SaveAsFail;
      saveas_test_sa = NULL;
      if (sa_save_calls != 6 || saveas_test_unsafe) goto SaveAsFail;
    }

    /* RAM transfer: a receiver that takes a bitmap gets one and no file is
     * written; a refused bitmap is freed on the bounce (ASan would see a
     * leak); a receiver that does not take one still gets a file */
    {
      wuss_saveas_set_bitmap_fn(sa, saveas_test_bitmap);
      saveas_test_bitmap_calls = 0;
      strncpy(sa_path, wuss_saveas_get_path(sa), sizeof(sa_path) - 1);
      sa_path[sizeof(sa_path) - 1] = '\0';

      (void) wuss_window_set_hidden(sawin, 0);
      sarecv_tc.ram              = 1;
      ev.kind                    = wuss_EVENT_DRAG_END;
      ev.data.drag_end.drop      = sarecvwin;
      ev.data.drag_end.point     = POINT(50, 50);
      ev.data.drag_end.cancelled = 0;
      ev.data.drag_end.button    = wuss_BUTTON_SELECT;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      rc = wuss_idle(sawuss);
      if (rc != result_OK) goto SaveAsFail;
      if (saveas_test_bitmap_calls != 1 || sa_save_calls != 6) goto SaveAsFail;
      if (sarecv_tc.received.w != 3 || sarecv_tc.received.h != 2)
        goto SaveAsFail;
      if ((sawin->flags & wuss_WINDOW_HIDDEN) == 0) goto SaveAsFail;
      if (strcmp(wuss_saveas_get_path(sa), sa_path) != 0) goto SaveAsFail;

      sarecv_tc.refuse_ram = 1;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      rc = wuss_idle(sawuss);
      if (rc != result_OK) goto SaveAsFail;
      sarecv_tc.refuse_ram = 0;
      if (saveas_test_bitmap_calls != 2) goto SaveAsFail;

      /* the bounce ended the transfer: a fresh drag starts another */
      sarecv_tc.ram = 0;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      rc = wuss_idle(sawuss);
      if (rc != result_OK) goto SaveAsFail;
      if (saveas_test_bitmap_calls != 2 || sa_save_calls != 7) goto SaveAsFail;

      wuss_saveas_set_bitmap_fn(sa, NULL);
    }

    /* the file icon follows the filetype: b60 has its own, data falls back
     * to the generic one */
    {
      filetype_t ft;
      int        generic;

      wuss_saveas_set_filetype(sa, NULL);
      generic   = sawin->icons[0]->spec.u.bitmap.set;
      ft.riscos = 0xb60;
      ft.ext    = "png";
      wuss_saveas_set_filetype(sa, &ft);
      if (sawin->icons[0]->spec.u.bitmap.set == generic) goto SaveAsFail;
      wuss_saveas_set_filetype(sa, &ft);
      wuss_saveas_set_filetype(sa, NULL);
      if (sawin->icons[0]->spec.u.bitmap.set != generic) goto SaveAsFail;
    }

    /* opened standalone, the dialogue is centred on the pointer; dragging
     * its file icon drags the icon's image; Escape cancels and closes it */
    {
      static const struct
      {
        int                          over; /* dialogue, receiver or nothing */
        wuss_saveas_drop_shape_fn_t *fn;
        wuss_pointer_shape_t         expected;
      }
      drops[] =
      {
        { 1, saveas_test_takes,   wuss_POINTER_SHAPE_COPY     },
        { 0, saveas_test_takes,   wuss_POINTER_SHAPE_GRAB     },
        { 1, saveas_test_refuses, wuss_POINTER_SHAPE_NO_ENTRY },
        { 1, NULL,                wuss_POINTER_SHAPE_GRAB     },
        { 2, saveas_test_takes,   wuss_POINTER_SHAPE_NO_ENTRY }
      };

      box_t        content;
      int          cx, cy;
      wuss_icon_t *file;
      point_t      press;
      int          i;

      rc = wuss_mouse_move(sawuss, POINT(100, 100), NULL);
      if (rc == result_OK)
        rc = wuss_saveas_open(sa);
      if (rc != result_OK) goto SaveAsFail;
      if ((sawin->flags & wuss_WINDOW_HIDDEN) != 0) goto SaveAsFail;
      wuss_window_get_content_bounds(sawin, &content);
      cx = (content.x0 + content.x1) / 2;
      cy = (content.y0 + content.y1) / 2;
      if (cx < 99 || cx > 101 || cy < 99 || cy > 101) goto SaveAsFail;

      file  = sawin->icons[0];
      press = POINT(content.x0 - sawin->scroll.x + file->spec.bbox.x0 + 4,
                    content.y0 - sawin->scroll.y + file->spec.bbox.y0 + 4);
      rc = wuss_mouse_click(sawuss, press, wuss_BUTTON_SELECT,
                            wuss_MOUSE_DOWN, NULL);
      if (rc == result_OK)
        rc = wuss_mouse_move(sawuss, POINT(press.x + 20, press.y), NULL);
      if (rc != result_OK) goto SaveAsFail;
      if (!wuss_is_dragging(sawuss) || sawuss->drag.draw == NULL ||
          sawuss->drag.opaque != file->spec.u.bitmap.image ||
          sawuss->drag.hotspot.x != 4 || sawuss->drag.hotspot.y != 4)
        goto SaveAsFail;

      /* the pointer shows what a drop would do: a plain grab over the
       * dialogue, the drop shape function's answer over another window (a
       * grab with no function) and no entry over nothing */
      for (i = 0; i < (int) NELEMS(drops); i++)
      {
        wuss_saveas_set_drop_shape_fn(sawuss, drops[i].fn);
        rc = wuss_mouse_move(sawuss, drops[i].over == 0 ? press :
                                     drops[i].over == 1 ? POINT(12, 40)
                                                        : POINT(198, 198),
                             NULL);
        if (rc == result_OK)
          rc = wuss_idle(sawuss);
        if (rc != result_OK) goto SaveAsFail;
        if (wuss_get_pointer_shape(sawuss) != drops[i].expected)
        {
          printf("drop %d: shape %d, expected %d\n", i,
                 (int) wuss_get_pointer_shape(sawuss), (int) drops[i].expected);
          goto SaveAsFail;
        }
      }

#ifdef WUSS_ICONBAR
      /* the function is told of an icon bar icon, but not asked about the
       * rest of the bar, which has nowhere to save to */
      {
        wuss_iconbar_icon_spec_t spec;
        wuss_iconbar_icon_t     *icon;

        memset(&spec, 0, sizeof(spec));
        spec.text = "Icon";
        rc = wuss_iconbar_icon_create(sarecv, &spec, &icon);
        if (rc != result_OK) goto SaveAsFail;
        wuss_saveas_set_drop_shape_fn(sawuss, saveas_test_icon);
        rc = wuss_mouse_move(sawuss, POINT(20, 190), NULL);
        if (rc == result_OK)
          rc = wuss_idle(sawuss);
        if (rc != result_OK) goto SaveAsFail;
        if (wuss_get_pointer_shape(sawuss) != wuss_POINTER_SHAPE_COPY)
          goto SaveAsFail;
        rc = wuss_mouse_move(sawuss, POINT(198, 190), NULL);
        if (rc == result_OK)
          rc = wuss_idle(sawuss);
        if (rc != result_OK) goto SaveAsFail;
        if (wuss_get_pointer_shape(sawuss) != wuss_POINTER_SHAPE_NO_ENTRY)
          goto SaveAsFail;
        wuss_iconbar_icon_destroy(icon);
      }
#endif
      wuss_saveas_set_drop_shape_fn(sawuss, NULL);

      rc = wuss_key(sawuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, NULL);
      if (rc != result_OK) goto SaveAsFail;
      if (wuss_is_dragging(sawuss)) goto SaveAsFail;
      if (sawin->pointer_shape != wuss_POINTER_SHAPE_ARROW) goto SaveAsFail;

      ev.kind          = wuss_EVENT_KEY;
      ev.data.key.code = wuss_KEY_ESCAPE;
      if (!wuss_saveas_handle_event(sa, sawin, &ev, &sa_rc)) goto SaveAsFail;
      if ((sawin->flags & wuss_WINDOW_HIDDEN) == 0) goto SaveAsFail;
    }

    /* a second handle shares the one dialogue: opening it shows its own
     * leafname and no option, and each handle keeps its own state while the
     * other is shown */
    {
      wuss_saveas_t *sa2;

      rc = wuss_saveas_create(sawuss, &sa_ft, "Other", saveas_test_save,
                              &sa_save_calls, &sa2);
      if (rc != result_OK) goto SaveAsFail;
      if (wuss_saveas_window(sa2) != sawin) goto SaveAsFail;
      if (strcmp(wuss_icon_get_text(sa_leaf), "Other") == 0) goto SaveAsFail;

      wuss_icon_set_selected(sawin, sawin->icons[4], 1);
      rc = wuss_saveas_open(sa2);
      if (rc != result_OK) goto SaveAsFail;
      if (strcmp(wuss_icon_get_text(sa_leaf), "Other") != 0) goto SaveAsFail;
      if (sawin->nicons != 4 || wuss_saveas_get_option(sa2)) goto SaveAsFail;
      if (!wuss_saveas_get_option(sa)) goto SaveAsFail;

      wuss_saveas_set_leafname(sa, "Back");
      if (strcmp(wuss_saveas_get_path(sa), "Back") != 0) goto SaveAsFail;
      if (strcmp(wuss_icon_get_text(sa_leaf), "Other") != 0) goto SaveAsFail;

      /* an option shaded while another handle shows is shaded on return, and
       * keeps its state */
      wuss_saveas_set_option_disabled(sa, 1);

      rc = wuss_saveas_open(sa);
      if (rc != result_OK) goto SaveAsFail;
      if (strcmp(wuss_icon_get_text(sa_leaf), "Back") != 0) goto SaveAsFail;
      if (sawin->nicons != 5 || !wuss_saveas_get_option(sa)) goto SaveAsFail;
      if (!(sawin->icons[4]->spec.flags & wuss_ICON_FLAGS_DISABLED))
        goto SaveAsFail;
      wuss_saveas_set_option_disabled(sa, 0);
      if (sawin->icons[4]->spec.flags & wuss_ICON_FLAGS_DISABLED)
        goto SaveAsFail;

      wuss_saveas_destroy(sa2);
      if (sawuss->saveas == NULL) goto SaveAsFail;
    }

    wuss_saveas_destroy(sa);
    if (sawuss->saveas != NULL) goto SaveAsFail;
    reap_test_tasks();
    wuss_destroy(sawuss);
    free(sapixels);
    bmfont_destroy(safont);
    saveas_test_remove_scratch_dir(sa_scratch);
    goto SaveAsOK;

SaveAsFail:
    printf("wuss_test: saveas check failed\n");
    return result_TEST_FAILED;
SaveAsOK: ;
  }
#endif /* WUSS_COMPONENTS && !_WIN32 && !__riscos */

  wuss_fixture_close(&fixture);

  return result_TEST_PASSED;

Failure:
  printf("wuss_component_test: failed (rc=0x%X)\n", rc);
  wuss_fixture_close(&fixture);

  return result_TEST_FAILED;
}

#else

result_t wuss_component_test(const char *resources)
{
  NOT_USED(resources);
  return result_TEST_PASSED;
}

#endif
