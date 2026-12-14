/* wuss/component/error.c -- error report window */

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "geom/box.h"
#include "geom/stack.h"
#include "utils/array.h"

#include "wuss/icon.h"
#include "wuss/icon-spec.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "wuss/component/dialogue.h"
#include "wuss/component/error.h"

#include "../core/types.h"
#include "../font/font.h"
#include "../icon.h"

/* ----------------------------------------------------------------------- */

/* the icon pool entry drawn left of the message, and its size in pixels. The
 * reserved window always shows the error image */
#define ERROR_IMAGE_NAME "error"
#define ERROR_IMAGE_SIZE 34

/* each kind's icon pool entry and default title */
static const struct
{
  const char *image;
  const char *title;
}
error_kinds[wuss_ERROR_KIND__LIMIT] =
{
  [wuss_ERROR_KIND_ERROR]    = { ERROR_IMAGE_NAME, "Error"       },
  [wuss_ERROR_KIND_WARNING]  = { "warning",        "Warning"     },
  [wuss_ERROR_KIND_INFO]     = { "info",           "Information" },
  [wuss_ERROR_KIND_QUESTION] = { "question",       "Question"    }
};

/* the message wraps to at most this fraction of the screen width, in at most
 * this many lines; the last line takes whatever is left. The wrap width is
 * tried in steps of ERROR_WRAP_STEP for the one that brings the window nearest
 * to ERROR_ASPECT_W:ERROR_ASPECT_H */
#define ERROR_WRAP_DIVISOR 2
#define ERROR_WRAP_STEP    8
#define ERROR_MAX_LINES    8
#define ERROR_ASPECT_W     8
#define ERROR_ASPECT_H     3

/* pixels between the message's lines */
#define ERROR_LEADING 2

/* the gap either side of the image and the application icon */
#define ERROR_ICON_GAP (wuss_STD_GAP * 3)

/* the label of the default button */
#define ERROR_DISMISS "Dismiss"

/* icons, in creation order; an absent Cancel or application icon leaves its
 * slot out and the later ones move up. The message has an icon per line */
enum
{
  ERROR_ICON_IMAGE,
  ERROR_ICON_MESSAGE,
  ERROR_ICON_OK,
  ERROR_ICON_CANCEL,
  ERROR_ICON_APP,
  ERROR_ICON__COUNT
};

#define ERROR_ICON_LIMIT (ERROR_ICON__COUNT + ERROR_MAX_LINES - 1)

/* layout items, in creation order: a VBOX of a row above a row of buttons.
 * The first row has the image and the message and, at its right end, the
 * application's icon. The buttons are pushed to the right, with Cancel before
 * OK. A report without Cancel or an application icon leaves those items out:
 * see error_solve. See docs/windowing/wuss-layout.md */
enum
{
  ERROR_ST_ROOT,
  ERROR_ST_BODY,
  ERROR_ST_IMAGE,
  ERROR_ST_MESSAGE,
  ERROR_ST_BODY_SPACER,
  ERROR_ST_APP,
  ERROR_ST_BUTTONS,
  ERROR_ST_SPACER,
  ERROR_ST_CANCEL,
  ERROR_ST_OK,
  ERROR_ST__LIMIT
};

static const stack_item_t error_layout[ERROR_ST__LIMIT] =
{
  [ERROR_ST_ROOT]        = { .kind = stack_KIND_VBOX, .parent = -1,
                             .gap = wuss_STD_GAP, .pad = wuss_STD_INSETS },
  [ERROR_ST_BODY]        = STACK_HBOX(ERROR_ST_ROOT, 0, ERROR_ICON_GAP,
                                      stack_ALIGN_CENTRE),
  [ERROR_ST_IMAGE]       = STACK_LEAF(ERROR_ST_BODY, ERROR_IMAGE_SIZE,
                                      ERROR_IMAGE_SIZE, stack_ALIGN_CENTRE),
  [ERROR_ST_MESSAGE]     = STACK_LEAF(ERROR_ST_BODY, 0, 0,
                                      stack_ALIGN_CENTRE),
  [ERROR_ST_BODY_SPACER] = STACK_SPACER(ERROR_ST_BODY, 1),
  [ERROR_ST_APP]         = STACK_LEAF(ERROR_ST_BODY, 0, 0,
                                      stack_ALIGN_CENTRE),
  [ERROR_ST_BUTTONS]     = STACK_HBOX(ERROR_ST_ROOT, 0, wuss_STD_GAP,
                                      stack_ALIGN_END),
  [ERROR_ST_SPACER]      = STACK_SPACER(ERROR_ST_BUTTONS, 1),
  [ERROR_ST_CANCEL]      = STACK_LEAF(ERROR_ST_BUTTONS, 0, 0,
                                      stack_ALIGN_CENTRE),
  [ERROR_ST_OK]          = STACK_LEAF(ERROR_ST_BUTTONS, 0, 0,
                                      stack_ALIGN_CENTRE)
};

