/* wuss/tasks/texturing/texturing-file.c -- texture graphs as JSON files */

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "datastruct/nodegraph.h"
#include "framebuf/colour.h"
#include "framebuf/colourspace.h"
#include "framebuf/effects.h"
#include "framebuf/pixelfmt.h"
#include "framebuf/tonemap.h"
#include "io/fileops.h"
#include "io/filetype.h"
#include "io/json.h"
#include "io/path.h"
#include "utils/array.h"

#include "texturing-file.h"

/* The file's "format" member, which tells it from other JSON. */
#define TEXTURING_FILE_FORMAT "wuss-texture"

/* Where the furthest node may be: the node view's document, less a node. */
#define TEXTURING_FILE_MAX_X 912
#define TEXTURING_FILE_MAX_Y 748

/* The names that files use. They are fixed, whatever the app's labels say. */

/* in EFFECTSTACK_* order */
static const char *const texturing_effect_names[EFFECTSTACK__LIMIT] =
{
  "Clear", "Tone", "Grey", "Blur", "Sharpen", "Expand", "Equalise", "Hue",
  "Invert", "Median", "Erode", "Dilate", "Edges"
};

/* in effects_blur_* order */
static const char *const texturing_blur_names[] = { "Box", "Gaussian" };

/* in colourspace_BLEND_* order */
static const char *const texturing_blend_names[colourspace_BLEND__COUNT] =
{
  "RGB", "Linear RGB", "HSV", "HSL", "OKLab"
};

/* A tone map's channels. A file has "RGB" or the three that follow it. */
static const struct
{
  const char        *name;
  tonemap_channels_t channels;
}
texturing_channels[] =
{
  { "RGB",   tonemap_CHANNEL_RGB   },
  { "Red",   tonemap_CHANNEL_RED   },
  { "Green", tonemap_CHANNEL_GREEN },
  { "Blue",  tonemap_CHANNEL_BLUE  },
  { "Alpha", tonemap_CHANNEL_ALPHA }
};

/* ----------------------------------------------------------------------- */

static const char texturing_base64[] =
  "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/* No string that is written needs escapes: all are this file's names, the
 * kinds', parameters' and schemes' or formulae that compile. */

static void texturing_write_params(FILE *f, const texturing_node_t *n)
{
  const confdlg_row_t *row;
  int                  i;
  int                  value;

  fprintf(f, ",\n      \"params\": {");
  for (i = 0; i < TEXTURING_NPARAMS; i++)
  {
    row = &texturing_rows[n->kind][i];
    if (row->label == NULL)
      break;

    value = n->params[row->offset / sizeof(int)];
    fprintf(f, "%s \"%s\": ", i > 0 ? "," : "", row->label);
    if (row->strings != NULL)
      fprintf(f, "\"%s\"", row->strings[value - row->min]);
    else
      fprintf(f, "%d", value);
  }
  fprintf(f, " }");
}

static void texturing_write_colour(FILE *f, const colour_t *c)
{
  unsigned int r, g, b;

  colour_get_rgb(c, &r, &g, &b);
  fprintf(f, "\"#%02X%02X%02X%02X\"", r, g, b, colour_get_alpha(c));
}

static void texturing_write_ramp(FILE *f, const texturing_node_t *n)
{
  int i;

  fprintf(f, ",\n      \"blend\": \"%s\",\n      \"stops\": [",
          texturing_blend_names[n->blend]);
  for (i = 0; i < n->nstops; i++)
  {
    fprintf(f, "%s\n        { \"pos\": %u, \"colour\": ", i > 0 ? "," : "",
            n->stops[i].pos);
    texturing_write_colour(f, &n->stops[i].colour);
    fprintf(f, " }");
  }
  fprintf(f, "\n      ]");
}

/* ponytail: the pixels as they are, 256KiB a picture; pack them if files get
 * too big to handle */
static void texturing_write_picture(FILE *f, const texturing_node_t *n)
{
  pixelfmt_rgba8888_t px;
  unsigned int        rgb;
  int                 i;

  if (!n->params[0])
    return; /* nothing loaded */

  /* a pixel's three bytes are just four digits */
  fprintf(f, ",\n      \"image\": \"");
  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    px  = n->out.image[i];
    rgb = (unsigned int) (PIXELFMT_Rxxx8888(px) << 16 |
                          PIXELFMT_xGxx8888(px) << 8 | PIXELFMT_xxBx8888(px));
    fputc(texturing_base64[rgb >> 18], f);
    fputc(texturing_base64[rgb >> 12 & 63], f);
    fputc(texturing_base64[rgb >> 6 & 63], f);
    fputc(texturing_base64[rgb & 63], f);
  }
  fputc('"', f);
}

