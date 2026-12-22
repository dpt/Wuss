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

#define TASKMANAGER_MARGIN     4
#define TASKMANAGER_GAP        8
#define TASKMANAGER_COLUMNS    3 /* of figures, after the labels */
#define TASKMANAGER_ROWS       10 /* the headings, then the statistics */
#define TASKMANAGER_INDENT     8 /* px, of a child task's name per level */
#define TASKMANAGER_SAFE_INSET 8 /* px, of the safe area's left and right */
#define TASKMANAGER_MAX_WIDTH  1024 /* px, of the apps window's content */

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
  int                 apps_width; /* of the apps window: the safe area's */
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
  return (wuss_get_font_n(tm.wuss, wuss_FONT_SLOT_BOLD) != NULL) ?
         wuss_FONT_SLOT_BOLD : wuss_FONT_SLOT_REGULAR;
}

static int taskmanager_text_width(int slot, const char *text)
{
  int width;

  width = 0;
  wuss_text_measure(tm.wuss, slot, text, (int) strlen(text), INT_MAX, NULL,
                    &width);

  return width;
}

/* The x of the bars in the apps window: after the names, then the figures. */
static int taskmanager_bar_x(void)
{
  return TASKMANAGER_MARGIN + tm.label_width +
         2 * TASKMANAGER_GAP + tm.figure_width;
}

/* The widest content of 'window' which fits the safe area, up to
 * TASKMANAGER_MAX_WIDTH.
 * ponytail: the inset copies wuss's private WUSS_SAFE_INSET; a public safe
 * area query if it changes */
static int taskmanager_safe_width(const wuss_window_t *window)
{
  size2d_t max;

  wuss_window_get_max_content(window, &max);

  return CLAMP(max.w - 2 * TASKMANAGER_SAFE_INSET, 1, TASKMANAGER_MAX_WIDTH);
}

/* Whether root task 'task' is part of wuss, not an app: one of tasks.c's
 * System category, one of main.c's own, or a dialogue that all apps share. A dialogue that one app owns must be a child of that app
 * (wuss_set_task_parent), or it is listed here as an app.
 * ponytail: matches names, so keep the lists in step; a flag on the task desc
 * if they drift */
static int taskmanager_is_system(const wuss_task_t *task)
{
  static const char *const names[] =
  {
    "Menu", "Pinboard", "Filing", "AppsFiler", "TaskManager", "Display",
    "Palette", "Error", "Error reserve", "SaveAs", "Prompt", "Wuss:Iconbar",
    "Wuss:Menu"
  };

  const char *name;
  size_t      i;

  name = wuss_task_get_name(task);
  if (name == NULL)
    return 0;

  for (i = 0; i < NELEMS(names); i++)
    if (strcmp(name, names[i]) == 0)
      return 1;

  return 0;
}

/* The memory of the frontend and the framebuffer. */
static size_t taskmanager_screen_memory(void)
{
  /* slot 0 holds what no one owns, so it is not the screen's */
  return (g_tasks.screen_owner != 0) ?
         alloc_counting_owner_bytes(g_tasks.screen_owner) : 0;
}

/* The sum of the memory of the system tasks and the screen, or of the
 * apps. A child counts nothing itself, so this is the sum of the root
 * tasks' figures. */
static size_t taskmanager_memory(int system)
{
  const wuss_task_t *task;
  size_t             total;

  total = system ? taskmanager_screen_memory() : 0;
  for (task = wuss_task_next(tm.wuss, NULL);
       task != NULL;
       task = wuss_task_next(tm.wuss, task))
    if (taskmanager_is_system(wuss_task_get_root(task)) == system)
      total += wuss_task_get_memory(task);

  return total;
}

/* The apps window's document: as wide as the safe area; for the system tasks
 * then the apps, a heading, one row for each task's name, figure and bar,
 * then the subtotal, with the screen's row before the system subtotal; then
 * the total. */
static size2d_t taskmanager_apps_size(void)
{
  const wuss_task_t *task;
  int                ntasks;

  ntasks = 0;
  for (task = wuss_task_next(tm.wuss, NULL);
       task != NULL;
       task = wuss_task_next(tm.wuss, task))
    ntasks++;

  return SIZE2D(tm.apps_width,
                2 * TASKMANAGER_MARGIN + (ntasks + 6) * tm.row_height);
}

/* The stats window's document: the headings, then the statistics. */
static size2d_t taskmanager_stats_size(void)
{
  return SIZE2D(2 * TASKMANAGER_MARGIN + tm.label_width +
                TASKMANAGER_COLUMNS * (TASKMANAGER_GAP + tm.value_width),
                2 * TASKMANAGER_MARGIN + TASKMANAGER_ROWS * tm.row_height);
}

/* Measure the rows and columns in the current fonts. Returns 0 if there is no
 * system font. */
