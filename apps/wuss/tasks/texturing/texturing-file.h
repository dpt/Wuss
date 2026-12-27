/* wuss/tasks/texturing/texturing-file.h -- texture graphs as JSON files */

#ifndef TASKS_TEXTURING_FILE_H
#define TASKS_TEXTURING_FILE_H

#include "base/result.h"
#include "datastruct/nodegraph.h"

#include "../common/effectstack.h"

#include "texturing-gen.h"

/* A texture graph file (filetype_RISCOS_TEXTURE) is one JSON object. See
 * docs/tasks/texturing.md for its members. */

/* Bumped when an older Texturing would misread the file. */
#define TEXTURING_FILE_VERSION 1

/* The biggest graph and file that load, and so that save. */
#define TEXTURING_FILE_MAX_NODES 1024
#define TEXTURING_FILE_MAX_BYTES (64 * 1024 * 1024)

/* An Effects node's stack, as the file holds it. */
typedef struct texturing_effect_list
{
  effectstack_element_t *elements;
  int                    nelements;
  int                    level; /* percent */
}
texturing_effect_list_t;

/* Describe the stack in an Effects node's client. The elements stay the
 * client's. */
typedef void (texturing_effects_get_fn_t)(void                    *client,
                                          texturing_effect_list_t *list);

/* Give node n of graph, a new Effects node, a client that holds a copy of
 * list. */
typedef result_t (texturing_effects_set_fn_t)(void             *opaque,
                                              nodegraph_t      *graph,
                                              nodegraph_node_t  n,
                                              const texturing_effect_list_t
                                                               *list);

/* Write graph to path. A failed save leaves any old file as it was. Return
 * result_TOO_BIG for a graph that could not be loaded back. */
result_t texturing_save(nodegraph_t                *graph,
                        texturing_effects_get_fn_t *get,
                        const char                 *path);

/* Make *graph from the file at path, its nodes sharing ctx. Return
 * result_PARSE_ERROR if the file is not a texture graph or holds a value out
 * of its range, or result_TOO_BIG. On failure *graph is NULL. */
result_t texturing_load(const char                 *path,
                        const texturing_ctx_t      *ctx,
                        texturing_effects_set_fn_t *set,
                        void                       *opaque,
                        nodegraph_t               **graph);

#endif /* TASKS_TEXTURING_FILE_H */
