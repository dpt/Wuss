/* wuss/tasks/taskmanager/taskmanager.c -- permanent icon bar "Tasks" icon owning the Wuss menu */

#ifdef WUSS_ICONBAR

#include <limits.h>
#include <string.h>

#include "base/debug.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/bmfont.h"
#include "text/numfmt.h"
#include "utils/alloc.h"
#include "wuss/iconbar.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "../common/common.h"

#include "taskmanager.h"
#include "../tasks.h"

#define TASKMANAGER_MARGIN  4
#define TASKMANAGER_GAP     8
#define TASKMANAGER_COLUMNS 3 /* of figures, after the labels */
#define TASKMANAGER_ROWS    10 /* the headings, then the statistics */
#define TASKMANAGER_INDENT  8 /* px, of a child task's name per level */
#define TASKMANAGER_BOLD    1 /* font slot of the bold weight */
#define TASKMANAGER_BAR_K   4 /* KB of a task's memory per pixel of its bar */

/* The figures counted here, in row order. */
enum
{
  TASKMANAGER_APPS,
  TASKMANAGER_TASKS,
  TASKMANAGER_WINDOWS,
  TASKMANAGER_VISIBLE,
  TASKMANAGER_NCOUNTS
};

typedef struct taskmanager_stats
{
  int           counts[TASKMANAGER_NCOUNTS];
  alloc_stats_t alloc;
}
taskmanager_stats_t;

/* only one instance: the icon lasts as long as wuss does */
static struct
{
  wuss_t             *wuss;
  wuss_task_t        *task;
  wuss_window_t      *apps;   /* the task names window, or NULL when closed */
  wuss_window_t      *stats;  /* the statistics window, or NULL when closed */
  size2d_t            apps_size; /* the apps window's document */
  int                 label_width;
  int                 value_width;
  int                 figure_width; /* of a task's memory in the apps window */
  int                 row_height;
  taskmanager_stats_t shown;  /* the statistics last drawn */
  int                 low[TASKMANAGER_NCOUNTS];
  int                 high[TASKMANAGER_NCOUNTS];
}
tm;

/* ponytail: the lowest and highest counts are sampled once a frame, so miss a
 * window opened and closed within one */
static void taskmanager_get_stats(taskmanager_stats_t *stats)
{
  int i;

  memset(stats, 0, sizeof(*stats)); /* it gets memcmp'd, padding included */

  /* each app has one icon */
  stats->counts[TASKMANAGER_APPS]  = wuss_iconbar_icon_count(tm.wuss);
  stats->counts[TASKMANAGER_TASKS] = wuss_task_count(tm.wuss);
  wuss_window_count(tm.wuss, &stats->counts[TASKMANAGER_WINDOWS],
                    &stats->counts[TASKMANAGER_VISIBLE]);
  alloc_counting_get_stats(&stats->alloc);

  for (i = 0; i < TASKMANAGER_NCOUNTS; i++)
  {
    tm.low[i]  = MIN(tm.low[i], stats->counts[i]);
    tm.high[i] = MAX(tm.high[i], stats->counts[i]);
  }
}

/* The bold font slot, or the regular one when no bold weight was supplied. */
static int taskmanager_bold(void)
{
  return (wuss_get_font_n(tm.wuss, TASKMANAGER_BOLD) != NULL) ?
         TASKMANAGER_BOLD : 0;
}

static int taskmanager_text_width(int slot, const char *text)
{
  int width;

  width = 0;
  wuss_text_measure(tm.wuss, slot, text, (int) strlen(text), INT_MAX, NULL,
                    &width);

  return width;
}

/* The length in pixels of the bar of a task's memory. */
static int taskmanager_bar_width(const wuss_task_t *task)
{
  return (int) DIVIDE_ROUNDING_UP(wuss_task_get_memory(task),
                                  TASKMANAGER_BAR_K * 1024);
}

/* The x of the bars in the apps window: after the names, then the figures. */
static int taskmanager_bar_x(void)
{
  return TASKMANAGER_MARGIN + tm.label_width +
         2 * TASKMANAGER_GAP + tm.figure_width;
}

/* The apps window's document: one row for each task's name, figure and bar,
 * then the total. */
