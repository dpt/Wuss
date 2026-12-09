/* wuss/component/error.h -- error report window */

/**
 * \file error.h
 *
 * A wuss component: the equivalent of RISC OS's Wimp_ReportError. It puts up
 * a message with an OK button, labelled Dismiss, and, optionally, a Cancel
 * button, and reports which was chosen through a callback. A confirmation
 * (wuss_error_confirm) labels its OK button with the action's verb.
 *
 * Each report has a kind: error, warning, information or question. The kind
 * picks the image at the left of the message and the default title.
 *
 * Unlike the Wimp's, the report is not modal. It is an ordinary window, and
 * there is only ever one of them: a singleton, created on the first
 * wuss_error_report and kept for the life of the wuss instance. The caller
 * carries on at once and the rest of the desktop stays usable.
 *
 * A report made while another is showing is queued, not dropped, and shown
 * once the earlier ones have been answered. Each report is answered exactly
 * once. The window has no close icon: RETURN activates OK and, with a Cancel
 * button, ESCAPE activates Cancel; with no Cancel button ESCAPE also
 * activates OK, as dismissing the only choice there is.
 *
 * The message is wrapped to the width that brings the window nearest to 8:3,
 * up to half the screen width.
 *
 * Built only when WUSS_COMPONENTS is defined.
 */

#ifndef WUSS_COMPONENT_ERROR_H
#define WUSS_COMPONENT_ERROR_H

#ifdef __cplusplus
extern "C"
{
#endif

#include "base/result.h"

#include "wuss/wuss.h"

/* ----------------------------------------------------------------------- */

/** What a report is. Each kind has its own image and default title. */
typedef enum
{
  wuss_ERROR_KIND_ERROR,    /**< Something failed. Title "Error". */
  wuss_ERROR_KIND_WARNING,  /**< Something may go wrong. Title "Warning". */
  wuss_ERROR_KIND_INFO,     /**< Information only. Title "Information". */
  wuss_ERROR_KIND_QUESTION, /**< A choice for the user. Title "Question". */
  wuss_ERROR_KIND__LIMIT
}
wuss_error_kind_t;

/** Which buttons a report has. */
typedef enum
{
  wuss_ERROR_BUTTONS_OK,       /**< OK only; it is the default. */
  wuss_ERROR_BUTTONS_OK_CANCEL /**< OK and Cancel; OK is the default. */
}
wuss_error_buttons_t;

/** The user's choice. */
typedef enum
{
  wuss_ERROR_OK,    /**< OK was pressed. */
  wuss_ERROR_CANCEL /**< Cancel was pressed or ESCAPE was typed. */
}
wuss_error_choice_t;

/**
 * Choice callback: the report has been answered. Called once per report,
 * after its window has moved on to the next queued report or been hidden. It
 * may call wuss_error_report.
 *
 * \param[in] choice What the user chose.
 * \param[in] opaque As passed to wuss_error_report.
 * \return \ref result_OK, or a failure, which the error window's handler
 *         returns.
 */
typedef result_t (wuss_error_choice_fn_t)(wuss_error_choice_t choice,
                                          void               *opaque);

/* ----------------------------------------------------------------------- */

/**
 * Report an error, or give a warning, information or a question: show it
 * now, or queue it behind those already showing.
 *
 * \param[in] wuss    Window manager.
 * \param[in] app_icon Name of the icon pool entry for the application the
 *                     report is from, drawn at the right of the message, or
 *                     NULL for none. A name the pool lacks is the same as
 *                     NULL; copied.
 * \param[in] title   Titlebar caption, or NULL for the kind's default title;
 *                    copied.
 * \param[in] message The report, on one line; copied.
 * \param[in] kind    What the report is.
 * \param[in] buttons Which buttons to have.
 * \param[in] fn      Called with the user's choice, or NULL if the caller
 *                    does not care.
 * \param[in] opaque  Passed back to \p fn.
 * \return \ref result_OK, \ref result_OOM, \ref result_NULL_ARG if \p wuss
 *         or \p message is NULL, \ref result_BAD_ARG if \p kind is out of
 *         range, or a wuss_task_create / wuss_window_create /
 *         wuss_icon_create code. On failure nothing is queued and \p fn is
 *         not called, but the message shows in the reserved window if there
 *         is one (see wuss_error_reserve).
 */
result_t wuss_error_report(wuss_t                 *wuss,
                           const char             *app_icon,
                           const char             *title,
                           const char             *message,
                           wuss_error_kind_t       kind,
                           wuss_error_buttons_t    buttons,
                           wuss_error_choice_fn_t *fn,
                           void                   *opaque);

/**
 * Ask the user to confirm an action: as wuss_error_report with
 * wuss_ERROR_KIND_QUESTION and wuss_ERROR_BUTTONS_OK_CANCEL, but the OK
 * button reads \p verb, not Dismiss, so that it says what it does.
 *
 * \param[in] wuss     Window manager.
 * \param[in] app_icon As for wuss_error_report.
 * \param[in] title    As for wuss_error_report.
 * \param[in] message  The question, on one line; copied.
 * \param[in] verb     The OK button's text, e.g. "Delete"; copied.
 * \param[in] fn       As for wuss_error_report. wuss_ERROR_OK means the
 *                     action was confirmed.
 * \param[in] opaque   Passed back to \p fn.
 * \return As for wuss_error_report, or \ref result_NULL_ARG if \p verb is
 *         NULL.
 */
result_t wuss_error_confirm(wuss_t                 *wuss,
                            const char             *app_icon,
                            const char             *title,
                            const char             *message,
                            const char             *verb,
                            wuss_error_choice_fn_t *fn,
                            void                   *opaque);

/**
 * The number of reports waiting, the one showing included.
 *
 * \param[in] wuss Window manager.
 * \return The count, 0 if none, or if \p wuss has no error window.
 */
int wuss_error_pending(const wuss_t *wuss);

/**
 * Build the reserved error window, hidden, and register it as the wuss
 * instance's out-of-memory handler (see wuss_set_oom_handler). A report
 * cannot be made once memory has run out, nor when its window fails, so this
 * window is made in advance, complete, and shows without allocating.
 * wuss_oom shows it with an out-of-memory message. A wuss_error_report that
 * fails shows its own title and message in it, cut to one line, but offers
 * only OK and calls no function. It holds one message, the latest, and is
 * kept for the life of the wuss instance.
 *
 * Call it once, early, after the icon pool has loaded. A second call for the
 * same \p wuss does nothing.
 *
 * \param[in] wuss Window manager.
 * \return \ref result_OK, \ref result_NULL_ARG, \ref result_BAD_ARG if
 *         another wuss instance has the window, or a wuss_task_create /
 *         wuss_dialogue_create / wuss_icon_create_array code.
 */
result_t wuss_error_reserve(wuss_t *wuss);

#ifdef __cplusplus
}
#endif

#endif /* WUSS_COMPONENT_ERROR_H */
