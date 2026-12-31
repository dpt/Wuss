# [Wuss](https://github.com/dpt/Wuss) > orbing

Orbing is the lit sphere designer in the `wuss` app. It draws one big sphere,
lit by up to four coloured lights, in the spirit of the Spheroid Designer in
Kai's Power Tools 3. Save writes the sphere as a PNG, transparent outside its
edge.

The source is `apps/wuss/tasks/orbing/orbing.c`.

## Using it

![Orbing with a lit sphere beside its control strip](../images/tasks/orbing.png)

Run `wuss -t Orbing` (or pick Orbing from the Apps folder). Each window is a
new sphere. The sphere fills the window beside a control strip. The sphere
scales with the window.

### The control strip

The strip has three frames:

- **Background**: the colour outside the sphere.
- **Sphere**: **Ambient**, **Glow**, **Bump**, **Scale** and the surface
  colour. Ambient adds a flat share of the surface colour. Glow adds the
  surface colour at the rim. Bump sets the depth of the texture and Scale
  sets its size. They do nothing when the texture is None.
- **Light _n_**: the current light. **Size** and **Sharp** set the size and
  edge hardness of its highlight. **Level** sets its intensity, from 0% to
  200%. **On** switches it on or off. The frame also holds its colour.

Each colour set's button opens a true-colour picker on that colour.

### Placing lights

Each lit light shows as a ring marker. The marker is dotted when the light
is behind the sphere. The current light's marker is filled.

- Click a marker to make that light current. Drag it to move it.
- Click anywhere else to move the current light there. This also switches
  it on. Keep the button down and drag to keep moving it.
- Inside the disc, the light faces the surface under the pointer.
- A band just outside the disc wraps round to the back of the sphere, for
  rim and back lighting.

The arrow keys move the current light by 1 pixel. With `Shift` they move it
by 8 pixels.

### Menu

| Row             | Key      | Does                                              |
|-----------------|----------|---------------------------------------------------|
| **Save ⇒**      | `F3`     | Opens the Save As box for the PNG                 |
| **Display ⇒**   |          | **Dithering**: Nearest, Bayer or Blue noise       |
| **Light ⇒**     | `1`-`4`  | Picks the current light                           |
| **Texture ⇒**   |          | Picks the bump texture, or None                   |
| **Presets ⇒**   |          | Default, Chrome, Eclipse, Golf ball, Pearl, Planet, Plastic |
| **Light colour...** | `C`  | Opens the picker on the current light's colour    |
| **Mutate**      | `M`      | Nudges the settings a little                      |
| **Randomise**   | `Ctrl-R` | Picks every setting afresh                        |
| **Reset**       | `R`      | Goes back to the Default preset                   |

`O` switches the current light on or off, as its **On** option does.

The textures are Bricked, Cobbled, Dimpled, Hammered, Rippled, Rocky and
Wrinkled. A texture changes how the surface catches the light. It does not
change the sphere's colour or its outline.

Dithering sets how the preview shows on a paletted screen. It does not
change the saved PNG.

Mutate nudges the sliders, the lit lights' directions and the hues of the
lights and the sphere. It leaves the lights that are off alone. Randomise
also picks which lights are on, and keeps at least one on. Randomise picks a
texture and a new variation of it. Mutate keeps the texture.

## Internals

The sphere is seen straight on, so each pixel's surface normal N comes from
its position, and the view direction V is +z. Per light L:

```
diffuse  = max(0, N.L) * light colour * sphere colour
specular = smoothstep(max(0, N.H) ^ e) * light colour, H = |L + V|
```

The highlight size picks the exponent e. The sharpness narrows the smoothstep
around 0.5. `orbing_make_spec` tabulates each light's highlight once per
redraw, so that no pixel needs a `pow`. Glow adds (1 - N.V)^3 of the sphere
colour. The sum is clamped, then blended over the background by the pixel's
disc coverage. This anti-aliases the edge.

A texture bends N before the lighting sums. Its heights come from the
Texturing task's generators (`texturing_reference`), as a 256 by 256 tile that
wraps. `orbing_make_slopes` blurs the heights to suit the sphere's size, so
that a small sphere does not alias. It then takes their slopes and scales them
to an RMS of 1, so that Bump has a similar strength for every texture. The
slopes are cached until the texture, its variation or the blur changes. The
Lambert azimuthal equal-area projection maps the tile onto the visible half of
the sphere. This has no seam and no pole.

The wrap band is `ORBING_WRAP` (0.25) radii wide. In it, z falls from 0 at
the rim to -1 at the band's outer edge. Markers use the inverse, so a back
light's marker sits where the pointer placed it. The arrow keys stop just
short of the band's outer edge, where the marker would jump.

Mutate offsets each light direction and normalises it again. This is not a
true bounded rotation: a turn is up to about 20 degrees.

Save renders the sphere at its current diameter into a `bgra8888` bitmap.
Its alpha is the disc coverage.
