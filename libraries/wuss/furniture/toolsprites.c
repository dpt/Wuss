/* toolsprites.c -- window furniture sprites cut from a sheet */

#include <assert.h>
#include <string.h>

#include "base/result.h"
#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/pixelfmt.h"
#include "geom/box.h"
#include "geom/orient.h"
#include "utils/alloc.h"

#include "wuss/toolsprites.h"

/* ----------------------------------------------------------------------- */

#define TOOLSPRITES_NSTRIPS   4
#define TOOLSPRITES_VERTICAL  3  /* the strip stored turned clockwise */
#define TOOLSPRITES_MAX_STRIP 19 /* sprites in the longest strip */

struct wuss_toolsprites
{
  const alloc_t *alloc;
  bitmap_t       sprites[wuss_TOOLSPRITE__COUNT];
};

/* the sprites in each strip, from the top of the sheet */
static const int strip_count[TOOLSPRITES_NSTRIPS] = { 19, 6, 9, 9 };

/* the first sprite of strip 2 that is stored turned clockwise */
#define TOOLSPRITES_TURNED_FROM 3

/* every sprite in sheet order: left to right along each strip in turn. The
 * vertical strip runs bottom to top. */
static const wuss_toolsprite_t sheet_order[wuss_TOOLSPRITE__COUNT] =
{
  wuss_TOOLSPRITE_BACK,
  wuss_TOOLSPRITE_BACK_PRESSED,
  wuss_TOOLSPRITE_CLOSE,
  wuss_TOOLSPRITE_CLOSE_PRESSED,
  wuss_TOOLSPRITE_UP,
  wuss_TOOLSPRITE_UP_PRESSED,
  wuss_TOOLSPRITE_DOWN,
  wuss_TOOLSPRITE_DOWN_PRESSED,
  wuss_TOOLSPRITE_LEFT,
  wuss_TOOLSPRITE_LEFT_PRESSED,
  wuss_TOOLSPRITE_RIGHT,
  wuss_TOOLSPRITE_RIGHT_PRESSED,
  wuss_TOOLSPRITE_RESIZE,
  wuss_TOOLSPRITE_RESIZE_PRESSED,
  wuss_TOOLSPRITE_TOGGLE_BIG,
  wuss_TOOLSPRITE_TOGGLE_BIG_PRESSED,
  wuss_TOOLSPRITE_TOGGLE_SMALL,
  wuss_TOOLSPRITE_TOGGLE_SMALL_PRESSED,
  wuss_TOOLSPRITE_BLANK,

  wuss_TOOLSPRITE_TITLE_LEFT,
  wuss_TOOLSPRITE_TITLE_MIDDLE,
  wuss_TOOLSPRITE_TITLE_RIGHT,
  wuss_TOOLSPRITE_VBLANK_BOTTOM,
  wuss_TOOLSPRITE_VBLANK_MIDDLE,
  wuss_TOOLSPRITE_VBLANK_TOP,

  wuss_TOOLSPRITE_HWELL_LEFT,
  wuss_TOOLSPRITE_HWELL_MIDDLE,
  wuss_TOOLSPRITE_HSAUSAGE_LEFT,
  wuss_TOOLSPRITE_HSAUSAGE_MIDDLE,
  wuss_TOOLSPRITE_HSAUSAGE_RIGHT,
  wuss_TOOLSPRITE_HACTIVE_LEFT,
  wuss_TOOLSPRITE_HACTIVE_MIDDLE,
  wuss_TOOLSPRITE_HACTIVE_RIGHT,
  wuss_TOOLSPRITE_HWELL_RIGHT,

  wuss_TOOLSPRITE_VWELL_BOTTOM,
  wuss_TOOLSPRITE_VWELL_MIDDLE,
  wuss_TOOLSPRITE_VSAUSAGE_BOTTOM,
  wuss_TOOLSPRITE_VSAUSAGE_MIDDLE,
  wuss_TOOLSPRITE_VSAUSAGE_TOP,
  wuss_TOOLSPRITE_VACTIVE_BOTTOM,
  wuss_TOOLSPRITE_VACTIVE_MIDDLE,
  wuss_TOOLSPRITE_VACTIVE_TOP,
  wuss_TOOLSPRITE_VWELL_TOP
};

/* ----------------------------------------------------------------------- */

/* Non-zero if every pixel of "box" in the rgba8888 "bm" is transparent. */
static int is_clear(const bitmap_t *bm, const box_t *box)
{
  const pixelfmt_rgba8888_t *row;
  int                        y;
  int                        x;

  for (y = box->y0; y < box->y1; y++)
  {
    row = (const pixelfmt_rgba8888_t *)
          ((const char *) bm->base + (size_t) y * bm->rowbytes);
    for (x = box->x0; x < box->x1; x++)
      if ((row[x] >> 24) != 0)
        return 0;
  }

  return 1;
}

/* Split "area" of "bm" into its runs of lines that are not wholly clear:
 * rows when "rows" is set, else columns. Stores up to "max" runs in "runs".
 * Returns the number of runs, which may exceed "max". */
