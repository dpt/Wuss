/* filing-test.c -- Filing task tests */

#include <stdio.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"

#include "wuss/test/all-tests.h"

#if defined(WUSS_APP) && defined(WUSS_ICONBAR)

#include "geom/box.h"
#include "io/path.h"
#include "wuss/iconbar.h"
#include "wuss/message.h"
#include "wuss/task.h"
#include "wuss/window.h"
#include "wuss/wuss.h"

#include "../../../../libraries/wuss/core/impl.h"
#include "../../../../libraries/wuss/test/harness.h"
#include "filing.h"

/* ----------------------------------------------------------------------- */

#define FILING_TEST_ROOT "wuss-filing-test-root"

/* plays a saver: records the last message and bounce it receives */
typedef struct saver
{
  int                  message_count;
  int                  bounced_count;
  wuss_message_t       last_message; /* a copy: the delivered message lives
                                      * on wuss's stack */
}
saver_t;

static result_t saver_handle(wuss_window_t      *window,
                             const wuss_event_t *event,
                             void               *task_data)
{
  saver_t *saver;

  NOT_USED(window);

  saver = task_data;

  if (event->kind == wuss_EVENT_MESSAGE)
  {
    saver->message_count++;
    saver->last_message = *event->data.message;
  }
  else if (event->kind == wuss_EVENT_MESSAGE_BOUNCED)
  {
    saver->bounced_count++;
    saver->last_message = *event->data.message;
  }

  return result_OK;
}

/* ----------------------------------------------------------------------- */

result_t filing_test(const char *resources)
{
  result_t                    rc;
  wuss_fixture_t              fixture;
  wuss_t                     *wuss;
  static saver_t              saver;
  wuss_task_t                *delegate;
  box_t                       box;
  wuss_window_t              *reply_window;
  filing_task_t              *filing;
  wuss_msg_target_t           target = { NULL, NULL };
  wuss_data_save_t            save;
  unsigned int                my_ref;
  const wuss_data_save_ack_t *ack;

  NOT_USED(resources);

  rc = wuss_fixture_open(&fixture, 400, 300);
  if (rc != result_OK)
    goto Failure;
  wuss = fixture.wuss;

  memset(&saver, 0, sizeof(saver));
  delegate = mk_task(wuss, saver_handle, &saver);
  if (delegate == NULL)
  {
    rc = result_OOM;
    goto Failure;
  }

  box = (box_t) BOX_POS_SIZE(10, 10, 100, 100);
  rc = wuss_window_create(delegate, &box, "Saver", wuss_WINDOW_DEFAULT,
                          wuss_NO_BACKDROP, SIZE2D(0, 0), SIZE2D(0, 0),
                          &reply_window);
  if (rc != result_OK)
    goto Failure;

  filing_set_root(FILING_TEST_ROOT);
  rc = filing_create(wuss, &filing);
  if (rc != result_OK)
    goto Failure;

  target.window = wuss->iconbar.window;
  target.icon   = filing->iconbar_icon;

  printf("test: a DataSave to the icon bar icon is acknowledged with a path "
         "in the root\n");

  memset(&save, 0, sizeof(save));
  save.filetype     = filetype_from_riscos(0xFFF);
  save.reply_window = reply_window;
  strcpy(save.leafname, "Doc");
  rc = wuss_send_recorded_to(delegate, &target, wuss_MESSAGE_DATA_SAVE,
                             &save, sizeof(save), 0, &my_ref);
  if (rc != result_OK)
    goto Failure;
  rc = wuss_idle(wuss);
  if (rc != result_OK)
    goto Failure;

  ack = (const wuss_data_save_ack_t *) saver.last_message.data;
  if (saver.bounced_count != 0 || saver.message_count != 1 ||
      saver.last_message.action != wuss_MESSAGE_DATA_SAVE_ACK ||
      saver.last_message.your_ref != my_ref || ack->unsafe != 0 ||
      strncmp(ack->path, FILING_TEST_ROOT, strlen(FILING_TEST_ROOT)) != 0 ||
      strcmp(path_leaf(ack->path), "Doc") != 0)
  {
    rc = result_TEST_FAILED;
    goto Failure;
  }

  printf("test: a DataSave to the icon bar icon with a bad leafname "
         "bounces\n");

  save.leafname[0] = '\0';
  rc = wuss_send_recorded_to(delegate, &target, wuss_MESSAGE_DATA_SAVE,
                             &save, sizeof(save), 0, &my_ref);
  if (rc != result_OK)
    goto Failure;
  rc = wuss_idle(wuss);
  if (rc != result_OK)
    goto Failure;

  if (saver.bounced_count != 1 || saver.message_count != 1 ||
      saver.last_message.my_ref != my_ref)
  {
    rc = result_TEST_FAILED;
    goto Failure;
  }

  printf("test: a DataLoad to the icon bar icon is acknowledged\n");

  rc = wuss_send_recorded_to(delegate, &target, wuss_MESSAGE_DATA_LOAD,
                             FILING_TEST_ROOT "/Doc",
                             sizeof(FILING_TEST_ROOT "/Doc"), 0, &my_ref);
  if (rc != result_OK)
    goto Failure;
  rc = wuss_idle(wuss);
  if (rc != result_OK)
    goto Failure;

  if (saver.bounced_count != 1 || saver.message_count != 2 ||
      saver.last_message.action != wuss_MESSAGE_DATA_LOAD_ACK ||
      saver.last_message.your_ref != my_ref)
  {
    rc = result_TEST_FAILED;
    goto Failure;
  }

  filing_set_root(NULL);
  wuss_fixture_close(&fixture);

  return result_TEST_PASSED;

Failure:
  printf("filing_test: failed (rc=0x%X)\n", rc);
  filing_set_root(NULL);
  wuss_fixture_close(&fixture);

  return result_TEST_FAILED;
}

#else

result_t filing_test(const char *resources)
{
  NOT_USED(resources);
  return result_TEST_PASSED;
}

#endif
