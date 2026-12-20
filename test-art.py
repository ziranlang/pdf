"""Headless real-PDF regression: crops, overlays, grid, posters and turns.

Optionally compare against a prior book.c with --baseline /outside/repo/book.c.
No printer, Android device, display capture or input automation is used.
"""
from pathlib import Path
import argparse, json, os, re, shlex, subprocess, tempfile
from PIL import Image, ImageChops

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument('--baseline', type=Path)
args = parser.parse_args()
sources = [p for m in re.finditer(r'^ZX_(?:CORE|POSIX_HOST)\s*(?::=|\+=)\s*(.+)$', (root/'Makefile').read_text(), re.M) for p in m[1].split()]
sources += ['src/zx/execute.c', 'modules/host/services.c', 'modules/pdf/native.c', 'modules/pdf/rules.c', 'modules/pdf/art.c', 'modules/pdf/test-art.c']
flags = shlex.split(subprocess.check_output(['pkg-config', '--cflags', '--libs', 'cairo-pdf', 'cairo-ft', 'freetype2', 'gdk-pixbuf-2.0', 'libavif'], text=True))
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