static int split(const bitmap_t *bm,
                 const box_t    *area,
                 int             rows,
                 box_t          *runs,
                 int             max)
{
  int   n;
  int   start;
  int   end;
  int   pos;
  box_t line;
  int   solid;

  n     = 0;
  start = -1;
  end   = rows ? area->y1 : area->x1;
  for (pos = rows ? area->y0 : area->x0; pos <= end; pos++)
  {
    line = *area;
    if (rows)
    {
      line.y0 = pos;
      line.y1 = pos + 1;
    }
    else
    {
      line.x0 = pos;
      line.x1 = pos + 1;
    }
    solid = pos < end && !is_clear(bm, &line);

    if (solid && start < 0)
    {
      start = pos;
    }
    else if (!solid && start >= 0)
    {
      if (n < max)
      {
        runs[n] = *area;
        if (rows)
        {
          runs[n].y0 = start;
          runs[n].y1 = pos;
        }
        else
        {
          runs[n].x0 = start;
          runs[n].x1 = pos;
        }
      }
      n++;
      start = -1;
    }
  }

  return n;
}

/* ----------------------------------------------------------------------- */

result_t wuss_toolsprites_load(const alloc_t       *alloc,
                               const char          *filename,
                               wuss_toolsprites_t **out)
{
  result_t            rc;
  bitmap_t            sheet;
  wuss_toolsprites_t *ts;
  box_t               whole;
  box_t               strips[TOOLSPRITES_NSTRIPS];
  box_t               pieces[TOOLSPRITES_MAX_STRIP];
  int                 k;
  int                 s;
  int                 i;
  bitmap_t            cut;

  if (filename == NULL || out == NULL)
    return result_NULL_ARG;

  *out = NULL;

  if (alloc == NULL)
    alloc = &alloc_default;

  rc = bitmap_load_png_deep(alloc, &sheet, filename, pixelfmt_rgba8888);
  if (rc != result_OK)
    return rc;

  ts = NULL;

  if (sheet.format != pixelfmt_rgba8888)
  {
    rc = result_INCOMPATIBLE; /* no alpha channel to find the gaps by */
    goto Failure;
  }

  ts = alloc->malloc(sizeof(*ts));
  if (ts == NULL)
  {
    rc = result_OOM;
    goto Failure;
  }
  memset(ts, 0, sizeof(*ts));
  ts->alloc = alloc;

  whole.x0 = 0;
  whole.y0 = 0;
  whole.x1 = sheet.size.w;
  whole.y1 = sheet.size.h;
  if (split(&sheet, &whole, 1, strips, TOOLSPRITES_NSTRIPS) !=
      TOOLSPRITES_NSTRIPS)
  {
    rc = result_INCOMPATIBLE;
    goto Failure;
  }

  k = 0;
  for (s = 0; s < TOOLSPRITES_NSTRIPS; s++)
  {
    /* every strip is as deep as the icons are high */
    if (split(&sheet, &strips[s], 0, pieces, TOOLSPRITES_MAX_STRIP) !=
        strip_count[s] ||
        strips[s].y1 - strips[s].y0 != strips[0].y1 - strips[0].y0)
    {
      rc = result_INCOMPATIBLE;
      goto Failure;
    }

    for (i = 0; i < strip_count[s]; i++, k++)
    {
      if (s == 0 &&
          pieces[i].x1 - pieces[i].x0 != pieces[i].y1 - pieces[i].y0)
      {
        rc = result_INCOMPATIBLE; /* icons are square */
        goto Failure;
      }

      rc = bitmap_extract(alloc, &sheet, &pieces[i], &cut);
      if (rc != result_OK)
        goto Failure;

      if (s != TOOLSPRITES_VERTICAL &&
          !(s == 1 && i >= TOOLSPRITES_TURNED_FROM))
      {
        ts->sprites[sheet_order[k]] = cut;
        continue;
      }

      /* turn it back upright */
      rc = bitmap_orient(alloc, &cut, orient_ROTATE_CCW,
                         &ts->sprites[sheet_order[k]]);
      alloc->free(cut.base);
      alloc->free(cut.palette);
      if (rc != result_OK)
        goto Failure;
    }
  }

  alloc->free(sheet.base);
  alloc->free(sheet.palette);

  *out = ts;

  return result_OK;


Failure:
  alloc->free(sheet.base);
  alloc->free(sheet.palette);
  wuss_toolsprites_destroy(ts);

  return rc;
}

void wuss_toolsprites_destroy(wuss_toolsprites_t *doomed)
{
  int i;

  if (doomed == NULL)
    return;

  for (i = 0; i < wuss_TOOLSPRITE__COUNT; i++)
  {
    doomed->alloc->free(doomed->sprites[i].base);
    doomed->alloc->free(doomed->sprites[i].palette);
  }

  doomed->alloc->free(doomed);
}

const bitmap_t *wuss_toolsprites_get(const wuss_toolsprites_t *sprites,
                                     wuss_toolsprite_t         sprite)
{
  assert(sprite >= 0 && sprite < wuss_TOOLSPRITE__COUNT);

  return &sprites->sprites[sprite];
}
