/* wuss/tasks/texturing/texturing-expr.h -- formulae run over a tile */

#ifndef TASKS_TEXTURING_EXPR_H
#define TASKS_TEXTURING_EXPR_H

#include <stdint.h>

#include "base/result.h"

/* Bytes in the longest formula, with its terminator. Matches the text that a
 * promptbox holds. */
#define TEXTURING_FORMULA_SIZE 256

/* One step of a compiled formula. */
typedef struct texturing_expr_op
{
  int code;
  int value; /* a number's, 16.16 */
}
texturing_expr_op_t;

/* A formula compiled to steps for a stack machine. Every step comes from at
 * least one character of the formula, so none can overflow it. */
typedef struct texturing_expr
{
  int                 nops;
  texturing_expr_op_t ops[TEXTURING_FORMULA_SIZE];
}
texturing_expr_t;

/* Compile formula into expr. If it is wrong, return result_PARSE_ERROR with
 * *bad, unless bad is NULL, at the first character that does not fit, or at
 * the terminator if the formula stops short.
 *
 * A formula has numbers, + - * / ^, brackets, the variables x, y, a and b and
 * the functions listed in texturing-expr.c. Capitals are as small letters. A
 * formula that compiles holds only letters, digits, spaces and . , ( ) + - *
 * / ^, so needs no escapes in a file. */
result_t texturing_expr_compile(const char       *formula,
                                texturing_expr_t *expr,
                                const char      **bad);

/* Run expr for each pixel of a tile into out. x and y run from 0 up to 1
 * across and down the tile. The values a and b, 128 if NULL, and the result
 * are scaled so that 255 is 1. The result is not clamped. Arithmetic is 16.16
 * and saturates. Anything with no answer, such as 1 / 0, is 0. */
void texturing_expr_run(const texturing_expr_t *expr,
                        uint32_t                seed,
                        const int              *a,
                        const int              *b,
                        int                    *out);

#endif /* TASKS_TEXTURING_EXPR_H */
