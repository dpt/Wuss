/* wuss/tasks/shortcuts/shortcuts.c -- keyboard and mouse shortcut list task */

#ifdef WUSS_APP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FORTIFY
#include "fortify/fortify.h"
#endif

#include "base/utils.h"
#include "framebuf/bmfont.h"
#include "wuss/gadget/gridview.h"
#include "wuss/icon.h"
#include "wuss/menu.h"
#include "wuss/task.h"
#include "wuss/window.h"

#include "../apps.h"
#include "../common/taskapp.h"
#include "../common/common.h"

#define SHORTCUTS_LABEL_CHARS 20 /* label column width */
#define SHORTCUTS_COLUMNS      2 /* keys, then action */
#define SHORTCUTS_ROWS        21 /* window opens at most this many tall */
#define SHORTCUTS_MAX_PAIRS   16 /* most pairs of columns side by side */

/* shows every keyboard shortcut and mouse action as pairs of grid columns: the
 * keys or buttons, then what they do. The list runs down each pair in turn,
 * with as many pairs as the window has room for */
typedef struct shortcuts_task
{
  taskapp_instance_t base;
  wuss_gridview_t   *gv;
  int                columns; /* the grid's, when last flowed */
  int                starts[SHORTCUTS_MAX_PAIRS + 1]; /* first row of
                                                       * shortcuts[] in each
                                                       * pair, then the end */
}
shortcuts_task_t;

/* First the chords handled ahead of any window's task: tasks_system_key, the
 * main loop's key case and tasks_launcher_key in apps/wuss, the core's drag and
 * menu cancels, and the writable field keys in wuss__writable_key. Then, by
 * task, each task's menu shortcuts and direct keys. A system chord wins over a
 * task's key, so a shortcut it shadows is left out. Mouse actions follow the
 * keys in each group; MENU opens a menu nearly everywhere, so only the system
 * group lists it. Keep in step with those. A row with no action is a group
 * heading. */
