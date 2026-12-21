/* wuss/tasks/lettering/lettering-face.c -- Lettering's whole-face checks */

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include <limits.h>
#include <stdlib.h>

#include "base/utils.h"
#include "framebuf/bmfont.h"

#include "lettering-face.h"

/* ----------------------------------------------------------------------- */

#define LT_SPACES_MAX 8 /* codepoints of a glyph checked for a space */
#define LT_SLANT_ROWS 4 /* rows per pixel of slant: about 14 degrees */

int letteringface_inked(bmfont_t *font, int gid)
{
  int w, h;
  int x, y;

  bmfont_get_info(font, &w, &h, NULL, NULL);

  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++)
      if (bmfont_get_ink(font, gid, x, y))
        return 1;

  return 0;
}

int letteringface_cell_bottom(bmfont_t *font)
{
  int h;
  int ascent;
  int descent;

  bmfont_get_info(font, NULL, &h, &ascent, &descent);

  return (ascent < h) ? ascent + descent : h - 1;
}

int letteringface_cell_edit_fits(bmfont_t *font,
                                 int       left,
                                 int       top,
                                 int       right,
                                 int       bottom)
{
  int fw, fh;
  int ascent;
  int w, h;
  int cell_bottom;
  int newbottom;

  bmfont_get_info(font, &fw, &fh, &ascent, NULL);

  w = fw + left + right;
  h = fh + top + bottom;
  if (w < 3 || w > 32 || h < 2 || h + 1 > w * 3)
    return 0;

  if (ascent >= fh)
    return 1; /* no grid rows */

  /* the cell bottom moves with the top edge, and with the bottom edge too
   * when it is the last row */
  cell_bottom = letteringface_cell_bottom(font);
  newbottom   = cell_bottom + top;
  if (cell_bottom == fh - 1)
    newbottom += bottom;
  newbottom = MIN(newbottom, h - 1);

  return ascent + top >= 1 && ascent + top < newbottom;
}

/* ----- flip ----- */

/* swap two ink pixels of a glyph */
static void letteringface_swap_ink(bmfont_t *font,
                                   int       gid,
                                   int       x0,
                                   int       y0,
                                   int       x1,
                                   int       y1)
{
  int ink;

  ink = bmfont_get_ink(font, gid, x0, y0);
  bmfont_set_ink(font, gid, x0, y0, bmfont_get_ink(font, gid, x1, y1));
  bmfont_set_ink(font, gid, x1, y1, ink);
}

void letteringface_flip(bmfont_t *font, int gid, int vertical)
{
  int w, h;
  int span;
  int x, y;

  bmfont_get_info(font, &w, &h, NULL, NULL);

  if (!vertical)
  {
    span = MIN((int) bmfont_get_advance(font, gid), w);
    if (span <= 0)
      span = w;
    for (y = 0; y < h; y++)
      for (x = 0; x < span / 2; x++)
        letteringface_swap_ink(font, gid, x, y, span - 1 - x, y);
  }
  else
  {
    for (y = 0; y < h / 2; y++)
      for (x = 0; x < w; x++)
        letteringface_swap_ink(font, gid, x, y, x, h - 1 - y);
  }
}

/* ----- slant ----- */

/* how far slant moves row y right: a pixel per LT_SLANT_ROWS rows, with the
 * unmoved band centred on the baseline. Negative below it */
static int letteringface_slant_shift(int ascent, int y)
{
  int d;

  d = ascent - 1 - y + LT_SLANT_ROWS / 2;

  return (d >= 0) ? d / LT_SLANT_ROWS
                  : -((-d + LT_SLANT_ROWS - 1) / LT_SLANT_ROWS);
}

unsigned letteringface_slant(bmfont_t *font, int gid)
{
  unsigned char row[32]; /* bmfont cells are at most 32 wide */
  int           w, h;
  int           ascent;
  unsigned      edges;
  int           y;
  int           shift;
  int           x;

  bmfont_get_info(font, &w, &h, &ascent, NULL);

  /* refuse first if any ink would leave the cell */
  edges = 0;
  for (y = 0; y < h; y++)
  {
    shift = letteringface_slant_shift(ascent, y);
    for (x = 0; x < w; x++)
    {
      if (!bmfont_get_ink(font, gid, x, y))
        continue;
      if (x + shift < 0)
        edges |= LETTERINGFACE_EDGE_LEFT;
      else if (x + shift >= w)
        edges |= LETTERINGFACE_EDGE_RIGHT;
    }
  }
  if (edges)
    return edges;

  for (y = 0; y < h; y++)
  {
    shift = letteringface_slant_shift(ascent, y);
    if (shift == 0)
      continue;
    for (x = 0; x < w; x++)
      row[x] = (unsigned char) bmfont_get_ink(font, gid, x, y);
    for (x = 0; x < w; x++)
      bmfont_set_ink(font, gid, x, y,
                     (x - shift >= 0 && x - shift < w) ? row[x - shift] : 0);
  }

  return 0;
}

