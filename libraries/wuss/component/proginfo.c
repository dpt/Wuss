/* wuss/component/proginfo.c -- a shared "program information" dialogue */

#include <stddef.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"

#include "wuss/task.h"
#include "wuss/window.h"

#include "wuss/component/dialogue.h"
#include "wuss/component/info.h"
#include "wuss/component/proginfo.h"

#include "../core/types.h"

/* ----------------------------------------------------------------------- */

/* One singleton per wuss_t (wuss->proginfo, see component.h) -- no per-task
 * instances, no create -- rebuilt lazily when the caller's task changes,
 * since the dialogue's window belongs to one "home" task at a time. pending
 * is only read back on show, so no copy beyond the struct assignment is
 * needed. */

/* Fills rows (>= 4 entries) from desc's non-NULL fields, in Name, Purpose,
 * Author, Version order. Shared by proginfo_build (initial layout) and
 * proginfo_fillout (relayout on show). */
static int proginfo_rows(const wuss_proginfo_desc_t *desc,
                         wuss_info_row_t            *rows)
{
  static const char *const labels[4] =
  {
    "Name", "Purpose", "Author", "Version"
  };

  const char *values[4];
  int         nrows;
  int         i;

  values[0] = desc->name;
  values[1] = desc->purpose;
  values[2] = desc->author;
  values[3] = desc->version;

  nrows = 0;
  for (i = 0; i < 4; i++)
  {
    if (values[i] == NULL)
      continue;

    rows[nrows].label = labels[i];
    rows[nrows].value = values[i];
    nrows++;
  }

  return nrows;
}

static result_t proginfo_fillout(void *opaque)
{
  struct wuss__proginfo *pi;
  wuss_info_row_t rows[4];
  int             nrows;

  pi = opaque;

  nrows = proginfo_rows(&pi->pending, rows);
  wuss_info_set_image(pi->info, pi->pending.icon);
  /* the name, when present, is always the first row */
  wuss_info_set_bold_row(pi->info, (pi->pending.name != NULL) ? 0 : -1);

  return wuss_info_set_rows(pi->info, rows, nrows);
}

/* Free the singleton's owned window/dialogue, leaving pi->task cleared so
 * the next call rebuilds from scratch. */
static void proginfo_free(struct wuss__proginfo *pi)
{
  if (pi->task == NULL)
    return; /* never built, or already freed */

  wuss_dialogue_destroy(pi->dialogue);
  wuss_info_destroy(pi->info);
  pi->dialogue = NULL;
  pi->info     = NULL;
  pi->task     = NULL;
}

/* (Re)build the singleton's dialogue window on task. */
static result_t proginfo_build(struct wuss__proginfo *pi, wuss_task_t *task)
{
  result_t        rc;
  wuss_info_row_t rows[4];
  int             nrows;

  proginfo_free(pi);

  nrows = proginfo_rows(&pi->pending, rows);
  rc = wuss_info_create(task, "About this program", rows, nrows, &pi->info);
  if (rc != result_OK)
    return rc;

  rc = wuss_dialogue_create_on_window(wuss_info_window(pi->info),
                                      proginfo_fillout, pi, &pi->dialogue);
  if (rc != result_OK)
  {
    wuss_info_destroy(pi->info);
    pi->info = NULL;
    return rc;
  }

  pi->task = task;

  return result_OK;
}

wuss_window_t *wuss_proginfo_window(wuss_task_t                *task,
                                    const wuss_proginfo_desc_t *desc)
{
  struct wuss__proginfo *pi;

  if (task == NULL || desc == NULL)
    return NULL;

  pi = &task->wuss->proginfo;

  pi->pending = *desc;

  if (task != pi->task)
    if (proginfo_build(pi, task) != result_OK)
      return NULL;

  return wuss_dialogue_window(pi->dialogue);
}

void wuss_proginfo_destroy(wuss_task_t *task)
{
  if (task != NULL && task == task->wuss->proginfo.task)
    proginfo_free(&task->wuss->proginfo);
}

result_t wuss_proginfo_handle_pre_show(wuss_task_t *task)
{
  return wuss_dialogue_handle_pre_show(task->wuss->proginfo.dialogue);
}