/* one queued report; the strings are owned */
typedef struct
{
  char                   *title;
  char                   *app_icon; /* icon pool entry, or NULL */
  char                   *message;
  wuss_error_kind_t       kind;
  wuss_error_buttons_t    buttons;
  char                   *ok_label; /* OK button text, or NULL for Dismiss */
  wuss_error_choice_fn_t *fn;
  void                   *opaque;
}
error_report_t;

/* the text of a report's OK button */
#define ERROR_OK_LABEL(report) \
  ((report)->ok_label != NULL ? (report)->ok_label : ERROR_DISMISS)

/* The singleton. Built on the first report and dropped, with its window, by
 * the task's wuss_EVENT_QUIT when the wuss instance goes. queue[0] is the
 * report on show, if shown. */
static struct
{
  wuss_t          *wuss;
  alloc_t          alloc;
  wuss_task_t     *task;
  wuss_dialogue_t *dialogue;
  wuss_icon_t     *icons[ERROR_ICON_LIMIT];
  char            *lines; /* the message's lines, each NUL-terminated, as
                             the message icons show them */
  error_report_t  *queue;
  int              nicons;
  int              shown;
  int              used;
  int              allocated;
}
g;

/* ----------------------------------------------------------------------- */

static void error_report_free(error_report_t *report)
{
  g.alloc.free(report->title);
  g.alloc.free(report->app_icon);
  g.alloc.free(report->message);
  g.alloc.free(report->ok_label);
}

/* ----------------------------------------------------------------------- */

static result_t error_show_head(void);
static void error_fallback(wuss_t     *wuss,
                           const char *title,
                           const char *message,
                           result_t    rc);

/* an error window sits in the menus' stack, so that it can come in front of
 * an open menu, and a click on it leaves the menu open */
static void error_over_menus(wuss_window_t *win)
{
  wuss_window_set_stack(win, wuss_STACK_TOP);
  wuss__window_set_keeps_menu(win);
}

/* take the report on show off the queue, then put up the next one, or hide.
 * The callback comes last: it may report again. Returns the first failure
 * from a callback. */
static result_t error_answer(wuss_error_choice_t choice)
{
  result_t       crc;
  error_report_t done;

  if (g.used == 0)
    return result_OK;

  crc = result_OK;

  done = g.queue[0];
  array_delete_element(g.queue, sizeof(*g.queue), g.used, 0);
  g.used--;
  error_report_free(&done);

  /* a next report that cannot be shown is told in the reserved window and
   * answered Cancel, rather than left to wedge the queue */
  while (g.used > 0)
  {
    result_t       rc;
    error_report_t failed;

    rc = error_show_head();
    if (rc == result_OK)
      break;

    failed = g.queue[0];
    array_delete_element(g.queue, sizeof(*g.queue), g.used, 0);
    g.used--;
    error_fallback(g.wuss, failed.title, failed.message, rc);
    error_report_free(&failed);
    if (failed.fn != NULL)
    {
      rc = failed.fn(wuss_ERROR_CANCEL, failed.opaque);
      if (crc == result_OK)
        crc = rc;
    }
  }
  if (g.used == 0)
  {
    (void) wuss_dialogue_hide(g.dialogue);
    g.shown = 0;
  }

  if (done.fn != NULL)
  {
    result_t rc;

    rc = done.fn(choice, done.opaque);
    if (crc == result_OK)
      crc = rc;
  }

  return crc;
}

static result_t error_action_ok(wuss_button_t button, void *opaque)
{
  NOT_USED(opaque);
  NOT_USED(button);

  return error_answer(wuss_ERROR_OK);
}

