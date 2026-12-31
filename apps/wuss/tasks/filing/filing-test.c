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

#include "framebuf/bmfont.h"
#include "geom/box.h"
#include "io/dirlist.h"
#include "io/fileops.h"
#include "io/filetype.h"
#include "io/path.h"
#include "wuss/component/error.h"
#include "wuss/gadget/gridview.h"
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

/* filing_editors_fn_t: two image apps (Viewing the default for PNG, none
 * for GIF) and a text app (the default), then Hexing for any type */
static int fake_editors(filetype_t   type,
                        const char **names,
                        int          max,
                        int         *nspecific,
                        const char **dflt)
{
  int n;

  NOT_USED(max);

  n     = 0;
  *dflt = NULL;
  if (type.riscos == filetype_RISCOS_PNG ||
      type.riscos == filetype_RISCOS_GIF)
  {
    names[n++] = "Painting";
    names[n++] = "Viewing";
    if (type.riscos == filetype_RISCOS_PNG)
      *dflt = "Viewing";
  }
  else if (type.riscos == filetype_RISCOS_TEXT)
  {
    names[n++] = "Reading";
    *dflt      = "Reading";
  }
  *nspecific = n;
  names[n++] = "Hexing";

  return n;
}

/* whether filing_editors_common gives the expected names for types */
static int editors_match(const filetype_t  *types,
                         int                ntypes,
                         const char *const *expected,
                         int                nexpected,
                         int                nspecific_expected,
                         int                ndefault_expected)
{
  const char *names[FILING_OPEN_WITH_MAX];
  int         nspecific;
  int         ndefault;
  int         n;
  int         i;

  n = filing_editors_common(types, ntypes, names, &nspecific, &ndefault);
  if (n != nexpected || nspecific != nspecific_expected ||
      ndefault != ndefault_expected)
    return 0;
  for (i = 0; i < n; i++)
    if (strcmp(names[i], expected[i]) != 0)
      return 0;

  return 1;
}

static result_t open_with_test(void)
{
  static const char *const image[] = { "Viewing", "Painting", "Hexing" };
  static const char *const plain[] = { "Painting", "Viewing", "Hexing" };
  static const char *const any[]   = { "Hexing" };

  filetype_t png;
  filetype_t gif;
  filetype_t text;
  filetype_t data;
  filetype_t types[3];

  png  = filetype_from_riscos(filetype_RISCOS_PNG);
  gif  = filetype_from_riscos(filetype_RISCOS_GIF);
  text = filetype_from_riscos(filetype_RISCOS_TEXT);
  data = filetype_from_riscos(0xFFD);

  printf("test: Open with lists nothing without an editors function\n");

  filing_set_open_with_fns(NULL, NULL);
  if (!editors_match(&png, 1, NULL, 0, 0, 0))
    return result_TEST_FAILED;

  filing_set_open_with_fns(fake_editors, NULL);

  printf("test: Open with lists nothing for no files\n");

  if (!editors_match(types, 0, NULL, 0, 0, 0))
    return result_TEST_FAILED;

  printf("test: Open with lists the default app, then one type's apps, "
         "then those for any\n");

  types[0] = png;
  types[1] = png;
  if (!editors_match(types, 1, image, 3, 2, 1) ||
      !editors_match(types, 2, image, 3, 2, 1))
    return result_TEST_FAILED;

  printf("test: Open with puts no app first when the defaults differ\n");

  types[1] = gif;
  if (!editors_match(&gif, 1, plain, 3, 2, 0) ||
      !editors_match(types, 2, plain, 3, 2, 0))
    return result_TEST_FAILED;

  printf("test: Open with lists only the apps every type shares\n");

  types[1] = text;
  types[2] = png;
  if (!editors_match(types, 2, any, 1, 0, 0) ||
      !editors_match(types, 3, any, 1, 0, 0))
    return result_TEST_FAILED;

  printf("test: Open with lists only Hexing for an unlisted type\n");

  if (!editors_match(&data, 1, any, 1, 0, 0))
    return result_TEST_FAILED;

  filing_set_open_with_fns(NULL, NULL);

  return result_OK;
}

