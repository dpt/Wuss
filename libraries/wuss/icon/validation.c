/* wuss/icon/validation.c -- writable validation rules */

#include <assert.h>
#include <stddef.h>

#include "base/utils.h"

#include "../core/types.h"

/* ----------------------------------------------------------------------- */

static const wuss_char_range_t digits[] =
{
  { '0', '9' }
};

static const wuss_char_range_t signed_digits[] =
{
  { '0', '9' },
  { '-', '-' }
};

static const wuss_char_range_t decimal_digits[] =
{
  { '0', '9' },
  { '-', '-' },
  { '.', '.' }
};

static const wuss_char_range_t hex_digits[] =
{
  { '0', '9' },
  { 'A', 'F' },
  { 'a', 'f' }
};

/* Indexed by -1 - wuss_VALIDATION_UNSIGNED etc. */
static const wuss_validation_t builtin[] =
{
  { digits,         NELEMS(digits),         wuss_VALIDATION_NONE, 0 },
  { signed_digits,  NELEMS(signed_digits),  wuss_VALIDATION_NONE, 0 },
  { decimal_digits, NELEMS(decimal_digits), wuss_VALIDATION_NONE, 0 },
  { hex_digits,     NELEMS(hex_digits),     wuss_VALIDATION_NONE, 0 }
};

/* ----------------------------------------------------------------------- */

static int is_control(unsigned long codepoint)
{
  return codepoint < 0x20 || (codepoint >= 0x7F && codepoint <= 0x9F);
}

result_t wuss_window_set_validation(wuss_window_t           *window,
                                    const wuss_validation_t *rules,
                                    int                      nrules)
{
  int i;
  int j;

  assert(window != NULL);
  assert(rules  != NULL || nrules == 0);

  if (nrules < 0)
    return result_BAD_ARG;

  for (i = 0; i < nrules; i++)
  {
    if (rules[i].nallow < 0 ||
        (rules[i].nallow > 0 && rules[i].allow == NULL))
      return result_BAD_ARG;

    if (rules[i].display != 0 &&
        (is_control(rules[i].display) || rules[i].display > 0x10FFFF))
      return result_BAD_ARG;

    for (j = 0; j < rules[i].nallow; j++)
      if (rules[i].allow[j].lo > rules[i].allow[j].hi)
        return result_BAD_ARG;
  }

  window->rules  = rules;
  window->nrules = nrules;

  return result_OK;
}

const wuss_validation_t *wuss__validation_rule(const wuss_window_t *window,
                                               int                  validation)
{
  if (validation < 0 && -validation <= (int) NELEMS(builtin))
    return &builtin[-1 - validation];

  if (validation > 0 && validation <= window->nrules)
    return &window->rules[validation - 1];

  return NULL;
}

int wuss__validation_allows(const wuss_validation_t *rule,
                            unsigned long            codepoint)
{
  int in;
  int i;

  if (rule == NULL)
    return 1;

  in = rule->nallow == 0;
  for (i = 0; i < rule->nallow && !in; i++)
    in = codepoint >= rule->allow[i].lo && codepoint <= rule->allow[i].hi;

  if (rule->flags & wuss_VALIDATION_INVERT)
    return !in;
  else
    return in;
}