static const struct
{
  const char *keys;
  const char *action;
}
shortcuts[] =
{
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
  { "SELECT",         "Pause"               },
  { "ADJUST-drag",    "Rotate"              },
  { "Wheel",          "Zoom"                },
  { "Duckling",       NULL                  },
  { "SELECT",         "Poke duckling"       },
  { "SELECT-drag",    "Move duckling"       },
  { "Effecting",      NULL                  },
  { "F3",             "Save"                },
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
  { "SELECT",         "Explosion"           },
  { "ADJUST",         "Fleck explosion"     },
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
  { "R",              "Random palettes"     },
  { "Ctrl-R",         "Randomise"           },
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
  { "Resizing",       NULL                  },
  { "F3",             "Save"                },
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
  { "SELECT",         "Pause"               },
  { "ADJUST",         "Next model"          },
  { "Wheel",          "Zoom"                },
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
  { "Texturing",      NULL                  },
  { "F3",             "Save"                },
  { "M",              "Mutate"              },
  { "Ctrl-R",         "Randomise"           },
  { "Space",          "Reseed"              },
  { "K",              "Next kind"           },
  { "G",              "Next grain"          },
  { "Left",           "Previous colours"    },
  { "Right",          "Next colours"        },
  { "Delete",         "Delete node"         },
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

/* Share the groups out between pairs of columns at most rows tall, keeping
 * each group whole. Fills in starts. Returns zero if they do not fit. */
static int shortcuts_pack(int pairs, int rows, int *starts)
{
  const int nshortcuts = (int) NELEMS(shortcuts);
  int       pair;
  int       group, end;

  pair      = 0;
  starts[0] = 0;
  for (group = 0; group < nshortcuts; group = end)
  {
    for (end = group + 1; end < nshortcuts; end++)
      if (shortcuts[end].action == NULL)
        break;

    while (end - starts[pair] > rows)
    {
      if (starts[pair] == group || pair + 1 == pairs)
        return 0;
      starts[++pair] = group;
    }
  }

  while (pair < pairs)
    starts[++pair] = nshortcuts;

  return 1;
}

/* If the grid's column count has changed, share the list out again. The grid
 * fills row by row, so give it enough cells for the tallest pair. */
static result_t shortcuts_flow(shortcuts_task_t *task)
{
  const int nshortcuts = (int) NELEMS(shortcuts);
  int       columns;
  int       pairs;
  int       rows;

  columns = wuss_gridview_get_columns(task->gv);
  if (columns == task->columns)
    return result_OK;

  task->columns = columns;

  pairs = columns / SHORTCUTS_COLUMNS;
  if (pairs == 0) /* too narrow for a pair: each action goes below its keys */
    return wuss_gridview_set_count(task->gv, nshortcuts * SHORTCUTS_COLUMNS);

  rows = DIVIDE_ROUNDING_UP(nshortcuts, pairs);
  while (!shortcuts_pack(pairs, rows, task->starts))
    rows++;

  return wuss_gridview_set_count(task->gv, rows * columns);
}

/* The text for a cell of the grid, and whether it is a group heading or keys.
 * NULL if the cell is blank. */
static const char *shortcuts_cell_text(const shortcuts_task_t *task,
                                       int                     index,
                                       int                    *heading,
                                       int                    *keys)
{
  int column;
  int pair;
  int i;

  column = index % SHORTCUTS_COLUMNS;
  i      = index / SHORTCUTS_COLUMNS;
  if (task->columns >= SHORTCUTS_COLUMNS)
  {
    column = index % task->columns;
    pair   = column / SHORTCUTS_COLUMNS;
    if (pair >= task->columns / SHORTCUTS_COLUMNS)
      return NULL; /* an odd column left over */

    column %= SHORTCUTS_COLUMNS;
    i       = task->starts[pair] + index / task->columns;
    if (i >= task->starts[pair + 1])
      return NULL;
  }
  else if (i >= (int) NELEMS(shortcuts))
  {
    return NULL; /* spare cells, if the count could not be cut */
  }

  *heading = (shortcuts[i].action == NULL);
  *keys    = (column == 0 && !*heading);
  return (column == 0) ? shortcuts[i].keys : shortcuts[i].action;
}

/* wuss_gridview_item_fn_t: even cells are keys, odd cells actions, then blanks;
 * used only to measure the cell, so the order does not matter:
 * shortcuts_draw_cell does the drawing */
static void shortcuts_item(wuss_gridview_t      *gridview,
                           int                   index,
                           wuss_gridview_item_t *out,
                           void                 *opaque)
{
  NOT_USED(gridview);
  NOT_USED(opaque);

  if (index / 2 >= (int) NELEMS(shortcuts))
    return;

  out->label = (index & 1) ? shortcuts[index / 2].action
                           : shortcuts[index / 2].keys;
}

/* the system palette's nearest entry to an RGB value */
static colour_t shortcuts_colour(const shortcuts_task_t *task,
                                 int                     r,
                                 int                     g,
                                 int                     b)
{
  return wuss_get_palette(task->base.wuss, NULL)[wuss_nearest_colour(task->base.wuss,
                                                                r, g, b)];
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

/* wuss_gridview_draw_fn_t: the cell's text left-aligned: keys in a keycap, as
 * menus show them, and a group heading in the bold weight
 * (wuss_FONT_SLOT_BOLD) when one was supplied. The gridview has already filled
 * the background. */
static result_t shortcuts_draw_cell(wuss_gridview_t    *gv,
                                    const wuss_event_t *event,
                                    int                 index,
                                    const box_t        *screen_box,
                                    void               *opaque)
{
  shortcuts_task_t *task;
  const char       *text;
  int               heading;
  int               keys;
  int               slot;
  int               ascent;
  point_t           pos;
  char              label[32];

  NOT_USED(gv);

  task = opaque;
  text = shortcuts_cell_text(task, index, &heading, &keys);
  if (text == NULL)
    return result_OK;

  slot = (heading &&
          wuss_get_font_n(task->base.wuss, wuss_FONT_SLOT_BOLD) != NULL)
       ? wuss_FONT_SLOT_BOLD
       : wuss_FONT_SLOT_REGULAR;
  bmfont_get_info(wuss_get_font_n(task->base.wuss, slot), NULL, NULL, &ascent,
                  NULL);
  pos.x = screen_box->x0 + wuss_STD_GAP;
  /* centre the ascent alone, as menu rows do */
  pos.y = screen_box->y0 + (screen_box->y1 - screen_box->y0 - ascent) / 2 +
          ascent;
  if (keys)
  {
    shortcuts_label(text, label, sizeof(label));
    wuss_shortcut_draw(task->base.wuss, event->data.redraw.scr, label,
                       shortcuts_colour(task, 0xFF, 0xFF, 0xFF), pos.x,
                       screen_box->y0, screen_box->y1, pos.y);
    return result_OK;
  }

  return wuss_text_draw(task->base.wuss, slot, event->data.redraw.scr, text,
                        (int) strlen(text),
                        shortcuts_colour(task, 0x00, 0x00, 0x00),
                        shortcuts_colour(task, 0xFF, 0xFF, 0xFF), &pos, NULL);
}

static result_t shortcuts_init(shortcuts_task_t *task)
{
  result_t rc;

  rc = wuss_gridview_window_create(task->base.delegate, &task_place,
                                   "Shortcuts",
                                   (int) NELEMS(shortcuts) * 2,
                                   shortcuts_item, SHORTCUTS_LABEL_CHARS,
                                   NULL, task, 0, &task->gv,
                                   &task->base.window);
  if (rc != result_OK)
    return rc;

  wuss_gridview_set_layout(task->gv, SHORTCUTS_MAX_PAIRS * SHORTCUTS_COLUMNS,
                           0, 0);
  /* text only, so no glyph spacing; lines as tall as a menu's rows */
  wuss_gridview_set_padding(task->gv, wuss_STD_GAP * 2, 2, wuss_STD_GAP);
  wuss_gridview_set_draw(task->gv, shortcuts_draw_cell, 0);
  wuss_gridview_set_background(task->gv,
                               shortcuts_colour(task, 0xFF, 0xFF, 0xFF));
  wuss_gridview_fit_window(task->gv, SHORTCUTS_COLUMNS, SHORTCUTS_ROWS,
                           &task_place);

  return shortcuts_flow(task);
}

static result_t shortcuts_handle(wuss_window_t      *window,
                                 const wuss_event_t *event,
                                 void               *task_data)
{
  result_t          rc;
  shortcuts_task_t *st;

  NOT_USED(window);

  rc = result_OK;
  st = task_data;

  switch (event->kind)
  {
  case wuss_EVENT_QUIT:
    wuss_gridview_destroy(st->gv);
    return result_OK;

  case wuss_EVENT_PALETTE:
    if (st->gv != NULL)
    {
      wuss_gridview_set_background(st->gv,
                                   shortcuts_colour(st, 0xFF, 0xFF, 0xFF));
    }
    break;

  default:
    break;
  }

  if (st->gv != NULL)
  {
    (void) wuss_gridview_handle_event(st->gv, event, &rc);
    if (rc == result_OK)
      rc = shortcuts_flow(st);
  }

  return rc;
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