/* ----------------------------------------------------------------------- */

/* a filing_drop_shape_fn_t: takes PNGs, refuses directories */
static wuss_pointer_shape_t fake_drop_shape(const wuss_window_t *window,
                                            filetype_t           type,
                                            int                  is_dir)
{
  NOT_USED(window);

  if (is_dir)
    return wuss_POINTER_SHAPE_NO_ENTRY;

  return type.riscos == filetype_RISCOS_PNG ? wuss_POINTER_SHAPE_COPY
                                            : wuss_POINTER_SHAPE_ARROW;
}

/* Drag an item from the window "from" and check the pointer's shape. Plain
 * windows stand in for directory displays, in filing's first two slots. */
static result_t drag_pointer_test(wuss_t        *wuss,
                                  filing_task_t *filing,
                                  wuss_task_t   *delegate,
                                  wuss_window_t *from)
{
  static const struct
  {
    const char          *item; /* dragged from /a to a window on /a/dir */
    point_t              at;
    wuss_key_modifiers_t modifiers;
    wuss_pointer_shape_t expected;
  }
  tests[] =
  {
    { "/a/doc", { 250, 60 }, wuss_KEY_MOD_NONE,  wuss_POINTER_SHAPE_COPY     },
    { "/a/doc", { 250, 60 }, wuss_KEY_MOD_SHIFT, wuss_POINTER_SHAPE_GRAB     },
    { "/a/doc", {  60, 60 }, wuss_KEY_MOD_NONE,  wuss_POINTER_SHAPE_GRAB     },
    { "/a/doc", { 160, 200 }, wuss_KEY_MOD_NONE, wuss_POINTER_SHAPE_NO_ENTRY },
    { "/a/dir", { 250, 60 }, wuss_KEY_MOD_NONE,  wuss_POINTER_SHAPE_NO_ENTRY },
    { "/a/di",  { 250, 60 }, wuss_KEY_MOD_NONE,  wuss_POINTER_SHAPE_COPY     },
    /* already there, as a pin can be */
    { "/a/dir/doc", { 250, 60 }, wuss_KEY_MOD_NONE, wuss_POINTER_SHAPE_NO_ENTRY }
  };

  static const struct
  {
    filing_drop_shape_fn_t fn;
    unsigned short         type;
    int                    is_dir;
    wuss_pointer_shape_t   expected;
  }
  others[] =
  {
    { fake_drop_shape, filetype_RISCOS_PNG,  0, wuss_POINTER_SHAPE_COPY     },
    { fake_drop_shape, filetype_RISCOS_TEXT, 0, wuss_POINTER_SHAPE_GRAB     },
    { fake_drop_shape, filetype_RISCOS_PNG,  1, wuss_POINTER_SHAPE_NO_ENTRY },
    { NULL,            filetype_RISCOS_PNG,  0, wuss_POINTER_SHAPE_GRAB     }
  };

  result_t             rc;
  box_t                box;
  wuss_window_t       *to;
  int                  i;
  wuss_pointer_shape_t shape;

  box = (box_t) BOX_POS_SIZE(200, 30, 100, 100);
  rc = wuss_window_create(delegate, &box, "To", wuss_WINDOW_DEFAULT,
                          wuss_NO_BACKDROP, SIZE2D(0, 0), SIZE2D(0, 0), &to);
  if (rc != result_OK)
    return rc;

  filing->nwindows          = 2;
  filing->windows[0].window = from;
  strcpy(filing->windows[0].path, "/a");
  filing->windows[1].window = to;
  strcpy(filing->windows[1].path, "/a/dir");
  filing->drag_from         = from;

  rc = wuss_drag_start(from, SIZE2D(8, 8), POINT(4, 4));
  for (i = 0; rc == result_OK && i < (int) NELEMS(tests); i++)
  {
    strcpy(filing->drag_path, tests[i].item);
    wuss_set_modifiers(wuss, tests[i].modifiers);
    wuss_mouse_move(wuss, tests[i].at, NULL);
    rc = wuss_idle(wuss);
    if (rc != result_OK)
      break;

    shape = wuss_get_pointer_shape(wuss);
    if (shape != tests[i].expected)
    {
      printf("drag %d: shape %d, expected %d\n", i, (int) shape,
             (int) tests[i].expected);
      rc = result_TEST_FAILED;
    }
  }

  /* make "to" another task's window, which the drop shape function judges */
  filing->windows[1].window = NULL;
  wuss_set_modifiers(wuss, wuss_KEY_MOD_NONE);
  wuss_mouse_move(wuss, POINT(250, 60), NULL);
  for (i = 0; rc == result_OK && i < (int) NELEMS(others); i++)
  {
    filing_set_drop_shape_fn(others[i].fn);
    filing->drag_type   = filetype_from_riscos(others[i].type);
    filing->drag_is_dir = others[i].is_dir;
    rc = wuss_idle(wuss);
    if (rc != result_OK)
      break;

    shape = wuss_get_pointer_shape(wuss);
    if (shape != others[i].expected)
    {
      printf("drag over another task %d: shape %d, expected %d\n", i,
             (int) shape, (int) others[i].expected);
      rc = result_TEST_FAILED;
    }
  }
  filing_set_drop_shape_fn(NULL);

  wuss_key(wuss, wuss_KEY_ESCAPE, wuss_KEY_MOD_NONE, NULL);
  filing->drag_path[0]      = '\0';
  filing->windows[0].window = NULL;
  filing->windows[1].window = NULL;
  filing->nwindows          = 0;
  wuss_window_destroy(to);

  return rc;
}

