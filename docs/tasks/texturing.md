# [Wuss](https://github.com/dpt/Wuss) > texturing

Texturing makes tileable procedural textures in the `wuss` app, in the
manner of the RISC OS desktop backdrops. Each texture is a 256 x 256 tile
that repeats with no seam, as every noise lattice wraps at the tile's edge.
The texture is the output of a node graph, which you can edit in its own
window.

The sources are in `apps/wuss/tasks/texturing/`:

- `texturing.c`: the windows, menus, dialogues and input.
- `texturing-gen.c`: the node kinds, generators, colour schemes and presets.
  It has no wuss dependency, so `texturinggen_test` runs headless. The test
  is in `libraries/wuss/test/texturing-gen-test.c`.
- `texturing-expr.c`: compiles and runs the formulae of Expression nodes. The
  same test covers it.
- `texturing-file.c`: loads and saves graphs. The same test covers it.

The graph is a DPTLib `nodegraph_t` (`datastruct/nodegraph.h`). The graph
window is a `wuss_nodeview_t` gadget. Effects nodes use the shared effect
stack in `apps/wuss/tasks/common/effectstack.c`, with its `wrap` set.

## Using it

![Texturing with a texture behind its node graph](../images/tasks/texturing.png)

Run `wuss -t Texturing` (or pick Texturing from the Apps folder). The window
shows the tile repeated twice each way, so that a seam would show. A small
crosshair marks each tile's top left corner.

- A SELECT drag moves the tiles.
- ADJUST steps to the next colour scheme.

Once a click has given the window the input focus:

- `Space` reseeds every Seed node.
- `Left` and `Right` step the colour scheme.
- `K` rebuilds the chain with the next generator.
- `G` steps the Tone's grain through None, Light and Heavy.

A key that steps the scheme acts on the selected Colours node, else on the
first Colours node.

The window's menu has:

- **Save**: each row of its submenu opens a Save As box:
  - **Graph**: saves the node graph, so that you can edit it again later. This
    is the window's document: the title shows its name, with a `*` while it
    has unsaved changes.
  - **Image**: exports one tile as a PNG. Drag the Save As icon to another
    task to send it the tile as an image. An export does not count as a save.

  `F3` opens the box that you last saved from, which is Graph's at first.
- **Display**: **Dithering** picks Nearest, Bayer or Blue noise, for the
  desktop's few colours. It changes only the view, not the tile.
- **Reset origin**: puts the tiles back where they started. It is shaded when
  they are already there.
- **Graph**: opens the graph window.
- **Presets**: replaces the graph with a preset chain and keeps the seed.
  The presets are Canvas, Gingham, Granite, Lava, Marble, Masonry, Oak,
  Pebbled, Plaster, Polka, Rough, Streaked, Tweed and Veined.
- **Mutate** (`M`): nudges the parameters of the selected node, or of every
  generator, by up to 15% of each range. The seed and scheme stay.
- **Randomise** (`Ctrl-R`): picks fresh seeds, a generator and a scheme.

Presets, `K` and Randomise build the standard chain. A generator feeds a
Tone, the Tone feeds a Colourise, and the Colourise feeds the Output. One
Seed node feeds the generator and the Tone. One Colours node feeds the
Colourise. `K` and Randomise keep the Tone's grain and level.

To open a saved graph, double-click it in Filing, or drop it on Texturing's
icon or on either of its windows. It opens in a new window. A file that is
not a texture graph, or that is damaged, gives an error and opens nothing.

### The graph window

Each node is a box titled with its kind and a number. Its inputs are discs
on its left edge and its output is a disc on its right. The node's body
names each input beside its disc, then lists the node's settings. Ports and
links are coloured by type:

- blue: values, a tile of unclamped numbers
- purple: a colour scheme of 256 colours
- orange: a seed
- green: an image, a tile of RGBA pixels.

A legend at the window's bottom left names these types. It stays there as the
graph scrolls. Clicks go through it to the graph.

To edit the graph:

- SELECT on a node selects it and drags it about.
- SELECT on an output port drags out a link. Release it over an input of
  the same type to make the link.
- SELECT on a linked input lifts its link off. Drop it on another input, or
  on nothing to break it.