static size2d_t taskmanager_apps_size(void)
{
  const wuss_task_t *task;
  int                ntasks;
  int                bar_width;

  ntasks    = 0;
  bar_width = 0;
  for (task = wuss_task_next(tm.wuss, NULL);
       task != NULL;
       task = wuss_task_next(tm.wuss, task))
  {
    ntasks++;
    bar_width = MAX(bar_width, taskmanager_bar_width(task));
  }

  return SIZE2D(taskmanager_bar_x() + bar_width + TASKMANAGER_MARGIN,
                2 * TASKMANAGER_MARGIN + (ntasks + 1) * tm.row_height);
}

/* The stats window's document: the headings, then the statistics. */
static size2d_t taskmanager_stats_size(void)
{
  return SIZE2D(2 * TASKMANAGER_MARGIN + tm.label_width +
                TASKMANAGER_COLUMNS * (TASKMANAGER_GAP + tm.value_width),
                2 * TASKMANAGER_MARGIN + TASKMANAGER_ROWS * tm.row_height);
}

/* Bring *window to the front, or open it at size with title and flags. */
static result_t taskmanager_open(wuss_window_t     **window,
                                 int                 apps,
                                 const char         *title,
                                 wuss_window_flags_t flags)
{
  result_t  rc;
  bmfont_t *font;
  size2d_t  size;

  if (*window != NULL)
  {
    wuss_window_restack(*window, wuss_ZORDER_FRONT);
    return result_OK;
  }

  font = wuss_get_font(tm.wuss);
  if (font == NULL)
    return result_OK;

  bmfont_get_info(font, NULL, &tm.row_height, NULL, NULL);

  tm.label_width = taskmanager_text_width(0, "Current allocations");
  tm.value_width = MAX(taskmanager_text_width(0, "9,999,999,999"),
                       taskmanager_text_width(taskmanager_bold(), "Highest"));
  tm.figure_width = taskmanager_text_width(taskmanager_bold(), "99,999K");

  size = apps ? taskmanager_apps_size() : taskmanager_stats_size();
  if (apps)
    tm.apps_size = size;

  rc = wuss_window_create_at(tm.task, &task_place, size, title,
                             wuss_WINDOW_CLOSE | wuss_WINDOW_BACK | flags,
                             wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                             size, SIZE2D(0, 0), window);
  if (rc != result_OK)
    return rc;

  taskmanager_get_stats(&tm.shown);

  return result_OK;
}

result_t taskmanager_open_apps(void)
{
  return taskmanager_open(&tm.apps, 1, "Apps",
                          wuss_WINDOW_VSCROLL | wuss_WINDOW_RESIZE);
}

result_t taskmanager_open_stats(void)
{
  return taskmanager_open(&tm.stats, 0, "Stats", 0);
}

/* Draw 'text' in a row, in font 'slot': left aligned in the labels at column
 * 0, 'indent' pixels in, otherwise right aligned in that column of figures. */
static result_t taskmanager_cell(const wuss_event_t *event,
                                 int                 slot,
                                 int                 row,
                                 int                 column,
                                 int                 indent,
                                 const char         *text)
{
  const box_t *bounds;
  bmfont_t    *font;
  int          height, ascent;
  int          x;
  point_t      pos;

  bounds = event->data.redraw.bounds;
  font   = wuss_get_font(tm.wuss);

  bmfont_get_info(font, NULL, &height, &ascent, NULL);

  x = bounds->x0 + TASKMANAGER_MARGIN + indent;
  if (column > 0)
    x += tm.label_width + column * (TASKMANAGER_GAP + tm.value_width) -
         taskmanager_text_width(slot, text);

  pos = POINT(x, bounds->y0 - event->data.redraw.scroll.y +
                 TASKMANAGER_MARGIN + row * height + ascent);

  return wuss_text_draw(tm.wuss, slot, event->data.redraw.scr, text,
                        (int) strlen(text), colour_rgb(0x00, 0x00, 0x00),
                        colour_rgba(0, 0, 0, 0), &pos, NULL);
}

/* Draw 'bytes' in K in a row of the apps window, in font 'slot': right aligned
 * after the names, so a wider figure runs to the left. */
static result_t taskmanager_figure(const wuss_event_t *event,
                                   int                 slot,
                                   int                 row,
                                   size_t              bytes)
{
  char text[numfmt_GROUPED_MAX + 1]; /* and the 'K' */

  numfmt_grouped(DIVIDE_ROUNDING_UP(bytes, 1024), text);
  strcat(text, "K");

  return taskmanager_cell(event, slot, row, 0,
                          tm.label_width + TASKMANAGER_GAP + tm.figure_width -
                          taskmanager_text_width(slot, text), text);
}