static void texturing_write_tone(FILE *f, const tonemap_t *map)
{
  int            sync;
  size_t         i;
  int            colour;
  tonemap_spec_t spec;

  sync = tonemap_rgb_in_sync(map);
  for (i = 0; i < NELEMS(texturing_channels); i++)
  {
    if (texturing_channels[i].channels == tonemap_CHANNEL_ALPHA)
    {
      if (!tonemap_has_alpha(map))
        continue;
    }
    else
    {
      colour = texturing_channels[i].channels != tonemap_CHANNEL_RGB;
      if (colour == sync)
        continue;
    }

    tonemap_get_values(map, texturing_channels[i].channels, &spec);
    fprintf(f, ",\n          \"%s\": { \"gamma\": %d, \"brightness\": %d, "
            "\"contrast\": %d,\n            \"mid\": %d, \"bias\": %d, "
            "\"gain\": %d, \"invert\": %s, \"reflect\": %s }",
            texturing_channels[i].name, spec.gamma, spec.brightness,
            spec.contrast, spec.midd, spec.bias, spec.gain,
            spec.flags & tonemap_FLAG_INVERT ? "true" : "false",
            spec.flags & tonemap_FLAG_REFLECT ? "true" : "false");
  }
}

static void texturing_write_effects(FILE                          *f,
                                    const texturing_effect_list_t *list)
{
  const effectstack_element_t *el;
  int                          i;

  fprintf(f, ",\n      \"level\": %d,\n      \"effects\": [", list->level);
  for (i = 0; i < list->nelements; i++)
  {
    el = &list->elements[i];
    fprintf(f, "%s\n        { \"effect\": \"%s\"", i > 0 ? "," : "",
            texturing_effect_names[el->type]);
    if (el->type == EFFECTSTACK_CLEAR)
    {
      fprintf(f, ", \"colour\": ");
      texturing_write_colour(f, &el->u.clear);
    }
    else if (el->type == EFFECTSTACK_BLUR)
    {
      fprintf(f, ", \"method\": \"%s\", \"amount\": %d",
              texturing_blur_names[el->u.blur.method], el->u.blur.amount);
    }
    else if (el->type == EFFECTSTACK_TONE)
    {
      texturing_write_tone(f, el->u.tone);
    }
    else if (el->type == EFFECTSTACK_HUE)
    {
      fprintf(f, ", \"hue\": %d, \"saturation\": %d, \"lightness\": %d",
              el->u.hue.hue, el->u.hue.saturation, el->u.hue.lightness);
    }
    else if (el->type == EFFECTSTACK_MEDIAN ||
             el->type == EFFECTSTACK_ERODE ||
             el->type == EFFECTSTACK_DILATE)
    {
      fprintf(f, ", \"radius\": %d", el->u.radius);
    }
    else if (el->type == EFFECTSTACK_EDGES)
    {
      fprintf(f, ", \"strength\": %d", el->u.strength);
    }
    fprintf(f, " }");
  }
  fprintf(f, "%s]", list->nelements > 0 ? "\n      " : "");
}

/* The node's place in the graph from 1, its id in the file. */
static int texturing_node_id(nodegraph_t *graph, nodegraph_node_t node)
{
  nodegraph_node_t n;
  int              id;

  id = 1;
  for (n = nodegraph_next(graph, nodegraph_NONE); n != node;
       n = nodegraph_next(graph, n))
    id++;
  return id;
}

