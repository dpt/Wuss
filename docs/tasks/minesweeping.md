# [Wuss](https://github.com/dpt/Wuss) > minesweeping

Minesweeping is a minesweeper game in the `wuss` app. Uncover every cell
that has no mine, without uncovering a mine.

The source is `apps/wuss/tasks/minesweeping/minesweeping.c`. The explosion
uses the particles in `apps/wuss/tasks/common/fireball.c`.

## Using it

![A game of Minesweeping under way](../images/tasks/minesweeping.png)

Run `wuss -t Minesweeping` (or pick Minesweeping from the Apps folder). The
game starts on a 12 x 12 grid at Normal difficulty.

The strip above the grid shows two counters. On the left is the number of
mines less the number of flags. On the right is the time in seconds since
the first uncover. It stops at 999.

- SELECT on a hidden cell uncovers it. A cell shows the number of mines
  next to it. A cell with no mines next to it uncovers its neighbours too.
- SELECT on an uncovered number uncovers the rest of its neighbours, if the
  number of flags next to it is the same as the number.
- ADJUST on a hidden cell puts a flag on it, or takes the flag off. SELECT
  does nothing on a flagged cell.

The mines go down at the first uncover. They are never in the 3 x 3 cells
round that first cell, or in the four corners of the grid.

When you uncover a mine, it explodes and the grid shows every mine. A
banner then says "BOOM!", "You win!" or "New best!". A click anywhere on the
grid starts a new game. The best time is kept for each grid size and
difficulty until the app quits. It is not saved.

### Keys

Click the window to give it the input focus. A cursor then shows on one
cell.

| Key      | Does                         |
|----------|------------------------------|
| Arrows   | Move the cursor              |
| `Return` | Uncovers the cell, as SELECT |
| `Space`  | Flags the cell, as ADJUST    |
| `N`      | Starts a new game            |

### Menu

- **New game** (`N`): clears the grid.
- **Give up**: ends the game and shows every mine. It is shaded unless a
  game is in progress.
- **Grid size ⇒**: 24x24, 24x12, 16x16, 16x12 or 12x12. A pick starts a new
  game and fits the window to the grid.
- **Difficulty ⇒**: Easy, Normal or Hard. A pick starts a new game.

| Grid size | Easy | Normal | Hard |
|-----------|------|--------|------|
| 24x24     | 69   | 99     | 128  |
| 24x12     | 35   | 50     | 65   |
| 16x16     | 28   | 40     | 52   |
| 16x12     | 21   | 30     | 39   |
| 12x12     | 14   | 20     | 26   |

The Normal counts are the classic density of about 14%. Easy is 70% of
them and Hard 130%.

## Internals

Each cell is 22 pixels square, to match the `mine` and `flag` sprites in
the task's own sprite pool. The counters use the DPT-Digits 20 Bold font.

An uncover redraws only the cells it changed. A win, a loss and Give up
redraw the whole window.