/* Draw from row '*row' the names of the children of 'parent', or of the tasks
 * with no parent if NULL, each followed by its own children. */
static result_t taskmanager_names(const wuss_event_t *event,
                                  const wuss_task_t  *parent,
                                  int                 indent,
                                  int                *row)
{
  result_t           rc;
  const wuss_task_t *task;
  const wuss_task_t *root;
  const char        *name;
  const box_t       *bounds;

  /* ponytail: rescans the tasks per level, fine for the few tasks there are */
  for (task = wuss_task_next(tm.wuss, NULL);
       task != NULL;
       task = wuss_task_next(tm.wuss, task))
  {
    root = wuss_task_get_root(task);
    if ((root == task ? NULL : root) != parent)
      continue;

    name = wuss_task_get_name(task);
    rc   = taskmanager_cell(event, 0, *row, 0, indent,
                            name ? name : "(unnamed)");
    if (rc != result_OK)
      return rc;

    /* a child's memory is in its app's figure */
    if (root == task)
    {
      rc = taskmanager_figure(event, 0, *row, wuss_task_get_memory(task));
      if (rc != result_OK)
        return rc;
    }

    bounds = event->data.redraw.bounds;
    screen_fill_rect(event->data.redraw.scr,
                     bounds->x0 + taskmanager_bar_x(),
                     bounds->y0 - event->data.redraw.scroll.y +
                     TASKMANAGER_MARGIN + *row * tm.row_height + 1,
                     SIZE2D(taskmanager_bar_width(task), tm.row_height - 2),
                     colour_rgb(0x00, 0x00, 0xC0));
    (*row)++;

    rc = taskmanager_names(event, task, indent + TASKMANAGER_INDENT, row);
    if (rc != result_OK)
      return rc;
  }

  return result_OK;
}

static result_t taskmanager_redraw_stats(const wuss_event_t *event)
{
  static const char *const headings[TASKMANAGER_COLUMNS] =
  {
    "Current", "Lowest", "Highest"
  };
  static const char *const labels[TASKMANAGER_ROWS - 1] =
  {
    "Running apps", "Tasks", "Windows", "Visible windows",
    "Bytes", "Blocks", "Current allocations", "Total allocations", "Total frees"
  };
  static const int ncolumns[TASKMANAGER_ROWS - 1] =
  {
    3, 3, 3, 3, 3, 3, 1, 1, 1
  };

  result_t rc;
  size_t   values[TASKMANAGER_ROWS - 1][TASKMANAGER_COLUMNS];
  int      row;
  int      column;
  char     text[numfmt_GROUPED_MAX];

  for (row = 0; row < TASKMANAGER_NCOUNTS; row++)
  {
    values[row][0] = (size_t) tm.shown.counts[row];
    values[row][1] = (size_t) tm.low[row];
    values[row][2] = (size_t) tm.high[row];
  }
  values[4][0] = tm.shown.alloc.bytes;
  values[4][1] = tm.shown.alloc.bytes_low;
  values[4][2] = tm.shown.alloc.bytes_high;
  values[5][0] = tm.shown.alloc.blocks;
  values[5][1] = tm.shown.alloc.blocks_low;
  values[5][2] = tm.shown.alloc.blocks_high;
  values[6][0] = tm.shown.alloc.allocs - tm.shown.alloc.frees;
  values[7][0] = tm.shown.alloc.allocs;
  values[8][0] = tm.shown.alloc.frees;

  for (column = 0; column < TASKMANAGER_COLUMNS; column++)
  {
    rc = taskmanager_cell(event, taskmanager_bold(), 0, column + 1, 0,
                          headings[column]);
    if (rc != result_OK)
      return rc;
  }

  for (row = 0; row < TASKMANAGER_ROWS - 1; row++)
  {
    rc = taskmanager_cell(event, 0, row + 1, 0, 0, labels[row]);
    if (rc != result_OK)
      return rc;

    for (column = 0; column < ncolumns[row]; column++)
    {
      numfmt_grouped(values[row][column], text);
      rc = taskmanager_cell(event, 0, row + 1, column + 1, 0, text);
      if (rc != result_OK)
        return rc;
    }
  }

  return result_OK;
}