static void texturing_write_node(FILE                       *f,
                                 nodegraph_t                *graph,
                                 nodegraph_node_t            node,
                                 int                         id,
                                 texturing_effects_get_fn_t *get)
{
  const texturing_node_t *n;
  int                     x, y;
  texturing_effect_list_t list;
  int                     ninputs;
  int                     i;
  nodegraph_node_t        source;

  n = texturing_node(graph, node);
  (void) nodegraph_get_pos(graph, node, &x, &y);

  fprintf(f, "%s\n    { \"id\": %d, \"kind\": \"%s\", \"x\": %d, \"y\": %d",
          id > 1 ? "," : "", id, texturing_node_names[n->kind], x, y);
  if (n->muted)
    fprintf(f, ", \"muted\": true");

  if (n->kind < TEXTURING_NCONFS)
  {
    texturing_write_params(f, n);
  }
  else if (n->kind == TEXTURING_NODE_COLOURS)
  {
    fprintf(f, ",\n      \"scheme\": \"%s\"",
            texturing_schemes[n->params[0]].name);
  }
  else if (n->kind == TEXTURING_NODE_SEED)
  {
    fprintf(f, ",\n      \"seed\": %u", (unsigned int) n->params[0]);
  }
  else if (n->kind == TEXTURING_NODE_RAMP)
  {
    texturing_write_ramp(f, n);
  }
  else if (n->kind == TEXTURING_NODE_PICTURE)
  {
    texturing_write_picture(f, n);
  }
  else if (n->kind == TEXTURING_NODE_EXPRESSION)
  {
    fprintf(f, ",\n      \"formula\": \"%s\"", n->formula);
  }
  else if (n->kind == TEXTURING_NODE_EFFECTS && n->client != NULL)
  {
    get(n->client, &list);
    texturing_write_effects(f, &list);
  }

  ninputs = nodegraph_class(graph, node)->ninputs;
  if (ninputs > 0)
  {
    fprintf(f, ",\n      \"inputs\": [");
    for (i = 0; i < ninputs; i++)
    {
      source = nodegraph_source(graph, node, i);
      fprintf(f, "%s", i > 0 ? ", " : "");
      if (source == nodegraph_NONE)
        fprintf(f, "null");
      else
        fprintf(f, "%d", texturing_node_id(graph, source));
    }
    fprintf(f, "]");
  }
  fprintf(f, " }");
}

result_t texturing_save(nodegraph_t                *graph,
                        texturing_effects_get_fn_t *get,
                        const char                 *path)
{
  result_t         rc;
  char             tmp[DPTLIB_MAXPATH];
  int              len;
  FILE            *f;
  nodegraph_node_t n;
  int              id;
  long             size;

  /* beside the file, then moved over it */
  len = snprintf(tmp, sizeof(tmp), "%s~", path);
  if (len < 0 || (size_t) len >= sizeof(tmp))
    return result_BUFFER_OVERFLOW;

  f = fopen(tmp, "wb");
  if (f == NULL)
    return result_FOPEN_FAILED;

  fprintf(f, "{\n  \"format\": \"" TEXTURING_FILE_FORMAT "\",\n"
          "  \"version\": %d,\n  \"nodes\": [", TEXTURING_FILE_VERSION);
  id = 0;
  for (n = nodegraph_next(graph, nodegraph_NONE); n != nodegraph_NONE;
       n = nodegraph_next(graph, n))
    texturing_write_node(f, graph, n, ++id, get);
  fprintf(f, "\n  ]\n}\n");

  rc   = result_OK;
  size = ftell(f);
  if (id > TEXTURING_FILE_MAX_NODES || size > TEXTURING_FILE_MAX_BYTES)
    rc = result_TOO_BIG;
  if (size < 0 || ferror(f))
    rc = result_FOPEN_FAILED;
  if (fclose(f) != 0)
    rc = result_FOPEN_FAILED;

  if (rc != result_OK)
  {
    (void) remove(tmp);
    return rc;
  }

  rc = fileops_replace(tmp, path);
  if (rc != result_OK)
    return rc;

  return filetype_set(path, filetype_from_riscos(filetype_RISCOS_TEXTURE));
}

/* ----------------------------------------------------------------------- */

/* These read node or effect "object" of the file. */

static result_t texturing_read_params(const json_t *j,
                                      int           object,
                                      int           kind,
                                      int           params[TEXTURING_NPARAMS])
{
  result_t             rc;
  int                  from;
  const confdlg_row_t *row;
  int                 *param;
  int                  i;

  from = json_member(j, object, "params");
  if (from != json_NONE && j->values[from].type != json_OBJECT)
    return result_PARSE_ERROR;

  for (i = 0; i < TEXTURING_NPARAMS; i++)
  {
    row = &texturing_rows[kind][i];
    if (row->label == NULL)
      break;

    param = &params[row->offset / sizeof(int)];
    if (row->strings != NULL)
    {
      /* every such row starts at 0 */
      rc = json_choice(j, from, row->label, row->strings, row->max + 1, param);
    }
    else
    {
      rc = json_int(j, from, row->label, row->min, row->max, param);
      if (rc == result_OK && row->step > 0 &&
          (*param - row->min) % row->step != 0)
        rc = result_PARSE_ERROR;
    }
    if (rc != result_OK)
      return rc;
  }
  return result_OK;
}