- Double-click a node to edit it. Most nodes open a dialogue of their
  parameters by the pointer. A Seed node rerolls its seed. An Effects node
  opens its effect stack. A Ramp node opens the colour ramp editor. An
  Expression node asks for its formula.
- MENU over a Colours node opens its list of schemes.
- Drop a PNG or JPEG on the window to load it into the Picture node under
  the pointer, or into a new Picture node there.

The graph window's menu has:

- **Add**: puts a node at the pointer, from these submenus:
  - **Input**: Fill, Colours, Ramp, Seed and Picture.
  - **Generate**: the 17 generators.
  - **Adjust**: Tone, Curve, Relief, Warp, Move, Caustics, Erosion and
    Wind.
  - **Combine**: Blend, Maths and Expression.
  - **Image**: Colourise, Effects, Seamless, Regions and Normals.
- **Duplicate** (`Ctrl-D`): copies the selected node, with its settings and
  the links into its inputs. You cannot duplicate the Output.
- **Delete** (`Delete`): removes the selected node. You cannot delete the
  Output.
- **Delete disconnected** (`Ctrl-Delete`): removes every node that the Output
  does not depend on, whether or not it has links.
- **Mute** (`M`): makes the selected node pass its input through unchanged,
  until you pick Mute again. A muted node shows "Muted" and hides its
  settings.
  You can mute a node that has an input of its output's type: Tone, Curve,
  Relief, Warp, Move, Caustics, Erosion, Wind, Blend, Maths, Expression,
  Effects, Seamless and Regions. It passes its first linked input of that type, but a Relief
  prefers its base.
- **Snap to grid** (`S`): when ticked, as it is at first, nodes that you drag,
  add, duplicate or tidy land on the grid behind them.
- **Tidy** (`T`): lays the nodes out again.

A new node goes to the nearest place that is clear of the other nodes. MENU
over a node selects it, so these rows act on it.

Closing the texture window closes the graph window and every effect stack
too.

### Nodes

The generators each take a seed and give values. A "Scale" is the log2 of
the lattice cells across the tile, so higher is finer.

| Generator | Parameters |
|-----------|------------|
| Clouds    | Scale, Contrast, Detail, Warp |
| Marble    | Scale, Veins, Turbulence, Slant |
| Wood      | Scale, Rings, Roughness, Detail |
| Cells     | Scale, Contrast, Jitter, Edges, Mode (Distance, Flat, Flagstone, Spots, Vein or Wires) |
| Stone     | Scale, Relief, Patches, Light, Highlights |
| Weave     | Thread, Relief, Wobble, Pattern (plain, twill or basket) |
| Veins     | Scale, Width, Stretch, Dark |
| Checks    | Scale, Low, High |
| Gradient  | Across, Down, Low, High |
| Stripes   | Across, Down, Width, Low, High |
| Dots      | Scale, Size, Softness, Stagger |
| Bricks    | Courses, Bricks, Mortar, Shade |
| Scatter   | Scale, Size, Variation, Shape (Cone, Dome, Star or Ring), Overlap (Highest or Sum) |
| Tiles     | Across, Down, Line, Softness, Shape (Hexagons, Triangles or Scales) |
| Turbulence | Scale, Bands, Warp, Detail |
| Water     | Drops, Size, Rings, Strength, Phase |
| Scratches | Number, Length, Width, Angle, Spread |

Cells's modes all start from points strewn over the tile, each with the cell of
pixels nearest to it:

- **Distance**: dark at each point and lighter away from it.
- **Flat**: one value for each cell, like a mosaic. Raise Edges to add leading,
  like stained glass.
- **Flagstone**: paving with thin dark joints.
- **Spots**: skin or bubbles, from three sizes of cell together.
- **Vein**: bright lines between the cells, like cracks or netting.
- **Wires**: angular lines, like a circuit board.

Edges changes only Distance and Flat.

Tiles covers the tile with hexagons, triangles or overlapping scales. Across is
the number of shapes in a row, and Down is the number of pairs of rows, as the
rows must be even in number to tile. Hexagons and triangles are closest to
regular when Down is about 0.6 of Across, such as 7 and 4. Line is the width in
pixels of the dark line between shapes. Softness is how far the edge's fade
reaches towards the middle, as a percentage. At 100 with a Relief node, the
shapes look cut like gems, or like fish scales.

