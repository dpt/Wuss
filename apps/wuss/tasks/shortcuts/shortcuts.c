/* wuss/tasks/shortcuts/shortcuts.c -- keyboard and mouse shortcut list task */

#ifdef WUSS_APP

#include <limits.h>
#include <stdio.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "datastruct/ntree.h"
#include "framebuf/bmfont.h"
#include "wuss/gadget/treeview.h"
#include "wuss/icon.h"
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/taskapp.h"
#include "../common/common.h"

#define SHORTCUTS_ROWS 21 /* window opens this many rows tall */

enum
{
  SHORTCUTS_MENU_EXPAND_ALL,
  SHORTCUTS_MENU_COLLAPSE_ALL,
  SHORTCUTS_MENU__LIMIT
};

/* shows every keyboard shortcut and mouse action in a tree, a branch for each
 * group: the keys or buttons, then what they do. The groups are in two
 * categories, for the system and the apps. */
typedef struct shortcuts_task
{
  taskapp_instance_t base;
  wuss_treeview_t   *tv;
  int                keys_width; /* of the keys column */
  wuss_menu_item_t   menu_items[SHORTCUTS_MENU__LIMIT];
}
shortcuts_task_t;

/* the action of a shortcuts[] row that starts a category */
#define SHORTCUTS_CATEGORY ""

/* First the chords handled ahead of any window's task: tasks_system_key, the
 * main loop's key case and tasks_launcher_key in apps/wuss, the core's drag and
 * menu cancels, and the writable field keys in wuss__writable_key. Then, by
 * task, each task's menu shortcuts and direct keys. A system chord wins over a
 * task's key, so a shortcut it shadows is left out. Mouse actions follow the
 * keys in each group; MENU opens a menu nearly everywhere, so only the system
 * group lists it. Keep in step with those. A row with no action is a group
 * heading, and one with SHORTCUTS_CATEGORY is the heading of a category of
 * groups. */
