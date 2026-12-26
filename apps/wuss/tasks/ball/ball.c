/* wuss/tasks/ball/ball.c -- bouncing ball task */

#ifdef WUSS_APP

#include <math.h>
#include <stdlib.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/colour.h"
#include "framebuf/palettes.h"
#include "framebuf/screen.h"
#include "geom/box.h"
#include "utils/rng.h"
#include "wuss/component/colourmenu.h"
#include "wuss/menu.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/taskapp.h"
#include "../common/common.h"

#define BALL_MAX 32 /* Menu > Add ball beyond this is ignored */

/* one bouncing ball, centre in local content coords */
typedef struct ball
{
  int      x, y;
  int      dx, dy;
  int      radius;
  colour_t colour;
}
ball_t;

/* ball_task::flags bits */
enum
{
  ball_FLAG_PAUSED  = 1u << 0, /* Menu > Pause; idle does nothing while set */
  ball_FLAG_GRAVITY = 1u << 1, /* Menu > Gravity; dy grows each tick */
  ball_FLAG_DAMPING = 1u << 2  /* Menu > Damping; wall bounces lose speed */
};

/* window A's task: balls that bounce off the content box's edges, so the
 * redraw loop has something moving to repaint every frame. SELECT grabs the
 * ball under the pointer, which follows the pointer until release and is
 * then thrown with the pointer's last movement; an ADJUST click removes the
 * most recently added ball; Menu > Add ball adds one at the centre of the
 * view; Menu > Clear removes all but the first; Menu > Gravity pulls them
 * downward; Menu > Damping makes wall bounces lose speed. Once a click has
 * given the window the input focus, Space pauses/resumes, A adds a ball, G
 * toggles gravity, D toggles damping and C clears. Menu > Save opens a
 * Save As dialogue (drag its icon onto a Filer window, or Save with a full
 * path already typed) that writes the window's content out. */
typedef struct ball_task
{
  taskapp_instance_t  base;
  wuss_menu_item_t    menu_items[7]; /* per-instance, not a shared static */
  unsigned int        flags; /* ball_FLAG_* */
  colour_t            bg;
  wuss_colourlist_t   colours; /* Menu > Colours, its one row Background */
  ball_t              balls[BALL_MAX];
  int                 nballs;
  int                 grabbed; /* index of the ball held by SELECT, or -1 */
  rng_t               rng;     /* new balls' radii and colours */
}
ball_task_t;

#define BALL_MIN_LARGE_RADIUS 14 /* every radius from here up is allowed */
#define BALL_MAX_RADIUS       20
#define BALL_MAX_DY     16 /* cap on vertical speed under gravity */

/* with damping on, a wall bounce keeps 3/4 of the speed, truncated towards
 * zero so every bounce loses something and a slow ball comes to rest. With
 * damping off, a bounce only reverses direction. */
#define BALL_BOUNCE(v, damp) ((v) = -((damp) ? (v) * 3 / 4 : (v)))

/* MENU click pops this menu; the item table and wuss_menu_t live per-instance
 * in ball_task_t, not as a file-scope static */
enum
{
  BALL_MENU_PAUSE = 0,
  BALL_MENU_SAVE,
  BALL_MENU_ADD,
  BALL_MENU_CLEAR,
  BALL_MENU_GRAVITY,
  BALL_MENU_DAMPING,
  BALL_MENU_COLOURS
};

static const char *const ball_colour_names[] = { "Background" };

/* below BALL_MIN_LARGE_RADIUS only these radii are allowed */
static const int ball_small_radii[] = { 5, 7, 8, 12 };

/* a fresh radius, picked evenly from ball_small_radii and
 * [BALL_MIN_LARGE_RADIUS, BALL_MAX_RADIUS] */
static int ball_random_radius(ball_task_t *bc)
{
  int i;

  i = rng_range(&bc->rng, (int) (NELEMS(ball_small_radii) +
                                 BALL_MAX_RADIUS - BALL_MIN_LARGE_RADIUS + 1));
  if (i < (int) NELEMS(ball_small_radii))
    return ball_small_radii[i];

  return BALL_MIN_LARGE_RADIUS + i - (int) NELEMS(ball_small_radii);
}

/* a fresh system-palette colour, never the background's so the ball stays
 * visible */
static colour_t ball_random_colour(ball_task_t *bc)
{
  const colour_t *palette;
  int             npalette;
  colour_t        c;

  palette = wuss_get_palette(bc->base.wuss, &npalette);
  do
    c = palette[rng_range(&bc->rng, npalette)];
  while (c.primary == bc->bg.primary);

  return c;
}