/* ----------------------------------------------------------------------- */

#define LOAD_TEST_PIN    FILING_TEST_ROOT "/pin"
#define LOAD_TEST_DIR    FILING_TEST_ROOT "/dir"
#define LOAD_TEST_COPY   LOAD_TEST_DIR "/pin"
#define LOAD_TEST_DETOUR LOAD_TEST_DIR "/../dir/pin"

/* whether the file at path holds the text load_test wrote */
static int load_test_intact(const char *path)
{
  FILE *f;
  char  text[8];
  int   intact;

  f = fopen(path, "rb");
  if (f == NULL)
    return 0;

  intact = fread(text, 1, sizeof(text), f) == 3 && memcmp(text, "pin", 3) == 0;
  fclose(f);

  return intact;
}

/* Send DataLoads to a directory window, as a drop of a pin does, then to the
 * icon bar icon. Needs
 * nothing but FILING_TEST_ROOT, which it makes and the caller deletes. */
static result_t load_test(wuss_t        *wuss,
                          filing_task_t *filing,
                          wuss_task_t   *delegate,
                          saver_t       *saver)
{
  static const struct
  {
    const char *path;
    int         force;
    int         acknowledged;
  }
  tests[] =
  {
    { LOAD_TEST_PIN,               0, 1 }, /* copied in */
    { LOAD_TEST_COPY,              0, 1 }, /* a finished save */
    { LOAD_TEST_DETOUR,            1, 1 }, /* onto itself: left intact */
    { LOAD_TEST_PIN,               0, 0 }, /* already exists */
    { LOAD_TEST_PIN,               1, 1 }, /* replaced */
    { FILING_TEST_ROOT "/missing", 0, 0 }
  };

  result_t          rc;
  FILE             *f;
  filing_window_t  *to;
  int               i;
  int               bounced;
  wuss_msg_target_t target;

  rc = fileops_mkdir(FILING_TEST_ROOT);
  if (rc == result_OK)
    rc = fileops_mkdir(LOAD_TEST_DIR);
  if (rc != result_OK)
    return rc;

  f = fopen(LOAD_TEST_PIN, "wb");
  if (f == NULL)
    return result_FOPEN_FAILED;
  fputs("pin", f);
  fclose(f);

  rc = wuss_send(delegate, NULL, wuss_MESSAGE_FILER_OPEN_DIR, LOAD_TEST_DIR,
                 sizeof(LOAD_TEST_DIR), 0);
  if (rc == result_OK)
    rc = wuss_idle(wuss);
  if (rc != result_OK)
    return rc;
  if (filing->nwindows != 1 || dirlist_count(filing->windows[0].listing) != 0)
    return result_TEST_FAILED;

  for (i = 0; i < (int) NELEMS(tests); i++)
  {
    to              = &filing->windows[0];
    filing->options = tests[i].force ? 1u << FILING_OPTIONS_FORCE : 0;
    bounced         = saver->bounced_count;
    rc = wuss_send_recorded(delegate, to->window, wuss_MESSAGE_DATA_LOAD,
                            tests[i].path, strlen(tests[i].path) + 1, 0, NULL);
    if (rc == result_OK)
      rc = wuss_idle(wuss);
    if (rc != result_OK)
      return rc;

    if ((saver->bounced_count == bounced) != tests[i].acknowledged ||
        dirlist_count(to->listing) != 1 || !load_test_intact(LOAD_TEST_PIN) ||
        !load_test_intact(LOAD_TEST_COPY))
    {
      printf("load %d: wrong result\n", i);
      return result_TEST_FAILED;
    }
  }

  /* the icon bar icon stands for the root, which has no window open: the
   * first load copies the file there, the second finds it already exists */
  rc = fileops_delete(LOAD_TEST_PIN);
  if (rc != result_OK)
    return rc;

  target.window   = wuss->iconbar.window;
  target.icon     = filing->iconbar_icon;
  filing->options = 0;
  for (i = 0; i < 2; i++)
  {
    bounced = saver->bounced_count;
    rc = wuss_send_recorded_to(delegate, &target, wuss_MESSAGE_DATA_LOAD,
                               LOAD_TEST_COPY, sizeof(LOAD_TEST_COPY), 0,
                               NULL);
    if (rc == result_OK)
      rc = wuss_idle(wuss);
    if (rc != result_OK)
      return rc;

    if (saver->bounced_count - bounced != i ||
        !load_test_intact(LOAD_TEST_PIN) || !load_test_intact(LOAD_TEST_COPY))
    {
      printf("load on the icon %d: wrong result\n", i);
      return result_TEST_FAILED;
    }
  }

  return result_OK;
}