/* "#RRGGBBAA", which must be there. */
static result_t texturing_read_colour(const json_t *j,
                                      int           object,
                                      colour_t     *colour)
{
  const char   *s;
  unsigned long v;

  s = json_text(j, json_member(j, object, "colour"));
  if (s == NULL || s[0] != '#' || strlen(s) != 9 ||
      strspn(s + 1, "0123456789ABCDEFabcdef") != 8)
    return result_PARSE_ERROR;

  v       = strtoul(s + 1, NULL, 16);
  *colour = colour_rgba(v >> 24 & 0xFF, v >> 16 & 0xFF, v >> 8 & 0xFF,
                        v & 0xFF);
  return result_OK;
}

/* A Ramp's blend and its stops, one or more in order of position. */
static result_t texturing_read_ramp(const json_t     *j,
                                    int               object,
                                    texturing_node_t *n)
{
  result_t rc;
  int      blend;
  int      i;
  int      pos;
  int      count;

  blend = n->blend;
  rc = json_choice(j, object, "blend", texturing_blend_names,
                   NELEMS(texturing_blend_names), &blend);
  if (rc != result_OK)
    return rc;
  n->blend = (colourspace_blend_t) blend;

  rc = json_array(j, object, "stops", &i);
  if (rc != result_OK)
    return rc;

  pos = 0;
  for (count = 0; i != json_NONE; i = j->values[i].next, count++)
  {
    if (count == TEXTURING_RAMP_MAX_STOPS)
      return result_PARSE_ERROR;
    rc = json_int(j, i, "pos", pos, 255, &pos); /* never before the last */
    if (rc == result_OK)
      rc = texturing_read_colour(j, i, &n->stops[count].colour);
    if (rc != result_OK)
      return rc;
    n->stops[count].pos = (unsigned int) pos;
  }
  if (count == 0)
    return result_PARSE_ERROR;
  n->nstops = count;
  return result_OK;
}

/* A Picture's pixels, if it has any: see texturing_write_picture. */
static result_t texturing_read_picture(const json_t     *j,
                                       int               object,
                                       texturing_node_t *n)
{
  int           i;
  const char   *s;
  unsigned char values[256];
  unsigned int  a, b, c, d;
  unsigned int  rgb;

  i = json_member(j, object, "image");
  if (i == json_NONE)
    return result_OK;
  s = json_text(j, i);
  if (s == NULL || strlen(s) != (size_t) TEXTURING_NPIXELS * 4)
    return result_PARSE_ERROR;

  memset(values, 0xFF, sizeof(values));
  for (i = 0; i < 64; i++)
    values[(unsigned char) texturing_base64[i]] = (unsigned char) i;

  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    a = values[(unsigned char) *s++];
    b = values[(unsigned char) *s++];
    c = values[(unsigned char) *s++];
    d = values[(unsigned char) *s++];
    if ((a | b | c | d) > 63)
      return result_PARSE_ERROR;
    rgb = a << 18 | b << 12 | c << 6 | d;
    n->out.image[i] = (pixelfmt_rgba8888_t)
      PIXELFMT_MAKE_RGBA8888(rgb >> 16, rgb >> 8 & 0xFF, rgb & 0xFF, 255);
  }

  n->params[0] = 1;
  return result_OK;
}

/* An Expression's formula, if the file has one. */
static result_t texturing_read_formula(const json_t     *j,
                                       int               object,
                                       texturing_node_t *n)
{
  int         i;
  const char *s;

  i = json_member(j, object, "formula");
  if (i == json_NONE)
    return result_OK;
  s = json_text(j, i);
  if (s == NULL)
    return result_PARSE_ERROR;
  return texturing_formula_set(n, s, NULL);
}