static result_t error_action_cancel(wuss_button_t button, void *opaque)
{
  NOT_USED(opaque);
  NOT_USED(button);

  return error_answer(wuss_ERROR_CANCEL);
}

/* ----------------------------------------------------------------------- */

/* the application icon's bitmap, or NULL for none */
static const bitmap_t *error_app_bitmap(const wuss_t         *wuss,
                                        const error_report_t *report)
{
  if (report->app_icon == NULL)
    return NULL;

  return wuss_iconpool_bitmap(wuss, wuss_iconpool_lookup(wuss,
                                                         report->app_icon));
}

/* the widest wrap: a fraction of the screen width */
static int error_wrap_limit(const wuss_t *wuss)
{
  size2d_t scr;

  wuss_get_screen_size(wuss, &scr);

  return MAX(scr.w / ERROR_WRAP_DIVISOR, ERROR_WRAP_STEP);
}

/* the distance from one message line to the next */
static int error_pitch(const wuss_t *wuss)
{
  int height;

  bmfont_get_info(wuss_get_font(wuss), NULL, &height, NULL, NULL);

  return height + ERROR_LEADING;
}

/* the width of the message's widest word, so that no wrap splits a word */
static int error_widest_word(const wuss_t *wuss, const char *message)
{
  bmfont_t      *font;
  int            widest;
  const char    *p;
  int            len;
  bmfont_width_t w;

  font   = wuss_get_font(wuss);
  widest = 0;
  for (p = message; *p != '\0'; p += len)
  {
    len = (int) strcspn(p, " \n");
    (void) wuss__text_measure(font, p, len, INT_MAX, NULL, &w);
    widest = MAX(widest, (int) w);
    if (p[len] != '\0')
      len++;
  }

  return widest;
}

/* wrap the message to wrap pixels: the start and length of each line, in
 * bytes. Returns the number of lines, and the widest in *width */
static int error_wrap(const wuss_t *wuss,
                      const char   *message,
                      int           wrap,
                      int           starts[ERROR_MAX_LINES],
                      int           lens[ERROR_MAX_LINES],
                      int          *width)
{
  bmfont_t      *font;
  int            len;
  int            at;
  int            n;
  bmfont_width_t w;

  font   = wuss_get_font(wuss);
  len    = (int) strlen(message);
  at     = 0;
  *width = 0;
  for (n = 0; n < ERROR_MAX_LINES && (n == 0 || at < len); n++)
  {
    starts[n] = at;
    if (n == ERROR_MAX_LINES - 1)
    {
      lens[n] = len - at;
      at      = len;
    }
    else
    {
      lens[n] = bmfont_wrap(font, message, len, &at, wrap);
    }

    (void) wuss__text_measure(font, message + starts[n], lens[n], INT_MAX,
                              NULL, &w);
    *width = MAX(*width, (int) w);
  }

  return n;
}

/* solve the layout for a report with its message wrapped to wrap pixels: the
 * window size, and a box for every item (empty for those left out). A NULL
 * boxes only measures the smallest size. Otherwise a window narrower than
 * ERROR_ASPECT_W:ERROR_ASPECT_H is widened to it */