/* Invalidation box (virtual content space, as ball positions are held)
 * covering a ball -- or its swept range -- whose centre spans
 * [vx0,vx1] x [vy0,vy1]. wuss_window_invalidate maps this to the screen and
 * applies scroll, so this must not. The circle occupies [c-radius,c+radius]
 * inclusive, i.e. 2*radius+1 pixels; box_t is half-open so x1/y1 get the
 * extra 1. */
static box_t ball_local_box(int vx0, int vy0, int vx1, int vy1, int radius)
{
  box_t local;

  local.x0 = vx0 - radius;
  local.y0 = vy0 - radius;
  local.x1 = vx1 + radius + 1;
  local.y1 = vy1 + radius + 1;

  return local;
}

static result_t ball_init(ball_task_t *task)
{
  result_t  rc;
  wuss_t   *wuss;
  colour_t *fields[1];

  wuss = task->base.wuss;

  rng_seed(&task->rng, (uint32_t) rand());
  /* a palette entry, so ball_random_colour can avoid it exactly */
  task->bg      = wuss_get_palette(wuss, NULL)[wuss_nearest_colour(wuss, 0xFF,
                                                                   0x00,
                                                                   0x00)];
  task->nballs  = 1;
  task->grabbed = -1;
  task->flags   = ball_FLAG_DAMPING;

  task->balls[0].x     = 50;
  task->balls[0].y      = 50;
  task->balls[0].dx     = 3;
  task->balls[0].dy     = 2;
  task->balls[0].radius = ball_random_radius(task);
  task->balls[0].colour = ball_random_colour(task);

  fields[0] = &task->bg;
  rc = wuss_colourlist_init(&task->colours, wuss, NELEMS(fields), fields,
                            ball_colour_names);
  if (rc != result_OK)
    return rc;

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, BALL_MENU_PAUSE, "Pause",
                          wuss_MENU_ITEM_NONE, "SPACE");

  taskapp_save_row(&task->base, task->menu_items, BALL_MENU_SAVE,
                   wuss_MENU_ITEM_NONE);

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, BALL_MENU_ADD, "Add ball",
                          wuss_MENU_ITEM_DASHED, "A");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, BALL_MENU_CLEAR, "Clear",
                          wuss_MENU_ITEM_DISABLED, "C"); /* one ball */

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, BALL_MENU_GRAVITY, "Gravity",
                          wuss_MENU_ITEM_DASHED, "G");

  WUSS_MENU_ITEM_SHORTCUT(task->menu_items, BALL_MENU_DAMPING, "Damping",
                          wuss_MENU_ITEM_NONE, "D");

  WUSS_MENU_ITEM_MENU(task->menu_items, BALL_MENU_COLOURS, "Colours",
                      wuss_MENU_ITEM_NONE, &task->colours.menu);

  WUSS_MENU_TITLE(task->base.menu, "Bouncing Ball", task->menu_items,
                 NELEMS(task->menu_items));

  return result_OK;
}

static result_t ball_redraw(const wuss_event_t *event, void *task_data)
{
  ball_task_t *bc;
  screen_t    *scr;
  const box_t *content, *bounds;
  int          sx, sy;
  int          i;

  bc = task_data;

  scr     = event->data.redraw.scr;
  content = event->data.redraw.content;
  bounds  = event->data.redraw.bounds;
  sx      = event->data.redraw.scroll.x;
  sy      = event->data.redraw.scroll.y;

  screen_fill_rect(scr, content->x0, content->y0, box_size(content),
                   bc->bg);

  for (i = 0; i < bc->nballs; i++)
  {
    const ball_t *b;

    b = &bc->balls[i];

    screen_fill_circle(scr, bounds->x0 - sx + b->x,
                            bounds->y0 - sy + b->y,
                            b->radius,
                            b->colour);
  }

  return result_OK;
}

/* the topmost ball under (x, y) in virtual content space, or -1 */
static int ball_hit(const ball_task_t *bc, int x, int y)
{
  int           i;
  const ball_t *b;
  int           ox, oy;

  /* later balls are drawn over earlier ones */
  for (i = bc->nballs - 1; i >= 0; i--)
  {
    b  = &bc->balls[i];
    ox = x - b->x;
    oy = y - b->y;
    if (ox * ox + oy * oy <= b->radius * b->radius)
      break;
  }

  return i;
}

/* the pointer is a grab over a ball, and while one is held. The balls move
 * under a still pointer, so this asks where it is */