static result_t texturing_read_tone(const json_t *j,
                                    int           object,
                                    tonemap_t    *map)
{
  result_t       rc;
  size_t         i;
  int            from;
  tonemap_spec_t spec;
  int            invert, reflect;

  for (i = 0; i < NELEMS(texturing_channels); i++)
  {
    from = json_member(j, object, texturing_channels[i].name);
    if (from == json_NONE)
      continue;
    if (j->values[from].type != json_OBJECT)
      return result_PARSE_ERROR;

    /* what the map has now is no change */
    tonemap_get_values(map, texturing_channels[i].channels, &spec);
    invert  = 0;
    reflect = 0;
    rc = json_int(j, from, "gamma", 10, 290, &spec.gamma);
    if (rc == result_OK)
      rc = json_int(j, from, "brightness", 0, 200, &spec.brightness);
    if (rc == result_OK)
      rc = json_int(j, from, "contrast", 0, 200, &spec.contrast);
    if (rc == result_OK)
      rc = json_int(j, from, "mid", 0, 100, &spec.midd);
    if (rc == result_OK)
      rc = json_int(j, from, "bias", 0, 100, &spec.bias);
    if (rc == result_OK)
      rc = json_int(j, from, "gain", 0, 100, &spec.gain);
    if (rc == result_OK)
      rc = json_bool(j, from, "invert", &invert);
    if (rc == result_OK)
      rc = json_bool(j, from, "reflect", &reflect);
    if (rc != result_OK)
      return rc;

    spec.flags = (invert ? tonemap_FLAG_INVERT : 0) |
                 (reflect ? tonemap_FLAG_REFLECT : 0);
    tonemap_set(map, texturing_channels[i].channels, &spec);
  }
  return result_OK;
}

static result_t texturing_read_effect(const json_t          *j,
                                      int                    object,
                                      effectstack_element_t *el)
{
  result_t rc;
  int      type;
  int      method;

  type = -1;
  rc = json_choice(j, object, "effect", texturing_effect_names,
                   NELEMS(texturing_effect_names), &type);
  if (rc != result_OK)
    return rc;

  el->type = (effectstack_type_t) type;
  switch (type)
  {
  case -1:
    return result_PARSE_ERROR; /* it has no "effect" */

  case EFFECTSTACK_CLEAR:
    return texturing_read_colour(j, object, &el->u.clear);

  case EFFECTSTACK_BLUR:
    method            = effects_blur_BOX;
    el->u.blur.amount = effects_blur_MIN_AMOUNT;
    rc = json_choice(j, object, "method", texturing_blur_names,
                     NELEMS(texturing_blur_names), &method);
    if (rc == result_OK)
      rc = json_int(j, object, "amount", effects_blur_MIN_AMOUNT,
                    effects_blur_MAX_AMOUNT, &el->u.blur.amount);
    el->u.blur.method = (effects_blur_method_t) method;
    return rc;

  case EFFECTSTACK_TONE:
    el->u.tone = tonemap_create(NULL);
    if (el->u.tone == NULL)
      return result_OOM;
    rc = texturing_read_tone(j, object, el->u.tone);
    if (rc != result_OK)
      tonemap_destroy(el->u.tone);
    return rc;

  case EFFECTSTACK_HUE:
    el->u.hue.hue        = 0;
    el->u.hue.saturation = 100;
    el->u.hue.lightness  = 0;
    rc = json_int(j, object, "hue", -180, 180, &el->u.hue.hue);
    if (rc == result_OK)
      rc = json_int(j, object, "saturation", 0, effects_hue_MAX_SATURATION,
                    &el->u.hue.saturation);
    if (rc == result_OK)
      rc = json_int(j, object, "lightness", -100, 100, &el->u.hue.lightness);
    return rc;

  case EFFECTSTACK_MEDIAN:
  case EFFECTSTACK_ERODE:
  case EFFECTSTACK_DILATE:
    el->u.radius = effects_rank_MIN_RADIUS;
    return json_int(j, object, "radius", effects_rank_MIN_RADIUS,
                    effects_rank_MAX_RADIUS, &el->u.radius);

  case EFFECTSTACK_EDGES:
    el->u.strength = 100;
    return json_int(j, object, "strength", 0, effects_edges_MAX_STRENGTH,
                    &el->u.strength);

  default:
    return result_OK;
  }
}

