/* macmenu.m -- extra items in the macOS application menu */

/* No DPTLib headers here: DPTLIB_ALLOC_COUNT would turn Cocoa's malloc users
 * into the counting allocator. The menu action runs on the main thread inside
 * SDL's event pump, so it calls Cocoa directly. */

#import <Cocoa/Cocoa.h>

#include "macmenu.h"

@interface WussMenuTarget : NSObject
{
@public
  const char *(*root)(void);
}
- (void)openRoot:(id)sender;
@end

@implementation WussMenuTarget
- (void)openRoot:(id)sender
{
  NSString *path;

  (void) sender;
  path = [[NSFileManager defaultManager]
          stringWithFileSystemRepresentation:root()
                                      length:strlen(root())];
  /* a relative root (the default ".") resolves against the current dir */
  [[NSWorkspace sharedWorkspace]
   openURL:[[NSURL fileURLWithPath:path] URLByStandardizingPath]];
}
@end

void macmenu_install(const char *(*root)(void))
{
  static WussMenuTarget *target;
  NSMenu                *app;
  NSMenuItem            *item;

  if (target != nil)
    return;

  app = [[[NSApp mainMenu] itemAtIndex:0] submenu];
  if (app == nil)
    return;

  target = [WussMenuTarget new];
  target->root = root;

  /* after "About Wuss" and its separator */
  item = [[NSMenuItem alloc] initWithTitle:@"Open root"
                                    action:@selector(openRoot:)
                             keyEquivalent:@""];
  [item setTarget:target];
  [app insertItem:item atIndex:2];
  [app insertItem:[NSMenuItem separatorItem] atIndex:3];
}