Scatter strews shapes about, one at a random place in each lattice cell. Size
is the largest radius, as a percentage of a cell. Variation makes some shapes
smaller and lower. Overlap sets what overlapping shapes give: the highest of
them or their sum. For gravel or pebbles, link Domes to a Relief's Height. For
a night sky, use Stars.

Turbulence draws bands that swirl like oil on water or marbled paper. Each
octave of its noise pushes the next one about. Warp is the furthest, in pixels,
that the first octave pushes. Bands sets how often the values rise and fall.

Water draws the rings of drops that fall at random places. Size is how far the
rings of a drop reach, as a percentage of half the tile, and Rings is how many
there are. Phase moves them outwards. Strength is their height, and above 100
the crests fold back on themselves. Link it to a Relief's Height for a lit
surface, or to a Caustics node for the light on the floor below.

Scratches draws light lines at random places on black. Length is that of the
longest, as a percentage of the tile, and Width is in pixels. Angle is the way
they run, in degrees clockwise from upright, and Spread the most that each turns
from it. For brushed metal, use many long scratches 1 pixel wide with little
Spread. To scratch another texture, combine the two with a Maths node.

The other nodes:

- **Tone**: adds per-pixel grain, from its seed, and a level to every value.
  The level moves a stepped scheme's balance between its tones.
- **Curve**: reshapes values, clamped to 0..255, through a curve. Shape is
  Sawtooth, Triangle, Sine, Bell, Round or Steps. Repeats sets how many times
  the shape runs over the range and Shift moves its start. Bias and Gain bend
  the result, and 50 leaves it alone. A Sawtooth with one repeat and no shift
  changes nothing.
- **Relief**: lights its Height input as a height field and adds the result to
  its Base input. An unlinked input reads as 128. Depth sets the
  strength. Light and Highlights work as Stone's do. Size is the distance in
  pixels over which it measures the slope, so higher gives broader relief.
- **Warp**: pushes its first input about by up to Amount pixels, both ways or
  only across or down. The push comes from noise, set by the seed input,
  Scale and Detail. Link values to the Displace input to push by them instead.
  Values of 128 then push nowhere, and the seed, Scale and Detail do nothing.
- **Move**: moves its input about in a regular pattern. Mode is:
  - **Mirror**: reflects a corner of the input across and down. Repeats sets how
    many copies fit across the tile and Phase which part of the input to use.
  - **Turn**: turns the whole tile clockwise by as many quarter turns as
    Repeats.
  - **Twirl**: winds the input into whirlpools, Repeats across and down. Amount
    is the turn at the middle of each, as a percentage of a full turn.
  - **Wave**: bends the input in waves, Repeats across and down. Amount is how
    far it bends, as a percentage of a quarter of the tile, and Phase moves the
    waves along.
  - **Kaleido**: a kaleidoscope. As Mirror, but it reflects along the diagonals
    too.

  A negative Amount goes the other way. Mirror and Kaleido tile even if their
  input does not.
- **Caustics**: draws the light on the floor of a pool whose surface is the
  Height input. Crests gather the light into bright lines. Depth is how far the
  surface bends the light, as a percentage. Water needs about 15 to 40, and
  gentler heights such as Clouds need about 100. Brightness scales the result,
  and even light is 64 at 100. Softness is how many times the light is blurred.
- **Erosion**: wears its Height input away as rain wears a hillside, to leave
  gullies and ridges. Link it to a Relief's Height to see them. Drops is how many
  thousand drops of water fall, at places set by the seed. Depth is the most
  that each wears off a pixel, where 100 is one value. Distance is the most
  steps that a drop runs and Wander how much it strays from the way down. Flat
  ground does not wear.
- **Wind**: blows the light parts of its input into streaks over the darker
  parts. Length is that of the longest streak, in pixels, and most are much
  shorter. Strength is how bright they are, as a percentage. Angle is the way
  that the wind blows, in degrees clockwise from up the tile.