/* ----------------------------------------------------------------------- */

#define MOVE_TEST_FROM FILING_TEST_ROOT "/from"
#define MOVE_TEST_TO   FILING_TEST_ROOT "/to"

/* write text to the file at path */
static result_t move_test_write(const char *path, const char *text)
{
  FILE *f;
  int   ok;

  f = fopen(path, "wb");
  if (f == NULL)
    return result_FOPEN_FAILED;
  ok = fputs(text, f) >= 0;
  if (fclose(f) != 0)
    ok = 0;

  return ok ? result_OK : result_TEST_FAILED;
}

/* whether the file at path holds text, or, for a NULL text, nothing is at
 * path */
static int move_test_holds(const char *path, const char *text)
{
  FILE  *f;
  char   buf[16];
  size_t n;

  if (text == NULL)
    return !path_exists(path);

  f = fopen(path, "rb");
  if (f == NULL)
    return 0;
  n = fread(buf, 1, sizeof(buf), f);
  fclose(f);

  return n == strlen(text) && memcmp(buf, text, n) == 0;
}

/* the directory window whose path ends in leaf, or NULL */
static filing_window_t *move_test_find(filing_task_t *filing,
                                       const char    *leaf)
{
  int i;

  for (i = 0; i < filing->nwindows; i++)
    if (filing->windows[i].window != NULL &&
        strcmp(path_leaf(filing->windows[i].path), leaf) == 0)
      return &filing->windows[i];

  return NULL;
}

