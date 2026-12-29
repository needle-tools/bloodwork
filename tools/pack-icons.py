# /// script
# dependencies = ["picosvg==0.22.3", "fonttools==4.60.1"]
# ///
"""Makes a font of the app's icons, for Windows: uv run tools/pack-icons.py. The drawings are those in icons.m."""
import re
import pathlib
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.svgLib.path import parse_path
from picosvg.svg import SVG

here = pathlib.Path(__file__).parent.parent / "bloodwork"
source = (here / "native" / "icons.m").read_text()
drawn = re.findall(r'^\s*@"(<.*>)",', source, re.M)
named = re.findall(r'^\s*\{ @"([\w-]+)", (\d+), @"(<.*>)" \}', source, re.M)
UNIT = 960
icons = [(f"{i}", 24, body) for i, body in enumerate(drawn)] + [(name, int(box), body) for name, box, body in named]

glyphs, widths, codes, table = {".notdef": TTGlyphPen(None).glyph()}, {".notdef": (UNIT, 0)}, {}, []
for i, (name, box, body) in enumerate(icons):
    svg = SVG.fromstring(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {box} {box}">{body}</svg>').topicosvg()
    pen, glyph = TTGlyphPen(None), f"i{i}"
    k = UNIT / box
    for shape in svg.shapes():
        parse_path(shape.as_path().d, TransformPen(Cu2QuPen(pen, 0.6, reverse_direction=True), (k, 0, 0, -k, 0, UNIT)))
    glyphs[glyph] = pen.glyph()
    widths[glyph] = (UNIT, 0)
    codes[0xE000 + i] = glyph
    table.append((name, 0xE000 + i))

font = FontBuilder(UNIT, isTTF=True)
font.setupGlyphOrder(list(glyphs))
font.setupCharacterMap(codes)
font.setupGlyf(glyphs)
font.setupHorizontalMetrics({g: (UNIT, glyphs[g].xMin if g != ".notdef" else 0) for g in glyphs})
font.setupHorizontalHeader(ascent=UNIT, descent=0)
font.setupNameTable({"familyName": "Bloodwork Icons", "styleName": "Regular", "uniqueFontIdentifier": "Bloodwork Icons", "fullName": "Bloodwork Icons", "version": "Version 1.0", "psName": "BloodworkIcons"})
font.setupOS2(sTypoAscender=UNIT, sTypoDescender=0, usWinAscent=UNIT, usWinDescent=0, sCapHeight=UNIT, sxHeight=UNIT, version=4)
font.setupMaxp()
font.setupPost()
font.font["head"].created = font.font["head"].modified = 0
font.font.recalcTimestamp = False
font.save(here / "win" / "icons.ttf")
rows = "\n".join(f'    {{ "bloodwork.{n}", {c - 0xE000} }},' for n, c in table)
(here / "win" / "icons.h").write_text(f"// Made by tools/pack-icons.py. Each icon's place in icons.ttf, from U+E000 on.\nenum {{ MAP_ICONS = {len(drawn)} }};\nstatic const struct {{ const char *name; int at; }} ICON_AT[] = {{\n{rows}\n}};\n")
print(len(drawn), "for the map,", len(named), "named")