static result_t error_solve_at(const wuss_t         *wuss,
                               const error_report_t *report,
                               int                   wrap,
                               size2d_t             *size,
                               box_t                 boxes[ERROR_ST__LIMIT])
{
  result_t        rc;
  stack_item_t    items[ERROR_ST__LIMIT];
  box_t           solved[ERROR_ST__LIMIT];
  int             map[ERROR_ST__LIMIT];
  const bitmap_t *app;
  int             cancel, n, i;
  stack_item_t    item;
  int             pitch, primary;
  int             starts[ERROR_MAX_LINES], lens[ERROR_MAX_LINES];
  int             nlines, width;
  box_t           root;

  app    = error_app_bitmap(wuss, report);
  cancel = report->buttons == wuss_ERROR_BUTTONS_OK_CANCEL;

  /* leave out what the report does not have, renumbering the parents */
  n = 0;
  for (i = 0; i < ERROR_ST__LIMIT; i++)
  {
    map[i] = -1;
    if ((app == NULL && (i == ERROR_ST_BODY_SPACER || i == ERROR_ST_APP)) ||
        (!cancel && i == ERROR_ST_CANCEL))
      continue;

    item = error_layout[i];
    if (item.parent >= 0)
      item.parent = map[item.parent];
    map[i]   = n;
    items[n] = item;
    n++;
  }

  pitch   = error_pitch(wuss);
  primary = wuss_std_height(wuss, wuss_STD_PRIMARY_BUTTON);

  nlines = error_wrap(wuss, report->message, wrap, starts, lens, &width);

  items[map[ERROR_ST_BODY]].axis_size     = MAX(ERROR_IMAGE_SIZE,
                                                pitch * nlines);
  items[map[ERROR_ST_MESSAGE]].axis_size  = width;
  items[map[ERROR_ST_MESSAGE]].cross_size = pitch * nlines;
  items[map[ERROR_ST_BUTTONS]].axis_size  = primary;
  items[map[ERROR_ST_OK]].axis_size       =
    wuss__button_width(wuss, ERROR_OK_LABEL(report),
                       wuss_STD_PRIMARY_BUTTON_BORDER);
  items[map[ERROR_ST_OK]].cross_size      = primary;
  if (cancel)
  {
    items[map[ERROR_ST_CANCEL]].axis_size  =
      wuss__button_width(wuss, "Cancel", wuss_STD_SECONDARY_BUTTON_BORDER);
    items[map[ERROR_ST_CANCEL]].cross_size =
      wuss_std_height(wuss, wuss_STD_SECONDARY_BUTTON);
  }
  if (app != NULL)
  {
    items[map[ERROR_ST_APP]].axis_size  = app->size.w;
    items[map[ERROR_ST_APP]].cross_size = app->size.h;
    items[map[ERROR_ST_BODY]].axis_size =
      MAX(items[map[ERROR_ST_BODY]].axis_size, app->size.h);
  }

  rc = stack_smallest(items, n, size);
  if (rc != result_OK || boxes == NULL)
    return rc;

  /* ponytail: only widens; a window too wide (a long message filling all its
   * lines) stays so */
  size->w = MAX(size->w, DIVIDE_ROUNDING_UP(size->h * ERROR_ASPECT_W,
                                            ERROR_ASPECT_H));

  root = (box_t) BOX_POS_SIZE(0, 0, size->w, size->h);
  rc   = stack_solve(items, n, &root, solved);
  if (rc != result_OK)
    return rc;

  for (i = 0; i < ERROR_ST__LIMIT; i++)
    boxes[i] = map[i] >= 0 ? solved[map[i]] : (box_t) BOX_POS_SIZE(0, 0, 0, 0);

  return result_OK;
}

/* solve the layout for a report, wrapping its message to whichever width
 * brings the window nearest to ERROR_ASPECT_W:ERROR_ASPECT_H, and return that
 * width in *wrap. See error_solve_at */
static result_t error_solve(const wuss_t         *wuss,
                            const error_report_t *report,
                            int                  *wrap,
                            size2d_t             *size,
                            box_t                 boxes[ERROR_ST__LIMIT])
{
  result_t rc;
  int      limit;
  long     best;
  int      w;
  size2d_t s;
  long     off;

  limit = error_wrap_limit(wuss);
  *wrap = limit;
  best  = LONG_MAX;
  /* +1: a word exactly as wide as the wrap does not fit it */
  for (w = MIN(error_widest_word(wuss, report->message) + 1, limit);
       w <= limit;
       w += ERROR_WRAP_STEP)
  {
    rc = error_solve_at(wuss, report, w, &s, NULL);
    if (rc != result_OK)
      return rc;

    off = labs((long) s.w * ERROR_ASPECT_H - (long) s.h * ERROR_ASPECT_W);
    if (off <= best) /* on a tie, the wider wrap: fewer lines */
    {
      best  = off;
      *wrap = w;
    }
  }

  return error_solve_at(wuss, report, *wrap, size, boxes);
}

/* make the icons for boxes, with the message wrapped to wrap pixels,
 * replacing any already on the window */