static const struct
{
  const char *keys;
  const char *action;
}
shortcuts[] =
{
  { "System",         SHORTCUTS_CATEGORY    },
  { "Windows",        NULL                  },
  { "F7",             "Next window"         },
  { "Shift-F7",       "Previous window"     },
  { "Ctrl-`",         "Next window"         },
  { "Ctrl-Shift-`",   "Previous window"     },
  { "Ctrl-Shift-F",   "Toggle window size"  },
  { "Ctrl-F2",        "Close window"        },
  { "MENU",           "Open menu"           },
  { "Alt-MENU-drag",  "Pan window"          },
  { "Wheel",          "Scroll up or down"   },
  { "Shift-Wheel",    "Scroll sideways"     },
  { "Ctrl-Wheel",     "Zoom at pointer"     },
  { "Titlebar",       NULL                  },
  { "SELECT-drag",    "Move, bring to front" },
  { "ADJUST-drag",    "Move, keep depth"    },
  { "Close icon",     NULL                  },
  { "SELECT",         "Close window"        },
  { "ADJUST",         "Close, open parent"  },
  { "Shift-ADJUST",   "Open parent"         },
  { "Back icon",      NULL                  },
  { "SELECT",         "Send to back"        },
  { "ADJUST",         "Bring to front"      },
  { "Toggle size icon", NULL                },
  { "SELECT",         "Toggle full size"    },
  { "Shift-SELECT",   "Keep icon bar clear" },
  { "Resize icon",    NULL                  },
  { "SELECT-drag",    "Resize, to front"    },
  { "ADJUST-drag",    "Resize, keep depth"  },
  { "Scrollbars",     NULL                  },
  { "SELECT",         "Step or page"        },
  { "ADJUST",         "Step or page back"   },
  { "SELECT-drag",    "Scroll one way"      },
  { "ADJUST-drag",    "Scroll both ways"    },
  { "Icon bar",       NULL                  },
  { "SELECT",         "Open app or window"  },
  { "MENU",           "Open app menu"       },
  { "Menus",          NULL                  },
  { "SELECT",         "Choose, close menu"  },
  { "ADJUST",         "Choose, keep menu"   },
  { "Buttons",        NULL                  },
  { "SELECT",         "Do, close dialogue"  },
  { "ADJUST",         "Do, keep dialogue"   },
  { "Save dialogue",  NULL                  },
  { "SELECT-drag",    "Save to a window"    },
  { "ADJUST-drag",    "Save, keep dialogue" },
  { "Lists",          NULL                  },
  { "SELECT",         "Select item"         },
  { "ADJUST",         "Toggle item"         },
  { "SELECT-drag",    "Select in box"       },
  { "ADJUST-drag",    "Add box to selection" },
  { "Trees",          NULL                  },
  { "SELECT",         "Expand or collapse"  },
  { "Shift-SELECT",   "Toggle whole branch" },
  { "ADJUST",         "Toggle, close others" },
  { "Shift-ADJUST",   "Toggle whole level"  },
  { "Colour ramps",   NULL                  },
  { "SELECT",         "Add or pick stop"    },
  { "SELECT-drag",    "Move stop"           },
  { "Double SELECT",  "Edit stop colour"    },
  { "ADJUST",         "Delete stop"         },
  { "Mask editing",   NULL                  },
  { "SELECT-drag",    "Paint mask"          },
  { "ADJUST-drag",    "Erase mask"          },
  { "Apps",           NULL                  },
  { "F10",            "Next app"            },
  { "Shift-F10",      "Previous app"        },
  { "Ctrl-Tab",       "Next app"            },
  { "Ctrl-Shift-Tab", "Previous app"        },
  { "Ctrl-F10",       "App to front"        },
  { "F11",            "Hide app"            },
  { "Shift-F11",      "Hide other apps"     },
  { "Ctrl-H",         "Hide app"            },
  { "Ctrl-Shift-H",   "Hide other apps"     },
  { "Ctrl-F11",       "Show all apps"       },
  { "Ctrl-F9",        "Quit app"            },
  { "Ctrl-Q",         "Quit app"            },
  { "Ctrl-Shift-Esc", "Kill app"            },
  { "Wuss",           NULL                  },
#ifndef __EMSCRIPTEN__
  { "Ctrl-Shift-Q",   "Quit Wuss"           },
  { "Ctrl-Shift-3",   "Save screenshot"     },
#endif
#ifndef __riscos
  { "Alt-Return",     "Toggle full screen"  },
#endif
  { "Ctrl-=",         "Zoom in"             },
  { "Ctrl--",         "Zoom out"            },
  { "Ctrl-0",         "Actual size"         },
  { "Escape",         "Cancel drag"         },
  { "Escape",         "Close menu"          },
  { "Clipboard",      NULL                  },
  { "Ctrl-A",         "Select all text"     },
  { "Ctrl-C",         "Copy text"           },
  { "Ctrl-X",         "Cut text"            },
  { "Ctrl-V",         "Paste text"          },
  { "Insert",         "Paste text"          },
  { "Field",          NULL                  },
  { "Ctrl-Z",         "Clear selection"     },
  { "Ctrl-U",         "Clear field"         },
  { "Tab",            "Next field"          },
  { "Shift-Tab",      "Previous field"      },
  { "Caret",          NULL                  },
  { "Shift-Left",     "Word left"           },
  { "Shift-Right",    "Word right"          },
  { "Ctrl-Left",      "Start of field"      },
  { "Ctrl-Right",     "End of field"        },
  { "Dialogues",      NULL                  },
  { "Return",         "Default action"      },
  { "Escape",         "Cancel"              },
  { "Debug",          NULL                  },
  { "Shift-F1",       "Redraw"              },
  { "Ctrl-Shift-F1",  "Garbage"             },
  { "Shift-F3",       "Pixel stress"        },
  { "Apps",           SHORTCUTS_CATEGORY    },
  { "Apps folder",    NULL                  },
  { "Arrows",         "Move cursor"         },
  { "Return",         "Open item"           },
  { "Ctrl-B",         "Open parent"         },
  { "F2",             "Large icons"         },
  { "F3",             "Small icons"         },
  { "F4",             "Full info"           },
  { "Home",           "Scroll to top"       },
  { "End",            "Scroll to bottom"    },
  { "Page Up",        "Page up"             },
  { "Page Down",      "Page down"           },
  { "Ctrl-Up",        "Scroll to top"       },
  { "Ctrl-Down",      "Scroll to bottom"    },
  { "Ctrl-Page Up",   "Scroll to top"       },
  { "Ctrl-Page Down", "Scroll to bottom"    },
  { "Double SELECT",  "Open item"           },
  { "Double ADJUST",  "Open, close folder"  },
  { "Shift-Double",   "Close open folder"   },
  { "Ball",           NULL                  },
  { "Space",          "Pause"               },
  { "F3",             "Save"                },
  { "A",              "Add ball"            },
  { "C",              "Clear"               },
  { "G",              "Gravity"             },
  { "D",              "Damping"             },
  { "SELECT-drag",    "Throw ball"          },
  { "ADJUST",         "Remove ball"         },
  { "Bordering",      NULL                  },
  { "F3",             "Save"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "SELECT-drag",    "Pan image"           },
  { "Chars",          NULL                  },
  { "F3",             "Save"                },
  { "SELECT",         "Zoom glyph"          },
  { "SELECT",         "Next page (blank)"   },
  { "ADJUST",         "Page back (blank)"   },
  { "Checker",        NULL                  },
  { "F3",             "Save"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "Left",           "Previous pattern"    },
  { "Right",          "Next pattern"        },
  { "Up",             "Wider bands"         },
  { "Down",           "Narrower bands"      },
  { "SELECT",         "Next pattern"        },
  { "ADJUST",         "Previous pattern"    },
  { "Wheel",          "Band width"          },
  { "Clock",          NULL                  },
  { "F3",             "Save"                },
  { "D",              "Digital"             },
  { "S",              "Seconds"             },
  { "H",              "12-hour"             },
  { "SELECT",         "Seconds"             },
  { "ADJUST",         "Digital"             },
  { "Compositing",    NULL                  },
  { "F3",             "Save"                },
  { "Left",           "Previous operator"   },
  { "Right",          "Next operator"       },
  { "SELECT",         "Next operator"       },
  { "ADJUST",         "Previous operator"   },
  { "Configuring",    NULL                  },
  { "Return",         "Apply timing"        },
  { "SELECT",         "Open section"        },
  { "Double SELECT",  "Test on dog"         },
  { "SELECT-drag",    "Drag dog"            },
  { "Curving",        NULL                  },
  { "F3",             "Save"                },
  { "H",              "Hull"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset points"        },
  { "Left",           "Previous curve kind" },
  { "Right",          "Next curve kind"     },
  { "Up",             "More segments"       },
  { "Down",           "Fewer segments"      },
  { "SELECT-drag",    "Move point"          },
  { "ADJUST",         "Next curve kind"     },
  { "Wheel",          "Segment count"       },
  { "Dithering",      NULL                  },
  { "F3",             "Save"                },
  { "Space",          "Pause"               },
  { "T",              "Edit mask"           },
  { "+",              "Zoom in"             },
  { "-",              "Zoom out"            },
  { "1-9",            "Zoom 100% to 900%"   },
  { "Ctrl-Wheel",     "Zoom at pointer"     },
  { "SELECT",         "Show original"       },
  { "Move pointer",   "Move compare split"  },
  { "Double SELECT",  "Edit palette colour" },
  { "Doughnut",       NULL                  },
  { "Space",          "Pause"               },
  { "F3",             "Save"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "Arrows",         "Rotate"              },
  { "[",              "Less major density"  },
  { "]",              "More major density"  },
  { ",",              "Less minor density"  },
  { ".",              "More minor density"  },
  { "-",              "Less tube density"   },
  { "=",              "More tube density"   },
  { "+",              "More tube density"   },
  { "<",              "Slower"              },
  { ">",              "Faster"              },
  { "SELECT",         "Pause"               },
  { "ADJUST-drag",    "Rotate"              },
  { "Wheel",          "Zoom"                },
  { "Duckling",       NULL                  },
  { "SELECT",         "Poke duckling"       },
  { "SELECT-drag",    "Move duckling"       },
  { "Effecting",      NULL                  },
  { "F3",             "Save"                },
  { "F8",             "Undo"                },
  { "M",              "Mutate"              },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "Delete",         "Delete effect"       },
  { "Return",         "Apply effects"       },
  { "Escape",         "Reset effects"       },
  { "T",              "Edit mask"           },
  { "+",              "Zoom in"             },
  { "-",              "Zoom out"            },
  { "1-9",            "Zoom 100% to 900%"   },
  { "Ctrl-Wheel",     "Zoom at pointer"     },
  { "SELECT",         "Show original"       },
  { "SELECT-drag",    "Reorder effects"     },
  { "Extracting",     NULL                  },
  { "F3",             "Save"                },
  { "R",              "Reset patch"         },
  { "+",              "Zoom in"             },
  { "-",              "Zoom out"            },
  { "1-9",            "Zoom 100% to 900%"   },
  { "Ctrl-Wheel",     "Zoom at pointer"     },
  { "SELECT-drag",    "Move patch"          },
  { "ADJUST-drag",    "Pan image"           },
  { "Fern",           NULL                  },
  { "Space",          "Pause"               },
  { "F3",             "Save"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "Left",           "Previous seed"       },
  { "Right",          "Next seed"           },
  { "SELECT",         "Next seed"           },
  { "ADJUST",         "Previous seed"       },
  { "Wheel",          "Zoom"                },
  { "Filing",         NULL                  },
  { "Arrows",         "Move cursor"         },
  { "Return",         "Open item"           },
  { "Ctrl-A",         "Select all"          },
  { "Ctrl-Z",         "Clear selection"     },
  { "Insert",         "New directory"       },
  { "Ctrl-D",         "New directory"       },
  { "Ctrl-B",         "Open parent"         },
  { "Ctrl-C",         "Copy"                },
  { "Ctrl-R",         "Rename"              },
  { "Delete",         "Delete"              },
  { "Ctrl-X",         "Delete"              },
  { "Ctrl-N",         "Count"               },
  { "F1",             "Help"                },
  { "Backspace",      "Help"                },
  { "Ctrl-I",         "Info"                },
  { "Ctrl-F",         "Find"                },
  { "Ctrl-T",         "Set type"            },
  { "Ctrl-S",         "Stamp"               },
  { "F2",             "Large icons"         },
  { "F3",             "Small icons"         },
  { "F4",             "Full info"           },
  { "Shift-F1",       "Sort by name"        },
  { "Shift-F2",       "Sort by type"        },
  { "Shift-F3",       "Sort by size"        },
  { "Shift-F4",       "Sort by date"        },
  { "F5",             "Confirm all"         },
  { "F6",             "Verbose"             },
  { "F8",             "Newer"               },
  { "F9",             "Confirm deletes"     },
  { "Home",           "Scroll to top"       },
  { "End",            "Scroll to bottom"    },
  { "Page Up",        "Page up"             },
  { "Page Down",      "Page down"           },
  { "Ctrl-Up",        "Scroll to top"       },
  { "Ctrl-Down",      "Scroll to bottom"    },
  { "Ctrl-Page Up",   "Scroll to top"       },
  { "Ctrl-Page Down", "Scroll to bottom"    },
  { "Double SELECT",  "Open item"           },
  { "Double ADJUST",  "Open, close viewer"  },
  { "Shift-Double",   "Close open viewer"   },
  { "SELECT-drag",    "Copy or load"        },
  { "ADJUST-drag",    "Copy, close viewer"  },
  { "Shift-drag",     "Move"                },
  { "Fireworks",      NULL                  },
  { "Space",          "Pause"               },
  { "F3",             "Save"                },
  { "C",              "Clear"               },
  { "W",              "Walls"               },
  { "M",              "Markers"             },
  { "<",              "Slower"              },
  { ">",              "Faster"              },
  { "SELECT",         "Explosion"           },
  { "ADJUST",         "Fleck explosion"     },
  { "Flowing",        NULL                  },
  { "Space",          "Pause"               },
  { "F3",             "Save"                },
  { "P",              "Pixels"              },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "<",              "Slower"              },
  { ">",              "Faster"              },
  { "Framing",        NULL                  },
  { "F3",             "Save"                },
  { "F8",             "Undo"                },
  { "F9",             "Redo"                },
  { "Ctrl-D",         "Duplicate"           },
  { "Delete",         "Delete"              },
  { "Ctrl-A",         "Select all"          },
  { "Ctrl-Z",         "Clear selection"     },
  { "Ctrl-F",         "Bring to front"      },
  { "Ctrl-B",         "Send to back"        },
  { "S",              "Snap to grid"        },
  { "G",              "Show grid"           },
  { "L",              "Lock to grid"        },
  { "Arrows",         "Nudge images"        },
  { "Shift-Arrows",   "Nudge by 8 pixels"   },
  { "Tab",            "Select next image"   },
  { "Shift-Tab",      "Select previous"     },
  { "Escape",         "Cancel drag"         },
  { "Home",           "Scroll to top"       },
  { "End",            "Scroll to bottom"    },
  { "Page Up",        "Page up"             },
  { "Page Down",      "Page down"           },
  { "Ctrl-Up",        "Scroll to top"       },
  { "Ctrl-Down",      "Scroll to bottom"    },
  { "Ctrl-Page Up",   "Scroll to top"       },
  { "Ctrl-Page Down", "Scroll to bottom"    },
  { "SELECT",         "Select image"        },
  { "ADJUST",         "Toggle image"        },
  { "SELECT-drag",    "Move images"         },
  { "Gradient",       NULL                  },
  { "F3",             "Save"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "S",              "Next shape"          },
  { "D",              "Next dither matrix"  },
  { "SELECT",         "Next dither matrix"  },
  { "ADJUST",         "Previous matrix"     },
  { "ADJUST-drag",    "Saturate, brighten"  },
  { "Greebling",      NULL                  },
  { "F3",             "Save"                },
  { "P",              "Random palettes"     },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "Space",          "Reseed"              },
  { "Left",           "Previous palette"    },
  { "Right",          "Next palette"        },
  { "SELECT",         "Reseed"              },
  { "ADJUST",         "Next palette"        },
  { "Hexing",         NULL                  },
  { "F3",             "Save"                },
  { "F5",             "Goto offset"         },
  { "F8",             "Undo"                },
  { "F9",             "Redo"                },
  { "Tab",            "Hex or characters"   },
  { "0-9 A-F",        "Type nibble (hex)"   },
  { "Printable",      "Type byte (chars)"   },
  { "Arrows",         "Move cursor"         },
  { "Page Up",        "Page up"             },
  { "Page Down",      "Page down"           },
  { "Home",           "Start of row"        },
  { "End",            "End of row"          },
  { "Ctrl-Home",      "Start of file"       },
  { "Ctrl-End",       "End of file"         },
  { "SELECT",         "Place cursor"        },
  { "Jottings",       NULL                  },
  { "Left",           "Character left"      },
  { "Right",          "Character right"     },
  { "Up",             "Line up"             },
  { "Down",           "Line down"           },
  { "Page Up",        "Page up"             },
  { "Page Down",      "Page down"           },
  { "Shift-Left",     "Word left"           },
  { "Alt-Left",       "Word left"           },
  { "Shift-Right",    "Word right"          },
  { "Alt-Right",      "Word right"          },
  { "Home",           "Start of line"       },
  { "Ctrl-Left",      "Start of line"       },
  { "End",            "End of line"         },
  { "Ctrl-Right",     "End of line"         },
  { "Ctrl-Home",      "Start of note"       },
  { "Ctrl-Up",        "Start of note"       },
  { "Ctrl-End",       "End of note"         },
  { "Ctrl-Down",      "End of note"         },
  { "Backspace",      "Delete left"         },
  { "Delete",         "Delete right"        },
  { "Shift-Backspace", "Delete word left"   },
  { "Alt-Backspace",  "Delete word left"    },
  { "Shift-Delete",   "Delete word right"   },
  { "Alt-Delete",     "Delete word right"   },
  { "Ctrl-Backspace", "Clear to line start" },
  { "Ctrl-Delete",    "Clear to line end"   },
  { "Ctrl-K",         "Clear to line end"   },
  { "Ctrl-U",         "Delete line"         },
  { "Escape",         "Stop editing"        },
  { "Double SELECT",  "Start editing"       },
  { "SELECT",         "Place caret"         },
  { "Keys",           NULL                  },
  { "Any but F keys", "Add to history"      },
  { "Lettering",      NULL                  },
  { "F3",             "Save face, preview"  },
  { "F8",             "Undo"                },
  { "F9",             "Redo"                },
  { "Ctrl-C",         "Copy glyph"          },
  { "Ctrl-V",         "Paste glyph"         },
  { "Delete",         "Clear glyph"         },
  { "Ctrl-A",         "Select all"          },
  { "Ctrl-Z",         "Clear selection"     },
  { "F4",             "Find character"      },
  { "Ctrl-I",         "Invert glyph"        },
  { "Shift-H",        "Flip horizontally"   },
  { "Shift-V",        "Flip vertically"     },
  { "Arrows",         "Nudge glyph"         },
  { "+",              "Zoom in"             },
  { "-",              "Zoom out"            },
  { "1-9",            "Zoom 100% to 900%"   },
  { "1-4",            "Grid scale"          },
  { "Ctrl-Wheel",     "Zoom at pointer"     },
  { "Double SELECT",  "Edit glyph"          },
  { "Shift-SELECT",   "Select range"        },
  { "SELECT-drag",    "Move glyph"          },
  { "ADJUST-drag",    "Copy glyph"          },
  { "SELECT-drag",    "Toggle ink (editor)" },
  { "ADJUST-drag",    "Clear ink (editor)"  },
  { "Drag strip",     "Set advance width"   },
  { "SELECT",         "Edit glyph (preview)" },
  { "Minesweeping",   NULL                  },
  { "N",              "New game"            },
  { "Arrows",         "Move cursor"         },
  { "Return",         "Uncover cell"        },
  { "Space",          "Flag cell"           },
  { "SELECT",         "Uncover cell"        },
  { "SELECT",         "Clear round number"  },
  { "ADJUST",         "Flag cell"           },
  { "Orbing",         NULL                  },
  { "F3",             "Save"                },
  { "1-4",            "Choose light"        },
  { "C",              "Light colour"        },
  { "M",              "Mutate"              },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "O",              "Toggle light"        },
  { "Arrows",         "Nudge light"         },
  { "Shift-Arrows",   "Shove light"         },
  { "SELECT",         "Choose or aim light" },
  { "SELECT-drag",    "Move light"          },
  { "Oscillating",    NULL                  },
  { "Space",          "Pause"               },
  { "F3",             "Save"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "Left",           "Previous frequencies" },
  { "Right",          "Next frequencies"    },
  { "<",              "Slower"              },
  { ">",              "Faster"              },
  { "SELECT",         "Next frequencies"    },
  { "ADJUST",         "Reverse drift"       },
  { "Painting",       NULL                  },
  { "F3",             "Save"                },
  { "F8",             "Undo"                },
  { "F9",             "Redo"                },
  { "Ctrl-X",         "Cut"                 },
  { "Ctrl-C",         "Copy"                },
  { "Ctrl-V",         "Paste"               },
  { "Ctrl-A",         "Select all"          },
  { "Ctrl-Z",         "Select none"         },
  { "Ctrl-I",         "Invert selection"    },
  { "T",              "Edit mask"           },
  { "F",              "Fill selection"      },
  { "Delete",         "Clear selection"     },
  { "Shift-H",        "Flip horizontally"   },
  { "Shift-V",        "Flip vertically"     },
  { "Shift-R",        "Rotate right"        },
  { "Shift-L",        "Rotate left"         },
  { "B",              "Pencil"              },
  { "H",              "Paintbrush"          },
  { "K",              "Wobbly brush"        },
  { "E",              "Eraser"              },
  { "L",              "Line"                },
  { "R",              "Rectangle"           },
  { "X",              "Filled rectangle"    },
  { "C",              "Ellipse"             },
  { "D",              "Filled ellipse"      },
  { "N",              "Path"                },
  { "M",              "Filled path"         },
  { "F",              "Fill (no selection)" },
  { "G",              "Gradient"            },
  { "P",              "Spray"               },
  { "S",              "Select"              },
  { "Q",              "Ellipse select"      },
  { "O",              "Lasso"               },
  { "W",              "Magic wand"          },
  { "I",              "Pick colour"         },
  { "V",              "Move"                },
  { "[",              "Smaller size"        },
  { "]",              "Larger size"         },
  { "+",              "Zoom in"             },
  { "-",              "Zoom out"            },
  { "1-9",            "Zoom 100% to 900%"   },
  { "Return",         "Commit move"         },
  { "Escape",         "End edit/move/select"},
  { "Arrows",         "Nudge selection"     },
  { "Shift-Arrows",   "Nudge by 8 pixels"   },
  { "Tab",            "Hide/show toolbars"  },
  { "Ctrl-Wheel",     "Zoom at pointer"     },
  { "Space-drag",     "Pan view"            },
  { "SELECT-drag",    "Use foreground"      },
  { "ADJUST-drag",    "Use background"      },
  { "Shift-drag",     "Keep square or angle" },
  { "Ctrl-drag",      "Draw from centre"    },
  { "Shift-drag",     "Add to selection"    },
  { "Alt-drag",       "Take from selection" },
  { "SELECT-drag",    "Move (Move tool)"    },
  { "ADJUST-drag",    "Copy (Move tool)"    },
  { "SELECT",         "Set foreground"      },
  { "ADJUST",         "Set background"      },
  { "ADJUST",         "Edit colour (chips)" },
  { "Palette",        NULL                  },
  { "SELECT",         "Choose colour"       },
  { "Double SELECT",  "Edit colour"         },
  { "Pinboard",       NULL                  },
  { "Double SELECT",  "Open pin"            },
  { "SELECT",         "Select pin"          },
  { "ADJUST",         "Toggle pin"          },
  { "SELECT-drag",    "Move pin"            },
  { "Shift-drop",     "Set backdrop image"  },
  { "Reading",        NULL                  },
  { "R",              "Reset"               },
  { "Resizing",       NULL                  },
  { "F3",             "Save"                },
  { "+",              "Zoom in"             },
  { "-",              "Zoom out"            },
  { "1-9",            "Zoom 100% to 900%"   },
  { "Ctrl-Wheel",     "Zoom at pointer"     },
  { "SELECT-drag",    "Pan image"           },
  { "Saturn",         NULL                  },
  { "Space",          "Pause"               },
  { "F3",             "Save"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "Left",           "Previous seed"       },
  { "Right",          "Next seed"           },
  { "SELECT",         "Next seed"           },
  { "ADJUST",         "Previous seed"       },
  { "Wheel",          "Zoom"                },
  { "Sofa",           NULL                  },
  { "Space",          "Pause"               },
  { "F3",             "Save"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "Up",             "Previous model"      },
  { "Down",           "Next model"          },
  { "S",              "Solid"               },
  { "L",              "Move light (solid)"  },
  { "Left",           "Rotate when paused"  },
  { "Right",          "Rotate when paused"  },
  { "<",              "Slower"              },
  { ">",              "Faster"              },
  { "SELECT",         "Pause"               },
  { "ADJUST",         "Next model"          },
  { "Wheel",          "Zoom"                },
  { "Sparking",       NULL                  },
  { "Space",          "Pause"               },
  { "F3",             "Save"                },
  { "M",              "Mutate"              },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "SELECT-drag",    "Move emitter"        },
  { "ADJUST-drag",    "Move attractor"      },
  { "Spectrum games", NULL                  },
  { "Ctrl-P",         "Pause"               },
  { "Ctrl-]",         "Faster"              },
  { "Ctrl-[",         "Slower"              },
  { "Ctrl-M",         "Monochromatic"       },
  { "Arrows",         "Kempston joystick"   },
  { ".",              "Kempston fire"       },
  { "Shift",          "Caps Shift"          },
  { "Other keys",     "Spectrum keyboard"   },
  { "Ctrl-Wheel",     "Single, double size" },
  { "Sudoku",         NULL                  },
  { "N",              "New game"            },
  { "R",              "Restart"             },
  { "Arrows",         "Move cursor"         },
  { "1-9",            "Enter digit"         },
  { "0",              "Clear cell"          },
  { "Space",          "Clear cell"          },
  { "Backspace",      "Clear cell"          },
  { "Delete",         "Clear cell"          },
  { "SELECT",         "Move, then next"     },
  { "ADJUST",         "Move, then previous" },
  { "Synthesising",   NULL                  },
  { "F3",             "Save"                },
  { "Ctrl-R",         "Randomise"           },
  { "R",              "Reset"               },
  { "SELECT-drag",    "Move tile origin"    },
  { "Texturing",      NULL                  },
  { "F3",             "Save"                },
  { "M",              "Mutate"              },
  { "Ctrl-R",         "Randomise"           },
  { "Space",          "Reseed"              },
  { "K",              "Next kind"           },
  { "G",              "Next grain"          },
  { "Left",           "Previous colours"    },
  { "Right",          "Next colours"        },
  { "Ctrl-D",         "Duplicate node"      },
  { "Delete",         "Delete node"         },
  { "Ctrl-Delete",    "Delete disconnected" },
  { "M",              "Mute node"           },
  { "S",              "Snap to grid"        },
  { "T",              "Tidy nodes"          },
  { "Delete",         "Delete effect"       },
  { "Escape",         "Reset effects"       },
  { "SELECT-drag",    "Move tile origin"    },
  { "ADJUST",         "Next colours"        },
  { "SELECT-drag",    "Move node or link"   },
  { "Double SELECT",  "Edit node"           },
  { "SELECT-drag",    "Reorder effects"     },
  { "Tagging",        NULL                  },
  { "F2",             "List"                },
  { "F3",             "Cloud"               },
  { "F4",             "Scaling off"         },
  { "F5",             "Scaling on"          },
  { "F6",             "Sort by name"        },
  { "Ctrl-F3",        "Selected first"      },
  { "Ctrl-R",         "Rename tag"          },
  { "Ctrl-K",         "Delete tag"          },
  { "Ctrl-N",         "New tag"             },
  { "Viewing",        NULL                  },
  { "Space",          "Next image"          },
  { "Shift-Space",    "Previous image"      },
  { "P",              "Pause"               },
  { "+",              "Zoom in"             },
  { "-",              "Zoom out"            },
  { "1-9",            "Zoom 100% to 900%"   },
  { "Arrows",         "Scroll"              },
  { "Page Up",        "Page up"             },
  { "Page Down",      "Page down"           },
  { "Home",           "Top left"            },
  { "End",            "Bottom"              },
  { "Ctrl-Wheel",     "Zoom at pointer"     },
  { "SELECT-drag",    "Pan image or tiles"  }
};