/* ----- spread ----- */

/* the matrix bits that copy ink across each edge: a column or row of the
 * 3 x 3 grid */
#define LT_SPREAD_LEFT   (bmfont_SPREAD(0, 0) | bmfont_SPREAD(0, 1) | \
                          bmfont_SPREAD(0, 2))
#define LT_SPREAD_TOP    (bmfont_SPREAD(0, 0) | bmfont_SPREAD(1, 0) | \
                          bmfont_SPREAD(2, 0))
#define LT_SPREAD_RIGHT  (bmfont_SPREAD(2, 0) | bmfont_SPREAD(2, 1) | \
                          bmfont_SPREAD(2, 2))
#define LT_SPREAD_BOTTOM (bmfont_SPREAD(0, 2) | bmfont_SPREAD(1, 2) | \
                          bmfont_SPREAD(2, 2))

unsigned letteringface_spread_edges(bmfont_t *font, int gid, unsigned matrix)
{
  int      w, h;
  unsigned edges;
  int      y;
  int      x;

  bmfont_get_info(font, &w, &h, NULL, NULL);

  /* ink on an edge crosses it if the matrix copies any way across it */
  edges = 0;
  for (y = 0; y < h; y++)
    for (x = 0; x < w; x++)
    {
      if (!bmfont_get_ink(font, gid, x, y))
        continue;
      if (x == 0 && (matrix & LT_SPREAD_LEFT))
        edges |= LETTERINGFACE_EDGE_LEFT;
      if (y == 0 && (matrix & LT_SPREAD_TOP))
        edges |= LETTERINGFACE_EDGE_TOP;
      if (x == w - 1 && (matrix & LT_SPREAD_RIGHT))
        edges |= LETTERINGFACE_EDGE_RIGHT;
      if (y == h - 1 && (matrix & LT_SPREAD_BOTTOM))
        edges |= LETTERINGFACE_EDGE_BOTTOM;
    }

  return edges;
}

/* ----- trim ----- */

int letteringface_trim_edges(bmfont_t *font, int edges[4])
{
  int fw, fh;
  int ascent;
  int count;
  int x0, y0, x1, y1;
  int adv;
  int gid;
  int y;
  int x;
  int w, h;
  int short_by;
  int give;

  bmfont_get_info(font, &fw, &fh, &ascent, NULL);
  count = bmfont_get_count(font);

  /* the ink's bounding box, inclusive, and the widest advance */
  x0  = fw;
  y0  = fh;
  x1  = -1;
  y1  = -1;
  adv = 0;
  for (gid = 0; gid < count; gid++)
  {
    adv = MAX(adv, (int) bmfont_get_advance(font, gid));
    for (y = 0; y < fh; y++)
      for (x = 0; x < fw; x++)
        if (bmfont_get_ink(font, gid, x, y))
        {
          x0 = MIN(x0, x);
          y0 = MIN(y0, y);
          x1 = MAX(x1, x);
          y1 = MAX(y1, y);
        }
  }

  edges[0] = (x1 < 0) ? 0 : x0;               /* no ink: keep the left */
  edges[1] = MIN(y0, ascent - 1);             /* baseline stays at 1+ */
  edges[2] = fw - MAX(x1 + 1, adv);           /* advances stay whole */
  edges[3] = fh - MAX(y1 + 1, ascent + 2);    /* a row below the baseline */

  /* the cell must stay 3+ wide and its height + 1 no more than 3x its width:
   * give columns back, at the right first */
  h        = fh - edges[1] - edges[3];
  w        = fw - edges[0] - edges[2];
  short_by = MAX(3, DIVIDE_ROUNDING_UP(h + 1, 3)) - w;
  if (short_by > 0)
  {
    give      = MIN(short_by, edges[2]);
    edges[2] -= give;
    edges[0] -= MIN(short_by - give, edges[0]);
  }

  return edges[0] || edges[1] || edges[2] || edges[3];
}

/* ----- compact ----- */

/* whether a codepoint is a space character, which needs no ink */
static int letteringface_is_space(unsigned long cp)
{
  return cp == 0x20 || cp == 0xA0 || cp == 0x1680 ||
         (cp >= 0x2000 && cp <= 0x200B) || cp == 0x202F || cp == 0x205F ||
         cp == 0x3000 || cp == 0xFEFF;
}