static void ball_hover(const ball_task_t *bc)
{
  point_t p;
  box_t   content;
  point_t scroll;
  int     grab;

  wuss_get_pointer(bc->base.wuss, &p);
  wuss_window_get_content_bounds(bc->base.window, &content);
  wuss_window_get_scroll(bc->base.window, &scroll);

  grab = bc->grabbed >= 0 ||
         ball_hit(bc, p.x - content.x0 + scroll.x,
                  p.y - content.y0 + scroll.y) >= 0;
  wuss_window_set_pointer(bc->base.window, grab ? wuss_POINTER_SHAPE_GRAB
                                                : wuss_POINTER_SHAPE_ARROW);
}

/* match the window and menu titles, and whether Clear has anything to do,
 * to the ball count; an ADJUST pick of Add ball leaves the menu open, so its
 * title and Clear row are updated live as well */
static void ball_set_title(ball_task_t *bc)
{
  const char *title;

  title = (bc->nballs > 1) ? "Bouncing Balls" : "Bouncing Ball";
  wuss_window_set_title(bc->base.window, title);
  bc->base.menu.title = title; /* read on the next wuss_menu_open */
  wuss_menu_set_title_live(bc->base.menu_handle, &bc->base.menu, title);

  /* the held ball may have just been removed */
  if (bc->grabbed >= bc->nballs)
    bc->grabbed = -1;
  ball_hover(bc);

  /* Clear has nothing to do while only the first ball remains */
  wuss_menu_disable_item_live(bc->base.menu_handle, &bc->base.menu, BALL_MENU_CLEAR,
                              bc->nballs <= 1);
}

static result_t ball_mouse(wuss_mouse_action_t action,
                           int                 x,
                           int                 y,
                           wuss_button_t       button,
                           void               *task_data)
{
  ball_task_t *bc;
  box_t        local;

  bc = task_data;

  if (action == wuss_MOUSE_MOVE)
  {
    ball_t *b;
    int     old_x, old_y;

    if (bc->grabbed < 0)
    {
      ball_hover(bc);
      return result_OK;
    }

    b = &bc->balls[bc->grabbed];
    if (x == b->x && y == b->y)
      return result_OK; /* keep the last real step as the throw velocity */

    old_x = b->x;
    old_y = b->y;

    /* x,y already arrive in virtual content space, as ball positions are
     * held. The pointer's step becomes the velocity the ball is thrown with
     * on release. */
    b->dx = CLAMP(x - old_x, -BALL_MAX_DY, BALL_MAX_DY);
    b->dy = CLAMP(y - old_y, -BALL_MAX_DY, BALL_MAX_DY);
    b->x  = x;
    b->y  = y;

    local = ball_local_box(MIN(old_x, b->x), MIN(old_y, b->y),
                           MAX(old_x, b->x), MAX(old_y, b->y),
                           b->radius);
    wuss_window_invalidate(bc->base.window, &local);

    return result_OK;
  }

  if (action == wuss_MOUSE_UP)
  {
    bc->grabbed = -1; /* idle takes over, from the last pointer step */
    ball_hover(bc);
    return result_OK;
  }

  if (button & wuss_BUTTON_MENU)
  {
    wuss_menu_tick_item(&bc->base.menu, BALL_MENU_PAUSE,
                        bc->flags & ball_FLAG_PAUSED);
    wuss_menu_tick_item(&bc->base.menu, BALL_MENU_GRAVITY,
                        bc->flags & ball_FLAG_GRAVITY);
    wuss_menu_tick_item(&bc->base.menu, BALL_MENU_DAMPING,
                        bc->flags & ball_FLAG_DAMPING);

    return wuss_menu_open_at_pointer(bc->base.delegate, &bc->base.menu,
                                     &bc->base.menu_handle);
  }

  if (button & wuss_BUTTON_SELECT)
  {
    bc->grabbed = ball_hit(bc, x, y);
    ball_hover(bc);
  }
  else if (button & wuss_BUTTON_ADJUST)
  {
    ball_t *b;

    if (bc->nballs <= 1)
      return result_OK; /* keep at least one ball on screen */

    b = &bc->balls[--bc->nballs];

    local = ball_local_box(b->x, b->y, b->x, b->y, b->radius);
    wuss_window_invalidate(bc->base.window, &local);

    ball_set_title(bc);
  }

  return result_OK;
}

