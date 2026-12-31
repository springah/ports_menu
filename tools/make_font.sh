#!/usr/bin/env bash
# Makes src/font_noto_sans.inc: the library's font, cut down to Latin and with a lower line, as a compressed C array.
#
#   tools/make_font.sh <folder with imgui.h> <NotoSans-Regular.ttf> [<other output file>]
#
# The font is Noto Sans Regular 2.015 (SIL Open Font License 1.1, licenses/NotoSans-OFL.txt), the file
# NotoSans/hinted/ttf/NotoSans-Regular.ttf of
# https://github.com/notofonts/latin-greek-cyrillic/releases/download/NotoSans-v2.015/NotoSans-v2.015.zip
# Its licence and its name table reserve no font name, so the changed font may keep the name.
#
# Needs, and neither downloads nor installs:
#   - pyftsubset of fontTools (the file in src/ was made with 4.69.1): on the PATH, or its path in PYFTSUBSET
#   - the Python that has fontTools: python or python3 beside pyftsubset or on the PATH, or its path in PYTHON
#   - a C++ compiler: clang++, g++ or c++ on the PATH, or its path in CXX; for ImGui's own binary_to_compressed_c.cpp.
#     On Windows clang++ finds its headers only in a Visual Studio command prompt: start Git's bash from one
#   - sha256sum
set -euo pipefail

if [ $# -lt 2 ]; then
  echo "usage: tools/make_font.sh <folder with imgui.h> <NotoSans-Regular.ttf> [<output file>]" >&2
  exit 2
fi
imgui="$1"
ttf="$2"
out="${3:-$(dirname "$0")/../src/font_noto_sans.inc}"
packer="$imgui/misc/fonts/binary_to_compressed_c.cpp"
[ -f "$packer" ] || { echo "there is no $packer" >&2; exit 1; }
[ -f "$ttf" ] || { echo "there is no $ttf" >&2; exit 1; }

# The name and version written into the file are this one's. For another version change them together, here, in the README
# and in the measurements below.
want=478c558ea716033cd60c03438f628dfa75694dcf6b5f6d505a2f05fd2b4f3823
got="$(sha256sum < "$ttf" | cut -d' ' -f1)"
if [ "$got" != "$want" ]; then
  echo "$ttf is not Noto Sans Regular 2.015 as released (SHA-256 $got)" >&2
  exit 1
fi

if [ -z "${CXX:-}" ]; then
  for c in clang++ g++ c++; do
    if command -v "$c" > /dev/null; then CXX="$c"; break; fi
  done
fi
[ -n "${CXX:-}" ] || { echo "no C++ compiler: set CXX" >&2; exit 1; }

subset="${PYFTSUBSET:-pyftsubset}"
command -v "$subset" > /dev/null || { echo "no pyftsubset (fontTools): put it on the PATH or set PYFTSUBSET" >&2; exit 1; }
beside="$(dirname "$(command -v "$subset")")"
version=""
for python in ${PYTHON:+"$PYTHON"} "$beside/python" "$beside/python3" python3 python; do
  version="$("$python" -c 'import fontTools; print(fontTools.version)' 2> /dev/null | tr -d '\r' || true)"
  if [ -n "$version" ]; then break; fi
done
[ -n "$version" ] || { echo "no Python that has fontTools: set PYTHON" >&2; exit 1; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# The same letters as kRanges in src/fonts.cpp. (ImGui does not use the kerning, nor the hinting that is left out here.) Every
# name record is kept, the copyright and the licence among them.
"$subset" "$ttf" \
  --unicodes="U+0020-007E,U+00A0-00FF,U+2013-2014,U+2018-2019,U+201C-201D,U+2022,U+2026" \
  --layout-features='kern' --no-hinting --desubroutinize --name-IDs='*' \
  --output-file="$work/cut.ttf"

# A lower line, and by that larger letters. ImGui makes a font's ascent plus descent as high as the size asked for. The menu's
# sizes and its layout were made with Roboto Medium, whose small letters are 1082/2400 = 0.4508 of that height; Noto Sans's are
# 536/1362 = 0.3935. A larger size would give letters as tall, but a higher line with them; so ascent and descent are made
# smaller instead: 0.4508 / 0.3935 = 1.1456. The baseline divides the line as Roboto's does, 1900 of 2400 from the top, so that
# text sits in rows and buttons as it did. Capitals come out one hundredth lower than Roboto's (0.6006 of the line against
# 0.6067). The outlines are not touched. tests/font_tests.cpp measures the baked letters: another font needs other numbers.
# The three pairs a rasteriser may read all get the same numbers: hhea (ImGui's own), OS/2 typo (FreeType, as this font asks
# for them), OS/2 win. Nothing else changes, the time stamp in the file neither.
cat > "$work/line.py" << 'PY'
import sys
from fontTools.ttLib import TTFont
font = TTFont(sys.argv[1], recalcBBoxes=False, recalcTimestamp=False)
hhea, os2 = font["hhea"], font["OS/2"]
line = round((hhea.ascent - hhea.descent) / 1.1456)
above = round(line * 1900 / 2400)
hhea.ascent = os2.sTypoAscender = os2.usWinAscent = above
os2.usWinDescent = line - above   # this one is counted downwards
hhea.descent = os2.sTypoDescender = above - line
hhea.lineGap = os2.sTypoLineGap = 0
font.save(sys.argv[2])
print(f"{above} above and {line - above} below the baseline")
PY
metrics="$("$python" "$work/line.py" "$work/cut.ttf" "$work/font.ttf" | tr -d '\r')"

"$CXX" -O2 -o "$work/pack.exe" "$packer"
{
  echo "// Written by tools/make_font.sh; do not edit."
  echo "// Noto Sans Regular, version 2.015. Copyright 2022 The Noto Project Authors"
  echo "// (https://github.com/notofonts/latin-greek-cyrillic). This file is NOT under this repository's BSD licence but under the"
  echo "// SIL Open Font License, Version 1.1: licenses/NotoSans-OFL.txt."
  echo "// A modified version: cut down with fontTools $version (pyftsubset) to U+0020-007E, U+00A0-00FF, the dashes U+2013 and"
  echo "// U+2014, the quotes U+2018, U+2019, U+201C and U+201D, the bullet U+2022 and the ellipsis U+2026, without hinting. Its"
  echo "// ascent and descent (hhea and OS/2) were changed to $metrics, of 1000, so that the letters are"
  echo "// larger in a line of the same height (why: tools/make_font.sh); the outlines are the original's. Then compressed with Dear"
  echo "// ImGui's binary_to_compressed_c."
  (cd "$work" && ./pack.exe -u8 font.ttf kNotoSans) | tr -d '\r' | sed '/^\/\/ File:/d;/^\/\/ Exported using/d'
} > "$work/font.inc"
cp "$work/font.inc" "$out"

echo "wrote $out"
echo "cut-down font $(wc -c < "$work/font.ttf") bytes, $(grep -o 'compressed_size = [0-9]*' "$out")"