static result_t taskmanager_redraw(const wuss_window_t *window,
                                   const wuss_event_t  *event)
{
  result_t           rc;
  int                row;
  size_t             total;
  const wuss_task_t *task;

  if (wuss_get_font(tm.wuss) == NULL)
    return result_OK;

  taskmanager_get_stats(&tm.shown);

  if (window == tm.stats)
    return taskmanager_redraw_stats(event);

  row = 0;

  rc = taskmanager_names(event, NULL, 0, &row);
  if (rc != result_OK)
    return rc;

  /* a child counts nothing itself, so this is the sum of the apps' figures */
  total = 0;
  for (task = wuss_task_next(tm.wuss, NULL);
       task != NULL;
       task = wuss_task_next(tm.wuss, task))
    total += wuss_task_get_memory(task);

  rc = taskmanager_cell(event, taskmanager_bold(), row, 0, 0, "Total");
  if (rc != result_OK)
    return rc;

  return taskmanager_figure(event, taskmanager_bold(), row, total);
}

static result_t taskmanager_handle(wuss_window_t      *window,
                                   const wuss_event_t *event,
                                   void               *task_data)
{
  result_t            rc;
  taskmanager_stats_t stats;
  size2d_t            size;

  NOT_USED(task_data);

  switch (event->kind)
  {
  case wuss_EVENT_ICON:
    if (window != NULL)
      return result_OK;
    if (event->data.iconbar_icon.button & wuss_BUTTON_MENU) /* opens on press */
      return event->data.iconbar_icon.action == wuss_MOUSE_DOWN ?
             tasks_open_menu() : result_OK;
    if (event->data.iconbar_icon.action != wuss_MOUSE_UP)
      return result_OK;
    if (event->data.iconbar_icon.button & wuss_BUTTON_SELECT)
      return taskmanager_open_apps();
    return result_OK; /* ADJUST: nothing yet */

  case wuss_EVENT_REDRAW:
    return taskmanager_redraw(window, event);

  case wuss_EVENT_IDLE:
    taskmanager_get_stats(&stats); /* even when closed: it tracks the counts */
    if (tm.apps != NULL)
    {
      /* it grows and shrinks with the tasks and their longest bar */
      size = taskmanager_apps_size();
      if (size.w != tm.apps_size.w || size.h != tm.apps_size.h)
      {
        rc = wuss_window_set_doc(tm.apps, size);
        if (rc != result_OK)
          return rc;
        tm.apps_size = size;
      }
    }
    /* creating a task allocates, so this catches a change of names even when
     * the number of tasks is unchanged. Any change of a task's memory changes
     * the total too. */
    if (memcmp(&stats, &tm.shown, sizeof(stats)) != 0)
    {
      if (tm.apps != NULL)
        wuss_window_invalidate_visible(tm.apps);
      if (tm.stats != NULL)
        wuss_window_invalidate_visible(tm.stats);
    }
    return result_OK;

  case wuss_EVENT_CLOSE:
    if (window == tm.apps)
      tm.apps = NULL;
    else if (window == tm.stats)
      tm.stats = NULL;
    return result_OK;

  default:
    return result_OK;
  }
}

result_t taskmanager_create(wuss_t *wuss)
{
  result_t                 rc;
  wuss_task_t             *wtask;
  wuss_task_desc_t         desc;
  wuss_iconbar_icon_spec_t spec;
  wuss_iconbar_icon_t     *icon;

  desc.handle    = taskmanager_handle;
  desc.task_data = NULL;
  desc.name      = "TaskManager";
  rc = wuss_task_create(wuss, &desc, &wtask);
  if (rc != result_OK)
    return rc;

  tm.wuss = wuss;
  tm.task = wtask;

  alloc_counting_reset_lows();

  memset(&spec, 0, sizeof(spec));
  spec.text     = NULL;
  spec.side     = wuss_ICONBAR_RIGHT;
  spec.priority = 0x60000000; /* outermost */
  spec.image = wuss_task_iconpool_find(wtask, "app_taskmanager");
  if (spec.image == NULL)
    logf_warning("%s", "taskmanager: icon 'app_taskmanager' unavailable");
  rc = wuss_iconbar_icon_create(wtask, &spec, &icon);
  if (rc != result_OK)
  {
    wuss_task_destroy(wtask);
    return rc;
  }

  /* start the lowest and highest counts from the current ones */
  taskmanager_get_stats(&tm.shown);
  memcpy(tm.low, tm.shown.counts, sizeof(tm.low));
  memcpy(tm.high, tm.shown.counts, sizeof(tm.high));

  return result_OK;
}

#endif /* WUSS_ICONBAR */
