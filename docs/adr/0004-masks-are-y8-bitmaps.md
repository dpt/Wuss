# 4. Masks are y8 bitmaps, drawn with DPTLib's paint tools

Status: accepted

## Context

Painting and Effecting both need a soft mask: a per-pixel level, from 0 to
255, that limits how much of a change reaches each pixel. Painting already
had a hard selection, a `geom/region.h` region. Effecting had no way to
limit its effect stack at all.

We wanted one way to make and edit masks that both tasks could share, and
considered three models:

- **Region only.** Keep `region_t` and give it soft edges. A region holds
  sparse runs of set pixels, so it cannot hold a level per pixel.
- **Task-private masks.** Each task keeps its own buffer and its own tools.
  Painting's drawing tools would not reach Effecting.
- **y8 bitmaps.** A mask is an ordinary `pixelfmt_y8` `bitmap_t`. DPTLib's
  screen, blur and paint code learn y8, so every drawing tool works on a
  mask as it does on a canvas.

## Decision

A mask is a `pixelfmt_y8` bitmap of the image's size. DPTLib gains y8
support in the span, colour, conversion, load and save code and in
`screen_*`, `effects_blur_apply` on y8, the drawing tools in
`framebuf/paint.h` (brush, rectangle, ellipse, path and flood fill), and
`effects_blend_mask`, which blends two bitmaps through a mask.

The region stays. Painting has two selection modes: Hard, a region, and
Soft, a region plus a mask. The region is the mask's pixels at 128 and over,
so moves, transforms and the ants keep working on it.

Wuss gains `apps/wuss/tasks/common/maskedit.{c,h}`, a "Mask" pane of tools
that paint a mask over a task's image. Effecting uses it. Painting does not:
its own tools already draw on the mask during a mask edit.

## Reasons

- One drawing path. A mask edit in Painting is the canvas tools pointed at a
  y8 screen, so it gets every tool, symmetry and undo with no copies.
- The blend is one function in DPTLib, used by Painting's soft selection and
  by `effectstack_run`, so the two cannot drift apart.
- A y8 mask loads and saves as a greyscale PNG, so the user can make one in
  any image editor.

## Consequences

- The mask costs one byte per pixel, whatever the selection's shape. A hard
  selection still costs only its runs.
- A mask is for one image. Effecting drops it when a new image loads, and
  Painting drops it when the selection moves or transforms.
- `maskedit` keeps its own one-step undo (Undo again redoes). Painting's
  mask edit uses the document's undo.
- New DPTLib API lands first. Wuss then bumps its DPTLib pin.