/* Depth in the tree of a shortcuts[] row: 0 for a category, 1 for a group, 2
 * for a shortcut. */
static int shortcuts_depth(size_t row)
{
  if (shortcuts[row].action == NULL)
    return 1;

  return shortcuts[row].action[0] == '\0' ? 0 : 2;
}

/* Rewrite a shortcuts[] key as a menu shortcut label (see
 * wuss_menu_item_t.shortcut): '^' for Ctrl, WUSS_MENU_SHIFT for Shift, then
 * the key in UPPERCASE, shortened where menus shorten it */
static void shortcuts_label(const char *keys, char *label, size_t size)
{
  static const struct
  {
    const char *name;
    const char *label;
  }
  names[] =
  {
    { "Backspace", "BKSP" },
    { "Delete",    "DEL"  },
    { "Escape",    "ESC"  },
    { "Insert",    "INS"  },
    { "Page Down", "PGDN" },
    { "Page Up",   "PGUP" }
  };

  const char *ctrl;
  const char *shift;
  size_t      i;

  ctrl = "";
  if (strncmp(keys, "Ctrl-", 5) == 0)
  {
    ctrl  = "^";
    keys += 5;
  }

  shift = "";
  if (strncmp(keys, "Shift-", 6) == 0)
  {
    shift = WUSS_MENU_SHIFT;
    keys += 6;
  }

  for (i = 0; i < NELEMS(names); i++)
    if (strcmp(keys, names[i].name) == 0)
      keys = names[i].label;

  (void) snprintf(label, size, "%s%s%s", ctrl, shift, keys);
  for (; *label != '\0'; label++)
    if (*label >= 'a' && *label <= 'z')
      *label += 'A' - 'a';
}