- **Blend**: mixes an amount of input B into input A.
- **Maths**: combines A and B by Add, Subtract, Multiply, Screen,
  Difference, Min, Max, Average, Add wrap, Overlay, Hard light, Dodge or Burn.
  Add wrap starts again from 0 when the sum passes 255. Overlay raises the
  contrast of A by B, and Hard light that of B by A. Dodge brightens A where B
  is light, and Burn darkens it where B is dark.
- **Expression**: makes values by a formula, run at every pixel. See
  [Formulae](#formulae).
- **Fill**: one level everywhere.
- **Seed**: a seed. An unlinked seed input reads as zero.
- **Colours**: one of 23 colour schemes. The 9 stepped schemes (Desktop,
  Grey 16, Linen, Denim, Sage, Clay, Lilac, Ochre and Teal) map each fifth
  of the value range to one of five close tones, as the RISC OS backdrops
  do. Grain then speckles between them. The 14 smooth schemes ramp through
  three colours.
- **Ramp**: a scheme built from up to 16 colour stops in the colour ramp
  editor.
- **Colourise**: turns values into an image through the linked scheme. An
  unlinked scheme input reads as the first scheme.
- **Effects**: runs its own effect stack over an image. Effects nodes can be
  chained. The stack's window adds, edits and deletes effects (Clear, Tone,
  Grey, Blur, Sharpen, Expand, Equalise, Hue, Invert, Median, Erode, Dilate and
  Edges) and sets the level. `Escape` resets it. Blur, Sharpen, Median, Erode,
  Dilate and Edges read across the tile's edges, so a tile that has no seams
  keeps none.
- **Seamless**: makes an image tile whose edges do not meet. Method is Shift,
  which hides the edges under a copy of the image moved by half a tile, or
  Stretch, which overlaps opposite edges and enlarges the image a little to
  make up for it. Shift leaves everything inside the border alone, and Stretch
  suits most pictures. Border is the width of the strip that is mixed, as a
  percentage of the tile. Softness is the part of that strip that fades, and 0
  gives a hard cut.
- **Regions**: varies the colour of each part of an image at random, so that no
  two bricks or tiles look alike. A region is a patch of joined pixels that are
  close in value, and a patch may cross the tile's edges. Link the generator
  that draws the shapes, such as Bricks, Tiles or Cells in its Flat mode, to the
  Regions input. If that input has no link, the regions are found in the image
  itself. Tolerance is how far a pixel may differ from the first one of its
  region. Raise it if there are specks along the edges of the shapes. Shift
  moves the image inside each region, by up to that percentage of half the
  tile. Turn is the most degrees that the hue turns and Light the most, as a
  percentage, that the brightness changes. To give each stone of a floor
  its own piece of marble, link a marble image, link a Cells in its Flat mode to
  Regions and set Shift to 100. The lines between shapes are regions too, so
  they change as one.
- **Normals**: turns its Height input into a normal map, which gives a 3D
  program the way that each pixel's surface faces. Link it to the Output, then
  use Save > Image. Red is light where the surface faces right, green where it
  faces up and blue where it faces straight out. Strength sets how steep the
  slopes are: at 100, the range 0 to 255 stands 16 pixels high. Set Swap green
  to 1 for a program that expects green to be light where the surface faces
  down. The map tiles if the Height input does.
- **Picture**: an image from a file, stretched to fill the tile and made
  opaque. It gives flat grey until a load succeeds. Follow it with a Seamless
  if the picture does not tile.
- **Output**: the image that the window shows and Save > Image writes. There is one
  only, and it has no parameters.

### Formulae

Double-click an Expression node to type its formula, of up to 255 characters.
A new node has `0.5 + 0.5 * sin(4 * x) * sin(4 * y)`. If the formula is wrong,
Texturing shows where and the node keeps its old one. Double-click the node
again to correct what you typed.

A result of 0 is dark and 1 is light. Results outside that range pass to the
next node as they are, as from Maths. A formula can use:

- numbers up to 32767, such as `4` or `0.25`
- `+ - * /`, brackets and `^` for powers
- `x` and `y`: the place in the tile, from 0 at the left and top up to 1
- `a` and `b`: the values of the inputs A and B, or half if they have no link

