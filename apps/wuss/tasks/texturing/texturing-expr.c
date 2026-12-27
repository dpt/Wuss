/* wuss/tasks/texturing/texturing-expr.c -- formulae run over a tile */

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/result.h"
#include "base/utils.h"
#include "utils/fxp.h"
#include "utils/rng.h"

#include "texturing-expr.h"
#include "texturing-gen.h"

/* Most cells across the tile in noise(). */
#define EXPR_MAX_CELLS 256

enum
{
  EXPR_NUMBER,
  EXPR_X,
  EXPR_Y,
  EXPR_A,
  EXPR_B,
  EXPR_NEGATE,
  EXPR_ADD,
  EXPR_SUBTRACT,
  EXPR_MULTIPLY,
  EXPR_DIVIDE,
  EXPR_POWER,
  EXPR_SIN,
  EXPR_COS,
  EXPR_SQRT,
  EXPR_ABS,
  EXPR_INT,
  EXPR_FRAC,
  EXPR_MIN,
  EXPR_MAX,
  EXPR_MOD,
  EXPR_NOISE,
  EXPR_IF
};

/* The names a formula may use. Variables take no arguments. */
static const struct
{
  const char *name;
  int         nargs;
  int         code;
}
texturing_expr_functions[] =
{
  { "x",     0, EXPR_X     },
  { "y",     0, EXPR_Y     },
  { "a",     0, EXPR_A     },
  { "b",     0, EXPR_B     },
  { "sin",   1, EXPR_SIN   }, /* of an angle in turns */
  { "cos",   1, EXPR_COS   },
  { "sqrt",  1, EXPR_SQRT  },
  { "abs",   1, EXPR_ABS   },
  { "int",   1, EXPR_INT   }, /* rounded down */
  { "frac",  1, EXPR_FRAC  }, /* what int leaves */
  { "min",   2, EXPR_MIN   },
  { "max",   2, EXPR_MAX   },
  { "mod",   2, EXPR_MOD   }, /* with the sign of the second */
  { "noise", 3, EXPR_NOISE }, /* at u, v, of n cells across the tile */
  { "if",    3, EXPR_IF    }  /* the second if the first > 0, or the third */
};

/* ----------------------------------------------------------------------- */

typedef struct texturing_parser
{
  const char       *at; /* the next character, never a space */
  texturing_expr_t *expr;
}
texturing_parser_t;

static int texturing_parse_sum(texturing_parser_t *p);

static void texturing_parse_space(texturing_parser_t *p)
{
  while (*p->at == ' ')
    p->at++;
}

/* Step past c if it is next. */
static int texturing_parse_skip(texturing_parser_t *p, char c)
{
  if (*p->at != c)
    return 0;
  p->at++;
  texturing_parse_space(p);
  return 1;
}

static void texturing_parse_emit(texturing_parser_t *p, int code, int value)
{
  texturing_expr_op_t *op;

  op        = &p->expr->ops[p->expr->nops++];
  op->code  = code;
  op->value = value;
}

static int texturing_is_digit(char c)
{
  return c >= '0' && c <= '9';
}

/* A letter in lower case, or 0 if c is none. */
static char texturing_letter(char c)
{
  if (c >= 'A' && c <= 'Z')
    c = (char) (c - 'A' + 'a');
  return c >= 'a' && c <= 'z' ? c : 0;
}

/* Digits, with a point among them or before them. */
static int texturing_parse_number(texturing_parser_t *p)
{
  const char *s;
  int         whole;
  int         ndigits;
  int         part, unit;

  s       = p->at;
  whole   = 0;
  ndigits = 0;
  for (; texturing_is_digit(*s); s++, ndigits++)
  {
    whole = whole * 10 + *s - '0';
    if (whole > SHRT_MAX)
      return 0; /* more than 16.16 holds */
  }

  part = 0;
  unit = 1;
  if (*s == '.')
    for (s++; texturing_is_digit(*s); s++, ndigits++)
      if (unit < 1000000) /* the rest are too small to matter */
      {
        part  = part * 10 + *s - '0';
        unit *= 10;
      }
  if (ndigits == 0)
    return 0;

  /* a fraction may not round up past the largest number */
  part = (int) (((int64_t) part * FIX16_ONE + unit / 2) / unit);
  texturing_parse_emit(p, EXPR_NUMBER,
                       whole * FIX16_ONE + MIN(part, FIX16_ONE - 1));
  p->at = s;
  texturing_parse_space(p);
  return 1;
}