/* Size the keys column to the widest keycap. Returns the width of a whole
 * row. */
static int shortcuts_measure(shortcuts_task_t *task)
{
  const wuss_t  *wuss;
  int            slot;
  int            keys_width, action_width;
  size_t         i;
  char           label[32];
  bmfont_width_t width;

  wuss = task->base.wuss;
  slot = wuss_get_font_n(wuss, wuss_FONT_SLOT_BOLD) != NULL
       ? wuss_FONT_SLOT_BOLD
       : wuss_FONT_SLOT_REGULAR;

  keys_width   = 0;
  action_width = 0;
  for (i = 0; i < NELEMS(shortcuts); i++)
  {
    if (shortcuts_depth(i) < 2)
      continue;

    shortcuts_label(shortcuts[i].keys, label, sizeof(label));
    width = 0;
    (void) wuss_text_measure(wuss, slot, label, (int) strlen(label), INT_MAX,
                             NULL, &width);
    keys_width   = MAX(keys_width, (int) width);
    width        = task_text_width(wuss, shortcuts[i].action);
    action_width = MAX(action_width, (int) width);
  }

  /* room for the keycap's own padding, then a gap */
  task->keys_width = keys_width + wuss_STD_GAP * 4;
  return task->keys_width + action_width;
}

/* wuss_treeview_leaf_fn_t: the keys in a keycap, as menus show them, then the
 * action */
