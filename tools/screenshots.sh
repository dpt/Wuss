#!/bin/sh
# screenshots.sh -- regenerate the task screenshots in docs/images/tasks
#
# Run from the repo root: tools/screenshots.sh [NAME...]
# WUSS names the app binary (default build-sdl/wuss). Each shot drives the app
# headless with a script. See apps/wuss/script.h for the commands. Click
# positions assume the default theme, font and 640x480 screen.

set -e

repo=$PWD
wuss=${WUSS:-$repo/build-sdl/wuss}
out=$repo/docs/images/tasks
only=" $* "
jobs=
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# Filing titles a window with its full path, unless that is too long for
# DPTLIB_MAXPATH. Work somewhere too long so that the title is just "Samples"
# and does not show whose machine this ran on.
long=$(printf '%0130d' 0)
mkdir -p "$out" "$work/$long/$long/Samples"
cd "$work/$long/$long"
cp "$repo/resources/test/wuss/painting/rgb512.png" \
   "$repo/resources/wuss-tasks/compositing/A.png" \
   "$repo/resources/wuss-tasks/duckling/iconpool/pond.png" \
   "$repo/resources/text/About_Wuss.md" \
   "$repo/resources/text/Markdown_Demo.md" Samples
cp "$repo/resources/bmfonts/DPT-Digits/10/Bold.png" Samples/Digits.png
cp "$repo/resources/wuss-tasks/duckling/iconpool/mama_33x34.png" Samples/duck.png
mkdir Textures
cp "$repo/resources/test/wuss/bordering/grass.png" \
   "$repo/resources/test/wuss/bordering/sand.png" Textures
mkdir Photos
cp "$repo/resources/test/wuss/extracting/wall.png" Photos
root=Samples # what Filing shows

# the task's icon, and where Filing shows each sample
icon="447 453"
A="70 347"
about="192 347"
digits="314 347"
duck="436 347"
markdown="70 404"
pond="192 404"
rgb="314 404"

# shot NAME TASK: run the script on stdin, then save the screen. The app spends
# most of its time waiting for frames, so all the shots run at once.
shot()
{
  case "$only" in "  " | *" $1 "*) ;; *) return 0 ;; esac
  {
    echo "wait 20"
    cat
    echo "wait 40"
    [ -n "$DUMP" ] && echo dump
    echo "png $1.png"
  } > "$1.txt"
  run "$1" "$2" &
  jobs="$jobs $!"
}

run()
{
  if ! SDL_VIDEODRIVER=dummy "$wuss" --depth 32 --resources "$repo" \
       --root "$root" --tasks "$2" --script "$1.txt" > "$1.log" 2>&1 ||
     [ ! -f "$1.png" ]
  then
    echo "$1: failed" >&2
    grep -v '(info)' "$1.log" >&2
    return 1
  fi
  if [ -n "$DUMP" ]; then grep 'window "[^"]' "$1.log" | grep -v 'hidden$'; fi
  mv "$1.png" "$out/$1.png"
}

close_welcome="click select 28 16
wait 5"

open_filing="click select 25 453
wait 20"

close_filing="click select 28 318
wait 20"

# drag FROM TO: drag a file from the Filing window
drag()
{
  echo "down select $1
move 300 200
wait 3
move $2
wait 3
up select $2
wait 30"
}

# drop FILE: open a sample in the task by dropping it on the icon
drop()
{
  echo "$close_welcome"
  echo "$open_filing"
  drag "$1" "$icon"
  echo "$close_filing"
}

open="$close_welcome
click select $icon
wait 40"

root=Textures
shot bordering Bordering <<EOF
$close_welcome
$open_filing
$(drag "45 404" "$icon")
click select 28 375
wait 20
$open_filing
$(drag "118 404" "560 100")
click select 28 375
wait 20
click menu 300 150
wait 20
EOF
root=Samples

shot chars Chars <<EOF
$open
EOF

shot configuring Configuring <<EOF
$open
EOF

shot dithering Dithering <<EOF
$(drop "$rgb")
click menu 300 100
EOF

shot effecting Effecting <<EOF
$(drop "$rgb")
click select 177 122
wait 5
click select 200 147
wait 20
click select 168 74
wait 5
click select 227 122
EOF

root=Photos
shot extracting Extracting <<EOF
$close_welcome
$open_filing
$(drag "45 404" "$icon")
click select 28 375
wait 20
click select 192 94
wait 20
$(drag "261 160" "245 159")
$(drag "501 160" "428 187")
$(drag "501 340" "428 313")
$(drag "261 340" "245 341")
click menu 300 120
sleep 0.5
click select 330 245
sleep 0.5
$(drag "210 94" "409 170")
$(drag "200 62" "67 62")
click select 560 170
EOF
root=Samples

shot filing Tagging <<EOF
$close_welcome
$open_filing
click menu $about
EOF

shot framing Framing <<EOF
$open
$open_filing
$(drag "$A" "200 160")
$(drag "$duck" "420 120")
$(drag "$pond" "450 230")
$close_filing
click select 420 120
key ctrl+a
click menu 100 100
wait 5
move 176 200
wait 20
move 309 276
wait 20
move 381 314
wait 20
click select 420 273
wait 20
key ctrl+z
EOF

shot hexing Hexing <<EOF
$(drop "$about")
EOF

shot jottings Tagging <<EOF
click menu 100 100
EOF

shot lettering Lettering <<EOF
$(drop "$digits")
click select 200 200
click select 200 200
EOF

shot maskedit Effecting <<EOF
$(drop "$rgb")
click select 177 122
wait 5
click select 200 166
wait 20
click menu 300 300
wait 5
move 393 370
wait 20
click select 440 371
wait 20
down select 250 48
move 500 240
wait 3
up select 500 240
wait 5
click select 132 452
wait 5
click select 94 109
wait 5
down select 160 100
move 360 300
wait 3
up select 360 300
EOF

shot minesweeping Minesweeping <<EOF
$open
click select "Minesweeping" 150 170
wait 30
click select "Minesweeping" 30 60
EOF

shot orbing Orbing <<EOF
$open
EOF

shot painting Painting <<EOF
$(drop "$duck")
key 8
EOF

shot pinboard Tagging <<EOF
$close_welcome
$open_filing
$(drag "$about" "80 80")
$(drag "$rgb" "180 80")
$(drag "$pond" "280 80")
$close_filing
click menu 248 95
EOF

shot reading Reading <<EOF
$(drop "$markdown")
EOF

shot resizing Resizing <<EOF
$(drop "$duck")
click menu 400 275
wait 5
move 500 354
wait 20
click select 536 340
wait 20
down select 560 251
move 330 120
wait 3
up select 330 120
wait 5
click menu 200 170
wait 5
move 300 230
wait 20
EOF

shot sparking Sparking <<EOF
$open
sleep 2.0
click menu 550 200
EOF

shot synthesising Synthesising <<EOF
$(drop "$pond")
wait 100
click menu 400 100
wait 5
move 510 198
wait 20
EOF

shot tagging Tagging <<EOF
$open
EOF

shot taskmanager Tagging <<EOF
$close_welcome
click select 615 453
wait 20
click menu 615 453
EOF

shot texturing Texturing <<EOF
$open
click menu 300 100
wait 5
click select 317 152
EOF

shot viewing Viewing <<EOF
$(drop "$duck")
EOF

status=0
for job in $jobs; do wait "$job" || status=1; done
exit $status
