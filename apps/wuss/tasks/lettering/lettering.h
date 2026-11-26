/* wuss/tasks/lettering/lettering.h -- bitmap font editor task */

#ifndef TASKS_LETTERING_H
#define TASKS_LETTERING_H

#ifdef WUSS_APP

#include "base/result.h"
#include "wuss/wuss.h"

/* install the Lettering app on the icon bar */
result_t lettering_app_create(wuss_t *wuss);

/* open the face at path, a bmfont PNG, in Lettering, or bring it to the
 * front if it is already open. Reports a face that will not load */
result_t lettering_open(wuss_t *wuss, const char *path);

#endif /* WUSS_APP */

#endif /* TASKS_LETTERING_H */
