"""Headless real-PDF regression: crops, overlays, grid, posters and turns.

Optionally compare against a prior book.c with --baseline /outside/repo/book.c.
No printer, Android device, display capture or input automation is used.
"""
from pathlib import Path
import argparse, json, math, os, re, shlex, subprocess, tempfile
from PIL import Image, ImageChops, ImageFilter

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument('--baseline', type=Path)
args = parser.parse_args()
# Let Make expand included portable and desktop source lists.
sources = subprocess.check_output([
    'make', '-s', '--no-print-directory', '-f', 'Makefile', '-f', '-', 'pdf-test-sources'
], input='pdf-test-sources:\n\t@echo $(ZX_CORE) $(ZX_POSIX_HOST)\n', cwd=root, text=True).split()
sources += ['src/zx/execute.c', 'modules/host/services.c', 'modules/json/host.c', 'modules/pdf/native.c', 'modules/pdf/reader.c', 'modules/pdf/rules.c', 'modules/pdf/art.c', 'modules/pdf/test-art.c']
flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'cairo-pdf', 'cairo-ft', 'freetype2', 'gdk-pixbuf-2.0', 'libavif', 'zlib'], text=True))
font = Path('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf')
with tempfile.TemporaryDirectory(prefix='print-art-') as scratch:
    scratch = Path(scratch)
    home = scratch/'home'
    config = home/'.config'
    config.mkdir(parents=True)
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(config))
    exports = home/'Documents/Ziran/Print'
    binaries = []
    for i, book in enumerate([root/'modules/pdf/book.c'] + ([args.baseline] if args.baseline else [])):
        binary = scratch/f'check-{i}'
        subprocess.run(['cc', '-std=gnu11', '-O1', '-Isrc', '-Imodules/pdf', '-Imodules/host', *sources, str(book), *flags, '-lm', '-ldl', '-o', str(binary)], cwd=root, check=True)
        binaries.append(binary)
    # Rectangular color regions expose squashing, panel leaks and overlay shifts.
    wide = Image.new('RGB', (400, 200), 'red')
    wide.paste('blue', (200, 0, 400, 150)); wide.paste('magenta', (0, 150, 400, 200))
    wide.save(scratch/'wide.png')
    Image.new('RGBA', (80, 160), (0, 180, 0, 190)).save(scratch/'tall.png')
    art = {'__ziranResource': 1}; layer = {'__ziranResource': 2}
    pages = [
        {'caption': 'Chapter\nA complete illustrated story.', 'picture': art, 'crop': .75, 'rightHand': True, 'layers': [{'picture': layer, 'x': 90, 'y': 20, 'width': 40, 'height': 80}]},
        {'caption': 'A cover\nEnglish\nDeutsch\nEspañol', 'picture': art, 'cover': True},
        {'caption': 'An illustrated grid', 'items': [{'picture': art, 'caption': 'A wide image'}, {'picture': layer, 'caption': 'A tall image'}, {'picture': art, 'caption': 'A centered final item'}]},
        {'caption': '', 'picture': art, 'layers': [{'picture': layer, 'x': 15, 'y': 30, 'width': 22, 'height': 55}], 'poster': {'margin': 5, 'fit': 'contain', 'labels': [{'x': 15, 'y': 100, 'width': 100, 'height': 40, 'size': 5, 'caption': 'A positioned label', 'color': '#503824'}]}},
    ]
    # Two independent days, each split into writing and checklist columns.
    day = dict(x=10, y=10, width=125, height=72, heading='Monday', date='2026-12-21',
               headingGap=4, ink='#d00000', lines=4, spacing=10, body='Writing',
               columns='notes_tasks', notesLabel='Notes', tasksLabel='Tasks',
               tasks=[dict(text='Reading', checked=True)])
    wide_rule = dict(x=10, y=84, width=125, height=1, lines=0,
                     svgPath='M0,10 L40,10', ink='#0000FF')
    tall_rule = dict(wide_rule, x=72, y=32, width=1, height=47, svgPath='M20 0L20 20')
    curve = dict(wide_rule, y=167, height=20,
                 svgPath='M0 10 Q10 0 20 10 C25 20 35 20 40 10 Z')
    sections = [day, dict(day, y=90, heading='Tuesday', date='2026-12-22',
                          headingGap=0, ink='#008000'), wide_rule, tall_rule, curve]
    def ruled(rules, preview):
        path = scratch/'rules.json'
        path.write_text(json.dumps(dict(font={'__ziranResource': 0}, preview=preview,
            layout={'paper': 'A5'}, pages=[dict(rules=rules, hideFolio=True)])))
        return json.loads(subprocess.check_output(
            [binaries[0], font, scratch/'wide.png', scratch/'tall.png', path,
             scratch/'rules.png'], env=env, text=True))

    assert 'image' in ruled(sections, True)
    preview = Image.open(scratch/'rules.png').convert('RGB')
    pdf = Path(ruled(sections, False)['path'])
    text = subprocess.check_output(['pdftotext', pdf, '-'], text=True)
    for word in ['Monday', 'Tuesday', 'Writing', 'Reading', 'Notes', 'Tasks']:
        assert word in text, text
    subprocess.run(['pdftoppm', '-scale-to', '1024', '-png', '-singlefile', pdf,
                    scratch/'rules-export'], check=True)
    output = Image.open(scratch/'rules-export.png').convert('RGB')
    pdf.unlink()
    assert preview.size == output.size, (preview.size, output.size)
    # Rasterizers antialias differently. Check every mark in both directions.
    def marks(image):
        return image.convert('L').point(lambda n: 255 if n < 213 else 0)
    for a, b in [(preview, output), (output, preview)]:
        missing = ImageChops.subtract(marks(a), marks(b).filter(ImageFilter.MaxFilter(5)))
        assert missing.getbbox() is None, missing.getbbox()
        def region(x, y, w, h):
            return a.crop(tuple(round(v * 1024 / 210) for v in (x, y, x+w, y+h)))
        for y, channel in [(10, 0), (90, 1)]:
            for offset in [0, 6.5 + (4 if y == 10 else 0), 13 + (4 if y == 10 else 0)]:
                pixels = region(10, y+offset, 125, 6).get_flattened_data()
                assert any(px[channel] > px[2] + 50 for px in pixels), (y, offset)
            assert any(max(px) < 100 for px in region(10, y+20, 125, 12).get_flattened_data())
        assert marks(region(10, 18, 125, 2)).getbbox() is None
        for box, axis in [((12, 83, 120, 3), 1), ((71, 33, 3, 45), 0)]:
            bounds = marks(region(*box)).getbbox()
            assert bounds and 1 <= bounds[axis+2] - bounds[axis] <= 3, bounds
        assert marks(region(10, 167, 125, 20)).getbbox()[3] > 75
    invalid = [dict(svgPath=value) for value in [None, 1, '', 'M0 0', 'm0 0L1 1',
        'L1 1', 'M0 0H40', 'M0 0L41 0', 'M0 0L0 21', 'M0 0Q1 2 3', 'M0 0C1 2',
        'M0 0L1,,2', 'M0 0L1 2Z!', 'M0 0LNaN 2', 'M0 0L1 2' + ' '*8192]]
    invalid += [dict(ink=value) for value in [123, '#FFF', '1234567', '#1122gg', '#12345678']]
    invalid += [dict(headingGap=value) for value in [-1, '2', 65, 100]]
    for change in invalid:
        for mode in [True, False]:
            reply = ruled([dict(day, **change)], mode)
            assert 'error' in reply, (change, reply)
    assert not list(exports.iterdir())
    # Panels, pictures, filled paths and free type share one page with rules.
    base = dict(lines=0)
    typeset = [dict(base, x=10, y=10, width=60, height=30, fill='#00c000', radius=8),
               dict(base, x=80, y=10, width=40, height=30, fill='#c000c0',
                    svgPath='M0 0 L40 0 L0 20 Z'),
               dict(base, x=20, y=50, width=100, height=30, picture=art),
               dict(base, x=10, y=90, width=125, height=22, textSize=8, leading=11,
                    text='Large left\nsecond', ink='#d00000'),
               dict(base, x=10, y=120, width=125, height=8, textSize=4, align='right',
                    text='flush right'),
               dict(base, x=10, y=130, width=30, height=20, textSize=4,
                    text='words wrap inside narrow boxes'),
               dict(base, x=10, y=160, width=60, height=7, date='2027-01-01',
                    textSize=2.8, align='left')]
    assert 'image' in ruled(typeset, True)
    preview = Image.open(scratch/'rules.png').convert('RGB')
    pdf = Path(ruled(typeset, False)['path'])
    boxes = {m[5]: [float(n) * 25.4 / 72 for n in m.groups()[:4]] for m in re.finditer(
        r'<word xMin="([\d.]+)" yMin="([\d.]+)" xMax="([\d.]+)" yMax="([\d.]+)">([^<]+)<',
        subprocess.check_output(['pdftotext', '-bbox', pdf, '-'], text=True))}
    assert abs(boxes['Large'][0] - 10) < .8 and abs(boxes['second'][0] - 10) < .8, boxes
    assert abs(boxes['second'][1] - boxes['Large'][1] - 11) < .1, boxes
    assert abs(boxes['right'][2] - 135) < .5, boxes
    assert boxes['boxes'][1] > boxes['words'][1] + 5, 'narrow text did not wrap'
    assert abs(boxes['2027-01-01'][0] - 10) < .5, boxes
    subprocess.run(['pdftoppm', '-scale-to', '1024', '-png', '-singlefile', pdf,
                    scratch/'typeset'], check=True)
    pdf.unlink()
    for image in [preview, Image.open(scratch/'typeset.png').convert('RGB')]:
        def at(x, y):
            return image.getpixel((round(x * 1024 / 210), round(y * 1024 / 210)))
        assert at(40, 25)[1] > 180 and at(40, 25)[0] < 20, at(40, 25)
        assert at(10.5, 10.5) == (255, 255, 255), 'square corner on a rounded panel'
        assert at(84, 14)[0] > 180 and at(116, 38) == (255, 255, 255), 'path fill'
        # A 2:1 picture keeps its shape: 60 mm wide in a 100 x 30 mm box.
        assert at(36, 65) == (255, 255, 255) and at(104, 65) == (255, 255, 255)
        assert at(45, 55)[0] > 180 and at(95, 55)[2] > 180, (at(45, 55), at(95, 55))
    invalid += [dict(fill='red'), dict(radius=-1), dict(strokeWidth=0), dict(align='middle'),
                dict(textSize=.5, text='x'), dict(leading=0, text='x'), dict(text=5),
                dict(text='tall', textSize=90), dict(text='a\n' * 40),
                dict(picture={'__ziranResource': 99999})]
    for change in invalid[-10:]:
        for mode in [True, False]:
            reply = ruled([dict(day, **change)], mode)
            assert 'error' in reply, (change, reply)
    assert 'error' in ruled([dict(base, x=0, y=0, width=5, height=5, fill='#000000')] * 257, True)
    assert not list(exports.iterdir())
    print('Panels, pictures, filled paths and free text match in preview and PDF')
    print(f'Split-day preview and PDF geometry, strokes, ink, gap and {len(invalid)*2} rejections passed')
    # Measure physical MediaBoxes and compare every finished pixel at each turn.
    def sheet_render(layout, preview):
        request = dict(font={'__ziranResource': 0}, layout=layout, preview=preview,
            pages=[dict(hideFolio=True, rules=[
                dict(x=7, y=11, width=31, height=13, lines=0,
                     svgPath='M0 0 L40 20', ink='#FF0000'),
                dict(x=53, y=70, width=23, height=19, lines=0,
                     svgPath='M0 20 L40 0', ink='#0000FF')])])
        if layout.get('booklet'):
            request['pages'].append(dict(blank=True))
        path = scratch/'dimensions.json'; path.write_text(json.dumps(request))
        png = scratch/'dimensions.png'
        result = json.loads(subprocess.check_output(
            [binaries[0], font, scratch/'wide.png', scratch/'tall.png', path, png],
            env=env, text=True))
        if preview:
            if 'image' not in result:
                return result
            with Image.open(png) as image:
                return image.convert('RGB')
        pdf = Path(result['path'])
        info = subprocess.check_output(['pdfinfo', pdf], text=True)
        dimensions = tuple(map(float, re.search(r'Page size:\s+([\d.]+) x ([\d.]+)', info).groups()))
        # Cairo compresses timestamps inside object streams. Compare actual PDF
        # rendering rather than volatile container bytes.
        subprocess.run(['pdftoppm', '-scale-to', '1024', '-png', '-singlefile',
                        pdf, scratch/'dimensions-export'], check=True)
        data = (scratch/'dimensions-export.png').read_bytes()
        pdf.unlink()
        return dimensions, data

    measured = 0
    for paper, edges in [('A3', (297, 420)), ('A4', (210, 297)),
                         ('A5', (148.5, 210)), ('A6', (105, 148)),
                         ('booklet', (297, 210))]:
        for landscape in [False, True]:
            for turns in range(4):
                layout = dict(paper='A5' if paper == 'booklet' else paper,
                              booklet=paper == 'booklet', landscape=landscape,
                              staples=True, turns=turns, previewPaperColor='#EFE4CD')
                expected = edges
                if landscape and paper != 'booklet': expected = expected[::-1]
                if turns % 2: expected = expected[::-1]
                base = sheet_render(layout, True)
                scale = (2048 if paper == 'A3' else 1024) / max(expected)
                assert base.size == tuple(math.ceil(n * scale) for n in expected), (layout, base.size)
                dimensions, pdf = sheet_render(layout, False)
                assert all(abs(a - b * 72 / 25.4) < .02 for a, b in zip(dimensions, expected)), (layout, dimensions)
                for view in range(4):
                    changed = dict(layout, previewTurns=view)
                    actual = sheet_render(changed, True)
                    rotated = base if view == 0 else base.transpose({
                        1: Image.Transpose.ROTATE_270, 2: Image.Transpose.ROTATE_180,
                        3: Image.Transpose.ROTATE_90}[view])
                    assert actual.size == rotated.size, (changed, actual.size, rotated.size)
                    assert ImageChops.difference(actual, rotated).getbbox() is None, changed
                    check_dimensions, check_pdf = sheet_render(changed, False)
                    assert check_dimensions == dimensions
                    assert check_pdf == pdf, changed
                measured += 1
    for invalid_turn in [-1, 4, 1.5, '1', None, True]:
        layout = dict(paper='A6', previewTurns=invalid_turn)
        assert isinstance(sheet_render(layout, True), dict), invalid_turn
        assert sheet_render(layout, False) == sheet_render(dict(paper='A6'), False)
    for size in [64, 577, 2048]:
        layout = dict(paper='A5', previewSize=size)
        assert sheet_render(layout, True).size == (math.ceil(148.5 * size / 210), size), size
        assert sheet_render(layout, False) == sheet_render(dict(paper='A5'), False)
    for invalid_size in [0, 63, 2049, 576.5, '576', None, True]:
        layout = dict(paper='A5', previewSize=invalid_size)
        assert isinstance(sheet_render(layout, True), dict), invalid_size
        assert sheet_render(layout, False) == sheet_render(dict(paper='A5'), False)
    print(f'{measured} physical paper/orientation/sheet-turn cases: MediaBoxes, exact bitmap rotations and unchanged PDF rendering passed')
    checked = 0
    layouts = [None, {'paper': 'A4', 'landscape': True}, {'paper': 'A5'}]
    layouts += [{'paper': 'A5', 'booklet': True, 'turns': t} for t in range(4)]
    for case, page in enumerate(pages):
        for layout in layouts:
            for preview in [False, True]:
                request = {'font': {'__ziranResource': 0}, 'pages': [page], 'preview': preview}
                if layout is not None:
                    request['layout'] = layout
                    if layout.get('booklet'):
                        request['pages'].append({'blank': True})
                path = scratch/'request.json'; path.write_text(json.dumps(request))
                outputs = []
                for i, binary in enumerate(binaries):
                    # The prior exporter dereferenced an absent optional layout.
                    # Bound-layout coverage exercises the repaired exporter alone.
                    if layout is None and i > 0:
                        continue
                    png = scratch/f'preview-{i}.png'
                    reply = json.loads(subprocess.check_output([str(binary), str(font), str(scratch/'wide.png'), str(scratch/'tall.png'), str(path), str(png)], env=env, text=True))
                    if preview:
                        assert 'image' in reply, reply
                        image = Image.open(png).convert('RGB'); image.load()
                        outputs.append(image)
                        assert sum(1 for px in image.get_flattened_data() if px[0]>180 and px[1]<100 and px[2]<100)>500, 'Missing preview illustration'
                        continue
                    pdf = Path(reply['path'])
                    if i == 0:
                        assert pdf.parent == exports, pdf
                    prefix = scratch/f'render-{i}'
                    subprocess.run(['pdftoppm', '-scale-to', '1024', '-png', '-singlefile', str(pdf), str(prefix)], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
                    image = Image.open(str(prefix)+'.png').convert('RGB'); image.load()
                    outputs.append(image)
                    assert sum(1 for px in image.get_flattened_data() if px[0]>180 and px[1]<100 and px[2]<100)>500, 'Missing red illustration'
                    assert not any(px[0]>200 and px[1]<60 and px[2]>200 for px in image.get_flattened_data()) if case==0 else True, 'Crop panel leaked'
                    text = subprocess.check_output(['pdftotext', str(pdf), '-'], text=True)
                    assert ('Chapter' if case==0 else 'cover' if case==1 else 'grid' if case==2 else 'positioned') in text, text
                    pdf.unlink()
                if len(outputs)==2:
                    assert ImageChops.difference(*outputs).getbbox() is None, (case, layout, 'baseline pixels differ')
                checked += 1
    # A chapter whose translations outgrow the space under tall art keeps the
    # whole picture, scaled down uniformly, instead of refusing the page.
    lines = ['Advanced conversations I', 'Gespräche für Fortgeschrittene I',
             'Conversaciones avanzadas I', 'Conversations avancées I',
             'Conversazioni avanzate I', 'Conversas avançadas I',
             'Zaawansowane rozmowy I']
    opener = {'caption': '\n'.join(lines), 'picture': layer, 'rightHand': True}
    for preview in [True, False]:
        request = {'font': {'__ziranResource': 0}, 'preview': preview,
                   'layout': {'paper': 'A5', 'booklet': True, 'staples': True, 'turns': 0},
                   'pages': [opener, {'blank': True}]}
        path = scratch/'request.json'; path.write_text(json.dumps(request))
        reply = json.loads(subprocess.check_output([str(binaries[0]), str(font), str(scratch/'wide.png'), str(scratch/'tall.png'), str(path), str(scratch/'opener.png')], env=env, text=True))
        if preview:
            assert 'image' in reply, reply
            continue
        pdf = Path(reply['path'])
        text = subprocess.check_output(['pdftotext', str(pdf), '-'], text=True)
        assert all(line in text for line in lines), text
        subprocess.run(['pdftoppm', '-scale-to', '1024', '-png', '-singlefile', str(pdf), str(scratch/'opener-export')], check=True)
        pdf.unlink()
        green = Image.open(scratch/'opener-export.png').convert('RGB')
        mask = Image.eval(green.split()[1], lambda n: 255 if n > 150 else 0)
        mask = ImageChops.multiply(mask, Image.eval(green.split()[0], lambda n: 255 if n < 120 else 0))
        box = mask.getbbox()
        assert box, 'Missing chapter art'
        aspect = (box[2] - box[0]) / (box[3] - box[1])
        assert abs(aspect - .5) < .02, ('Chapter art cropped or stretched', box)
    print('Seven-line chapter caption under tall art: whole picture scaled, preview and PDF passed')
    request['pages'] = [{'caption': 'Missing image must fail', 'picture': {'__ziranResource': 99999}}]
    request['layout'] = {'paper': 'A5'}
    request['preview'] = False
    path.write_text(json.dumps(request))
    reply = json.loads(subprocess.check_output([str(binaries[0]), str(font), str(scratch/'wide.png'), str(scratch/'tall.png'), str(path), str(scratch/'invalid.png')], env=env, text=True))
    assert 'path' not in reply and 'image' not in reply, reply
    assert not list(exports.iterdir()), 'Failed render or preview left files'
    request['pages'] = [pages[0]] * 365
    path.write_text(json.dumps(request))
    def export():
        return json.loads(subprocess.check_output(
            [binaries[0], font, scratch/'wide.png', scratch/'tall.png', path,
             scratch/'preview.png'], env=env, text=True))
    year = Path(export()['path'])
    assert year.parent == exports and year.stat().st_mode & 0o777 == 0o600
    info = subprocess.check_output(['pdfinfo', year], text=True)
    assert re.search(r'^Pages:\s+365$', info, re.M), info
    request['pages'] = [pages[1]]
    path.write_text(json.dumps(request))
    second = Path(export()['path'])
    assert second != year and year.exists() and second.exists()
    blocked = home/'blocked'
    blocked.touch()
    (config/'user-dirs.dirs').write_text('XDG_DOCUMENTS_DIR="$HOME/blocked"\n')
    assert export().get('error') == 'file'
    assert set(exports.iterdir()) == {year, second}
    request['preview'] = True
    path.write_text(json.dumps(request))
    assert 'image' in export()
    print('365-page illustrated PDF, unique exports, failed cleanup and blocked Documents passed')
    print(f'PDF art: {checked} export/preview cases passed; crop, overlay, grid, poster, Unicode wrapping, bound/landscape/A5 leaves, sheet turns and missing-image rejection' + ('; baseline PDFs pixel-identical' if args.baseline else ''))
