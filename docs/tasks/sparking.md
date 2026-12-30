# [Wuss](https://github.com/dpt/Wuss) > sparking

Sparking makes looping particle animations, such as fire, sparks and smoke, in
the `wuss` app, and saves them as animated GIFs.

The source is `apps/wuss/tasks/sparking/sparking.c`. The animation comes from
DPTLib's `particles` (`framebuf/particles.h`).

## Using it

![Sparking with its menu open](../images/tasks/sparking.png)

The window shows the animation as it runs. Hold SELECT to put the emitter,
where the particles are born, at the pointer. Hold ADJUST to put the attractor
there. The attractor does nothing until **Pull** is set.

The saved animation repeats without a jump. It also tiles, as particles that
leave by one edge come in by the opposite one.

### Menu

- **Save ⇒** (`F3`): saves one loop as a GIF, named `sparking.gif`, at 25 frames
  per second. Drag the Save As icon to Viewing to play it there.
- **Display ⇒**: the **Dithering** for a paletted screen. It changes only the
  view, not the saved file.
- **Size ⇒**: 64, 128, 256 or 512 pixels square. 256 is the default.
- **Length ⇒**: 16, 32, 64 or 128 frames in the loop. 64 is the default.
- **Colours ⇒**: Fire, Ice, Slime, Magic or Smoke.
- **Configuration ⇒**: how the particles behave, as below.
- **Presets ⇒**: Bubbles, Explosion, Fountain, Smoke, Snow, Sparkler, Torch or
  Vortex. Each sets the Configuration, colours, emitter and attractor. The size
  and length stay.
- **Mutate** (`M`): nudges every Configuration setting a little. The colours,
  size, length, emitter and attractor stay.
- **Randomise** (`Ctrl-R`): new particles, colours and settings. The size, length,
  emitter and attractor stay.
- **Reset** (`R`): puts the settings, colours, emitter and attractor back as they
  started. The size and length stay.
- **Pause** (`Space`): stops the animation on the window. Saving still works.

### Configuration

- **Particles**: how many are born in each loop.
- **Life**: the longest life, as a percentage of the loop.
- **Speed**, **Direction** and **Spread**: how fast the particles set off, which
  way, in degrees clockwise from rightwards, and over how wide an angle.
- **Wander**: how much they stray from a straight line.
- **Scatter**: the width of the area where they are born.
- **Size**: the size of the largest, as a percentage of the window.
- **Brightness**: how bright each one is at birth. Where they overlap, their
  brightness adds up.
- **Trail**: how slowly the light behind them fades.
- **Damping**: how quickly they slow down.
- **Pull**: how strongly the attractor pulls. A negative value pushes them away.