static void shortcuts_draw_leaf(wuss_treeview_t *tv,
                                screen_t        *scr,
                                int              index,
                                const box_t     *box,
                                colour_t         fg,
                                colour_t         bg,
                                void            *opaque)
{
  const shortcuts_task_t *task;
  const char             *action;
  int                     ascent;
  point_t                 pos;
  char                    label[32];

  NOT_USED(tv);

  task   = opaque;
  action = shortcuts[index].action;

  bmfont_get_info(wuss_get_font(task->base.wuss), NULL, NULL, &ascent, NULL);
  /* centre the ascent alone, as menu rows do */
  pos.x = box->x0 + task->keys_width;
  pos.y = box->y0 + (box->y1 - box->y0 - ascent) / 2 + ascent;

  shortcuts_label(shortcuts[index].keys, label, sizeof(label));
  wuss_shortcut_draw(task->base.wuss, scr, label, bg, box->x0, box->y0,
                     box->y1, pos.y);
  (void) wuss_text_draw(task->base.wuss, wuss_FONT_SLOT_REGULAR, scr, action,
                        (int) strlen(action), fg, bg, &pos, NULL);
}

/* Give the treeview the categories and groups as branches and the shortcuts as
 * leaves. A node's depth-first index is then its row in shortcuts[]. */
