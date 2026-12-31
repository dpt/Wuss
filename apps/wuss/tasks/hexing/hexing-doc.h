/* wuss/tasks/hexing/hexing-doc.h -- Hexing's bytes, edits and undo */

#ifndef TASKS_HEXING_DOC_H
#define TASKS_HEXING_DOC_H

#include <stddef.h>

#include "base/result.h"

/* the largest file Hexing opens */
#define HEXINGDOC_MAX (16 * 1024 * 1024)

typedef struct hexingdoc hexingdoc_t;

/* Load the whole file at path. Returns result_TOO_BIG for a file over
 * HEXINGDOC_MAX bytes, result_FILE_NOT_FOUND if it cannot be opened,
 * result_FOPEN_FAILED if it cannot be read, or result_OOM. */
result_t hexingdoc_load(const char *path, hexingdoc_t **out);

/* Write the bytes to path. The saved state stays as it was. */
result_t hexingdoc_save(const hexingdoc_t *doc, const char *path);

/* Make the bytes the saved state, so no byte is changed and the document is
 * not modified. The undo history stays. */
void hexingdoc_set_saved(hexingdoc_t *doc);

/* Destroy doc. Safe to pass NULL. */
void hexingdoc_destroy(hexingdoc_t *doc);

size_t hexingdoc_length(const hexingdoc_t *doc);

unsigned char hexingdoc_byte(const hexingdoc_t *doc, size_t offset);

/* whether the byte at offset differs from the saved state */
int hexingdoc_changed(const hexingdoc_t *doc, size_t offset);

/* whether any byte differs from the saved state */
int hexingdoc_modified(const hexingdoc_t *doc);

/* Set the byte at offset to value as one undo step, dropping any redo
 * steps. With merge, and when the last step set this same byte and nothing
 * was undone since, update that step instead: the second nibble typed into a
 * byte joins the first. A set to the current value does nothing. */
result_t hexingdoc_set(hexingdoc_t  *doc,
                       size_t        offset,
                       unsigned char value,
                       int           merge);

int hexingdoc_can_undo(const hexingdoc_t *doc);
int hexingdoc_can_redo(const hexingdoc_t *doc);

/* Undo or redo one step. Return 0 if there is none, else 1 with *offset set
 * to the byte the step changed. */
int hexingdoc_undo(hexingdoc_t *doc, size_t *offset);
int hexingdoc_redo(hexingdoc_t *doc, size_t *offset);

/* Put back the saved state and drop the undo history. */
void hexingdoc_revert(hexingdoc_t *doc);

#endif /* TASKS_HEXING_DOC_H */