/* A variable, or a function and its arguments. */
static int texturing_parse_name(texturing_parser_t *p)
{
  size_t len;
  int    i;
  size_t k;
  int    arg;

  for (len = 0; texturing_letter(p->at[len]); len++)
    ;

  for (i = 0; i < NELEMS(texturing_expr_functions); i++)
  {
    for (k = 0; k < len; k++)
      if (texturing_letter(p->at[k]) != texturing_expr_functions[i].name[k])
        break;
    if (k == len && texturing_expr_functions[i].name[k] == '\0')
      break;
  }
  if (i == NELEMS(texturing_expr_functions))
    return 0;

  p->at += len;
  texturing_parse_space(p);
  for (arg = 0; arg < texturing_expr_functions[i].nargs; arg++)
    if (!texturing_parse_skip(p, arg == 0 ? '(' : ',') ||
        !texturing_parse_sum(p))
      return 0;
  if (arg > 0 && !texturing_parse_skip(p, ')'))
    return 0;

  texturing_parse_emit(p, texturing_expr_functions[i].code, 0);
  return 1;
}

/* A negated or plain operand, with any power it is raised to. So -x^2 is
 * -(x^2), x^-1 is allowed and powers group from the right. */
static int texturing_parse_operand(texturing_parser_t *p)
{
  int ok;

  if (texturing_parse_skip(p, '-'))
  {
    if (!texturing_parse_operand(p))
      return 0;
    texturing_parse_emit(p, EXPR_NEGATE, 0);
    return 1;
  }

  if (texturing_parse_skip(p, '('))
    ok = texturing_parse_sum(p) && texturing_parse_skip(p, ')');
  else if (texturing_letter(*p->at))
    ok = texturing_parse_name(p);
  else
    ok = texturing_parse_number(p);
  if (!ok)
    return 0;

  if (texturing_parse_skip(p, '^'))
  {
    if (!texturing_parse_operand(p))
      return 0;
    texturing_parse_emit(p, EXPR_POWER, 0);
  }
  return 1;
}

static int texturing_parse_product(texturing_parser_t *p)
{
  int code;

  if (!texturing_parse_operand(p))
    return 0;
  for (;;)
  {
    if (texturing_parse_skip(p, '*'))
      code = EXPR_MULTIPLY;
    else if (texturing_parse_skip(p, '/'))
      code = EXPR_DIVIDE;
    else
      return 1;
    if (!texturing_parse_operand(p))
      return 0;
    texturing_parse_emit(p, code, 0);
  }
}

static int texturing_parse_sum(texturing_parser_t *p)
{
  int code;

  if (!texturing_parse_product(p))
    return 0;
  for (;;)
  {
    if (texturing_parse_skip(p, '+'))
      code = EXPR_ADD;
    else if (texturing_parse_skip(p, '-'))
      code = EXPR_SUBTRACT;
    else
      return 1;
    if (!texturing_parse_product(p))
      return 0;
    texturing_parse_emit(p, code, 0);
  }
}

result_t texturing_expr_compile(const char       *formula,
                                texturing_expr_t *expr,
                                const char      **bad)
{
  texturing_parser_t p;
  int                ok;

  p.at       = formula;
  p.expr     = expr;
  expr->nops = 0;

  if (strlen(formula) >= TEXTURING_FORMULA_SIZE)
  {
    p.at += TEXTURING_FORMULA_SIZE - 1;
    ok    = 0;
  }
  else
  {
    texturing_parse_space(&p);
    ok = texturing_parse_sum(&p) && *p.at == '\0';
  }

  if (!ok && bad != NULL)
    *bad = p.at;
  return ok ? result_OK : result_PARSE_ERROR;
}

/* ----------------------------------------------------------------------- */

static int texturing_saturate(int64_t v)
{
  return (int) CLAMP(v, INT_MIN, INT_MAX);
}

/* d in 16.16, or 0 if it is no number. */
static int texturing_from_double(double d)
{
  if (!isfinite(d))
    return 0;
  return (int) CLAMP(d * FIX16_ONE, (double) INT_MIN, (double) INT_MAX);
}

/* sin of v turns, from sine[], one turn in 256 steps and the first again. */
static int texturing_sine(const int *sine, unsigned int v)
{
  int i, f;

  i = v >> 8 & 255;
  f = v & 255;
  return sine[i] + ((sine[i + 1] - sine[i]) * f >> 8);
}

/* Smooth noise, 0..1, on a lattice of cells whose size is 1 / n. It repeats
 * every whole u and v, so tiles however they are pushed about. */
static int texturing_expr_noise(uint32_t seed, int u, int v, int n)
{
  int64_t p[2];
  int     cell[2], next[2];
  int     i;
  int64_t f;
  int     corner[4];
  int64_t top, bottom;

  n    = CLAMP(FIX16_ROUND_TO_INT((int64_t) n), 1, EXPR_MAX_CELLS);
  p[0] = (int64_t) FIX16_FRAC(u) * n;
  p[1] = (int64_t) FIX16_FRAC(v) * n;
  for (i = 0; i < 2; i++)
  {
    cell[i] = (int) FIX16_FLOOR_TO_INT(p[i]);
    next[i] = cell[i] + 1 < n ? cell[i] + 1 : 0;
    f       = FIX16_FRAC(p[i]);
    p[i]    = (f * f >> 16) * (3 * FIX16_ONE - 2 * f) >> 16;
  }

  for (i = 0; i < 4; i++)
    corner[i] = (int) (rng_hash32(seed, (i & 2 ? next[1] : cell[1]) *
                                        EXPR_MAX_CELLS +
                                        (i & 1 ? next[0] : cell[0])) &
                       0xFFFF);
  top    = corner[0] + ((corner[1] - corner[0]) * p[0] >> 16);
  bottom = corner[2] + ((corner[3] - corner[2]) * p[0] >> 16);
  return (int) (top + ((bottom - top) * p[1] >> 16));
}

