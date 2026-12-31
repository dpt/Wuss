/* wuss/tasks/hexing/hexing-doc.c -- Hexing's bytes, edits and undo */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "utils/array.h"

#include "hexing-doc.h"

/* ----------------------------------------------------------------------- */

/* one undo step: a single byte set */
typedef struct step
{
  size_t        offset;
  unsigned char before;
  unsigned char after;
}
step_t;

struct hexingdoc
{
  size_t         length;
  unsigned char *bytes;
  unsigned char *saved;  /* the bytes as last loaded or saved */
  size_t         ndiff;  /* bytes that differ from saved */

  step_t        *steps;  /* steps done, then steps undone */
  int            nsteps; /* steps done and undone */
  int            pos;    /* steps done */
  int            allocated;
};

/* ----------------------------------------------------------------------- */

/* set the byte at offset, keeping ndiff in step */
static void hexingdoc_poke(hexingdoc_t *doc, size_t offset, unsigned char v)
{
  int was;

  was                = doc->bytes[offset] != doc->saved[offset];
  doc->bytes[offset] = v;
  if (was && v == doc->saved[offset])
    doc->ndiff--;
  else if (!was && v != doc->saved[offset])
    doc->ndiff++;
}

result_t hexingdoc_load(const char *path, hexingdoc_t **out)
{
  result_t     rc;
  FILE        *f;
  long         len;
  hexingdoc_t *doc;

  *out = NULL;

  f = fopen(path, "rb");
  if (f == NULL)
    return result_FILE_NOT_FOUND;

  rc = result_FILE_NOT_FOUND;
  if (fseek(f, 0, SEEK_END) != 0)
    goto exit;

  len = ftell(f);
  if (len < 0 || fseek(f, 0, SEEK_SET) != 0)
    goto exit;

  rc = result_TOO_BIG;
  if (len > HEXINGDOC_MAX)
    goto exit;

  rc  = result_OOM;
  doc = calloc(1, sizeof(*doc));
  if (doc == NULL)
    goto exit;

  /* one byte more, so an empty file still gets blocks */
  doc->length = (size_t) len;
  doc->bytes  = malloc(doc->length + 1);
  doc->saved  = malloc(doc->length + 1);
  if (doc->bytes == NULL || doc->saved == NULL)
  {
    hexingdoc_destroy(doc);
    goto exit;
  }

  if (fread(doc->bytes, 1, doc->length, f) != doc->length)
  {
    hexingdoc_destroy(doc);
    rc = result_FILE_NOT_FOUND;
    goto exit;
  }

  memcpy(doc->saved, doc->bytes, doc->length);
  *out = doc;
  rc   = result_OK;

exit:
  fclose(f);
  return rc;
}

result_t hexingdoc_save(const hexingdoc_t *doc, const char *path)
{
  FILE *f;
  int   bad;

  f = fopen(path, "wb");
  if (f == NULL)
    return result_FILE_NOT_FOUND;

  bad = fwrite(doc->bytes, 1, doc->length, f) != doc->length;
  if (fclose(f) != 0)
    bad = 1;
  if (bad)
    return result_FILE_NOT_FOUND;

  return result_OK;
}

void hexingdoc_set_saved(hexingdoc_t *doc)
{
  memcpy(doc->saved, doc->bytes, doc->length);
  doc->ndiff = 0;
}

void hexingdoc_destroy(hexingdoc_t *doc)
{
  if (doc == NULL)
    return;

  free(doc->steps);
  free(doc->saved);
  free(doc->bytes);
  free(doc);
}

size_t hexingdoc_length(const hexingdoc_t *doc)
{
  return doc->length;
}

unsigned char hexingdoc_byte(const hexingdoc_t *doc, size_t offset)
{
  return doc->bytes[offset];
}

int hexingdoc_changed(const hexingdoc_t *doc, size_t offset)
{
  return doc->bytes[offset] != doc->saved[offset];
}

int hexingdoc_modified(const hexingdoc_t *doc)
{
  return doc->ndiff > 0;
}

result_t hexingdoc_set(hexingdoc_t  *doc,
                       size_t        offset,
                       unsigned char value,
                       int           merge)
{
  step_t *step;

  if (offset >= doc->length || doc->bytes[offset] == value)
    return result_OK;

  if (merge && doc->pos > 0 && doc->pos == doc->nsteps &&
      doc->steps[doc->pos - 1].offset == offset)
  {
    doc->steps[doc->pos - 1].after = value;
    hexingdoc_poke(doc, offset, value);
    return result_OK;
  }

  if (array_grow((void **) &doc->steps, sizeof(*doc->steps), doc->pos,
                 &doc->allocated, 1, 64))
    return result_OOM;

  step         = &doc->steps[doc->pos++];
  step->offset = offset;
  step->before = doc->bytes[offset];
  step->after  = value;
  doc->nsteps  = doc->pos;

  hexingdoc_poke(doc, offset, value);
  return result_OK;
}

int hexingdoc_can_undo(const hexingdoc_t *doc)
{
  return doc->pos > 0;
}

int hexingdoc_can_redo(const hexingdoc_t *doc)
{
  return doc->pos < doc->nsteps;
}

int hexingdoc_undo(hexingdoc_t *doc, size_t *offset)
{
  const step_t *step;

  if (doc->pos == 0)
    return 0;

  step    = &doc->steps[--doc->pos];
  hexingdoc_poke(doc, step->offset, step->before);
  *offset = step->offset;
  return 1;
}

int hexingdoc_redo(hexingdoc_t *doc, size_t *offset)
{
  const step_t *step;

  if (doc->pos == doc->nsteps)
    return 0;

  step    = &doc->steps[doc->pos++];
  hexingdoc_poke(doc, step->offset, step->after);
  *offset = step->offset;
  return 1;
}

void hexingdoc_revert(hexingdoc_t *doc)
{
  memcpy(doc->bytes, doc->saved, doc->length);
  doc->ndiff  = 0;
  doc->pos    = 0;
  doc->nsteps = 0;
}