static result_t ball_idle(void *task_data)
{
  ball_task_t *bc;
  box_t        content;
  point_t      scroll;
  int          width, height;
  int          damping;
  int          i;

  bc = task_data;

  /* the proginfo dialogue is a second window on this same (autoclose)
   * delegate, so closing the ball window alone never empties task->windows
   * and the task lingers until the dialogue closes too -- guard against the
   * dangling window in the meantime */
  if (bc->base.window == NULL)
    return result_OK;

  if (bc->flags & ball_FLAG_PAUSED)
    return result_OK;

  wuss_window_get_content_bounds(bc->base.window, &content);
  wuss_window_get_scroll(bc->base.window, &scroll);
  width  = content.x1 - content.x0;
  height = content.y1 - content.y0;

  damping = (bc->flags & ball_FLAG_DAMPING) != 0;

  for (i = 0; i < bc->nballs; i++)
  {
    ball_t *b;
    box_t   local;
    int     old_x, old_y;

    if (i == bc->grabbed)
      continue; /* the pointer moves it */

    b = &bc->balls[i];

    old_x = b->x;
    old_y = b->y;

    if (bc->flags & ball_FLAG_GRAVITY)
      b->dy = MIN(b->dy + 1, BALL_MAX_DY);

    b->x += b->dx;
    b->y += b->dy;

    if (b->x - b->radius < scroll.x)               { b->x = scroll.x + b->radius;              BALL_BOUNCE(b->dx, damping); }
    else if (b->x + b->radius >= scroll.x + width) { b->x = scroll.x + width - 1 - b->radius;  BALL_BOUNCE(b->dx, damping); }
    if (b->y - b->radius < scroll.y)               { b->y = scroll.y + b->radius;              BALL_BOUNCE(b->dy, damping); }
    else if (b->y + b->radius >= scroll.y + height){ b->y = scroll.y + height - 1 - b->radius; BALL_BOUNCE(b->dy, damping); }

    local = ball_local_box(MIN(old_x, b->x), MIN(old_y, b->y),
                           MAX(old_x, b->x), MAX(old_y, b->y),
                           b->radius);

    wuss_window_invalidate(bc->base.window, &local);
  }

  /* collisions: mass goes with area, so a big ball shoves a small one. The
   * pair is pushed apart along the line of centres, then, if still closing,
   * the velocity along that line is exchanged -- with restitution 3/4 under
   * damping, else elastic. The held ball is immovable, as the pointer owns
   * it. Integer maths throughout, bar the one square root for push-out. */
  for (i = 0; i < bc->nballs; i++)
  {
    int j;

    for (j = i + 1; j < bc->nballs; j++)
    {
      ball_t *a, *b;
      box_t   local;
      int     cx, cy, d2, d, r, k, f;
      int     ma, mb, na, nb, den, pa, pb, pen;

      a  = &bc->balls[i];
      b  = &bc->balls[j];
      cx = b->x - a->x;
      cy = b->y - a->y;
      r  = a->radius + b->radius;
      d2 = cx * cx + cy * cy;
      if (d2 == 0 || d2 > r * r)
        continue;

      /* f/4 is 1 + restitution */
      f   = damping ? 7 : 8;
      ma  = a->radius * a->radius;
      mb  = b->radius * b->radius;
      den = ma + mb;
      na  = mb;
      nb  = ma;
      if (i == bc->grabbed)
      {
        na = 0;
        nb = den;
      }
      else if (j == bc->grabbed)
      {
        na = den;
        nb = 0;
      }

      /* na/den and nb/den are the shares of the change each ball takes */
      d   = (int) sqrt((double) d2);
      pen = r - d;
      if (pen > 0)
      {
        pa = pen * na / den;
        pb = pen * nb / den;
        a->x -= cx * pa / d;
        a->y -= cy * pa / d;
        b->x += cx * pb / d;
        b->y += cy * pb / d;

        local = ball_local_box(a->x, a->y, a->x, a->y, a->radius + pen + 1);
        wuss_window_invalidate(bc->base.window, &local);
        local = ball_local_box(b->x, b->y, b->x, b->y, b->radius + pen + 1);
        wuss_window_invalidate(bc->base.window, &local);
      }

      k = (a->dx - b->dx) * cx + (a->dy - b->dy) * cy;
      if (k <= 0)
        continue; /* already moving apart */

      a->dx -= f * na * cx * k / (4 * den * d2);
      a->dy -= f * na * cy * k / (4 * den * d2);
      b->dx += f * nb * cx * k / (4 * den * d2);
      b->dy += f * nb * cy * k / (4 * den * d2);
    }
  }

  ball_hover(bc);

  return result_OK;
}

/* a new background swaps its colour with any ball wearing it, so no ball
 * vanishes into it */
static result_t ball_menu_select(ball_task_t *bc, const wuss_event_t *event)
{
  colour_t old_bg;
  int      i;

  old_bg = bc->bg;
  if (!wuss_colourlist_selected(&bc->colours, bc->base.wuss, event))
    return result_OK;

  for (i = 0; i < bc->nballs; i++)
    if (bc->balls[i].colour.primary == bc->bg.primary)
      bc->balls[i].colour = old_bg;

  wuss_window_invalidate_visible(bc->base.window);

  return result_OK;
}

