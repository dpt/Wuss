/* wuss/choices.c -- persistent user choices */

#ifdef WUSS_APP

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/debug.h"
#include "base/utils.h"
#include "io/keyval.h"
#include "framebuf/pattern.h"
#include "io/path.h"
#include "wuss/component/error.h"
#include "wuss/wuss.h"

#include "pointer.h"
#include "tasks/tasks.h"

#include "choices.h"

/* ----------------------------------------------------------------------- */

typedef enum choices_kind
{
  CHOICES_BOOL,
  CHOICES_INT,
  CHOICES_DEPTH,
  CHOICES_STRING
}
choices_kind_t;

/* One key: where its value lives in choices_t and what it may hold. */
typedef struct choices_key
{
  const char    *key;
  size_t         offset;
  size_t         size; /* CHOICES_STRING: the buffer's size */
  choices_kind_t kind;
  int            min;  /* CHOICES_INT: the range */
  int            max;
  unsigned int   bit;  /* CHOICES_BOOL: the choices_FLAG_* bit */
}
choices_key_t;

#define CHOICES_B(k, b) \
  { k, offsetof(choices_t, flags), 0, CHOICES_BOOL, 0, 0, b }
#define CHOICES_I(k, m, lo, hi) \
  { k, offsetof(choices_t, m), 0, CHOICES_INT, lo, hi, 0 }
#define CHOICES_S(k, m) \
  { k, offsetof(choices_t, m), sizeof(((choices_t *) 0)->m), \
    CHOICES_STRING, 0, 0, 0 }

/* in the order they are written */
static const choices_key_t choices_keys[] =
{
  CHOICES_I("display.width",            res_width,         128, 8192),
  CHOICES_I("display.height",           res_height,        128, 8192),
  { "display.depth", offsetof(choices_t, depth), 0, CHOICES_DEPTH, 0, 0, 0 },
  CHOICES_I("display.scale",            scale,             0, 16),
  CHOICES_B("display.fullscreen",       choices_FLAG_FULLSCREEN),
  CHOICES_B("display.crt",              choices_FLAG_CRT),
  CHOICES_B("display.software_pointer", choices_FLAG_POINTER),
  CHOICES_B("mouse.swap_buttons",       choices_FLAG_SWAP_BUTTONS),
  CHOICES_B("mouse.reverse_scroll",     choices_FLAG_REVERSE_SCROLL),
  CHOICES_I("mouse.double_click_ms",    double_click_ms,   0, 65535),
  CHOICES_I("mouse.double_click_px",    double_click_px,   0, 65535),
  CHOICES_I("mouse.drag_threshold_px",  drag_threshold_px, 0, 65535),
  CHOICES_I("mouse.pointer_size",       pointer_size,      0,
            POINTER_NSIZES - 1),
  CHOICES_B("windows.solid_drags",      choices_FLAG_SOLID_DRAGS),
  CHOICES_B("windows.snap_edges",       choices_FLAG_SNAP_EDGES),
  CHOICES_B("windows.snap_safe_area",   choices_FLAG_SNAP_SAFE_AREA),
  CHOICES_S("desktop.theme",            theme),
  CHOICES_S("desktop.palette",          palette),
  CHOICES_S("desktop.font",             font),
  CHOICES_I("desktop.backdrop_fg",      backdrop_fg,       -1,
            wuss_SYSTEM_PALETTE_LENGTH - 1),
  CHOICES_I("desktop.backdrop_bg",      backdrop_bg,       0,
            wuss_SYSTEM_PALETTE_LENGTH - 1),
  CHOICES_I("desktop.backdrop_pattern", backdrop_pattern,  0,
            screen_PATTERN__LIMIT - 1),
  CHOICES_B("jottings.welcomed",        choices_FLAG_JOTTINGS_WELCOMED)
};

const choices_t choices_defaults =
{
  choices_FLAG_SOLID_DRAGS | choices_FLAG_SNAP_EDGES |
  choices_FLAG_SNAP_SAFE_AREA,
  640, 480, 4, 0,
  0, 0, 0, 1,
  "", "", "", -1, 0, 0
};

choices_t   g_choices;

static bool choices_use_file; /* set by choices_load */

/* ----------------------------------------------------------------------- */

const char *choices_file_path(const char *leaf)
{
  static char path[DPTLIB_MAXPATH];

  char        dir[DPTLIB_MAXPATH];
  int         n;

  if (!choices_use_file || !path_user_config("Wuss", dir, sizeof(dir)))
    return NULL;

  /* dir is already in host form, so join with the host separator */
#ifdef __riscos
  n = snprintf(path, sizeof(path), "%s.%s", dir, leaf);
#else
  n = snprintf(path, sizeof(path), "%s/%s", dir, leaf);
#endif
  if (n < 0 || (size_t) n >= sizeof(path))
    return NULL;

  return path;
}

/* The choices file's path, or NULL if there is no config directory. */
static const char *choices_path(void)
{
  return choices_file_path("Choices");
}

