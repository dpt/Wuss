/* wuss/tasks/common/effectstack-apply.c -- run one effect of a stack */

/* This has no wuss dependency, so that it can be tested alone. */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bitmap.h"
#include "framebuf/effects.h"

#include "effectstack.h"

/* ----------------------------------------------------------------------- */

/* Return how many pixels away el reads from. */
static int effectstack_reach(const effectstack_element_t *el)
{
  switch (el->type)
  {
  case EFFECTSTACK_BLUR:
    return CLAMP(el->u.blur.amount, effects_blur_MIN_AMOUNT,
                 effects_blur_MAX_AMOUNT) - 1;

  case EFFECTSTACK_SHARPEN:
  case EFFECTSTACK_EDGES:
    return 1;

  case EFFECTSTACK_MEDIAN:
  case EFFECTSTACK_ERODE:
  case EFFECTSTACK_DILATE:
    return CLAMP(el->u.radius, effects_rank_MIN_RADIUS,
                 effects_rank_MAX_RADIUS);

  default:
    return 0;
  }
}

/* Run el over src with a border, reach pixels wide, of what lies beyond each
 * edge when src repeats. Then keep only the middle. */
static result_t effectstack_apply_wrapped(const effectstack_element_t *el,
                                          int                          reach,
                                          const bitmap_t              *src,
                                          bitmap_t                    *dst)
{
  result_t        rc;
  int             w, h;
  int             pw, ph;
  uint32_t       *pixels;
  int             x, y;
  int             sx, sy;
  const uint32_t *from;
  uint32_t       *to;
  bitmap_t        padded;

  w  = src->size.w;
  h  = src->size.h;
  pw = w + reach * 2;
  ph = h + reach * 2;

  pixels = malloc((size_t) pw * ph * sizeof(*pixels));
  if (pixels == NULL)
    return result_OOM;

  /* start each source position so that it is at 0 after reach steps */
  to = pixels;
  sy = (h - reach % h) % h;
  for (y = 0; y < ph; y++)
  {
    from = (const uint32_t *) ((const char *) src->base +
                               (ptrdiff_t) sy * src->rowbytes);
    sx   = (w - reach % w) % w;
    for (x = 0; x < pw; x++)
    {
      *to++ = from[sx];
      if (++sx == w)
        sx = 0;
    }
    if (++sy == h)
      sy = 0;
  }

  rc = bitmap_init(NULL, &padded, SIZE2D(pw, ph), src->format, pw * 4, NULL,
                   pixels);
  if (rc == result_OK)
    rc = effectstack_apply_element(el, 0, &padded, &padded);
  if (rc == result_OK)
    for (y = 0; y < h; y++)
      memcpy((char *) dst->base + (ptrdiff_t) y * dst->rowbytes,
             pixels + (size_t) (y + reach) * pw + reach,
             w * sizeof(*pixels));

  free(pixels);

  return rc;
}

result_t effectstack_apply_element(const effectstack_element_t *el,
                                   int                          wrap,
                                   const bitmap_t              *src,
                                   bitmap_t                    *dst)
{
  int reach;

  /* the other effects must not see a border, as some count the pixels */
  reach = wrap ? effectstack_reach(el) : 0;
  if (reach > 0)
    return effectstack_apply_wrapped(el, reach, src, dst);

  switch (el->type)
  {
  case EFFECTSTACK_CLEAR:
    return effects_clear_apply(src, dst, el->u.clear);

  case EFFECTSTACK_TONE:
    return effects_tonemap_apply(src, dst, el->u.tone);

  case EFFECTSTACK_GREY:
    return effects_grey_apply(src, dst);

  case EFFECTSTACK_BLUR:
    return effects_blur_apply(NULL, src, dst, el->u.blur.method,
                              el->u.blur.amount);

  case EFFECTSTACK_SHARPEN:
    return effects_sharpen_apply(NULL, src, dst);

  case EFFECTSTACK_EXPAND:
    return effects_expand_apply(src, dst, 0);

  case EFFECTSTACK_EQUALISE:
    return effects_equalise_apply(src, dst);

  case EFFECTSTACK_HUE:
    return effects_hue_apply(src, dst, el->u.hue.hue, el->u.hue.saturation,
                             el->u.hue.lightness);

  case EFFECTSTACK_INVERT:
    return effects_invert_apply(src, dst);

  case EFFECTSTACK_MEDIAN:
    return effects_rank_apply(NULL, src, dst, effects_rank_MEDIAN,
                              el->u.radius);

  case EFFECTSTACK_ERODE:
    return effects_rank_apply(NULL, src, dst, effects_rank_MINIMUM,
                              el->u.radius);

  case EFFECTSTACK_DILATE:
    return effects_rank_apply(NULL, src, dst, effects_rank_MAXIMUM,
                              el->u.radius);

  case EFFECTSTACK_EDGES:
    return effects_edges_apply(NULL, src, dst, el->u.strength);

  default:
    return result_BAD_ARG;
  }
}
