#!/usr/bin/env python3
"""The cars and circuits that ship with the game, as packages, from the files in def-content/ (which never go into git).

    uv run --with pillow python native/packaging/content/pack.py [ID...]

Writes def-content/shipped/<package>/, which the AppImage and the Windows zip take in (their build.sh runs
this with --copy FOLDER); a car that doesn't ship goes to def-content/converted/. Each package's `credit` is what
the game's Credits screen shows, so nothing is written without one. def-content/{alp,open-circuits,open-cars}/SOURCES.md say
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
DOWNLOADS = os.path.join(FROM, 'converted')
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
# The web's AMG_GT3_POP_TUNING, which the LC-GT3 has too
GT3_POPS = {
    'downshiftGain': 0.19, 'liftGain': 0.2, 'crackleGain': 0.14, 'gainJitter': [0.76, 1.12],
    'pitchRange': [0.91, 1.09], 'downshiftChance': 0.35, 'downshiftDelayRangeS': [0.035, 0.105],
    'cooldownRangeS': [0.24, 0.44], 'liftCooldownS': 0.38, 'maxLiftBurstCount': 2,
    'liftBurstGapRangeS': [0.11, 0.24], 'crackleRatePerS': 1.4, 'liftTimerOnDownshiftS': 0.4,
}
AMG = 'alp/site/cars/amg-gt3'
LC_GT3 = 'alp/site/cars/lc-gt3-r3'
LMDH = 'alp/site/cars/lc-lmdh'
# The single-seaters' liveries, the same on both, in the web's order
FORMULA = ['librecorsa', 'aurora', 'verdant', 'grid26_papaya', 'grid26_rosso', 'grid26_silver', 'grid26_cobalt',
           'grid26_emerald', 'grid26_bleu', 'grid26_royal', 'grid26_bianco', 'grid26_carbon', 'grid26_titanium',
           'grid26_crest', 'retro_red_white', 'retro_black_gold', 'retro_tri_93', 'retro_sky_05', 'retro_fluoro_09',
           'retro_hornet_99']
FORMULA_LOOK = {'overWheel': {'fromEye': [0, -0.03, 0.18], 'pitchDeg': -14, 'fov': 58}, 'cockpitForward': 0.02}
M4 = 'open-cars/site/cars/bmw-m4-gt3'


def lc_gt3(skin, name, swatch, picture):
    return {'id': skin, 'thumb': 'lc_gt3_' + skin, 'name': name, 'swatch': swatch, 'paint': [f'{LC_GT3}/liveries/{picture}.webp',
                                                                f'{LC_GT3}/liveries/{picture}_finish.webp']}


# `look` is what the web has in its code by a car's id: car-headlights.ts and onboard-views.ts.
# `physics` is the game's own car that it drives as. A livery has an `atlas` (laid on the body), one `painted` by the
# web's own code (bake-liveries.ts), or a `paint` on the body's own map: its colours and its finish
CARS = {
    'vecarz.mercedes-amg-gt3-evo': {
        'id': 'amg-gt3-evo', 'title': 'Mercedes-AMG GT3 Evo', 'sub': 'GT3 Evo · 6.2 L V8 · multi-stage ABS and TC',
        'badge': 'GT3 EVO', 'classId': 'gt3', 'year': 2020, 'physics': 'amg-gt3',
        'model': f'{AMG}-evo/model/amg-gt3-evo.glb', 'pictures': f'{AMG}-evo', 'baked': 'amg-gt3',
        'sound': 'alp/site/gt3/audio', 'limiterRpm': 7450, 'pops': GT3_POPS,
        'look': {
            'lamps': {'halfWidth': 0.74, 'height': 0.50, 'frontAt': 1.98, 'flare': 0.30, 'rearFlare': 0.19,
                      'rear': [[0.52, 0.695, -2.20, 0.19], [0.66, 0.695, -2.14, 0.18]],
                      # The light guide over the lamp and its lip, then its reflectors and pods, ever dimmer
                      'islands': [[0.9481, 0.2062], [0.0447, 0.9094], [0.2159, 0.8186], [0.1321, 0.1097],
                                  [0.2519, 0.9122, 0.8], [0.617, 0.8189, 0.8], [0.7857, 0.7456, 0.45],
                                  [0.97, 0.9092, 0.45], [0.2095, 0.6918, 0.45], [0.6757, 0.0183, 0.35],
                                  [0.9616, 0.5852, 0.15], [0.965, 0.1071, 0.15], [0.3569, 0.9124, 0.15],
                                  [0.4858, 0.9115, 0.15]]},
            'overWheel': {'fromEye': [0, 0.02, 0.56], 'pitchDeg': -4, 'fov': 58}, 'cockpitForward': 0.1,
        },
        'skins': [
            {'id': 'daytona_3', 'thumb': 'amg_verstappen_daytona', 'name': '#03 Verstappen Racing Daytona',
             'swatch': ['#c8ccd2', '#1e3a8a', '#dc143c'], 'atlas': f'{AMG}/skins/amg_verstappen_daytona/atlas.webp'},
            {'id': 'verstappen_3', 'name': '#3 Verstappen Racing 24HN', 'swatch': ['#0d1c45', '#dc143c', '#f6c915'],
             'atlas': f'{AMG}/skins/verstappen_3/atlas.webp', 'wingPanel': True},
            {'id': 'mamba_48', 'thumb': 'amg_mamba_48', 'name': '#48 Mamba Racing', 'swatch': ['#e8cc00', '#007c36', '#111318']},
            {'id': 'iron_lynx_61', 'thumb': 'amg_iron_lynx_61', 'name': '#61 Iron Lynx (WEC)', 'swatch': ['#11141a', '#b0ea00', '#eef3f8']},
            {'id': 'iron_lynx_79', 'thumb': 'amg_iron_lynx_79', 'name': '#79 Iron Lynx Cobalt', 'swatch': ['#0042b0', '#10141d', '#29ccf5']},
            {'id': 'getspeed_17', 'thumb': 'amg_getspeed_17', 'name': '#17 GetSpeed Performance', 'swatch': ['#f2f5f9', '#131720', '#e11d2e']},
            {'id': 'gruppem_99', 'thumb': 'amg_gruppem_99', 'name': '#99 GruppeM Racing', 'swatch': ['#dde4ec', '#d60024', '#0d2042']},
            {'id': 'express_75', 'thumb': 'amg_express_75', 'name': '#75 75 Express', 'swatch': ['#ff5a00', '#0e1117', '#f5c542']},
            {'id': 'silver_arrow_00', 'thumb': 'amg_silver_arrow_00', 'name': '#00 Affalterbach Works', 'swatch': ['#c7d0da', '#10141a', '#00d4be']},
        ],
        'credit': {
            'author': 'Vecarz',
            'url': 'https://sketchfab.com/3d-models/mercedes-amg-gt3-wwwvecarzcom-6a3f7e3455064721b74b7f0b66427a07',
            'license': 'CC BY-NC-SA 4.0', 'licenseUrl': CC + 'by-nc-sa/4.0/',
            'note': "From toddeppe's and VTX's versions of it; changed by Alp Yalay for LibreCorsa. Liveries: Verstappen "
                    'Racing Daytona by overwu after a design by Road Rhym, 24HN by Simon Getz, the others by '
                    'LibreCorsa. Engine sound: TRR. No car maker, team or sponsor has a part in this game.',
        },
    },
    'librecorsa.lc-gt3': {
        'id': 'lc-gt3', 'title': 'LC-GT3', 'sub': 'GT3 · 5.4 L V8 · front engine, rear-wheel drive',
        'badge': 'LC-GT3', 'classId': 'gt3', 'year': 2026, 'physics': 'lc-gt3',
        'model': 'alp/lc-gt3-release/lc-gt3-web.glb', 'pictures': LC_GT3,
        'sound': f'{LC_GT3}/audio', 'limiterRpm': 8000, 'pops': GT3_POPS,
        'look': {
            'lamps': {'halfWidth': 0.77, 'height': 0.52, 'frontAt': 1.96, 'flare': 0.16, 'rearFlare': 0.14,
                      'rear': [[0.8, 0.56, -1.91, 0.14], [0.45, 0.75, -1.93, 0.12], [0, 0.44, -1.94, 0.1]]},
            'overWheel': {'fromEye': [0, -0.03, 0.56], 'pitchDeg': -5, 'fov': 58},
        },
        # Its licence goes with it
        'texts': {'LICENSE.txt': 'alp/lc-gt3/LICENSE', 'ADDITIONAL-TERMS.md': 'alp/lc-gt3/ADDITIONAL-TERMS.md'},
        'skins': [
            lc_gt3('factory', '#3 LibreCorsa Factory', ['#f5f7fa', '#ccff00', '#08090d'], 'handover'),
            lc_gt3('works_alt', '#4 LibreCorsa Crest', ['#f1f3f4', '#007f8c', '#00414b'], 'crest'),
            lc_gt3('echo', '#5 LibreCorsa Echo', ['#f1f3f4', '#007f8c', '#3aadb5'], 'echo'),
            lc_gt3('alp', '#24 Alp Yalay', ['#2ecc71', '#0a0e0c', '#f0f0ec'], 'alp_green'),
            lc_gt3('alp_dark', '#24 Alp Yalay Dark', ['#0d1712', '#2ecc71', '#f0f0ec'], 'alp_dark'),
            lc_gt3('nord_cobalt', '#17 Svalbrik Racing', ['#0044a2', '#f1f3f4', '#ffc91f'], 'svalbrik'),
            lc_gt3('vermilion', '#28 Roscorvo GT', ['#b00f16', '#f2e8d2', '#f0b545'], 'roscorvo'),
            lc_gt3('halvorn_dusk', '#44 Halvorn Endurance', ['#e05319', '#131b2e', '#f1eee6'], 'halvorn'),
            lc_gt3('pine_heritage', '#62 Keldberg GT', ['#15452b', '#e9dabb', '#c87d42'], 'keldberg'),
            lc_gt3('obsidian_volt', '#88 Dornvek Carbon', ['#141820', '#b34dff', '#8d98a8'], 'dornvek_violet'),
        ],
        'credit': {
            'author': 'LibreCorsa', 'url': 'https://librecorsa.org',
            'license': 'AGPL-3.0 or later, with additional terms',
            'licenseUrl': 'https://github.com/librecorsa/lc-gt3/blob/main/LICENSE',
            'note': 'LC-GT3 by LibreCorsa, © 2026 Alp Yalay, unchanged. Its source: github.com/librecorsa/lc-gt3. '
                    'Engine sound mixed from recordings by Pessio Garage and iballobar13.',
        },
    },
    'librecorsa.lc-lmdh': {
        'id': 'lc-lmdh', 'title': 'LC-LMDH', 'sub': 'LMDh prototype · twin-turbo V8 hybrid · rear-wheel drive',
        'badge': 'LC-LMDH', 'classId': 'hypercar', 'year': 2026, 'physics': 'lc-lmdh',
        'model': f'{LMDH}/model/lc-lmdh.glb', 'pictures': LMDH, 'baked': 'lc-lmdh',
        'sound': f'{LMDH}/audio', 'limiterRpm': 8300,
        'look': {
            'lamps': {'halfWidth': 0.65, 'height': 0.365, 'frontAt': 2.61, 'flare': 0.30, 'rearFlare': 0.16,
                      'rear': [[0.958, 0.95, -2.37, 0.15], [0.78, 0.40, -2.27, 0.17]]},
            # Under the low roof, clear of its visor
            'cockpit': {'fromWheel': [-0.008, 0.161, -0.262], 'pitchDeg': -4, 'fov': 58},
                 'mendedGlass': 'glass_001',
                 'wheelPage': {'screen': 'light_004', 'hides': ['light_005', 'light_006', 'light_007']},
                 'wiper': {'material': 'carbon_weave', 'low': [-0.022, 0.745, 1.06], 'high': [0.022, 0.975, 1.52],
                           'pivot': [0, 0.738, 1.496], 'from': [0, 0.244, -0.434], 'to': [-0.852, -0.05, -0.521]},
            'overWheel': {'fromEye': [0, -0.02, 0.15], 'pitchDeg': -5, 'fov': 58},
        },
        'skins': [
            # The model's own paint
            {'id': 'factory_01', 'thumb': 'lmdh_factory_01', 'name': '#01 LibreCorsa Factory', 'swatch': ['#eef2f6', '#00b3cc', '#12161e'],
             'own': True},
            {'id': 'rossa_51', 'thumb': 'lmdh_rossa_51', 'name': '#51 Scuderia Rossa', 'swatch': ['#c40814', '#f2c200', '#111419']},
            {'id': 'penske_6', 'thumb': 'lmdh_penske_6', 'name': '#6 Stuttgart Penske', 'swatch': ['#f4f6fa', '#d91628', '#12151c']},
            {'id': 'gold_12', 'thumb': 'lmdh_gold_12', 'name': '#12 Jota Gold', 'swatch': ['#cfa024', '#101319', '#f8fafc']},
            {'id': 'alpine_36', 'thumb': 'lmdh_alpine_36', 'name': '#36 Bleu Endurance', 'swatch': ['#004ec7', '#11151d', '#e11d2e']},
            {'id': 'bavaria_15', 'thumb': 'lmdh_bavaria_15', 'name': '#15 WRT Hybrid V8', 'swatch': ['#12161f', '#009fe3', '#e11d2e']},
            {'id': 'valkyrie_009', 'thumb': 'lmdh_valkyrie_009', 'name': '#009 British Racing Works', 'swatch': ['#004d3d', '#b4ee00', '#10141a']},
            {'id': 'gazoo_7', 'thumb': 'lmdh_gazoo_7', 'name': '#7 Matte Works Kuro', 'swatch': ['#13161c', '#e11d2e', '#f4f7fb']},
        ],
        'credit': {
            'author': 'kilianhoffmann13', 'url': 'https://sketchfab.com/3d-models/d786aa263a804254aa92543dda11dba0',
            'license': 'CC BY 4.0', 'licenseUrl': CC + 'by/4.0/',
            'note': "Changed for LibreCorsa: cut to the game's budget, its marks removed, repainted. Liveries by "
                    'LibreCorsa. Engine sound: Engine Lab by bimbalanch. No car maker, team or '
                    'sponsor has a part in this game.',
        },
    },
    'librecorsa.lc26': {
        'id': 'lc26', 'title': 'LC26 Prototype', 'sub': '2026 model · active aero',
        'badge': 'PROTO 26', 'classId': 'f1', 'year': 2026, 'physics': 'lc26',
        'model': 'alp/site/cars/f12026/model/f12026.glb', 'pictures': 'alp/site/lc26', 'baked': 'formula',
        'sound': 'alp/site/cars/f12026-ford/audio', 'limiterRpm': 12500,
        'look': {
            'lamps': {'halfWidth': 0.16, 'height': 0.6, 'frontAt': 2.25, 'flare': 0.20, 'rearFlare': 0.18,
                      'rear': [[0, 0.31, -2.31, 0.18]]},
            **FORMULA_LOOK,
        },
        'skins': [{'id': skin} for skin in FORMULA],
        'credit': {
            'author': 'Qvist Designs', 'url': 'https://qvistdesigns.framer.website/',
            'license': 'CC BY 4.0', 'licenseUrl': CC + 'by/4.0/',
            'note': 'Changed by Alp Yalay for LibreCorsa. Steering wheel: DeX (CC BY 4.0). Liveries by LibreCorsa. '
                    'Engine sound: gallagheri, used with permission. No car maker, team or sponsor has a part in this '
                    'game.',
        },
    },
    'librecorsa.lc25': {
        'id': 'lc25', 'title': 'LC25 Prototype', 'sub': '2025 model · MGU-H · rear DRS',
        'badge': 'PROTO 25', 'classId': 'f1', 'year': 2025, 'physics': 'lc25',
        'model': 'alp/site/cars/lc25-r2/model/lc25.glb', 'pictures': 'alp/site/cars/lc25-r2', 'baked': 'formula',
        'sound': 'alp/site/cars/lc25-v6-r2/audio', 'limiterRpm': 13000,
        'look': {
            'lamps': {'halfWidth': 0.16, 'height': 0.58, 'frontAt': 2.38, 'flare': 0.20, 'rearFlare': 0.18,
                      'rear': [[0, 0.30, -2.42, 0.18]]},
            **FORMULA_LOOK,
        },
        'skins': [{'id': skin} for skin in FORMULA],
        'credit': {
            'author': 'shunqi',
            'url': 'https://sketchfab.com/3d-models/f1-2025-mclaren-mcl39-c6194270002b401bb25be7e35ab56e34',
            'license': 'CC BY 4.0', 'licenseUrl': CC + 'by/4.0/',
            'note': 'Changed by Alp Yalay for LibreCorsa. Steering wheel: DeX (CC BY 4.0). Liveries by LibreCorsa. '
                    'Engine sound: hahmad, used with permission. No car maker, team or sponsor has a part in this game.',
        },
    },
    'ddiaz-design.bmw-m4-gt3-evo': {
        # Not in the releases: one of those to be downloaded, so it goes to them, into def-content/converted/
        'shipped': False,
        'id': 'bmw-m4-gt3', 'title': 'BMW M4 GT3 Evo', 'sub': 'G82 GT3 Evo · AMG GT3 physics · ABS / TC',
        'badge': 'M4 GT3', 'classId': 'gt3', 'year': 2025, 'physics': 'amg-gt3',
        'model': f'{M4}/model/bmw-m4-gt3.glb', 'pictures': M4, 'baked': 'bmw-m4-gt3',
        'sound': f'{M4}/audio', 'limiterRpm': 7000,
        # 28 cm longer than the AMG's, its tail 18 cm further back
        'bodyPlan': [[0.0, 2.32], [0.61, 2.24], [0.94, 2.01], [1.02, 1.84], [1.02, 0.8], [1.02, -1.83], [0.87, -2.27],
                     [0.61, -2.46], [0.48, -2.52], [0.0, -2.52]],
        'look': {
            'lamps': {'halfWidth': 0.70, 'height': 0.50, 'frontAt': 2.18, 'flare': 0.30, 'rearFlare': 0.19,
                      'rear': [[0.48, 0.77, -2.36, 0.18], [0.66, 0.76, -2.32, 0.19]],
                      # Two light guides and the LEDs beside them, then the lenses, dimmer
                      'islands': [[0.0804, 0.7266], [0.0417, 0.0986, 0.8], [0.4176, 0.3503, 0.35]]},
            'overWheel': {'fromEye': [0, 0.02, 0.62], 'pitchDeg': -7, 'fov': 58}, 'cockpitForward': 0.1,
        },
        'skins': [
            {'id': 'verstappen_33', 'thumb': 'bmw_verstappen_33', 'name': '#33 Verstappen Racing', 'swatch': ['#0d1c45', '#dc143c', '#f6c915']},
            {'id': 'wrt_32', 'thumb': 'bmw_wrt_32', 'name': '#32 Team WRT Works', 'swatch': ['#f3f6fa', '#009fe3', '#e11d2e']},
            {'id': 'wrt_46', 'thumb': 'bmw_wrt_46', 'name': '#46 WRT "Il Dottore"', 'swatch': ['#0b2363', '#d8ec00', '#f4f7fb']},
            {'id': 'rowe_98', 'thumb': 'bmw_rowe_98', 'name': '#98 ROWE Racing', 'swatch': ['#13161d', '#f2f5f9', '#f2cf00']},
            {'id': 'schubert_11', 'thumb': 'bmw_schubert_11', 'name': '#11 Schubert Motorsport', 'swatch': ['#f5f7fa', '#008f36', '#13171f']},
            {'id': 'paul_miller_1', 'thumb': 'bmw_paul_miller_1', 'name': '#1 Paul Miller Racing', 'swatch': ['#f6f8fb', '#008e42', '#004da8']},
            {'id': 'turner_96', 'thumb': 'bmw_turner_96', 'name': '#96 Turner Motorsport', 'swatch': ['#ebb800', '#003fa8', '#f8fafc']},
            # The model's own paint
            {'id': 'stealth_25', 'thumb': 'bmw_stealth_25', 'name': '#25 Factory Carbon Stealth', 'swatch': ['#14171d', '#2c333f', '#009fe3'],
             'own': True},
        ],
        'credit': {
            'author': 'Ddiaz Design',
            'url': 'https://sketchfab.com/3d-models/2025-bmw-m4-gt3-evo-g82-113f83dd87064697a5ec2511d280b9d5',
            'license': 'CC BY-NC-SA 4.0', 'licenseUrl': CC + 'by-nc-sa/4.0/',
            'note': '"2025 BMW M4 GT3 EVO G82", changed by Alp Yalay for LibreCorsa. Liveries by LibreCorsa. Engine '
                    'sound: corsamode. No car maker, team or sponsor has a part in this game.',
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


def pack_car(package, c):
    car = c['id']
    made = os.path.join(TO if c.get('shipped', True) else DOWNLOADS, package + '.making')
    shutil.rmtree(made, ignore_errors=True)
    home = os.path.join(made, car)
    os.makedirs(home)
    source = lambda file: os.path.join(FROM, file)  # noqa: E731
    shutil.copyfile(source(c['model']), os.path.join(home, car + '.glb'))
    shutil.copyfile(source(c['pictures'] + '/thumb.webp'), os.path.join(home, 'thumb.webp'))
    for name, file in c.get('texts', {}).items():
        shutil.copyfile(source(file), os.path.join(made, name))
    shutil.copytree(source(c['sound']), os.path.join(home, 'audio'))
    file = os.path.join(home, 'audio/manifest.json')
    with open(file, encoding='utf-8') as f:
        bank = json.load(f)
    # What the tool that made it noted for itself; its author is in the package's own credit
    bank.pop('credit', None)
    for shot in bank.get('oneshots', []):
        for note in ('rpm', 'level_cut_db'):
            shot.pop(note, None)
    if 'pops' in c:
        bank['popTuning'] = c['pops']
    with open(file, 'w', encoding='utf-8') as f:
        json.dump(bank, f, ensure_ascii=False)
    baked = {}
    if 'baked' in c:
        folder = os.path.join(made, 'baked')
        subprocess.run(['npx', 'tsx', os.path.join(ROOT, 'native/packaging/content/bake-liveries.ts'), c['baked'], folder],
                       check=True, cwd=ROOT)
        with open(os.path.join(folder, 'liveries.json'), encoding='utf-8') as f:
            baked = {skin['id']: skin for skin in json.load(f)}
    skins = []
    for skin in c['skins']:
        at = f'{car}/skins/{skin["id"]}'
        os.makedirs(os.path.join(made, at))
        thumb = source(f'{c["pictures"]}/thumbs/{skin.get("thumb", skin["id"])}.webp')
        shutil.copyfile(thumb, os.path.join(made, at, 'thumb.webp'))
        out = {key: skin[key] for key in ('id', 'name', 'swatch') if key in skin}
        if 'colours' in baked.get(skin['id'], {}):
            out.update({'name': baked[skin['id']]['name'], 'swatch': baked[skin['id']]['colours']})
        if skin.get('own'):
            pass
        elif 'paint' in skin:
            for name, file in zip(('picture', 'finish'), skin['paint']):
                shutil.copyfile(source(file), os.path.join(made, at, name + '.webp'))
            out['paint'] = {'picture': f'{at}/picture.webp', 'finishPicture': f'{at}/finish.webp'}
        else:
            web = skin.get('thumb', skin['id'])
            painted = baked.get(web)
            shutil.copyfile(os.path.join(made, 'baked', web + '.webp') if painted else source(skin['atlas']),
                            os.path.join(made, at, 'atlas.webp'))
            out['paint'] = {'atlas': f'{at}/atlas.webp', **({'wingPanel': True} if skin.get('wingPanel') else {}),
                            **({key: painted[key] for key in ('finish', 'carbon', 'rim') if key in painted} if painted else {})}
        skins.append(out)
    shutil.rmtree(os.path.join(made, 'baked'), ignore_errors=True)
    manifest = {
        'format': 1, 'id': package, 'name': c['title'], 'version': '1.0.0', 'description': c['sub'],
        'credit': c['credit'],
        'cars': [{
            **{key: c[key] for key in ('id', 'title', 'sub', 'badge', 'classId', 'year', 'physics')},
            'model': f'{car}/{car}.glb', 'skins': skins, **{key: c[key] for key in ('look', 'bodyPlan') if key in c},
            'sound': {'dir': f'{car}/audio', 'limiterRpm': c['limiterRpm']},
        }],
    }
    with open(os.path.join(made, 'mod.json'), 'w', encoding='utf-8') as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
    return made


def copy(to):
    """All of them for a release's build: one that is missing stops it"""
    every = (*(p for p in CARS if CARS[p].get('shipped', True)), *CIRCUITS, *READY)
    missing = [p for p in every if not os.path.isfile(os.path.join(TO, p, 'mod.json'))]
    if missing:
        sys.exit(f'Not in {TO}: {", ".join(missing)}. Make them first (see the top of {__file__})')
    shutil.rmtree(to, ignore_errors=True)
    for package in every:
        shutil.copytree(os.path.join(TO, package), os.path.join(to, package))


def main():
    if sys.argv[1:2] == ['--copy'] and len(sys.argv) == 3:
        return copy(sys.argv[2])
    wanted = sys.argv[1:] or [*CARS, *CIRCUITS, *READY]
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
        elif package in CARS:
            made = pack_car(package, CARS[package])
        else:
            made = pack(package, CIRCUITS[package])
        done = made.removesuffix('.making')
        shutil.rmtree(done, ignore_errors=True)
        os.rename(made, done)
        size = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(done) for f in fs)
        print(f'{package}: {size / 1e6:.0f} MB')


if __name__ == '__main__':
    main()