static result_t error_build_icons(const error_report_t *report,
                                  int                   wrap,
                                  const box_t           boxes[ERROR_ST__LIMIT])
{
  result_t               rc;
  wuss_icon_spec_t       specs[ERROR_ICON_LIMIT];
  wuss_icon_t           *icons[ERROR_ICON_LIMIT];
  wuss_dialogue_action_t actions[2];
  wuss_window_t         *win;
  int                    cancel, n, ok, cancel_icon, i;
  int                    starts[ERROR_MAX_LINES], lens[ERROR_MAX_LINES];
  int                    nlines, width;
  char                  *lines;
  char                  *line;
  box_t                  box;
  int                    field;

  cancel = report->buttons == wuss_ERROR_BUTTONS_OK_CANCEL;
  win    = wuss_dialogue_window(g.dialogue);

  /* the icons borrow their text, so each line is copied out to end in a
   * NUL */
  nlines = error_wrap(g.wuss, report->message, wrap, starts, lens, &width);
  lines  = g.alloc.malloc(strlen(report->message) + (size_t) nlines);
  if (lines == NULL)
    return result_OOM;

  n = 0;
  memset(&specs[n], 0, sizeof(specs[n]));
  specs[n].bbox          = boxes[ERROR_ST_IMAGE];
  specs[n].type          = wuss_ICON_TYPE_BITMAP;
  specs[n].u.bitmap.name = error_kinds[report->kind].image;
  n++;

  field = (boxes[ERROR_ST_MESSAGE].y1 - boxes[ERROR_ST_MESSAGE].y0) / nlines;
  line  = lines;
  for (i = 0; i < nlines; i++)
  {
    memcpy(line, report->message + starts[i], (size_t) lens[i]);
    line[lens[i]] = '\0';

    box     = boxes[ERROR_ST_MESSAGE];
    box.y0 += field * i;
    box.y1  = box.y0 + field;
    wuss_icon_spec_label(&specs[n++], box, line, 0);

    line += lens[i] + 1;
  }

  ok = n;
  wuss_icon_spec_action(&specs[n++], boxes[ERROR_ST_OK],
                        ERROR_OK_LABEL(report), 1);

  cancel_icon = ok;
  if (cancel)
  {
    cancel_icon = n;
    wuss_icon_spec_action(&specs[n++], boxes[ERROR_ST_CANCEL], "Cancel", 0);
  }

  if (error_app_bitmap(g.wuss, report) != NULL)
  {
    memset(&specs[n], 0, sizeof(specs[n]));
    specs[n].bbox          = boxes[ERROR_ST_APP];
    specs[n].type          = wuss_ICON_TYPE_BITMAP;
    specs[n].u.bitmap.name = report->app_icon;
    n++;
  }

  rc = wuss_icon_create_array(win, specs, n, icons);
  if (rc != result_OK)
  {
    g.alloc.free(lines);
    return rc;
  }

  for (i = 0; i < g.nicons; i++)
    wuss_icon_destroy(win, g.icons[i]);
  memcpy(g.icons, icons, sizeof(*icons) * (size_t) n);
  g.nicons = n;
  g.alloc.free(g.lines);
  g.lines = lines;

  actions[0].icon = icons[ok];
  actions[0].fn   = error_action_ok;
  if (cancel)
  {
    actions[1].icon = icons[cancel_icon];
    actions[1].fn   = error_action_cancel;
  }

  /* with nothing to cancel, ESCAPE dismisses with OK */
  wuss_dialogue_set_cancel(g.dialogue, icons[cancel_icon]);

  return wuss_dialogue_set_actions(g.dialogue, actions, cancel ? 2 : 1);
}

/* put queue[0] on the window, which is then shown if it was not. A window
 * already up is resized about its top-left, not moved */