static int taskmanager_measure(void)
{
  bmfont_t *font;

  font = wuss_get_font(tm.wuss);
  if (font == NULL)
    return 0;

  bmfont_get_info(font, NULL, &tm.row_height, NULL, NULL);

  tm.label_width = taskmanager_text_width(0, "Current allocations");
  tm.value_width = MAX(taskmanager_text_width(0, "9,999,999,999"),
                       taskmanager_text_width(taskmanager_bold(), "Highest"));
  tm.figure_width = taskmanager_text_width(taskmanager_bold(), "99,999K");

  return 1;
}

/* Make the apps window as wide as the safe area, keeping its height, and its
 * document fit the tasks. */
static result_t taskmanager_fit_apps(void)
{
  result_t rc;
  box_t    content;

  tm.apps_width = taskmanager_safe_width(tm.apps);
  tm.apps_size  = taskmanager_apps_size();

  rc = wuss_window_set_doc(tm.apps, tm.apps_size);
  if (rc != result_OK)
    return rc;

  wuss_window_get_content_bounds(tm.apps, &content);

  return wuss_window_resize(tm.apps,
                            SIZE2D(tm.apps_width, content.y1 - content.y0));
}

/* Bring *window to the front, or open it at size with title and flags. */
static result_t taskmanager_open(wuss_window_t     **window,
                                 int                 apps,
                                 const char         *title,
                                 wuss_window_flags_t flags)
{
  result_t rc;
  size2d_t size;

  if (*window != NULL)
  {
    wuss_window_restack(*window, wuss_ZORDER_FRONT);
    return result_OK;
  }

  if (!taskmanager_measure())
    return result_OK;

  /* the apps window opens wider than the screen, so placing it shrinks it to
   * the safe area; it then takes that width as its own */
  if (apps)
  {
    wuss_get_screen_size(tm.wuss, &size);
    tm.apps_width = size.w;
  }

  size = apps ? taskmanager_apps_size() : taskmanager_stats_size();

  rc = wuss_window_create_at(tm.task, &task_place, size, title,
                             wuss_WINDOW_CLOSE | wuss_WINDOW_BACK | flags,
                             wuss_BACKDROP_COLOUR(wuss_COLOUR_WINDOW),
                             size, SIZE2D(0, 0), window);
  if (rc != result_OK)
    return rc;

  if (apps)
  {
    rc = taskmanager_fit_apps();
    if (rc != result_OK)
      return rc;
  }

  taskmanager_get_stats(&tm.shown);

  return result_OK;
}

result_t taskmanager_open_apps(void)
{
  return taskmanager_open(&tm.apps, 1, "Apps",
                          wuss_WINDOW_TOGGLE_SIZE | wuss_WINDOW_VSCROLL |
                          wuss_WINDOW_RESIZE);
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
  colour_t     fg;

  bounds = event->data.redraw.bounds;
  font   = wuss_get_font(tm.wuss);

  bmfont_get_info(font, NULL, &height, &ascent, NULL);

  x = bounds->x0 + TASKMANAGER_MARGIN + indent;
  if (column > 0)
    x += tm.label_width + column * (TASKMANAGER_GAP + tm.value_width) -
         taskmanager_text_width(slot, text);

  pos = POINT(x, bounds->y0 - event->data.redraw.scroll.y +
                 TASKMANAGER_MARGIN + row * height + ascent);

  /* the palette's black, as wuss_COLOUR_BLACK labels an icon */
  fg = wuss_get_palette(tm.wuss, NULL)[wuss_nearest_colour(tm.wuss, 0, 0, 0)];

  return wuss_text_draw(tm.wuss, slot, event->data.redraw.scr, text,
                        (int) strlen(text), fg, colour_rgba(0, 0, 0, 0), &pos,
                        NULL);
}

/* Draw 'bytes' in K in a row of the apps window, in font 'slot': right aligned
 * after the names, so a wider figure runs to the left. */
static result_t taskmanager_figure(const wuss_event_t *event,
                                   int                 slot,
                                   int                 row,
                                   size_t              bytes)
{
  char            text[numfmt_GROUPED_MAX + 1]; /* and the 'K' */
  size_t          total;
  int             space;
  int             width;
  wuss_config_t   config;
  const colour_t *palette;
  const box_t    *bounds;
  int             x, y;
  size2d_t        size;

  numfmt_grouped(DIVIDE_ROUNDING_UP(bytes, 1024), text);
  strcat(text, "K");

  /* the total's bar fills the space after the figures; the others scale to
   * it. ponytail: sums the tasks again per row, fine for the few there are */
  total = taskmanager_memory(1) + taskmanager_memory(0);
  space = MAX(tm.apps_width - taskmanager_bar_x() - TASKMANAGER_MARGIN, 0);
  width = (total == 0) ? 0 :
          (int) ((unsigned long long) bytes * (unsigned) space / total);

  /* drawn as a slider: the value, then the track for the rest */
  wuss_get_config(tm.wuss, &config);
  palette = wuss_get_palette(tm.wuss, NULL);
  bounds  = event->data.redraw.bounds;
  x       = bounds->x0 + taskmanager_bar_x();
  y       = bounds->y0 - event->data.redraw.scroll.y +
            TASKMANAGER_MARGIN + row * tm.row_height + 1;
  size    = SIZE2D(width, tm.row_height - 2);
  if (width > 0)
    screen_fill_rect(event->data.redraw.scr, x, y, size,
                     palette[config.slider.value]);
  size.w = space - width;
  if (size.w > 0)
    screen_fill_rect(event->data.redraw.scr, x + width, y, size,
                     palette[config.slider.track]);

  return taskmanager_cell(event, slot, row, 0,
                          tm.label_width + TASKMANAGER_GAP + tm.figure_width -
                          taskmanager_text_width(slot, text), text);
}