/* Give Effects node n the stack in object, by way of set. */
static result_t texturing_read_effects(const json_t               *j,
                                       int                         object,
                                       nodegraph_t                *graph,
                                       nodegraph_node_t            n,
                                       texturing_effects_set_fn_t *set,
                                       void                       *opaque)
{
  result_t                rc;
  texturing_effect_list_t list;
  int                     allocated;
  int                     i;

  list.elements  = NULL;
  list.nelements = 0;
  list.level     = 100;
  allocated      = 0;

  rc = json_int(j, object, "level", EFFECTSTACK_LEVEL_MIN,
                EFFECTSTACK_LEVEL_MAX, &list.level);
  if (rc == result_OK)
    rc = json_array(j, object, "effects", &i);
  if (rc != result_OK)
    return rc;

  for (; i != json_NONE; i = j->values[i].next)
  {
    if (array_grow((void **) &list.elements, sizeof(list.elements[0]),
                   list.nelements, &allocated, 1, 8))
      rc = result_OOM;
    else
      rc = texturing_read_effect(j, i, &list.elements[list.nelements]);
    if (rc != result_OK)
      goto exit;
    list.nelements++;
  }

  rc = set(opaque, graph, n, &list);

exit:
  for (i = 0; i < list.nelements; i++)
    if (list.elements[i].type == EFFECTSTACK_TONE)
      tonemap_destroy(list.elements[i].u.tone);
  free(list.elements);
  return rc;
}

/* Add the node in object to graph, unlinked. */
static result_t texturing_read_node(const json_t               *j,
                                    int                         object,
                                    nodegraph_t                *graph,
                                    const texturing_ctx_t      *ctx,
                                    texturing_effects_set_fn_t *set,
                                    void                       *opaque,
                                    nodegraph_node_t           *node)
{
  result_t          rc;
  int               kind;
  int               x, y;
  int               muted;
  int               params[TEXTURING_NPARAMS];
  double            seed;
  const char       *names[TEXTURING_NSCHEMES];
  int               i;
  texturing_node_t *n;

  kind  = -1;
  x     = 0;
  y     = 0;
  muted = 0;
  rc = json_choice(j, object, "kind", (const char *const *) texturing_node_names,
                   TEXTURING_NNODES, &kind);
  if (rc == result_OK && kind < 0)
    rc = result_PARSE_ERROR;
  if (rc == result_OK)
    rc = json_int(j, object, "x", INT_MIN, INT_MAX, &x);
  if (rc == result_OK)
    rc = json_int(j, object, "y", INT_MIN, INT_MAX, &y);
  if (rc == result_OK)
    rc = json_bool(j, object, "muted", &muted);
  if (rc != result_OK)
    return rc;

  /* a node put out of reach by hand is no reason to lose the graph */
  x = CLAMP(x, 0, TEXTURING_FILE_MAX_X);
  y = CLAMP(y, 0, TEXTURING_FILE_MAX_Y);

  memcpy(params, texturing_defaults[kind], sizeof(params));
  if (kind < TEXTURING_NCONFS)
  {
    rc = texturing_read_params(j, object, kind, params);
  }
  else if (kind == TEXTURING_NODE_COLOURS)
  {
    for (i = 0; i < TEXTURING_NSCHEMES; i++)
      names[i] = texturing_schemes[i].name;
    rc = json_choice(j, object, "scheme", names, TEXTURING_NSCHEMES,
                     &params[0]);
  }
  else if (kind == TEXTURING_NODE_SEED)
  {
    seed      = (uint32_t) params[0];
    rc        = json_whole(j, object, "seed", 0.0, 4294967295.0, &seed);
    params[0] = (int) (uint32_t) seed;
  }
  if (rc != result_OK)
    return rc;

  rc = texturing_node_add(graph, ctx, kind, params, x, y, node);
  if (rc != result_OK)
    return rc;

  n        = texturing_node(graph, *node);
  n->muted = muted && texturing_can_mute(kind);
  if (kind == TEXTURING_NODE_RAMP)
    return texturing_read_ramp(j, object, n);
  if (kind == TEXTURING_NODE_PICTURE)
    return texturing_read_picture(j, object, n);
  if (kind == TEXTURING_NODE_EXPRESSION)
    return texturing_read_formula(j, object, n);
  if (kind == TEXTURING_NODE_EFFECTS)
    return texturing_read_effects(j, object, graph, *node, set, opaque);
  return result_OK;
}

/* Link the inputs of node, object in the file, to the nodes with their ids.
 * The graph itself turns away links of unlike types and loops. */
