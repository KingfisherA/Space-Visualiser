#!/bin/bash
# Makes the macOS disk image's background (src/SV/Platform/macOS/DMG/Background.tiff), the
# counterpart of the Windows installer's MakeInstallerImages.ps1. Run it again after changing the
# design below or the icon positions in src/SV/Platform/macOS/DMG/dmg_settings.py.
#
#   ./Scripts/MakeDmgBackground.sh
#
# Writes the background as an SVG, renders it at 1x (660x420) and 2x (1320x840) with Inkscape, and
# combines the two into one multi-resolution TIFF with tiffutil, so it is sharp on Retina displays.
# Needs Inkscape (/Applications/Inkscape.app or on PATH) and macOS (tiffutil). The stars are placed
# from a fixed seed, so the image is the same every time.
#
# Finder draws the app and Applications icons and their names over the background, at the places
# given in dmg_settings.py (APP_X, APPS_X and ICON_Y below must match). It draws the names in black
# whatever the image (even in Dark appearance), so each name sits on a light pill. The window's
# height depends on the bars the user's Finder settings show (path bar, status bar, tab bar), so
# everything that matters is in the top 300 points, and the sky goes on below for a window without
# them.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/src/SV/Platform/macOS/DMG/Background.tiff"

if command -v inkscape >/dev/null 2>&1; then
    INKSCAPE=inkscape
elif [ -x /Applications/Inkscape.app/Contents/MacOS/inkscape ]; then
    INKSCAPE=/Applications/Inkscape.app/Contents/MacOS/inkscape
else
    echo "Install Inkscape to render the background" >&2
    exit 1
fi

# Window content size and icon centres, in points (dmg_settings.py)
W=660
H=420
APP_X=165
APPS_X=495
ICON_Y=160

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
SVG="$WORK/Background.svg"

# Stars: the same pattern every time
stars() {
    awk -v w="$W" -v h="$H" 'BEGIN {
        srand(1977)
        split("#ffffff #dfe8ff #fff3d6", tints, " ")
        for (i = 0; i < 260; i++) {
            x = rand() * w; y = rand() * h
            r = 0.3 + 1.0 * rand() ^ 3
            a = (70 + int(rand() * 185)) / 255
            t = tints[1 + int(rand() * 3)]
            printf "  <circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.2f\" fill=\"%s\" fill-opacity=\"%.2f\"/>\n", x, y, r, t, a
        }
    }'
}

# A bright star with a cross-shaped sparkle
sparkle() { # <x> <y>
    cat <<EOF
  <circle cx="$1" cy="$2" r="5" fill="url(#starGlow)"/>
  <path d="M $(($1 - 6)) $2 H $(($1 + 6)) M $1 $(($2 - 6)) V $(($2 + 6))" stroke="#ffffff" stroke-opacity="0.6" stroke-width="0.8"/>
EOF
}

# Tilted orbits around the app, as in the icon and the Windows installer's wizard image
orbits() {
    for i in 0 1 2 3 4; do
        rx=$((74 + 24 * i))
        ry=$(awk -v rx="$rx" 'BEGIN { printf "%.1f", rx * 0.36 }')
        opacity=$(awk -v i="$i" 'BEGIN { printf "%.2f", (46 - 7 * i) / 255 * 2.2 }')
        dash=""
        if [ $((i % 2)) -eq 1 ]; then dash=' stroke-dasharray="1.2 3"'; fi
        echo "    <ellipse cx=\"0\" cy=\"0\" rx=\"$rx\" ry=\"$ry\" fill=\"none\" stroke=\"#9fb4e8\" stroke-opacity=\"$opacity\" stroke-width=\"0.9\"$dash/>"
    done
}

# The pill behind an icon's name
label_pill() { # <centre x> <width>
    echo "  <rect x=\"$(($1 - $2 / 2))\" y=\"$((ICON_Y + 70))\" width=\"$2\" height=\"22\" rx=\"11\" fill=\"#e4eafa\" fill-opacity=\"0.9\"/>"
}

ARROW_X0=$((APP_X + 92))
ARROW_X1=$((APPS_X - 92))

cat >"$SVG" <<EOF
<svg xmlns="http://www.w3.org/2000/svg" width="$W" height="$H" viewBox="0 0 $W $H">
  <defs>
    <linearGradient id="sky" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#1b3a7a"/>
      <stop offset="0.45" stop-color="#0a1736"/>
      <stop offset="1" stop-color="#03060f"/>
    </linearGradient>
    <radialGradient id="starGlow">
      <stop offset="0" stop-color="#ffffff" stop-opacity="0.47"/>
      <stop offset="1" stop-color="#ffffff" stop-opacity="0"/>
    </radialGradient>
    <radialGradient id="sunGlow">
      <stop offset="0" stop-color="#ffb347" stop-opacity="0.24"/>
      <stop offset="1" stop-color="#ffb347" stop-opacity="0"/>
    </radialGradient>
    <radialGradient id="appsGlow">
      <stop offset="0" stop-color="#9fb4e8" stop-opacity="0.14"/>
      <stop offset="1" stop-color="#9fb4e8" stop-opacity="0"/>
    </radialGradient>
  </defs>
  <rect width="$W" height="$H" fill="url(#sky)"/>
$(stars)
$(sparkle 60 40)
$(sparkle 610 62)
$(sparkle 40 300)
$(sparkle 625 280)
$(sparkle 330 350)
  <g transform="translate($APP_X $ICON_Y) rotate(-14)">
$(orbits)
  </g>
  <circle cx="$APP_X" cy="$ICON_Y" r="110" fill="url(#sunGlow)"/>
  <circle cx="$APPS_X" cy="$ICON_Y" r="95" fill="url(#appsGlow)"/>

  <text x="$((W / 2))" y="46" text-anchor="middle" font-family="Helvetica Neue" font-weight="500"
        font-size="28" fill="#ffffff">Space Visualiser</text>
  <text x="$((W / 2))" y="68" text-anchor="middle" font-family="Helvetica Neue"
        font-size="13" fill="#ffc978">The Solar System and beyond</text>

  <path d="M $ARROW_X0 $ICON_Y H $((ARROW_X1 - 6))" stroke="#ffc978" stroke-opacity="0.85"
        stroke-width="3" stroke-linecap="round" stroke-dasharray="0.1 9" fill="none"/>
  <path d="M $((ARROW_X1 - 12)) $((ICON_Y - 11)) L $ARROW_X1 $ICON_Y L $((ARROW_X1 - 12)) $((ICON_Y + 11))"
        stroke="#ffc978" stroke-opacity="0.95" stroke-width="3" stroke-linecap="round"
        stroke-linejoin="round" fill="none"/>

$(label_pill "$APP_X" 160)
$(label_pill "$APPS_X" 110)

  <text x="$((W / 2))" y="296" text-anchor="middle" font-family="Helvetica Neue"
        font-size="13" fill="#c9d6f5">Drag Space Visualiser onto Applications to install it</text>
</svg>
EOF

render() { # <width> <output.png>
    "$INKSCAPE" "$SVG" --export-type=png --export-width="$1" --export-filename="$2" 2>/dev/null
}

render "$W" "$WORK/Background.png"
render $((W * 2)) "$WORK/Background@2x.png"
mkdir -p "$(dirname "$OUT")"
tiffutil -cathidpicheck "$WORK/Background.png" "$WORK/Background@2x.png" -out "$OUT" 2>/dev/null
echo "Wrote $OUT"