static result_t shortcuts_fill(shortcuts_task_t *task)
{
  result_t rc;
  ntree_t *root;
  ntree_t *parents[3]; /* for a node of each depth */
  size_t   i;
  ntree_t *node;
  int      depth;

  rc = ntree_new(NULL, &root);
  if (rc != result_OK)
    return rc;

  parents[0] = parents[1] = parents[2] = root;
  for (i = 0; i < NELEMS(shortcuts); i++)
  {
    rc = ntree_new(NULL, &node);
    if (rc != result_OK)
      goto exit;

    ntree_set_data(node, (void *) shortcuts[i].keys);
    depth = shortcuts_depth(i);
    rc    = ntree_append(parents[depth], node);
    if (rc != result_OK)
    {
      ntree_delete(node);
      goto exit;
    }

    if (depth < 2)
      parents[depth + 1] = node;
  }

  rc = wuss_treeview_set_tree(task->tv, root);

exit:
  ntree_delete(root);
  return rc;
}

static result_t shortcuts_init(shortcuts_task_t *task)
{
  result_t rc;
  int      row_width;
  int      cell;
  size2d_t size;

  row_width = shortcuts_measure(task);

  /* the treeview's margins and three levels of indent, then the row */
  cell = wuss_std_height(task->base.wuss, wuss_STD_LABEL) + wuss_STD_GAP;
  size = SIZE2D(wuss_STD_GAP * 2 + cell * 3 + row_width,
                wuss_STD_GAP * 2 + cell * SHORTCUTS_ROWS);

  /* no horizontal scrollbar: the treeview keeps the window wide enough */
  rc = wuss_window_create_at(task->base.delegate, &task_place, size,
                             "Shortcuts",
                             (wuss_WINDOW_DEFAULT & ~wuss_WINDOW_HSCROLL) |
                             wuss_WINDOW_FOCUSABLE,
                             wuss_NO_BACKDROP, size, SIZE2D(0, 0),
                             &task->base.window);
  if (rc != result_OK)
    return rc;

  rc = wuss_treeview_create(task->base.window, &task->tv);
  if (rc != result_OK)
    return rc;

  wuss_treeview_set_background(task->tv, wuss_COLOUR_WHITE);
  wuss_treeview_set_leaf_draw(task->tv, shortcuts_draw_leaf, row_width, task);

  rc = shortcuts_fill(task);
  if (rc != result_OK)
    return rc;

  wuss_treeview_expand_all(task->tv, 0);
  wuss_treeview_expand(task->tv, 0, 1); /* the first category */
  wuss_treeview_expand(task->tv, 1, 1); /* and its first group */
  wuss_treeview_set_full_width(task->tv, 1);

  WUSS_MENU_ITEM(task->menu_items, SHORTCUTS_MENU_EXPAND_ALL, "Expand all",
                 wuss_MENU_ITEM_NONE);
  WUSS_MENU_ITEM(task->menu_items, SHORTCUTS_MENU_COLLAPSE_ALL,
                 "Collapse all", wuss_MENU_ITEM_NONE);
  WUSS_MENU_TITLE(task->base.menu, "Shortcuts", task->menu_items,
                 NELEMS(task->menu_items));

  return result_OK;
}

