/* wuss/task/create.c -- register a task on a window manager */

#include <assert.h>
#include <stddef.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "utils/alloc.h"
#include "wuss/task.h"

#include "../impl.h"

result_t wuss_task_create(wuss_t                 *wuss,
                          const wuss_task_desc_t *desc,
                          wuss_task_t           **out)
{
  wuss_task_t *t;

  assert(wuss != NULL);
  assert(desc != NULL);
  assert(out  != NULL);

  t = wuss__malloc(wuss, sizeof(*t));
  if (t == NULL)
    return result_OOM;

  t->wuss      = wuss;
  t->handle    = desc->handle;
  t->task_data = desc->task_data;
  t->name      = desc->name;
  t->flags     = 0;
  t->parent    = wuss->task_parent;
  if (t->parent != NULL)
  {
    t->alloc_owner = t->parent->alloc_owner; /* its app is charged for it */
  }
  else
  {
    t->alloc_owner = alloc_counting_claim_owner();
    if (t->alloc_owner != 0)
      t->flags |= wuss_TASK__OWNER;
  }
  list_init(&t->windows);
#ifdef WUSS_ICONS
  t->iconpool.names    = NULL;
  t->iconpool.entries  = NULL;
  t->iconpool.nentries = 0;
  t->iconpool.bitmaps  = NULL;
  t->iconpool.nbitmaps = 0;
#endif

  list_add_to_tail(&wuss->tasks, &t->link);

  /* charge an app's setup to it. wuss__deliver puts back the owner of the
   * handler which created it.
   * ponytail: blocks the creator allocates before then, or after in the same
   * handler, are charged wrongly; an owner per creation call if it matters */
  if (t->flags & wuss_TASK__OWNER)
    alloc_counting_set_owner(t->alloc_owner);

  *out = t;

  return result_OK;
}

int wuss_task_count(const wuss_t *wuss)
{
  int           count;
  const list_t *t;

  count = 0;
  for (t = wuss->tasks.next; t != NULL; t = t->next)
    count++;

  return count;
}

wuss_task_t *wuss_task_next(const wuss_t *wuss, const wuss_task_t *task)
{
  list_t *link;

  link = (task != NULL) ? task->link.next : wuss->tasks.next;

  return (link != NULL) ? wuss__task_from_link(link) : NULL;
}

const char *wuss_task_get_name(const wuss_task_t *task)
{
  return task->name;
}

size_t wuss_task_get_memory(const wuss_task_t *task)
{
  /* a child shares its app's slot, so counts nothing itself */
  return (task->flags & wuss_TASK__OWNER) ?
         alloc_counting_owner_bytes(task->alloc_owner) : 0;
}
