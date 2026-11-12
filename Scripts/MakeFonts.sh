#!/bin/sh
# Builds the interface's fonts in Fonts/ (embedded in the executable, see src/SV/UI/Theme.cpp) as
# subsets of the released fonts, so they stay small:
#
#   Fonts/Inter-Regular.ttf, Fonts/Inter-SemiBold.ttf   Latin, Latin-1, Latin Extended-A, Greek
#                                                       and the punctuation and symbols used
#   Fonts/Lucide.ttf                                    only the icons in src/SV/UI/Icons.hpp
#
# Needs pyftsubset (pip install fonttools) and curl.
#
#   Scripts/MakeFonts.sh
set -e

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
INTER_VERSION=4.1
LUCIDE_VERSION=0.460.0

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

curl -sSL -o "$WORK/inter.zip" "https://github.com/rsms/inter/releases/download/v$INTER_VERSION/Inter-$INTER_VERSION.zip"
curl -sSL -o "$WORK/lucide.zip" "https://github.com/lucide-icons/lucide/releases/download/$LUCIDE_VERSION/lucide-font-$LUCIDE_VERSION.zip"
(cd "$WORK" && unzip -q inter.zip "extras/ttf/Inter-Regular.ttf" "extras/ttf/Inter-SemiBold.ttf" LICENSE.txt && unzip -q lucide.zip)

TEXT_RANGES="U+0020-007E,U+00A0-017F,U+0391-03C9,U+2010-2027,U+2030-203A,U+2070-209F,U+2190-2193,U+2212,U+2218,U+221E,U+2248,U+2264-2265"
for WEIGHT in Regular SemiBold; do
  pyftsubset "$WORK/extras/ttf/Inter-$WEIGHT.ttf" --unicodes="$TEXT_RANGES" \
    --layout-features='kern,liga,calt,tnum' --output-file="$ROOT/Fonts/Inter-$WEIGHT.ttf"
done
cp "$WORK/LICENSE.txt" "$ROOT/Fonts/Inter-LICENSE.txt"

# The icons' code points, from the comments on their definitions (// U+E119)
ICONS="$(grep -oE 'U\+E[0-9A-F]{3}' "$ROOT/src/SV/UI/Icons.hpp" | sort -u | paste -sd, -)"
pyftsubset "$WORK/lucide-font/lucide.ttf" --unicodes="$ICONS" --output-file="$ROOT/Fonts/Lucide.ttf"
# lucide.ttf stores every glyph's box as starting at 0,0, and the buttons centre their icons on
# these boxes: recalculate them from the outlines
python3 -I - "$ROOT/Fonts/Lucide.ttf" <<'PYTHON'
import sys
from fontTools.ttLib import TTFont
font = TTFont(sys.argv[1])
glyf = font["glyf"]
for name in font.getGlyphOrder():
    glyf[name].recalcBounds(glyf)
font.save(sys.argv[1])
PYTHON
curl -sSL -o "$ROOT/Fonts/Lucide-LICENSE.txt" "https://raw.githubusercontent.com/lucide-icons/lucide/$LUCIDE_VERSION/LICENSE"

ls -l "$ROOT/Fonts"