static void shortcuts_menu_select(shortcuts_task_t *task, int index)
{
  wuss_treeview_expand_all(task->tv, index == SHORTCUTS_MENU_EXPAND_ALL);
}

static result_t shortcuts_handle(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  shortcuts_task_t *st;

  NOT_USED(window);

  st = task_data;

  if (event->kind == wuss_EVENT_QUIT)
  {
    wuss_treeview_destroy(st->tv);
    return result_OK;
  }

  if (st->tv == NULL)
    return result_OK;

  switch (event->kind)
  {
  case wuss_EVENT_RELAYOUT: /* the font may have changed */
    wuss_treeview_set_leaf_draw(st->tv, shortcuts_draw_leaf,
                                shortcuts_measure(st), st);
    return result_OK;

  case wuss_EVENT_MENU_SELECT:
    if (event->data.menu_select.menu == &st->base.menu)
      shortcuts_menu_select(st, event->data.menu_select.index);
    return result_OK;

  case wuss_EVENT_MOUSE:
    if (event->data.mouse.action == wuss_MOUSE_DOWN &&
        (event->data.mouse.button & wuss_BUTTON_MENU))
      return wuss_menu_open_at_pointer(st->base.delegate, &st->base.menu,
                                       &st->base.menu_handle);
    break;

  case wuss_EVENT_KEY: /* leave it to the launcher's shortcuts */
    return result_WUSS_KEY_UNCLAIMED;

  default:
    break;
  }

  (void) wuss_treeview_handle_event(st->tv, event);
  return result_OK;
}

result_t shortcuts_app_create(wuss_t *wuss)
{
  static const taskapp_desc_t desc =
  {
    .name          = "Shortcuts",
    .purpose       = "Key and mouse shortcut list",
    .instance_size = sizeof(shortcuts_task_t),
    .init          = (taskapp_init_fn_t) shortcuts_init,
    .handle        = shortcuts_handle
  };

  return taskapp_install(wuss, &desc);
}

#endif /* WUSS_APP */