static result_t error_show_head(void)
{
  result_t              rc;
  const error_report_t *report;
  wuss_window_t        *win;
  int                   wrap;
  size2d_t              size, scr;
  box_t                 boxes[ERROR_ST__LIMIT];

  report = &g.queue[0];
  win    = wuss_dialogue_window(g.dialogue);

  rc = error_solve(g.wuss, report, &wrap, &size, boxes);
  if (rc != result_OK)
    return rc;

  wuss_window_set_title(win, report->title);

  rc = wuss_window_resize(win, size);
  if (rc != result_OK)
    return rc;

  rc = wuss_window_set_doc(win, size);
  if (rc != result_OK)
    return rc;

  rc = error_build_icons(report, wrap, boxes);
  if (rc != result_OK)
    return rc;

  if (!g.shown)
  {
    wuss_get_screen_size(g.wuss, &scr);
    wuss_window_move(win, POINT((scr.w - size.w) / 2, (scr.h - size.h) / 2));

    rc = wuss_window_set_hidden(win, 0);
    if (rc != result_OK)
      return rc;

    g.shown = 1;
  }

  /* over any menu opened since it was built, in the same stack */
  wuss_window_restack(win, wuss_ZORDER_FRONT);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

static result_t error_task_handle(wuss_window_t      *window,
                                  const wuss_event_t *event,
                                  void               *task_data)
{
  result_t rc;
  int      i;

  NOT_USED(window);
  NOT_USED(task_data);

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    rc = result_OK;
    (void) wuss_dialogue_handle_icon(g.dialogue, event, &rc);
    return rc;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(g.dialogue, event, &rc);
    return rc;

  case wuss_EVENT_PRE_CLOSE:
    return wuss_dialogue_handle_pre_close(g.dialogue);

  case wuss_EVENT_RELAYOUT:
    return (g.shown && g.used > 0) ? error_show_head() : result_OK;

  case wuss_EVENT_QUIT:
    /* the wuss instance is going: reports still waiting are not answered */
    for (i = 0; i < g.used; i++)
      error_report_free(&g.queue[i]);
    g.alloc.free(g.queue);
    wuss_dialogue_destroy(g.dialogue);
    g.alloc.free(g.lines);
    memset(&g, 0, sizeof(g));
    return result_OK;

  default:
    return result_OK;
  }
}

/* build the window and its task, empty and hidden */
static result_t error_create(wuss_t *wuss)
{
  result_t         rc;
  wuss_task_desc_t desc;
  size2d_t         size;

  g.wuss  = wuss;
  g.alloc = wuss->alloc;

  desc.handle    = error_task_handle;
  desc.task_data = NULL;
  desc.name      = "Error";
  rc = wuss_task_create(wuss, &desc, &g.task);
  if (rc != result_OK)
    return rc;

  size = SIZE2D(1, 1);
  rc = wuss_dialogue_create(g.task, size, "Error", NULL, NULL, &g.dialogue);
  if (rc != result_OK)
  {
    wuss_task_destroy(g.task);
    return rc;
  }

  error_over_menus(wuss_dialogue_window(g.dialogue));

  return result_OK;
}

/* queue a report: wuss_error_report with ok_label, the OK button's text, or
 * NULL for Dismiss. A NULL title takes the kind's */
static result_t error_queue(wuss_t                 *wuss,
                            const char             *app_icon,
                            const char             *title,
                            const char             *message,
                            wuss_error_kind_t       kind,
                            wuss_error_buttons_t    buttons,
                            const char             *ok_label,
                            wuss_error_choice_fn_t *fn,
                            void                   *opaque)
{
  result_t       rc;
  error_report_t report;
  int            created;

  if (wuss == NULL || message == NULL)
    return result_NULL_ARG;
  if ((unsigned) kind >= wuss_ERROR_KIND__LIMIT)
    return result_BAD_ARG;

  if (title == NULL)
    title = error_kinds[kind].title;

  created = 0;
  if (g.wuss == NULL)
  {
    rc = error_create(wuss);
    if (rc != result_OK)
    {
      memset(&g, 0, sizeof(g));
      error_fallback(wuss, title, message, rc);
      return rc;
    }
    created = 1;
  }
  else if (g.wuss != wuss)
  {
    return result_BAD_ARG;
  }

  report.title    = alloc_strdup(&g.alloc, title);
  report.message  = alloc_strdup(&g.alloc, message);
  report.app_icon = alloc_strdup(&g.alloc, app_icon);
  report.kind     = kind;
  report.buttons  = buttons;
  report.ok_label = alloc_strdup(&g.alloc, ok_label);
  report.fn       = fn;
  report.opaque   = opaque;
  rc = result_OOM;
  if (report.title == NULL || report.message == NULL ||
      (app_icon != NULL && report.app_icon == NULL) ||
      (ok_label != NULL && report.ok_label == NULL))
    goto failure;

  if (array_grow_alloc(&g.alloc, (void **) &g.queue, sizeof(*g.queue),
                       g.used, &g.allocated, 1, 4))
    goto failure;

  g.queue[g.used++] = report;

  /* something already on show leaves this one waiting */
  if (g.used == 1)
  {
    rc = error_show_head();
    if (rc != result_OK)
    {
      g.used--;
      goto failure;
    }
  }

  /* a queued report is no less urgent: bring the window up for it too */
  wuss_window_restack(wuss_dialogue_window(g.dialogue), wuss_ZORDER_FRONT);

  return result_OK;

failure:
  error_report_free(&report);
  if (created && g.used == 0)
  {
    wuss_task_destroy(g.task); /* its QUIT drops the rest of g */
  }

  /* callers drop the result: a report that could not be made is still told */
  error_fallback(wuss, title, message, rc);

  return rc;
}

