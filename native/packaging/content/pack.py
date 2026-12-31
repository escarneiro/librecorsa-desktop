#!/usr/bin/env python3
"""The circuits that ship with the game, as packages, from the files in def-content/ (which never go into git).

    uv run --with pillow python native/packaging/content/pack.py [ID...]

Writes def-content/shipped/<package>/, which the AppImage and the Windows zip take in (their build.sh runs
this with --copy FOLDER). Each package's `credit` is what
the game's Credits screen shows, so nothing is written without one. def-content/{alp,open-circuits}/SOURCES.md say
where the files come from.
"""
import io
import json
import os
import shutil
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '../../..'))
FROM = os.path.join(ROOT, 'def-content')
TO = os.path.join(FROM, 'shipped')
SITE = 'open-circuits/site/tracks'
CC = 'https://creativecommons.org/licenses/'
OSM = '© OpenStreetMap contributors (ODbL)'
CHANGED = 'Changed for this game: '

CIRCUITS = {
    'librecorsa.nordschleife': {
        'data': 'alp/nordschleife/data/track_data.json',
        'model': 'alp/nordschleife-release/nordschleife-web.glb',
        'scenery': ['alp/nordschleife-release/nordschleife-web-forest.glb'],
        'description': "The Nürburgring's 20.8 km North Loop, built from laser survey data.",
        'credit': {
            'author': 'LibreCorsa', 'url': 'https://librecorsa.org',
            'license': 'CC BY-NC-SA 4.0', 'licenseUrl': CC + 'by-nc-sa/4.0/',
            'note': 'Contains © GeoBasis-DE / LVermGeoRP 2025, dl-de/by-2-0, www.lvermgeo.rlp.de [data edited]. '
                    'Names © OpenStreetMap contributors (ODbL).',
        },
    },
    'adityajaindxb.madring': {
        'data': f'{SITE}/madring/track_data.json', 'model': f'{SITE}/madring/madring.glb',
        'credit': {
            'author': 'AdityaJainDXB', 'license': 'CC BY-NC-SA 4.0', 'licenseUrl': CC + 'by-nc-sa/4.0/',
            'note': 'Changed by Alp Yalay for LibreCorsa. Unofficial. Layout and buildings ' + OSM + '. The lap from '
                    'OpenF1 (CC BY-NC-SA 4.0). Heights and aerial photos: CC BY 4.0 scne.es, Instituto Geográfico '
                    'Nacional. Contains modified Copernicus Sentinel data 2026.',
        },
    },
    'adityajaindxb.yas-marina': {
        'data': f'{SITE}/yas_marina_gp/track_data.json', 'model': f'{SITE}/yas_marina_gp/yas_marina_gp.glb',
        'credit': {
            'author': 'AdityaJainDXB', 'license': 'CC BY-SA 4.0', 'licenseUrl': CC + 'by-sa/4.0/',
            'note': 'Changed by Alp Yalay for LibreCorsa. Layout and buildings ' + OSM + '. Heights: produced using '
                    'Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018, '
                    'provided under COPERNICUS by the European Union and ESA; all rights reserved. Run-off after a '
                    'SkySat photo by Planet Labs (CC BY-SA 4.0).',
        },
    },
    'ahza.mugello': {
        'data': f'{SITE}/mugello/track_data.json', 'model': f'{SITE}/mugello/mugello.glb',
        'signs': True,
        'credit': {
            'author': 'AHZA (Pasquale Grieco)', 'url': 'https://github.com/ahza-code',
            'license': 'CC BY 4.0', 'licenseUrl': CC + 'by/4.0/',
            'note': CHANGED + 'logos painted out of its signs; before that by Alp Yalay for LibreCorsa. Map data ' + OSM
                    + '. Heights and aerial photo: Regione Toscana (CC BY 4.0) and TINITALY/01, INGV (CC BY 4.0). '
                    'Textures: Poly Haven, ambientCG (CC0).',
        },
    },
    'carla.town13': {
        'id': 'town13',
        'data': f'{SITE}/carla_town13_slice/track_data.json',
        'model': f'{SITE}/carla_town13_slice/carla_town13_slice.glb',
        'scenery': [f'{SITE}/carla_town13_slice/scenery/carla.ktx2.glb'],
        'credit': {
            'author': 'CARLA Team (CVC, UAB)', 'url': 'https://carla.org',
            'license': 'CC BY 4.0', 'licenseUrl': CC + 'by/4.0/',
            'note': 'A part of Town13, changed by LibreCorsa. CARLA has no part in this game and does not endorse it.',
        },
    },
}
# Converted by the importer already: taken as they are, but for the note in their credit
READY = {
    'alp-yalay.rise-motordrome': {
        'from': 'converted/alp-yalay.rise-motordrome',
        'note': CHANGED + 'converted from its Assetto Corsa release. Trees: "Acacia tree" by evolveduk and "Cliff '
                'Shrub For Terrain" by Natural_Disbuster (lemedesign), both from Sketchfab, CC BY 4.0, changed. '
                'Heights: Terrain Tiles (Mapzen), SRTM data by NASA and USGS.',
    },
}