/* l modulo r, with the sign of r. */
static int texturing_modulo(int64_t l, int64_t r)
{
  int64_t m;

  if (r == 0)
    return 0;
  m = l % r;
  if (m != 0 && (m < 0) != (r < 0))
    m += r;
  return (int) m;
}

/* ponytail: powers and square roots go by way of doubles, once a pixel; give
 * them tables if a machine without floating point lags */
void texturing_expr_run(const texturing_expr_t *expr,
                        uint32_t                seed,
                        const int              *a,
                        const int              *b,
                        int                    *out)
{
  const double turn = 6.283185307179586;

  int                        sine[257];
  int                        i;
  int                        k;
  int                        stack[TEXTURING_FORMULA_SIZE];
  int                       *top; /* the last operand pushed */
  const texturing_expr_op_t *op;

  for (i = 0; i < 257; i++)
    sine[i] = (int) lrint(FIX16_ONE * sin(turn * i / 256));

  for (i = 0; i < TEXTURING_NPIXELS; i++)
  {
    top = stack; /* stack[0] stays empty */
    for (k = 0; k < expr->nops; k++)
    {
      op = &expr->ops[k];
      switch (op->code)
      {
      case EXPR_NUMBER:
        *++top = op->value;
        break;
      case EXPR_X:
        *++top = (i & (TEXTURING_SIZE - 1)) << (16 - TEXTURING_LOG2_SIZE);
        break;
      case EXPR_Y:
        *++top = (i >> TEXTURING_LOG2_SIZE) << (16 - TEXTURING_LOG2_SIZE);
        break;
      case EXPR_A:
        *++top = texturing_saturate((int64_t) (a ? a[i] : 128) * FIX16_ONE /
                                    255);
        break;
      case EXPR_B:
        *++top = texturing_saturate((int64_t) (b ? b[i] : 128) * FIX16_ONE /
                                    255);
        break;

      case EXPR_NEGATE:
        top[0] = texturing_saturate(-(int64_t) top[0]);
        break;
      case EXPR_SIN:
        top[0] = texturing_sine(sine, (unsigned int) top[0]);
        break;
      case EXPR_COS:
        top[0] = texturing_sine(sine, (unsigned int) top[0] + FIX16_ONE / 4);
        break;
      case EXPR_SQRT:
        top[0] = texturing_from_double(sqrt((double) top[0] / FIX16_ONE));
        break;
      case EXPR_ABS:
        if (top[0] < 0)
          top[0] = texturing_saturate(-(int64_t) top[0]);
        break;
      case EXPR_INT:
        top[0] = FIX16_FLOOR(top[0]);
        break;
      case EXPR_FRAC:
        top[0] = FIX16_FRAC(top[0]);
        break;

      case EXPR_ADD:
        top--;
        top[0] = texturing_saturate((int64_t) top[0] + top[1]);
        break;
      case EXPR_SUBTRACT:
        top--;
        top[0] = texturing_saturate((int64_t) top[0] - top[1]);
        break;
      case EXPR_MULTIPLY:
        top--;
        top[0] = texturing_saturate(FIX16_ROUND_TO_INT((int64_t) top[0] *
                                                       top[1]));
        break;
      case EXPR_DIVIDE:
        top--;
        top[0] = top[1] == 0 ? 0 :
                 texturing_saturate((int64_t) top[0] * FIX16_ONE / top[1]);
        break;
      case EXPR_POWER:
        top--;
        top[0] = texturing_from_double(pow((double) top[0] / FIX16_ONE,
                                           (double) top[1] / FIX16_ONE));
        break;
      case EXPR_MIN:
        top--;
        top[0] = MIN(top[0], top[1]);
        break;
      case EXPR_MAX:
        top--;
        top[0] = MAX(top[0], top[1]);
        break;
      case EXPR_MOD:
        top--;
        top[0] = texturing_modulo(top[0], top[1]);
        break;

      case EXPR_NOISE:
        top   -= 2;
        top[0] = texturing_expr_noise(seed, top[0], top[1], top[2]);
        break;
      case EXPR_IF:
        top   -= 2;
        top[0] = top[0] > 0 ? top[1] : top[2];
        break;
      }
    }
    out[i] = (int) FIX16_ROUND_TO_INT((int64_t) top[0] * 255);
  }
}