result_t wuss_error_report(wuss_t                 *wuss,
                           const char             *app_icon,
                           const char             *title,
                           const char             *message,
                           wuss_error_kind_t       kind,
                           wuss_error_buttons_t    buttons,
                           wuss_error_choice_fn_t *fn,
                           void                   *opaque)
{
  return error_queue(wuss, app_icon, title, message, kind, buttons, NULL, fn,
                     opaque);
}

result_t wuss_error_confirm(wuss_t                 *wuss,
                            const char             *app_icon,
                            const char             *title,
                            const char             *message,
                            const char             *verb,
                            wuss_error_choice_fn_t *fn,
                            void                   *opaque)
{
  if (verb == NULL)
    return result_NULL_ARG;

  return error_queue(wuss, app_icon, title, message,
                     wuss_ERROR_KIND_QUESTION, wuss_ERROR_BUTTONS_OK_CANCEL,
                     verb, fn, opaque);
}

int wuss_error_pending(const wuss_t *wuss)
{
  if (wuss == NULL || g.wuss != wuss)
    return 0;

  return g.used;
}

/* ----------------------------------------------------------------------- */

/* The reserved window. Built whole, hidden, by wuss_error_reserve, so that
 * showing it allocates nothing. Apart from the report singleton: a report
 * needs memory to queue. It tells wuss_oom, and any report that could not be
 * made. It holds one message, the latest: the title goes in the window's own
 * buffer, the message in its label's text block, made ERROR_RESERVE_LEN long
 * and rewritten in place.
 *
 * ponytail: one line, laid out once for the out-of-memory message, so a
 * longer message is cut, and a later font or theme change leaves it sized
 * for the old one; re-solve on wuss_EVENT_RELAYOUT if that matters */
#define ERROR_RESERVE_LEN 127

static struct
{
  wuss_t          *wuss;
  wuss_task_t     *task;
  wuss_dialogue_t *dialogue;
  wuss_icon_t     *message;
  size2d_t         size;
  int              shown;
}
reserve;

static const error_report_t oom_report =
{
  (char *) "Out of memory",
  NULL,
  (char *) "Memory has run out. Close something and try again.",
  wuss_ERROR_KIND_ERROR,
  wuss_ERROR_BUTTONS_OK,
  NULL,
  NULL,
  NULL
};

static result_t reserve_action_ok(wuss_button_t button, void *opaque)
{
  NOT_USED(opaque);
  NOT_USED(button);

  reserve.shown = 0;

  return wuss_dialogue_hide(reserve.dialogue);
}

/* put title and as much of message as fits on the window, then centre it
 * when it comes up; one already up stays where it is */
static void reserve_show(const char *title, const char *message)
{
  wuss_window_t *win;
  char          *text;
  int            len;
  int            fit;
  bmfont_width_t width;
  size2d_t       scr;

  win  = wuss_dialogue_window(reserve.dialogue);
  text = (char *) reserve.message->spec.text;
  len  = MIN((int) strlen(message), ERROR_RESERVE_LEN);
  fit  = len;
  (void) wuss__text_measure(wuss_get_font(reserve.wuss), message, len,
                            reserve.message->spec.bbox.x1 -
                            reserve.message->spec.bbox.x0, &fit, &width);
  memmove(text, message, (size_t) fit);
  text[fit] = '\0';
  wuss__icon_invalidate(win, reserve.message);
  wuss_window_set_title(win, title);

  if (!reserve.shown)
  {
    wuss_get_screen_size(reserve.wuss, &scr);
    wuss_window_move(win, POINT((scr.w - reserve.size.w) / 2,
                                (scr.h - reserve.size.h) / 2));
    if (wuss_window_set_hidden(win, 0) == result_OK)
      reserve.shown = 1;
  }
  wuss_window_restack(win, wuss_ZORDER_FRONT);
}

static void reserve_oom(void *opaque)
{
  NOT_USED(opaque);

  reserve_show(oom_report.title, oom_report.message);
}

