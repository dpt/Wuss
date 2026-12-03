/* macmenu.h -- extra items in the macOS application menu */

#ifndef APPS_WUSS_MACOS_MACMENU_H
#define APPS_WUSS_MACOS_MACMENU_H

/* Add "Open root" to the application menu SDL made. It reveals the Filer
 * root directory in the Finder. Call after SDL_Init(SDL_INIT_VIDEO).
 *
 * \param[in] root Returns the directory to reveal, read on each pick. */
void macmenu_install(const char *(*root)(void));

#endif /* APPS_WUSS_MACOS_MACMENU_H */