/* Draw from row '*row' the names of the children of 'parent', or if NULL of
 * the tasks with no parent which are system tasks or not as 'system' says,
 * each followed by its own children. */
static result_t taskmanager_names(const wuss_event_t *event,
                                  const wuss_task_t  *parent,
                                  int                 system,
                                  int                 indent,
                                  int                *row)
{
  result_t           rc;
  const wuss_task_t *task;
  const wuss_task_t *root;
  const char        *name;

  /* ponytail: rescans the tasks per level, fine for the few tasks there are */
  for (task = wuss_task_next(tm.wuss, NULL);
       task != NULL;
       task = wuss_task_next(tm.wuss, task))
  {
    root = wuss_task_get_root(task);
    if ((root == task ? NULL : root) != parent)
      continue;
    if (parent == NULL && taskmanager_is_system(task) != system)
      continue;

    name = wuss_task_get_name(task);
    rc   = taskmanager_cell(event, 0, *row, 0, indent,
                            name ? name : "(unnamed)");
    if (rc != result_OK)
      return rc;

    /* a child's memory is in its app's figure and bar */
    if (root == task)
    {
      rc = taskmanager_figure(event, 0, *row, wuss_task_get_memory(task));
      if (rc != result_OK)
        return rc;
    }
    (*row)++;

    rc = taskmanager_names(event, task, system, indent + TASKMANAGER_INDENT,
                           row);
    if (rc != result_OK)
      return rc;
  }

  return result_OK;
}

/* Draw from row '*row' the heading, names and subtotal of the system tasks or
 * of the apps. */
static result_t taskmanager_section(const wuss_event_t *event,
                                    int                 system,
                                    const char         *heading,
                                    int                *row)
{
  result_t rc;

  rc = taskmanager_cell(event, taskmanager_bold(), *row, 0, 0, heading);
  if (rc != result_OK)
    return rc;
  (*row)++;

  rc = taskmanager_names(event, NULL, system, TASKMANAGER_INDENT, row);
  if (rc != result_OK)
    return rc;

  if (system)
  {
    rc = taskmanager_cell(event, 0, *row, 0, TASKMANAGER_INDENT, "Screen");
    if (rc != result_OK)
      return rc;

    rc = taskmanager_figure(event, 0, *row, taskmanager_screen_memory());
    if (rc != result_OK)
      return rc;
    (*row)++;
  }

  rc = taskmanager_cell(event, taskmanager_bold(), *row, 0, 0, "Subtotal");
  if (rc != result_OK)
    return rc;

  rc = taskmanager_figure(event, taskmanager_bold(), *row,
                          taskmanager_memory(system));
  if (rc != result_OK)
    return rc;
  (*row)++;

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
  result_t rc;
  int      row;

  if (wuss_get_font(tm.wuss) == NULL)
    return result_OK;

  /* tm.shown is not taken again here: a partial redraw would take a change
   * that it does not draw, and the next idle would then miss it */
  if (window == tm.stats)
    return taskmanager_redraw_stats(event);

  row = 0;

  rc = taskmanager_section(event, 1, "System", &row);
  if (rc != result_OK)
    return rc;

  rc = taskmanager_section(event, 0, "Apps", &row);
  if (rc != result_OK)
    return rc;

  rc = taskmanager_cell(event, taskmanager_bold(), row, 0, 0, "Total");
  if (rc != result_OK)
    return rc;

  return taskmanager_figure(event, taskmanager_bold(), row,
                            taskmanager_memory(1) + taskmanager_memory(0));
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

  case wuss_EVENT_RELAYOUT:
    /* the fonts or the screen changed: measure again and fit the window */
    if (window == NULL || !taskmanager_measure())
      return result_OK;
    if (window == tm.apps)
      return taskmanager_fit_apps();
    size = taskmanager_stats_size();
    rc   = wuss_window_set_doc(window, size);
    if (rc != result_OK)
      return rc;
    return wuss_window_resize(window, size);

  case wuss_EVENT_IDLE:
    taskmanager_get_stats(&stats); /* even when closed: it tracks the counts */
    if (tm.apps != NULL)
    {
      /* it grows and shrinks with the tasks */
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
      tm.shown = stats;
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
