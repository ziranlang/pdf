"""Generate C99 paths for unembedded Latin text from the SIL OFL Liberation fonts."""
from pathlib import Path
from sys import argv
from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont


class Paths(BasePen):
    def __init__(self, glyphs):
        super().__init__(glyphs)
        self.commands = []

    def _moveTo(self, p):
        self.commands.extend([1, *map(round, p)])

    def _lineTo(self, p):
        self.commands.extend([2, *map(round, p)])

    def _curveToOne(self, a, b, c):
        self.commands.extend([3, *map(round, (*a, *b, *c))])

    def _closePath(self):
        self.commands.append(4)


lines = ['/* Latin outlines derived from Liberation Sans and Mono. See FONT-LICENSE.txt. */']
for family in ['Sans', 'Mono']:
    font = TTFont(Path(argv[1]) / f'Liberation{family}-Regular.ttf')
    assert font['head'].unitsPerEm == 2048
    glyphs = font.getGlyphSet()
    pen = Paths(glyphs)
    offsets = []
    for code in range(256):
        name = font.getBestCmap().get(code, '.notdef')
        offsets.append(len(pen.commands))
        pen.commands.append(glyphs[name].width)
        glyphs[name].draw(pen)
        pen.commands.append(0)
    for kind, data in [('offsets', offsets), ('paths', pen.commands)]:
        lines.append(f'static const {"int" if kind=="offsets" else "short"} {family}_{kind}[] = {{')
        for i in range(0, len(data), 16):
            lines.append('  ' + ','.join(map(str, data[i:i+16])) + ',')
        lines.append('};')
Path(__file__).with_name('glyphs.inc').write_text('\n'.join(lines) + '\n')