/* open a window on the directory at path */
static filing_window_t *move_test_open(filing_task_t *filing,
                                       wuss_task_t   *delegate,
                                       const char    *path)
{
  if (wuss_send(delegate, NULL, wuss_MESSAGE_FILER_OPEN_DIR, path,
                strlen(path) + 1, 0) != result_OK ||
      wuss_idle(filing->wuss) != result_OK)
    return NULL;

  return move_test_find(filing, path_leaf(path));
}

/* press key in the error box, which is over the middle of the screen */
static result_t move_test_answer(wuss_t *wuss, int key)
{
  result_t       rc;
  size2d_t       scr;
  wuss_window_t *box;

  wuss_get_screen_size(wuss, &scr);
  box = NULL;
  (void) wuss_mouse_move(wuss, POINT(scr.w / 2, scr.h / 2), &box);
  if (box == NULL)
    return result_TEST_FAILED;

  rc = wuss_set_focus(wuss, box);
  if (rc != result_OK)
    return rc;

  return wuss_key(wuss, key, wuss_KEY_MOD_NONE, NULL);
}

/* dismiss every error box, and return how many there were */
static int move_test_dismiss(wuss_t *wuss)
{
  int n;
  int left;

  for (n = 0; (left = wuss_error_pending(wuss)) > 0; n++)
  {
    if (move_test_answer(wuss, wuss_KEY_ESCAPE) != result_OK ||
        wuss_error_pending(wuss) >= left)
      return -1; /* stuck */
  }

  return n;
}

/* select the item called leaf, and no other */
static result_t move_test_select(filing_window_t *fw, const char *leaf)
{
  const dirlist_entry_t *entry;
  int                    i;

  for (i = 0; i < dirlist_count(fw->listing); i++)
  {
    entry = dirlist_get(fw->listing, i);
    if (entry != NULL && strcmp(entry->leaf, leaf) == 0)
    {
      wuss_gridview_select(fw->gridview, i);
      return result_OK;
    }
  }

  return result_NOT_FOUND;
}

/* end a Shift drag of the item called leaf, from one window over another */
static result_t move_test_drop(filing_task_t   *filing,
                               filing_window_t *from,
                               const char      *leaf,
                               filing_window_t *to,
                               int              cancelled)
{
  result_t     rc;
  wuss_event_t event;

  if (!path_join(from->path, leaf, filing->drag_path,
                 sizeof(filing->drag_path)))
    return result_BAD_ARG;

  memset(&event, 0, sizeof(event));
  event.kind                    = wuss_EVENT_DRAG_END;
  event.data.drag_end.drop      = cancelled ? NULL : to->window;
  event.data.drag_end.cancelled = cancelled;
  event.data.drag_end.button    = wuss_BUTTON_SELECT;

  wuss_set_modifiers(filing->wuss, wuss_KEY_MOD_SHIFT);
  rc = filing_handle(from->window, &event, filing);
  wuss_set_modifiers(filing->wuss, wuss_KEY_MOD_NONE);

  return rc;
}

/* pick Delete from the Selection menu of the window fw */
static result_t move_test_delete(filing_task_t *filing, filing_window_t *fw)
{
  wuss_event_t event;

  memset(&event, 0, sizeof(event));
  event.kind                   = wuss_EVENT_MENU_SELECT;
  event.data.menu_select.menu  = &filing->sel_menu;
  event.data.menu_select.index = FILING_SEL_MENU_DELETE;

  filing->menu_window = fw->window;

  return filing_handle(NULL, &event, filing);
}

#define FORCE_NEWER \
  ((1u << FILING_OPTIONS_FORCE) | (1u << FILING_OPTIONS_NEWER))