| Function        | Gives                                                     |
| --------------- | --------------------------------------------------------- |
| `sin(t)`        | the sine of `t`, which is in turns, so repeats at every 1 |
| `cos(t)`        | the cosine of `t`, likewise                               |
| `sqrt(t)`       | the square root                                           |
| `abs(t)`        | `t` without its sign                                      |
| `int(t)`        | the whole number at or below `t`                          |
| `frac(t)`       | what `int` leaves                                         |
| `min(t, u)`     | the smaller                                               |
| `max(t, u)`     | the larger                                                |
| `mod(t, u)`     | the remainder of `t / u`, with the sign of `u`            |
| `noise(u, v, n)`| smooth noise from 0 to 1, `n` lumps across, 1 to 256      |
| `if(c, t, u)`   | `t` where `c` is above 0, or `u`                          |

The Seed input changes the noise. Anything with no answer, such as `1 / 0`, is
0.

The texture tiles only if the formula gives the same at both edges. Keep to
these and it does:

- `sin` and `cos` of `x` and `y` times whole numbers, such as
  `sin(3 * x + 2 * y)`.
- `noise(x, y, n)`, which repeats at every whole `u` and `v`. You can add
  anything that tiles to `x` or `y`, such as `noise(x + 0.1 * sin(y), y, 8)`.

## File format

A graph file has the extension `.texture` and the RISC OS filetype &1D2. It
is a JSON object:

```json
{
  "format": "wuss-texture",
  "version": 1,
  "nodes": [
    { "id": 1, "kind": "Clouds", "x": 16, "y": 32,
      "params": { "Scale": 2, "Contrast": 100, "Detail": 7, "Warp": 0 },
      "inputs": [2] },
    { "id": 2, "kind": "Seed", "x": 16, "y": 128, "seed": 77 },
    { "id": 3, "kind": "Colourise", "x": 176, "y": 32, "inputs": [1, null] },
    { "id": 4, "kind": "Output", "x": 336, "y": 32, "inputs": [3] }
  ]
}
```

Every node has:

- `id`: a whole number from 1, different for each node.
- `kind`: the node's name, as above.
- `x` and `y`: its place in the graph window.
- `inputs`: the `id` of the node linked to each input, from the top, or
  `null` for none.
- `muted`: `true` if the node is muted.
- `params`: its settings, by the names in its dialogue. A setting that the
  dialogue shows as a word is that word.

Some kinds have more:

- Seed: `seed`, an unsigned 32-bit number.
- Colours: `scheme`, the scheme's name.
- Ramp: `blend`, and `stops`, a list of objects with a `pos` and a `colour`
  of the form `"#RRGGBBAA"`.
- Expression: `formula`, its text.
- Picture: `image`, the tile's 256 x 256 pixels as base64 of their red, green
  and blue bytes. The file holds the picture itself, so it does not need the
  original.
- Effects: `level`, a percentage, and `effects`, a list of objects with an
  `effect` name and that effect's settings.

A missing setting takes its default and an unknown member is ignored. There
must be exactly one Output. A value out of its range, a wrong formula, a link between ports of
different types or a loop makes the file fail to load. So does a `version`
newer than the app knows, more than 1024 nodes or more than 64 MB.

A save writes to a second file beside the old one, then renames it over the
old one. A save that fails leaves the old file as it was.

## Internals

Each node's state is a `texturing_node_t`. Its output is a union: unclamped
values, an RGBA image or a 256-colour palette. Values stay unclamped so that
a level added downstream sees what a clamp would have lost. The Output node
writes into the pixels that every node shares through `texturing_ctx_t`.

The tile edge is a power of two (`TEXTURING_LOG2_SIZE`), so every lattice
step is a shift and a mask. Every lattice is a power of two and every band
count is a whole number, so every generator tiles. Only an Expression or a
Picture can bring in a seam. Percentages become 8.8 multipliers once per
evaluation, not a divide per pixel.

An Expression node keeps only its formula's text. Each evaluation compiles it
to steps for a stack machine, then runs them at each pixel in 16.16 arithmetic
that saturates.

A muted node's output is a pointer to its input's, so muting copies nothing.
With no linked input it gives nothing, and the nodes it feeds read that input
as unlinked.

A parameter change dirties every node and evaluates the graph again, as the
dialogue does not say which node it edited.

`texturing_reference` makes the standard chain's texture without a graph.
The test checks the graph's output against it.
