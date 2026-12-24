/* wuss/tasks/lettering/lettering-face.h -- Lettering's whole-face checks */

#ifndef TASKS_LETTERING_FACE_H
#define TASKS_LETTERING_FACE_H

#include "framebuf/bmfont.h"

/* non-zero if glyph gid has any ink */
int letteringface_inked(bmfont_t *font, int gid);

/* the cell bottom, as bmfont keeps it: the last row when the baseline is
 * past the cell (no grid rows), else ascent + descent */
int letteringface_cell_bottom(bmfont_t *font);

/* non-zero if bmfont_resize accepts the cell edit, which adds (or, if
 * negative, removes) columns and rows at each edge: the cell 3 to 32 wide,
 * 2+ tall and its height + 1 no more than 3x its width, and the baseline,
 * which moves with the top edge, still above the cell bottom */
int letteringface_cell_edit_fits(bmfont_t *font,
                                 int       left,
                                 int       top,
                                 int       right,
                                 int       bottom);

/* mirror glyph gid in place. Horizontally it mirrors within its advance
 * width, or the whole cell if it has none; ink past the advance stays.
 * Vertically (vertical non-zero) it mirrors the whole cell */
void letteringface_flip(bmfont_t *font, int gid, int vertical);

/* cell edges, as bits, for the transforms to say where ink would leave */
#define LETTERINGFACE_EDGE_LEFT   1u
#define LETTERINGFACE_EDGE_TOP    2u
#define LETTERINGFACE_EDGE_RIGHT  4u
#define LETTERINGFACE_EDGE_BOTTOM 8u

/* slant glyph gid in place, to make an italic: shear it right by a pixel
 * every four rows above the baseline, and left below it, so the baseline
 * stays put. The advance does not change. If any ink would leave the cell,
 * change nothing and return the edges it would cross, else zero */
unsigned letteringface_slant(bmfont_t *font, int gid);

/* the edges that bmfont_spread() would copy glyph gid's ink across, with
 * matrix a set of bmfont_SPREAD() bits. Zero if no ink would be lost */
unsigned letteringface_spread_edges(bmfont_t *font,
                                    int       gid,
                                    unsigned  matrix);

/* the columns and rows Trim removes at each edge (left, top, right, bottom):
 * the blank margin outside every glyph's ink and advance width, less what
 * keeps the baseline and cell bottom inside and the cell a size bmfont
 * accepts. Return non-zero if there is anything to trim */
int letteringface_trim_edges(bmfont_t *font, int edges[4]);

/* where Compact puts each glyph: map[gid] is its new glyph ID, or -1 if it
 * is discarded, as it has no ink and maps no space character. Kept glyphs
 * are sorted by their lowest codepoint. Glyphs with no codepoints go last,
 * in their old order. map may be NULL. Return non-zero if Compact would
 * change the face: a glyph moves, a discarded glyph has codepoints, or a row
 * empties. Return -1 if map is not NULL and there is no memory to sort */
int letteringface_compacts(bmfont_t *font, int *map);

/* where Populate puts a glyph for each of the length codepoints from base:
 * gids[i] is the glyph ID for base + i, or -1 to leave it alone, as it has a
 * glyph with ink or a space character, or is a surrogate. A codepoint mapped
 * to an empty glyph keeps that glyph. The others take the cells after the
 * last one that has ink or a codepoint. Return the glyph count the face then
 * needs, which can be more than it has. Changes nothing */
int letteringface_populate_plan(bmfont_t     *font,
                                unsigned long base,
                                int           length,
                                int          *gids);

/* make glyph gid the placeholder for codepoint cp: map cp to it, if cp has
 * no glyph, and draw a hollow box on the baseline, as bmfont draws for an
 * unmapped codepoint. A space character stays blank */
result_t letteringface_populate(bmfont_t *font, int gid, unsigned long cp);

#endif /* TASKS_LETTERING_FACE_H */