/* Move items between two directory windows with Shift drags. Makes the tree
 * that delete_test goes on to use. */
static result_t move_test(wuss_t        *wuss,
                          filing_task_t *filing,
                          wuss_task_t   *delegate)
{
  static const struct
  {
    const char  *leaf;      /* dragged from "from" to "to" */
    const char  *existing;  /* text put in "to"/leaf first, or NULL */
    unsigned int options;
    int          cancelled;
    const char  *from_text; /* what each then holds, or NULL for no file */
    const char  *to_text;
    int          nerrors;
  }
  tests[] =
  {
    { "a", NULL,  0,                          1, "a",  NULL,  0 },
    { "a", NULL,  0,                          0, NULL, "a",   0 },
    { "b", "old", 0,                          0, "b",  "old", 1 },
    { "b", "old", FORCE_NEWER,                0, "b",  "old", 0 },
    { "b", "old", 1u << FILING_OPTIONS_FORCE, 0, NULL, "b",   0 },
    { "f", "f",   FORCE_NEWER,                0, NULL, "f",   0 }
  };

  result_t         rc;
  filing_window_t *from;
  filing_window_t *to;
  filing_window_t *sub;
  int              i;
  char             src[DPTLIB_MAXPATH];
  char             dst[DPTLIB_MAXPATH];

  if ((rc = fileops_mkdir(FILING_TEST_ROOT)) != result_OK ||
      (rc = fileops_mkdir(MOVE_TEST_FROM)) != result_OK ||
      (rc = fileops_mkdir(MOVE_TEST_FROM "/sub")) != result_OK ||
      (rc = fileops_mkdir(MOVE_TEST_TO)) != result_OK ||
      (rc = move_test_write(MOVE_TEST_FROM "/a", "a")) != result_OK ||
      (rc = move_test_write(MOVE_TEST_FROM "/b", "b")) != result_OK ||
      (rc = move_test_write(MOVE_TEST_FROM "/c", "c")) != result_OK ||
      (rc = move_test_write(MOVE_TEST_FROM "/d", "d")) != result_OK ||
      (rc = move_test_write(MOVE_TEST_FROM "/f", "f")) != result_OK ||
      (rc = move_test_write(MOVE_TEST_FROM "/sub/e", "e")) != result_OK)
    return rc;

  from = move_test_open(filing, delegate, MOVE_TEST_FROM);
  to   = move_test_open(filing, delegate, MOVE_TEST_TO);
  if (from == NULL || to == NULL)
    return result_TEST_FAILED;

  for (i = 0; i < (int) NELEMS(tests); i++)
  {
    if (!path_join(MOVE_TEST_FROM, tests[i].leaf, src, sizeof(src)) ||
        !path_join(MOVE_TEST_TO, tests[i].leaf, dst, sizeof(dst)))
      return result_TEST_FAILED;

    if (tests[i].existing != NULL)
    {
      rc = move_test_write(dst, tests[i].existing);
      if (rc != result_OK)
        return rc;
    }

    filing->options = tests[i].options;
    rc = move_test_drop(filing, from, tests[i].leaf, to, tests[i].cancelled);
    if (rc != result_OK)
      return rc;

    if (move_test_dismiss(wuss) != tests[i].nerrors ||
        !move_test_holds(src, tests[i].from_text) ||
        !move_test_holds(dst, tests[i].to_text))
    {
      printf("move %d: wrong result\n", i);
      return result_TEST_FAILED;
    }
  }
  filing->options = 0;

  /* c, d and sub are left; a, b and f have moved */
  if (dirlist_count(from->listing) != 3 || dirlist_count(to->listing) != 3)
    return result_TEST_FAILED;

  printf("test: a directory cannot move into itself\n");

  sub = move_test_open(filing, delegate, MOVE_TEST_FROM "/sub");
  if (sub == NULL)
    return result_TEST_FAILED;
  rc = move_test_drop(filing, from, "sub", sub, 0);
  if (rc != result_OK)
    return rc;
  if (move_test_dismiss(wuss) != 1 ||
      !move_test_holds(MOVE_TEST_FROM "/sub/e", "e") ||
      move_test_find(filing, "sub") == NULL)
    return result_TEST_FAILED;

  printf("test: a directory stays if Newer skipped a file inside it\n");

  if ((rc = fileops_mkdir(MOVE_TEST_TO "/sub")) != result_OK ||
      (rc = move_test_write(MOVE_TEST_TO "/sub/e", "old")) != result_OK)
    return rc;
  filing->options = FORCE_NEWER;
  rc = move_test_drop(filing, from, "sub", to, 0);
  filing->options = 0;
  if (rc != result_OK)
    return rc;
  if (move_test_dismiss(wuss) != 0 ||
      !move_test_holds(MOVE_TEST_FROM "/sub/e", "e") ||
      !move_test_holds(MOVE_TEST_TO "/sub/e", "old") ||
      move_test_find(filing, "sub") == NULL)
    return result_TEST_FAILED;
  rc = fileops_delete(MOVE_TEST_TO "/sub");
  if (rc != result_OK)
    return rc;

  printf("test: moving a selected item takes the whole selection, and closes "
         "a moved directory's window\n");

  wuss_gridview_select_all(from->gridview);
  rc = move_test_drop(filing, from, "c", to, 0);
  if (rc != result_OK)
    return rc;
  if (move_test_dismiss(wuss) != 0 ||
      dirlist_count(from->listing) != 0 || dirlist_count(to->listing) != 6 ||
      !move_test_holds(MOVE_TEST_FROM "/sub", NULL) ||
      !move_test_holds(MOVE_TEST_TO "/c", "c") ||
      !move_test_holds(MOVE_TEST_TO "/d", "d") ||
      !move_test_holds(MOVE_TEST_TO "/sub/e", "e") ||
      move_test_find(filing, "sub") != NULL)
    return result_TEST_FAILED;

  return result_OK;
}

