/* wuss/component/colourramp.h -- colour ramp editor dialogue */

/**
 * \file colourramp.h A wuss component: a dialogue for building a colour
 *       ramp, such as a gradient, from stops. A strip shows the ramp across
 *       256 pixels, one per position, with a marker under it for each stop.
 *
 * - SELECT on a marker selects that stop; drag it to move it. A stop dragged
 * past another changes places with it. - SELECT on the strip, or on the
 * track away from a marker, adds a stop there in the ramp's colour at that
 * point and selects it. - ADJUST on a marker deletes that stop, unless only
 * two are left. - A double-click on a marker opens a wuss_colourpicker on
 * the stop's colour. - The Blend pop-up picks the colour model the stops
 * blend through (see colourspace_ramp).
 *
 * Every change is reported at once through a callback, so the caller can
 * show it live. OK and Cancel work as in wuss_colourpicker: SELECT on OK
 * closes, ADJUST on OK keeps the ramp as the one Cancel goes back to, and
 * Cancel reports the old ramp and closes (SELECT) or stays (ADJUST). RETURN
 * is OK and ESCAPE is Cancel.
 *
 * Stops are opaque: alpha is ignored and reported as opaque. The dialogue
 * runs on a task of its own, so callers forward nothing.
 *
 * Built only when WUSS_COMPONENTS is defined.
 */

#ifndef WUSS_COMPONENT_COLOURRAMP_H
#define WUSS_COMPONENT_COLOURRAMP_H

#ifdef __cplusplus
extern "C"
{
#endif

#include "base/result.h"
#include "framebuf/colour.h"
#include "framebuf/colourspace.h"

#include "wuss/wuss.h"

/* ----------------------------------------------------------------------- */

/** Most stops a ramp holds. */
#define WUSS_COLOURRAMP_MAX_STOPS 16

/** Opaque handle: owns the dialogue, its icons and its task. */
typedef struct wuss_colourramp wuss_colourramp_t;

/**
 * Change callback: the ramp has changed. The ramp may be destroyed from
 * here.
 *
 * \param[in] stops  The stops, in order of position; valid until the next
 *                   change.
 * \param[in] nstops Number of stops, 2 to WUSS_COLOURRAMP_MAX_STOPS.
 * \param[in] blend  The model the stops blend through.
 * \param[in] opaque As passed to wuss_colourramp_create.
 * \return \ref result_OK, or a failure, which the editor's window handler
 *         returns.
 */
typedef result_t (wuss_colourramp_changed_fn_t)(const colour_stop_t *stops,
                                                int                  nstops,
                                                colourspace_blend_t  blend,
                                                void                *opaque);

/* ----------------------------------------------------------------------- */

/**
 * Create a colour ramp editor: a hidden window on a task of its own.
 *
 * \param[in]  wuss   Window manager.
 * \param[in]  title  Titlebar caption, or NULL for "Colour ramp"; copied.
 * \param[in]  fn     Called on every change.
 * \param[in]  opaque Passed back to \p fn.
 * \param[out] out    Filled with the new handle on success, untouched on
 *                    failure.
 * \return \ref result_OK, \ref result_OOM, \ref result_NULL_ARG if \p out,
 *         \p wuss or \p fn is NULL, or a wuss_task_create /
 *         wuss_window_create / wuss_icon_create code.
 */
result_t wuss_colourramp_create(wuss_t                       *wuss,
                                const char                   *title,
                                wuss_colourramp_changed_fn_t *fn,
                                void                         *opaque,
                                wuss_colourramp_t           **out);

/**
 * Free a colour ramp editor and its colour picker, closing their windows and
 * tasks without reporting anything. Safe to pass NULL.
 *
 * \param[in] doomed Handle to free, or NULL.
 */
void wuss_colourramp_destroy(wuss_colourramp_t *doomed);

/**
 * Show the editor set to \p stops and \p blend, which become the old ramp
 * too. A hidden editor opens centred on the pointer; one already shown is
 * reset and brought to the front where it is. Opening reports nothing.
 *
 * \param[in] ramp   Handle.
 * \param[in] stops  Stops, in order of position; copied.
 * \param[in] nstops Number of stops, 2 to WUSS_COLOURRAMP_MAX_STOPS.
 * \param[in] blend  The model the stops blend through.
 * \return \ref result_OK, \ref result_BAD_ARG if \p nstops or \p blend is
 *         out of range, \ref result_OOM, or a wuss_window_set_hidden code.
 */
result_t wuss_colourramp_open(wuss_colourramp_t   *ramp,
                              const colour_stop_t *stops,
                              int                  nstops,
                              colourspace_blend_t  blend);

/**
 * Hide the editor and its colour picker, reporting nothing. Use it when the
 * thing being edited goes away.
 *
 * \param[in] ramp Handle.
 */
void wuss_colourramp_close(wuss_colourramp_t *ramp);

/**
 * The stops currently set.
 *
 * \param[in]  ramp  Handle.
 * \param[out] stops Set to the stops, valid until the next change.
 * \return The number of stops.
 */
int wuss_colourramp_get_stops(const wuss_colourramp_t *ramp,
                              const colour_stop_t    **stops);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_COMPONENT_COLOURRAMP_H */