static result_t texturing_read_links(const json_t           *j,
                                     int                     object,
                                     nodegraph_t            *graph,
                                     nodegraph_node_t        node,
                                     const int              *ids,
                                     const nodegraph_node_t *nodes,
                                     int                     nnodes)
{
  result_t            rc;
  int                 i;
  int                 input;
  const json_value_t *value;
  int                 k;

  rc = json_array(j, object, "inputs", &i);
  if (rc != result_OK)
    return rc;

  for (input = 0; i != json_NONE; i = value->next, input++)
  {
    value = &j->values[i];
    if (input >= nodegraph_class(graph, node)->ninputs)
      return result_PARSE_ERROR;
    if (value->type == json_NULL)
      continue;
    if (value->type != json_NUMBER)
      return result_PARSE_ERROR;

    for (k = 0; k < nnodes; k++)
      if (ids[k] == value->number)
        break;
    if (k == nnodes)
      return result_PARSE_ERROR;

    rc = nodegraph_link(graph, nodes[k], node, input);
    if (rc != result_OK)
      return rc == result_OOM ? rc : result_PARSE_ERROR;
  }
  return result_OK;
}

/* Fill graph from the file's root. */
static result_t texturing_read_graph(const json_t               *j,
                                     int                         root,
                                     nodegraph_t                *graph,
                                     const texturing_ctx_t      *ctx,
                                     texturing_effects_set_fn_t *set,
                                     void                       *opaque)
{
  result_t          rc;
  const char       *format;
  int               version;
  int               first;
  int               i;
  int               k;
  int               nnodes;
  int               noutputs;
  int              *ids;
  nodegraph_node_t *nodes;

  format  = json_text(j, json_member(j, root, "format"));
  version = 0;
  rc      = json_int(j, root, "version", 1, TEXTURING_FILE_VERSION, &version);
  if (rc != result_OK)
    return rc;
  if (format == NULL || strcmp(format, TEXTURING_FILE_FORMAT) != 0 ||
      version == 0)
    return result_PARSE_ERROR;

  rc = json_array(j, root, "nodes", &first);
  if (rc != result_OK)
    return rc;
  nnodes = 0;
  for (i = first; i != json_NONE; i = j->values[i].next)
    nnodes++;
  if (nnodes == 0)
    return result_PARSE_ERROR;
  if (nnodes > TEXTURING_FILE_MAX_NODES)
    return result_TOO_BIG;

  ids   = malloc((size_t) nnodes * sizeof(*ids));
  nodes = malloc((size_t) nnodes * sizeof(*nodes));
  if (ids == NULL || nodes == NULL)
  {
    rc = result_OOM;
    goto exit;
  }

  noutputs = 0;
  nnodes   = 0;
  for (i = first; i != json_NONE; i = j->values[i].next)
  {
    ids[nnodes] = 0;
    rc = json_int(j, i, "id", 1, INT_MAX, &ids[nnodes]);
    for (k = 0; k < nnodes; k++)
      if (ids[k] == ids[nnodes])
        rc = result_PARSE_ERROR;
    if (rc == result_OK && ids[nnodes] == 0)
      rc = result_PARSE_ERROR;
    if (rc == result_OK)
      rc = texturing_read_node(j, i, graph, ctx, set, opaque, &nodes[nnodes]);
    if (rc != result_OK)
      goto exit;

    noutputs += texturing_node(graph, nodes[nnodes])->kind ==
                TEXTURING_NODE_OUTPUT;
    nnodes++;
  }
  if (noutputs != 1)
  {
    rc = result_PARSE_ERROR;
    goto exit;
  }

  for (i = first, k = 0; i != json_NONE; i = j->values[i].next, k++)
  {
    rc = texturing_read_links(j, i, graph, nodes[k], ids, nodes, nnodes);
    if (rc != result_OK)
      goto exit;
  }

exit:
  free(nodes);
  free(ids);
  return rc;
}

result_t texturing_load(const char                 *path,
                        const texturing_ctx_t      *ctx,
                        texturing_effects_set_fn_t *set,
                        void                       *opaque,
                        nodegraph_t               **graph)
{
  result_t rc;
  void    *data;
  size_t   size;
  json_t   j;

  *graph = NULL;

  rc = fileops_load(path, TEXTURING_FILE_MAX_BYTES, &data, &size);
  if (rc != result_OK)
    return rc;

  rc = json_parse(&j, data, size);
  if (rc == result_OK)
    rc = nodegraph_create(NULL, graph);
  if (rc == result_OK)
    rc = texturing_read_graph(&j, 0, *graph, ctx, set, opaque);
  if (rc != result_OK && *graph != NULL)
  {
    nodegraph_destroy(*graph);
    *graph = NULL;
  }

  json_free(&j);
  free(data);
  return rc;
}
