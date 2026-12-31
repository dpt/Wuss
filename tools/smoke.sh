#!/bin/sh
# smoke.sh -- start every task headless and check that none of them fails
#
# Run from the repo root: tools/smoke.sh [NAME...]
# WUSS names the app binary (default build-sdl/wuss, which has ASan on). Each
# task gets a run of its own: drop a text file and a picture on its icon, click
# the icon, open a menu, press some keys, then quit. A run fails if the app
# does, if it hangs, or if the task never shows a window. See
# apps/wuss/script.h for the commands. Click positions assume the default
# theme, font and 640x480 screen.

set -e

repo=$PWD

# These need more than a click or a drop to show a window of their own.
windowless=" Duckling Display Palette Pinboard Filing "

# run one task: this script calls itself so that xargs can run several at once
if [ -n "$SMOKE_WORK" ]; then
  name=$1
  log=$SMOKE_WORK/$name.log
  why=

  # perl's alarm outlives the exec, and unlike timeout(1) macOS has it
  SDL_VIDEODRIVER=dummy perl -e 'alarm 60; exec @ARGV or die' \
    "$WUSS" --depth 32 --resources "$repo" --root "$SMOKE_WORK/Samples" \
    --tasks "$name" --script "$SMOKE_WORK/script.txt" > "$log" 2>&1 ||
    why="exit status $?"

  # the app carries on after both of these
  if [ -z "$why" ] && grep -q 'runtime error:' "$log"; then
    why="undefined behaviour"
  fi
  if [ -z "$why" ] && grep -q 'no such task' "$log"; then
    why="no such task"
  fi

  if [ -z "$why" ]; then
    case "$windowless" in
    *" $name "*) ;;
    *)
      # Ignore the app's own windows. Filing's has a path for its title, and
      # Jottings has a "Welcome" too, so tell the app's by its place.
      grep '^  window "[^"]' "$log" |
        grep -Ev 'hidden$|"(Error|[^"]*Samples)" |"Welcome" .*visible=8,8,' |
        grep -q . || why="no window"
      ;;
    esac
  fi

  [ -z "$why" ] && exit 0
  echo "$name: failed ($why)" >&2
  grep -v '(info)' "$log" | tail -40 >&2
  exit 1
fi

WUSS=${WUSS:-$repo/build-sdl/wuss}
case "$WUSS" in /*) ;; *) WUSS=$repo/$WUSS ;; esac
if [ ! -x "$WUSS" ]; then
  echo "smoke.sh: no app at $WUSS" >&2
  exit 1
fi

SMOKE_WORK=$(mktemp -d)
trap 'rm -rf "$SMOKE_WORK"' EXIT
export WUSS SMOKE_WORK

# keep Jottings away from the user's own notes
HOME=$SMOKE_WORK/home
mkdir "$HOME" "$SMOKE_WORK/Samples"
export HOME
unset XDG_DATA_HOME XDG_CONFIG_HOME

cp resources/wuss-tasks/compositing/A.png "$SMOKE_WORK/Samples"
cp resources/text/About_Wuss.md "$SMOKE_WORK/Samples"

# drop X Y: drag the file at X Y in the Filing window to the task's icon
drop()
{
  cat <<EOF
down select $1 $2
move 300 200
wait 3
move 447 453
wait 3
up select 447 453
wait 30
dump
EOF
}

# Close the welcome window and drag aside the note that Jottings starts with, so
# that Filing's window opens in the bottom left corner. Drop the text file first: a
# window that opens for it does not cover the picture. The other way round,
# Reading's alert about the picture would block the text file.
{
  cat <<EOF
wait 20
click select 28 16
wait 5
down select 120 199
move 500 20
wait 3
up select 500 20
wait 5
click select 25 453
wait 20
EOF
  drop 163 404
  drop 70 404
  cat <<EOF
click select 28 375
wait 20
click select 447 453
wait 40
dump
click select 300 200
click menu 300 200
wait 20
key escape
type "a1 "
key return
key f3
wait 20
key escape
wheel -2 300 200
wait 20
dump
EOF
} > "$SMOKE_WORK/script.txt"

# every task in the app's own tables, so that a new one is covered at once
if [ $# -eq 0 ]; then
  sed -nE 's/^  \{ "([^"]+)", [a-z]+_app_create \},?$/\1/p' \
    apps/wuss/tasks/tasks.c > "$SMOKE_WORK/names"
else
  printf '%s\n' "$@" > "$SMOKE_WORK/names"
fi
if [ ! -s "$SMOKE_WORK/names" ]; then
  echo "smoke.sh: found no tasks in apps/wuss/tasks/tasks.c" >&2
  exit 1
fi

# the app spends most of its time waiting for frames
tr '\n' '\0' < "$SMOKE_WORK/names" | xargs -0 -n 1 -P 8 "$0" || exit 1

echo "smoke.sh: $(($(wc -l < "$SMOKE_WORK/names"))) tasks passed"