/* Parse value as kind into *out. Returns false if it is not one. */
static bool choices_parse(const choices_key_t *k,
                          const char          *value,
                          void                *out)
{
  char *end;
  long  l;

  switch (k->kind)
  {
  case CHOICES_BOOL:
    if (strcmp(value, "yes") == 0)
      *(unsigned int *) out |= k->bit;
    else if (strcmp(value, "no") == 0)
      *(unsigned int *) out &= ~k->bit;
    else
      return false;
    return true;

  case CHOICES_INT:
    l = strtol(value, &end, 10);
    if (end == value || *end != '\0' || l < k->min || l > k->max)
      return false;
    *(int *) out = (int) l;
    return true;

  case CHOICES_DEPTH:
    if (strcmp(value, "grey") == 0)
    {
      *(int *) out = app_DEPTH_GREY256;
      return true;
    }
    l = strtol(value, &end, 10);
    if (end == value || *end != '\0' ||
        (l != 1 && l != 2 && l != 4 && l != 8 && l != 15 && l != 16 &&
         l != 32))
      return false;
    *(int *) out = (int) l;
    return true;

  case CHOICES_STRING:
    if (strlen(value) >= k->size)
      return false;
    strcpy(out, value);
    return true;
  }

  return false;
}

/* Format the member at p as kind into buf. */
static void choices_format(const choices_key_t *k,
                           const void          *p,
                           char                *buf,
                           size_t               cap)
{
  switch (k->kind)
  {
  case CHOICES_BOOL:
    snprintf(buf, cap, "%s",
             (*(const unsigned int *) p & k->bit) ? "yes" : "no");
    break;

  case CHOICES_DEPTH:
    if (*(const int *) p == app_DEPTH_GREY256)
    {
      snprintf(buf, cap, "grey");
      break;
    }
    /* FALLTHROUGH */

  case CHOICES_INT:
    snprintf(buf, cap, "%d", *(const int *) p);
    break;

  case CHOICES_STRING:
    snprintf(buf, cap, "%s", (const char *) p);
    break;
  }
}

static bool choices_differs(const choices_key_t *k)
{
  const char *live;
  const char *def;

  live = (const char *) &g_choices + k->offset;
  def  = (const char *) &choices_defaults + k->offset;

  switch (k->kind)
  {
  case CHOICES_BOOL:   return ((*(const unsigned int *) live ^
                                *(const unsigned int *) def) & k->bit) != 0;
  case CHOICES_STRING: return strcmp(live, def) != 0;
  default:             return *(const int *) live != *(const int *) def;
  }
}

/* ----------------------------------------------------------------------- */

static result_t choices_pair(const char *key,
                             const char *value,
                             int         line,
                             void       *opaque)
{
  int i;

  NOT_USED(opaque);

  for (i = 0; i < (int) NELEMS(choices_keys); i++)
  {
    if (strcmp(choices_keys[i].key, key) != 0)
      continue;
    if (!choices_parse(&choices_keys[i], value,
                       (char *) &g_choices + choices_keys[i].offset))
      logf_warning("choices: line %d: bad value \"%s\" for %s", line, value,
                   key);
    return result_OK;
  }

  logf_warning("choices: line %d: unknown key \"%s\"", line, key);
  return result_OK;
}

static void choices_bad(int line, void *opaque)
{
  NOT_USED(opaque);

  logf_warning("choices: line %d: not a \"key = value\" pair", line);
}

void choices_load(bool use_file)
{
  const char *path;

  g_choices        = choices_defaults;
  choices_use_file = use_file;
  if (!use_file)
    return;

  path = choices_path();
  if (path == NULL)
    return;

  if (keyval_read(path, choices_pair, choices_bad, NULL) == result_OK)
    logf_info("choices: read \"%s\"", path);
}

result_t choices_save(void)
{
  static bool          reported;

  result_t             rc;
  const char          *path;
  char                 values[NELEMS(choices_keys)][128];
  char                 comments[NELEMS(choices_keys)][160];
  keyval_pair_t        pairs[NELEMS(choices_keys)];
  int                  npairs;
  int                  i;
  const choices_key_t *k;
  char                 def[128];
  char                 message[DPTLIB_MAXPATH + 32];

  if (!choices_use_file)
    return result_OK;

  path = choices_path();
  if (path == NULL)
  {
    rc = result_FILE_NOT_FOUND;
    goto failure;
  }

  npairs = 0;
  for (i = 0; i < (int) NELEMS(choices_keys); i++)
  {
    k = &choices_keys[i];
    if (!choices_differs(k))
      continue;

    choices_format(k, (const char *) &g_choices + k->offset,
                   values[npairs], sizeof(values[npairs]));
    choices_format(k, (const char *) &choices_defaults + k->offset,
                   def, sizeof(def));
    snprintf(comments[npairs], sizeof(comments[npairs]), "default: %s",
             def[0] != '\0' ? def : "(the theme's)");
    pairs[npairs].key     = k->key;
    pairs[npairs].value   = values[npairs];
    pairs[npairs].comment = comments[npairs];
    npairs++;
  }

  rc = keyval_write(path, "Wuss choices: only changed settings are listed",
                    pairs, npairs);
  if (rc != result_OK)
    goto failure;

  return result_OK;


failure:
  logf_error("choices: cannot save \"%s\" (%s)", path ? path : "(no path)",
             wuss_result_string(rc));
  if (!reported && g_tasks.wuss != NULL)
  {
    reported = true;
    snprintf(message, sizeof(message), "Cannot save choices to %s",
             path ? path : "the configuration directory");
    (void) wuss_error_report(g_tasks.wuss, NULL, "Choices", message,
                             wuss_ERROR_KIND_ERROR, wuss_ERROR_BUTTONS_OK,
                             NULL, NULL);
  }

  return rc;
}

void choices_reset(void)
{
  const char *path;

  g_choices = choices_defaults;
  if (!choices_use_file)
    return;

  path = choices_path();
  if (path != NULL)
    (void) remove(path);
}

#endif /* WUSS_APP */