/* Delete items from the window move_test filled */
static result_t delete_test(wuss_t        *wuss,
                            filing_task_t *filing,
                            wuss_task_t   *delegate)
{
  result_t         rc;
  filing_window_t *to;

  to = move_test_find(filing, "to");
  if (to == NULL ||
      move_test_open(filing, delegate, MOVE_TEST_TO "/sub") == NULL)
    return result_TEST_FAILED;

  printf("test: Delete asks first, and Cancel keeps the item\n");

  filing->options = 1u << FILING_OPTIONS_CONFIRM_DELETES;
  rc = move_test_select(to, "a");
  if (rc == result_OK)
    rc = move_test_delete(filing, to);
  if (rc != result_OK)
    return rc;
  if (wuss_error_pending(wuss) != 1 || !move_test_holds(MOVE_TEST_TO "/a", "a"))
    return result_TEST_FAILED;
  if (move_test_dismiss(wuss) != 1 || !move_test_holds(MOVE_TEST_TO "/a", "a"))
    return result_TEST_FAILED;

  printf("test: confirming Delete removes only the selected item\n");

  rc = move_test_select(to, "a");
  if (rc == result_OK)
    rc = move_test_delete(filing, to);
  if (rc == result_OK)
    rc = move_test_answer(wuss, wuss_KEY_RETURN);
  if (rc != result_OK)
    return rc;
  if (wuss_error_pending(wuss) != 0 ||
      !move_test_holds(MOVE_TEST_TO "/a", NULL) ||
      !move_test_holds(MOVE_TEST_TO "/b", "b") ||
      dirlist_count(to->listing) != 5 ||
      wuss_gridview_selected_count(to->gridview) != 0)
    return result_TEST_FAILED;

  printf("test: Delete without confirmation removes a directory and closes "
         "its window, but not one on a longer name\n");

  rc = fileops_mkdir(MOVE_TEST_TO "/sub.bak");
  if (rc != result_OK)
    return rc;
  if (move_test_open(filing, delegate, MOVE_TEST_TO "/sub.bak") == NULL)
    return result_TEST_FAILED;

  filing->options = 0;
  rc = move_test_select(to, "sub");
  if (rc == result_OK)
    rc = move_test_delete(filing, to);
  if (rc != result_OK)
    return rc;
  if (wuss_error_pending(wuss) != 0 ||
      !move_test_holds(MOVE_TEST_TO "/sub", NULL) ||
      move_test_find(filing, "sub") != NULL ||
      move_test_find(filing, "sub.bak") == NULL ||
      dirlist_count(to->listing) != 5)
    return result_TEST_FAILED;

  printf("test: Delete reports an item that has gone, and deletes the rest\n");

  rc = fileops_delete(MOVE_TEST_TO "/b");
  if (rc != result_OK)
    return rc;
  wuss_gridview_select_all(to->gridview);
  rc = move_test_delete(filing, to);
  if (rc != result_OK)
    return rc;
  if (move_test_dismiss(wuss) != 1 || dirlist_count(to->listing) != 0 ||
      !move_test_holds(MOVE_TEST_TO "/c", NULL) ||
      !move_test_holds(MOVE_TEST_TO "/d", NULL))
    return result_TEST_FAILED;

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
  bmfont_t                   *font;
  wuss_font_desc_t            fdesc;

  font = NULL;

  rc = wuss_fixture_open(&fixture, 400, 300);
  if (rc != result_OK)
    goto Failure;
  wuss = fixture.wuss;

  /* a failed copy's error box measures its text, so needs a real font */
  rc = bmfont_create(NULL,
                     pathf("%s/resources/bmfonts/Tiny/Regular.png",
                           resources), &font);
  if (rc != result_OK)
    goto Failure;
  fdesc.font       = font;
  fdesc.font_class = wuss_FONT_CLASS_NONE;
  fdesc.name       = NULL;
  rc = wuss_set_font_n(wuss, wuss_FONT_SLOT_REGULAR, &fdesc);
  if (rc != result_OK)
    goto Failure;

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

  printf("test: the pointer shows what a drop would do during a drag\n");

  rc = drag_pointer_test(wuss, filing, delegate, reply_window);
  if (rc != result_OK)
    goto Failure;

  rc = open_with_test();
  if (rc != result_OK)
    goto Failure;

  printf("test: a DataLoad to a directory window copies the file in\n");

  (void) fileops_delete(FILING_TEST_ROOT); /* left by a run that died */
  rc = load_test(wuss, filing, delegate, &saver);
  (void) fileops_delete(FILING_TEST_ROOT);
  if (rc != result_OK)
    goto Failure;

  /* load_test leaves its window open and its failures reported */
  (void) wuss_window_try_close(filing->windows[0].window);
  if (move_test_dismiss(wuss) < 0)
  {
    rc = result_TEST_FAILED;
    goto Failure;
  }

  printf("test: a Shift drag to a directory window moves the file\n");

  rc = move_test(wuss, filing, delegate);
  if (rc == result_OK)
    rc = delete_test(wuss, filing, delegate);
  (void) fileops_delete(FILING_TEST_ROOT);
  if (rc != result_OK)
    goto Failure;

  filing_set_root(NULL);
  wuss_fixture_close(&fixture);
  bmfont_destroy(font);

  return result_TEST_PASSED;

Failure:
  printf("filing_test: failed (rc=0x%X)\n", rc);
  filing_set_open_with_fns(NULL, NULL);
  filing_set_root(NULL);
  wuss_fixture_close(&fixture);
  bmfont_destroy(font);

  return result_TEST_FAILED;
}

#else

result_t filing_test(const char *resources)
{
  NOT_USED(resources);
  return result_TEST_PASSED;
}

#endif