/* whether Compact keeps the glyph: it has ink or maps a space character */
static int letteringface_compact_keeps(bmfont_t *font, int gid)
{
  unsigned long cps[LT_SPACES_MAX];
  int           n;
  int           i;

  if (letteringface_inked(font, gid))
    return 1;

  /* ponytail: only the first few codepoints are checked; a blank glyph
   * with many codepoints and a space past them is discarded */
  n = MIN(bmfont_get_codepoints(font, gid, cps, LT_SPACES_MAX),
          LT_SPACES_MAX);
  for (i = 0; i < n; i++)
    if (letteringface_is_space(cps[i]))
      return 1;

  return 0;
}

/* a kept glyph and the key that Compact sorts it by */
typedef struct
{
  unsigned long key;
  int           gid;
}
letteringface_sortee_t;

/* lowest codepoint first; glyphs with none (ULONG_MAX) keep their order */
static int letteringface_sortee_compare(const void *va, const void *vb)
{
  const letteringface_sortee_t *a = va;
  const letteringface_sortee_t *b = vb;

  if (a->key != b->key)
    return (a->key < b->key) ? -1 : 1;
  return a->gid - b->gid;
}

/* Compact's sort key: the glyph's lowest codepoint, or ULONG_MAX if none */
static unsigned long letteringface_compact_key(bmfont_t *font, int gid)
{
  unsigned long cp;

  return (bmfont_get_codepoints(font, gid, &cp, 1) > 0) ? cp : ULONG_MAX;
}

int letteringface_compacts(bmfont_t *font, int *map)
{
  int                     count;
  letteringface_sortee_t *sortees;
  int                     changes;
  int                     n;
  unsigned long           prev;
  int                     gid;
  unsigned long           key;
  int                     i;

  count   = bmfont_get_count(font);
  sortees = NULL;
  if (map != NULL)
  {
    sortees = malloc((size_t) MAX(count, 1) * sizeof(*sortees));
    if (sortees == NULL)
      return -1;
  }

  /* nothing moves if the kept glyphs come first and are already sorted */
  changes = 0;
  n       = 0;
  prev    = 0;
  for (gid = 0; gid < count; gid++)
  {
    if (map != NULL)
      map[gid] = -1;
    if (!letteringface_compact_keeps(font, gid))
    {
      if (bmfont_get_codepoints(font, gid, NULL, 0) > 0)
        changes = 1;
      continue;
    }

    key = letteringface_compact_key(font, gid);
    if (n != gid || key < prev)
      changes = 1;
    prev = key;
    if (sortees != NULL)
    {
      sortees[n].key = key;
      sortees[n].gid = gid;
    }
    n++;
  }

  if (sortees != NULL)
  {
    qsort(sortees, (size_t) n, sizeof(*sortees),
          letteringface_sortee_compare);
    for (i = 0; i < n; i++)
      map[sortees[i].gid] = i;
    free(sortees);
  }

  return changes || count > MAX(1, DIVIDE_ROUNDING_UP(n, 32)) * 32;
}

/* ----- populate ----- */

int letteringface_populate_plan(bmfont_t     *font,
                                unsigned long base,
                                int           length,
                                int          *gids)
{
  int           count;
  int           next;
  int           i;
  unsigned long cp;
  int           gid;

  count = bmfont_get_count(font);

  /* new glyphs go after the last cell in use, so that they stay together */
  for (next = count; next > 0; next--)
    if (bmfont_get_codepoints(font, next - 1, NULL, 0) > 0 ||
        letteringface_inked(font, next - 1))
      break;

  for (i = 0; i < length; i++)
  {
    cp  = base + (unsigned long) i;
    gid = bmfont_lookup(font, cp);
    if (cp >= 0xD800 && cp <= 0xDFFF)
      gids[i] = -1; /* a surrogate is not a character */
    else if (gid < 0)
      gids[i] = next++;
    else
      gids[i] = letteringface_compact_keeps(font, gid) ? -1 : gid;
  }

  return MAX(count, next);
}

result_t letteringface_populate(bmfont_t *font, int gid, unsigned long cp)
{
  result_t rc;
  int      w, h;
  int      ascent;
  int      x, y;

  if (bmfont_lookup(font, cp) < 0)
  {
    rc = bmfont_set_codepoints(font, gid, &cp, 1);
    if (rc != result_OK)
      return rc;
  }

  bmfont_get_info(font, &w, &h, &ascent, NULL);
  bmfont_set_advance(font, gid, w - 1);
  if (letteringface_is_space(cp))
    return result_OK;

  /* the last column stays blank, as letter spacing */
  h = MIN(h, ascent);
  for (y = 0; y < h; y++)
    for (x = 0; x < w - 1; x++)
      if (x == 0 || x == w - 2 || y == 0 || y == h - 1)
        bmfont_set_ink(font, gid, x, y, 1);

  return result_OK;
}