/* The "Pause" row stops or restarts the idle animation; the "Gravity" row
 * pulls the balls downward each tick; the "Damping" row makes wall bounces
 * lose speed. An ADJUST pick keeps the menu open, so retick the live row; a
 * SELECT pick has already closed it. */
static result_t ball_toggle(ball_task_t *bc, const wuss_event_t *event)
{
  int          index;
  unsigned int flag;

  index = event->data.menu_select.index;
  if (index == BALL_MENU_PAUSE)
    flag = ball_FLAG_PAUSED;
  else if (index == BALL_MENU_GRAVITY)
    flag = ball_FLAG_GRAVITY;
  else
    flag = ball_FLAG_DAMPING;
  bc->flags ^= flag;

  wuss_menu_tick_item_live(bc->base.menu_handle, &bc->base.menu, index,
                           (bc->flags & flag) != 0);

  return result_OK;
}

/* The "Add ball" row: add a ball at the centre of the visible content. */
static result_t ball_add(ball_task_t *bc)
{
  box_t   content;
  point_t scroll;
  ball_t *b;
  box_t   local;

  if (bc->base.window == NULL || bc->nballs >= BALL_MAX)
    return result_OK;

  wuss_window_get_content_bounds(bc->base.window, &content);
  wuss_window_get_scroll(bc->base.window, &scroll);

  b         = &bc->balls[bc->nballs++];
  b->x      = scroll.x + (content.x1 - content.x0) / 2;
  b->y      = scroll.y + (content.y1 - content.y0) / 2;
  b->dx     = (bc->nballs & 1) ? 3 : -3;
  b->dy     = (bc->nballs & 2) ? 2 : -2;
  b->radius = ball_random_radius(bc);
  b->colour = ball_random_colour(bc);

  local = ball_local_box(b->x, b->y, b->x, b->y, b->radius);
  wuss_window_invalidate(bc->base.window, &local);

  ball_set_title(bc);

  return result_OK;
}

/* The "Clear" row: remove every ball but the first. */
static result_t ball_clear(ball_task_t *bc)
{
  if (bc->base.window == NULL || bc->nballs <= 1)
    return result_OK;

  bc->nballs = 1;
  ball_set_title(bc);
  wuss_window_invalidate_visible(bc->base.window);

  return result_OK;
}

static result_t ball_handle(wuss_window_t      *window,
                            const wuss_event_t *event,
                            void               *task_data)
{
  ball_task_t *bc;

  NOT_USED(window);

  bc = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_REDRAW:
    return ball_redraw(event, task_data);

  case wuss_EVENT_MOUSE:
    return ball_mouse(event->data.mouse.action, event->data.mouse.point.x,
                      event->data.mouse.point.y, event->data.mouse.button, task_data);

  case wuss_EVENT_IDLE:
    return ball_idle(task_data);

  case wuss_EVENT_KEY:
    return wuss_menu_dispatch_shortcut(bc->base.delegate, &bc->base.menu, event);

  case wuss_EVENT_PRE_SUBMENU_OPEN:
  {
    result_t rc;

    /* Colours > Background: the shared colourmenu, set up per open */
    if (wuss_colourlist_pre_open(&bc->colours, bc->base.wuss, event, &rc))
      return rc;

    return result_OK;
  }

  case wuss_EVENT_MENU_SELECT:
    if (event->data.menu_select.menu == &bc->base.menu &&
        (event->data.menu_select.index == BALL_MENU_PAUSE ||
         event->data.menu_select.index == BALL_MENU_GRAVITY ||
         event->data.menu_select.index == BALL_MENU_DAMPING))
      return ball_toggle(bc, event);
    if (wuss_menu_select_is(event, &bc->base.menu, BALL_MENU_ADD))
      return ball_add(bc);
    if (wuss_menu_select_is(event, &bc->base.menu, BALL_MENU_CLEAR))
      return ball_clear(bc);
    return ball_menu_select(bc, event);

  default:
    return result_OK;
  }
}

result_t ball_app_create(wuss_t *wuss)
{
  static const taskapp_desc_t desc =
  {
    .name          = "Ball",
    .purpose       = "Balls bouncing off edges",
    .instance_size = sizeof(ball_task_t),
    .window_size   = { 200, 160 },
    .window_title  = "Bouncing Ball",
    .init          = (taskapp_init_fn_t) ball_init,
    .handle        = ball_handle,
    .save_name     = "ball.png"
  };

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