/* a report that could not be made, for rc: told in the reserved window if
 * there is one, else through wuss_oom if memory ran out */
static void error_fallback(wuss_t     *wuss,
                           const char *title,
                           const char *message,
                           result_t    rc)
{
  if (reserve.wuss != NULL && reserve.wuss == wuss)
    reserve_show(title != NULL ? title : "Error", message);
  else if (rc == result_OOM)
    wuss_oom(wuss);
}

static result_t reserve_task_handle(wuss_window_t      *window,
                                    const wuss_event_t *event,
                                    void               *task_data)
{
  result_t rc;

  NOT_USED(window);
  NOT_USED(task_data);

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    rc = result_OK;
    (void) wuss_dialogue_handle_icon(reserve.dialogue, event, &rc);
    return rc;

  case wuss_EVENT_KEY:
    rc = result_WUSS_KEY_UNCLAIMED;
    (void) wuss_dialogue_handle_key(reserve.dialogue, event, &rc);
    return rc;

  case wuss_EVENT_PRE_CLOSE:
    return wuss_dialogue_handle_pre_close(reserve.dialogue);

  case wuss_EVENT_QUIT:
    wuss_set_oom_handler(reserve.wuss, NULL, NULL);
    wuss_dialogue_destroy(reserve.dialogue);
    memset(&reserve, 0, sizeof(reserve));
    return result_OK;

  default:
    return result_OK;
  }
}

result_t wuss_error_reserve(wuss_t *wuss)
{
  result_t               rc;
  wuss_task_desc_t       desc;
  size2d_t               size;
  box_t                  boxes[ERROR_ST__LIMIT];
  char                   blank[ERROR_RESERVE_LEN + 1];
  wuss_icon_spec_t       specs[3];
  wuss_icon_t           *icons[3];
  wuss_dialogue_action_t action;

  if (wuss == NULL)
    return result_NULL_ARG;
  if (reserve.wuss != NULL)
    return reserve.wuss == wuss ? result_OK : result_BAD_ARG;

  /* the widest wrap, for one line */
  rc = error_solve_at(wuss, &oom_report, error_wrap_limit(wuss), &size,
                      boxes);
  if (rc != result_OK)
    return rc;

  reserve.wuss = wuss;
  reserve.size = size;

  desc.handle    = reserve_task_handle;
  desc.task_data = NULL;
  desc.name      = "Error reserve";
  rc = wuss_task_create(wuss, &desc, &reserve.task);
  if (rc != result_OK)
    goto failure;

  rc = wuss_dialogue_create(reserve.task, size, "Error", NULL, NULL,
                            &reserve.dialogue);
  if (rc != result_OK)
    goto failure;
  error_over_menus(wuss_dialogue_window(reserve.dialogue));

  /* one line: a message too long for that is cut, not wrapped. The label
   * starts blank, so that its text block holds the longest message */
  memset(blank, ' ', ERROR_RESERVE_LEN);
  blank[ERROR_RESERVE_LEN] = '\0';
  memset(&specs[0], 0, sizeof(specs[0]));
  specs[0].bbox          = boxes[ERROR_ST_IMAGE];
  specs[0].type          = wuss_ICON_TYPE_BITMAP;
  specs[0].u.bitmap.name = ERROR_IMAGE_NAME;
  wuss_icon_spec_label(&specs[1], boxes[ERROR_ST_MESSAGE], blank, 0);
  wuss_icon_spec_action(&specs[2], boxes[ERROR_ST_OK], ERROR_DISMISS, 1);
  rc = wuss_icon_create_array(wuss_dialogue_window(reserve.dialogue), specs, 3,
                              icons);
  if (rc != result_OK)
    goto failure;
  reserve.message = icons[1];

  action.icon = icons[2];
  action.fn   = reserve_action_ok;
  wuss_dialogue_set_cancel(reserve.dialogue, icons[2]);
  rc = wuss_dialogue_set_actions(reserve.dialogue, &action, 1);
  if (rc != result_OK)
    goto failure;

  wuss_set_oom_handler(wuss, reserve_oom, NULL);

  return result_OK;

failure:
  if (reserve.task != NULL)
    wuss_task_destroy(reserve.task); /* its QUIT drops the rest of reserve */
  memset(&reserve, 0, sizeof(reserve));

  return rc;
}