def plain_signs(webp):
    """Mugello's signs without the logos on them, which aren't under its licence: the boards for braking and the
    corners' numbers stay, the rest says the place's name in the game's own face, or nothing"""
    from PIL import Image, ImageDraw, ImageFont
    picture = Image.open(io.BytesIO(webp)).convert('RGB')
    assert picture.size == (2048, 1536), picture.size
    draw = ImageDraw.Draw(picture)
    blank = picture.getpixel((1500, 1300))
    for box in ((0, 0, 2047, 745), (1100, 746, 1440, 840), (0, 960, 2047, 1535)):
        draw.rectangle(box, fill=blank)
    face = os.path.join(ROOT, 'src/app/fonts/chakra-petch-700-normal.woff2')
    for x, y, size in ((440, 110, 150), (1640, 110, 150), (640, 338, 150), (1568, 338, 150), (1024, 535, 100),
                       (1560, 675, 90), (500, 1140, 120)):
        draw.text((x, y), 'MUGELLO', font=ImageFont.truetype(face, size), fill=(38, 40, 44), anchor='mm')
    out = io.BytesIO()
    picture.save(out, 'WEBP', quality=90)
    return out.getvalue()


def image_of(glb, name):
    size = int.from_bytes(glb[12:16], 'little')
    j = json.loads(glb[20:20 + size])
    view = j['bufferViews'][next(i['bufferView'] for i in j['images'] if i.get('name') == name)]
    at = 28 + size + view.get('byteOffset', 0)
    return glb[at:at + view['byteLength']]


def pack(package, c):
    data = json.load(open(os.path.join(FROM, c['data']), encoding='utf-8'))
    meta = data['metadata']
    circuit = c.get('id') or meta['id'].replace('_', '-')
    name, _, layout = meta['name'].partition(' — ')
    made = os.path.join(TO, package + '.making')
    shutil.rmtree(made, ignore_errors=True)
    os.makedirs(os.path.join(made, circuit))
    model = os.path.join(made, circuit, circuit + '.glb')
    if c.get('signs'):
        source = os.path.join(FROM, c['model'])
        signs = os.path.join(made, 'signs.webp')
        with open(source, 'rb') as f, open(signs, 'wb') as out:
            out.write(plain_signs(image_of(f.read(), 'signs')))
        subprocess.run(['node', os.path.join(ROOT, 'scripts/tracks/strip-track-props.mjs'), source, model,
                        '--replace', 'signs=' + signs], check=True, stdout=subprocess.DEVNULL)
        os.remove(signs)
    else:
        shutil.copyfile(os.path.join(FROM, c['model']), model)
    mesh = meta['mesh']
    mesh['url'] = f'{circuit}/{circuit}.glb'
    mesh.pop('scenery', None)
    for i, scenery in enumerate(c.get('scenery', [])):
        file = f'{circuit}/scenery{i or ""}.glb'
        shutil.copyfile(os.path.join(FROM, scenery), os.path.join(made, file))
        mesh.setdefault('scenery', []).append(file)
    # What this version doesn't have: a city's traffic and people
    for part in ('traffic', 'people'):
        data.pop(part, None)
    meta['credit'] = {'title': name, **c['credit']}
    with open(os.path.join(made, circuit, 'track_data.json'), 'w', encoding='utf-8') as f:
        json.dump(data, f, ensure_ascii=False, separators=(',', ':'))
    manifest = {
        'format': 1, 'id': package, 'name': name, 'version': '1.0.0',
        'description': c.get('description') or meta['description'], 'credit': c['credit'],
        'tracks': [{
            'id': circuit, 'name': name, 'layout': layout or 'Full circuit', 'country': meta['country'],
            'city': meta['city'], 'lengthM': round(meta['lengthMeters']), 'turns': len(data['turns']),
            'direction': meta['direction'], 'data': f'{circuit}/track_data.json',
        }],
    }
    with open(os.path.join(made, 'mod.json'), 'w', encoding='utf-8') as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
    return made


def copy(to):
    """All of them for a release's build: one that is missing stops it"""
    missing = [p for p in (*CIRCUITS, *READY) if not os.path.isfile(os.path.join(TO, p, 'mod.json'))]
    if missing:
        sys.exit(f'Not in {TO}: {", ".join(missing)}. Make them first (see the top of {__file__})')
    shutil.rmtree(to, ignore_errors=True)
    for package in (*CIRCUITS, *READY):
        shutil.copytree(os.path.join(TO, package), os.path.join(to, package))


def main():
    if sys.argv[1:2] == ['--copy'] and len(sys.argv) == 3:
        return copy(sys.argv[2])
    wanted = sys.argv[1:] or [*CIRCUITS, *READY]
    for package in wanted:
        if package in READY:
            made = os.path.join(TO, package + '.making')
            shutil.rmtree(made, ignore_errors=True)
            shutil.copytree(os.path.join(FROM, READY[package]['from']), made)
            file = os.path.join(made, 'mod.json')
            with open(file, encoding='utf-8') as f:
                manifest = json.load(f)
            manifest['credit']['note'] = READY[package]['note']
            with open(file, 'w', encoding='utf-8') as f:
                json.dump(manifest, f, ensure_ascii=False, indent=2)
        else:
            made = pack(package, CIRCUITS[package])
        done = os.path.join(TO, package)
        shutil.rmtree(done, ignore_errors=True)
        os.rename(made, done)
        size = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(done) for f in fs)
        print(f'{package}: {size / 1e6:.0f} MB')


if __name__ == '__main__':
    main()
