/* wuss/task/destroy.c -- unregister and free a task */

#include <stddef.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "utils/alloc.h"
#include "wuss/task.h"

#include "../impl.h"

void wuss__task_free(wuss_t *wuss, wuss_task_t *task)
{
  wuss__task_walk_t *walk;

  for (walk = wuss->task_walks; walk != NULL; walk = walk->outer)
    if (walk->next == &task->link)
      walk->next = task->link.next;

  list_remove(&wuss->tasks, &task->link);
#ifdef WUSS_ICONS
  /* here, not in wuss_task_destroy, so autoclose frees it too. Called once
   * the windows are gone: their icons point into this pool. */
  wuss__iconpool_clear(wuss, &task->iconpool);
#endif
  if (task->flags & wuss_TASK__OWNER)
    alloc_counting_release_owner(task->alloc_owner);
  wuss__free(wuss, task);
}

void wuss_task_destroy(wuss_task_t *doomed)
{
  wuss_t      *wuss;
  list_t      *e;
  wuss_task_t *child;

  if (doomed == NULL)
    return;

  /* Already being reaped -- by wuss_destroy's sweep, or a re-entrant call
   * from this task's own QUIT handler. The outer teardown owns the unlink
   * and free; doing it here too would double-free the node. */
  if (doomed->flags & wuss_TASK__REAPING)
    return;

  wuss = doomed->wuss;

  /* Mark the teardown so wuss_window_destroy's autoclose path doesn't also
   * fire QUIT and free the node from under us. */
  doomed->flags |= wuss_TASK__REAPING;

  /* If this task opened the live menu chain, tear it down now: leaving it
   * open would leave its owner (and any pending pick flash's owner) pointing
   * at `doomed` after it is freed below. The abandon also delivers
   * wuss_EVENT_MENU_CLOSED to `doomed`, so a wuss_menu_handle_t it still
   * holds is nulled before the QUIT below -- otherwise a QUIT handler that
   * calls wuss_menu_close on that stale handle double-frees the chain. */
  wuss__menu_task_closing(wuss, doomed);

  /* Children first, so each sees its own QUIT before the parent's. Each
   * destroy unlinks the child (and any autoclose sibling it brings down), so
   * restart the scan from the head every time. */
  do
  {
    child = NULL;
    for (e = wuss->tasks.next; e != NULL; e = e->next)
      if (wuss__task_from_link(e)->parent == doomed &&
          !(wuss__task_from_link(e)->flags & wuss_TASK__REAPING))
      {
        child = wuss__task_from_link(e);
        break;
      }
    wuss_task_destroy(child);
  }
  while (child != NULL);

  /* Let other tasks drop what they borrowed from this one, before its QUIT
   * frees its task data, while its windows and icon pool still exist. */
  wuss__message_task_close_down(wuss, doomed);

  /* One QUIT while every window is still alive. */
  (void) wuss__deliver_kind(doomed, NULL, wuss_EVENT_QUIT);

  /* Drop anything this task sent before the close loop below bounces
   * messages addressed to its windows, so none bounce back to it. */
  wuss__message_purge_task(wuss, doomed);

  /* Force-close every window the task owns, in task-list order. No
   * PRE_CLOSE/CLOSE -- wuss_window_destroy is the unvetoable teardown. Each
   * close unlinks the window's task_link, so re-read the head each time. */
  while ((e = doomed->windows.next) != NULL)
    wuss_window_destroy(wuss__window_from_task_link(e));

#ifdef WUSS_ICONBAR
  wuss__iconbar_task_destroyed(wuss, doomed);
#endif

  wuss__task_free(wuss, doomed); /* and its icon pool */
}
