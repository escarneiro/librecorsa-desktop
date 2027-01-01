#!/usr/bin/env python3
"""The cars and circuits the game downloads, as the content server's files, from def-content/converted/ (never in git).

    python3 native/packaging/content/downloads.py [--out FOLDER] [ID...]

Writes FOLDER (by default .work/content-server/bucket) as the bucket is to hold it, for rclone to copy up:

    catalogue.json                    everything there is to download (format 1, below)
    catalogue.json.sig                its Ed25519 signature, 64 bytes, by the key only the maintainer has
    packages/<id>/<hash>.zip          one package, mod.json at its top, files stored as they are
    previews/<hash>.webp              a car's picture, for the browser before it is downloaded

Zip and preview names are the first 16 hex digits of their own SHA-256, so a file once uploaded never changes
and may be kept for ever by any cache; only catalogue.json changes. The same package makes the same zip to the
byte, so a second run writes nothing new. Packages that ship with the game (def-content/shipped/) are left out;
a package without a credit (author and licence) is refused, as the Credits screen and the authors need it.
Without IDs every package is packed.

The signature: the game refuses a catalogue that its built-in public key (catalogue-key.txt beside this script)
doesn't verify, and one whose `published` is lower than the last it took, so whoever takes over the server or its
address can't hand players anything else. The private key is made once with `--keygen`, kept outside git (by
default .work/content-key/catalogue.pem; LCD_CONTENT_KEY or --key choose another) and backed up: without it no new
catalogue can be published for the releases that know its public half. `published` goes up by one whenever the
packages listed change.

catalogue.json: {"format": 1, "published": N, "packages": [{"id", "kind" ("cars"|"tracks"), "name", "version", "description",
"credit", "file", "bytes", "sha256", "cars": [{"id", "title", "sub", "badge", "classId", "year", "preview"}],
"tracks": [{"id", "name", "layout", "country", "city", "lengthM", "turns", "direction", "outline"}]}]},
paths relative to the catalogue, an outline being [[x, z], ...] round the lap in metres.
"""
import argparse
import hashlib
import json
import os
import sys
import tempfile
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '../../..'))
FROM = os.path.join(ROOT, 'def-content', 'converted')
SHIPPED = os.path.join(ROOT, 'def-content', 'shipped')
OUT = os.path.join(ROOT, '.work', 'content-server', 'bucket')
KEY = os.environ.get('LCD_CONTENT_KEY') or os.path.join(ROOT, '.work', 'content-key', 'catalogue.pem')
PUBLIC_KEY = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'catalogue-key.txt')
# The importer's own note of where it read from: not the package's
LEFT_OUT = {'imported-from.txt'}
# As the game takes no more (content/zip_file.hpp)
MOST_FILES = 20_000
MOST_BYTES = 2 * 1024 ** 3
OUTLINE_POINTS = 200
# 1980-01-01, zip's first day: no time of packing in the file, so it stays the same
STAMP = (1980, 1, 1, 0, 0, 0)


def sha256_of(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for piece in iter(lambda: f.read(1 << 20), b''):
            h.update(piece)
    return h.hexdigest()


def package_files(folder):
    """Paths in the package, sorted, with '/' between folders"""
    files = []
    for top, dirs, names in os.walk(folder):
        dirs[:] = sorted(d for d in dirs if not d.startswith('.'))
        for name in names:
            if name.startswith('.') or name in LEFT_OUT:
                continue
            path = os.path.join(top, name)
            if os.path.islink(path):
                raise SystemExit(f'{path}: a link, which a package may not hold')
            files.append(os.path.relpath(path, folder).replace(os.sep, '/'))
    return sorted(files)


def named_files(manifest):
    """What mod.json names, as content/mod_store.cpp's manifestFiles"""
    named = ['mod.json']
    for track in manifest.get('tracks', []):
        named.append(track['data'])

    def skins(skin_list, usual):
        for s in skin_list:
            folder = s.get('dir', usual + 'skins/' + s['id']).rstrip('/')
            if 'atlas' in s:
                named.append(folder + '/' + s['atlas'])
            named.extend(folder + '/' + f for f in s.get('files', []))

    skins(manifest.get('skins', []), '')
    for car in manifest.get('cars', []):
        named.append(car['model'])
        physics = car.get('physics')
        if isinstance(physics, dict) and 'file' in physics:
            named.append(physics['file'])
        skins(car.get('skins', []), car['model'][:car['model'].rfind('/') + 1])
    return named


def check(folder, manifest, files):
    problems = []
    credit = manifest.get('credit') or {}
    if not credit.get('author') or not credit.get('license'):
        problems.append('no credit (author and licence) in mod.json')
    if ('cars' in manifest) == ('tracks' in manifest):
        problems.append('neither cars nor circuits, or both')
    present = set(files)
    problems += [f'{f}: named in mod.json but not in the package' for f in named_files(manifest) if f not in present]
    if len(files) > MOST_FILES:
        problems.append(f'more than {MOST_FILES} files')
    if sum(os.path.getsize(os.path.join(folder, f)) for f in files) > MOST_BYTES:
        problems.append('larger than 2 GB')
    return problems


def put(data_path, out, folder, ext):
    """Moves a made file to its place by its hash; returns (path in the bucket, sha256, bytes)"""
    digest = sha256_of(data_path)
    name = f'{folder}/{digest[:16]}{ext}'
    place = os.path.join(out, name)
    size = os.path.getsize(data_path)
    if os.path.exists(place):
        os.remove(data_path)
    else:
        os.makedirs(os.path.dirname(place), exist_ok=True)
        os.replace(data_path, place)
    return name, digest, size


def make_zip(folder, files, to):
    # No zip64: the game's reader (content/zip_file.cpp, as the web's) takes none, and a package is under 2 GB
    with zipfile.ZipFile(to, 'w', zipfile.ZIP_STORED, allowZip64=False) as z:
        for f in files:
            info = zipfile.ZipInfo(f, STAMP)
            info.external_attr = 0o644 << 16
            info.create_system = 3
            info.file_size = os.path.getsize(os.path.join(folder, f))
            with open(os.path.join(folder, f), 'rb') as src, z.open(info, 'w') as dst:
                for piece in iter(lambda: src.read(1 << 20), b''):
                    dst.write(piece)


def outline(data_path):
    with open(data_path, encoding='utf-8') as f:
        samples = json.load(f).get('samples') or []
    if not samples:
        return None
    step = max(1, len(samples) // OUTLINE_POINTS)
    return [[round(s['p'][0], 1), round(s['p'][2], 1)] for s in samples[::step]]


def pack(package_id, out, work):
    folder = os.path.join(FROM, package_id)
    with open(os.path.join(folder, 'mod.json'), encoding='utf-8-sig') as f:
        manifest = json.load(f)
    if manifest.get('id') != package_id:
        raise SystemExit(f'{package_id}: mod.json says it is {manifest.get("id")}')
    files = package_files(folder)
    problems = check(folder, manifest, files)
    if problems:
        raise SystemExit(f'{package_id}:\n  ' + '\n  '.join(problems))

    made = os.path.join(work, package_id + '.zip')
    make_zip(folder, files, made)
    file, digest, size = put(made, out, f'packages/{package_id}', '.zip')
    entry = {
        'id': package_id,
        'kind': 'cars' if 'cars' in manifest else 'tracks',
        'name': manifest['name'],
        'version': str(manifest.get('version', '')),
        'description': manifest.get('description', ''),
        'credit': manifest['credit'],
        'file': file,
        'bytes': size,
        'sha256': digest,
    }
    if 'cars' in manifest:
        entry['cars'] = []
        for car in manifest['cars']:
            shown = {k: car[k] for k in ('id', 'title', 'sub', 'badge', 'classId', 'year') if k in car}
            thumb = os.path.join(folder, os.path.dirname(car['model']), 'thumb.webp')
            if os.path.exists(thumb):
                copy = os.path.join(work, 'preview.webp')
                with open(thumb, 'rb') as src, open(copy, 'wb') as dst:
                    dst.write(src.read())
                shown['preview'] = put(copy, out, 'previews', '.webp')[0]
            entry['cars'].append(shown)
    else:
        entry['tracks'] = []
        for track in manifest['tracks']:
            shown = {k: track[k] for k in ('id', 'name', 'layout', 'country', 'city', 'lengthM', 'turns',
                                           'direction') if k in track}
            lap = outline(os.path.join(folder, track['data']))
            if lap:
                shown['outline'] = lap
            entry['tracks'].append(shown)
    return entry


def public_hex(private):
    from cryptography.hazmat.primitives import serialization
    return private.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw).hex()


def keygen(key_path):
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    if os.path.exists(key_path):
        raise SystemExit(f'{key_path} is there already: a new key would lock out every release that knows the old one')
    private = Ed25519PrivateKey.generate()
    os.makedirs(os.path.dirname(key_path), exist_ok=True)
    fd = os.open(key_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, 'wb') as f:
        f.write(private.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                      serialization.NoEncryption()))
    with open(PUBLIC_KEY, 'w', encoding='ascii') as f:
        f.write(public_hex(private) + '\n')
    print(f'private key: {key_path} (back it up; never in git)\npublic key: {PUBLIC_KEY}')


def signer(key_path):
    """The private key, once it is known to be the one whose public half the game carries"""
    from cryptography.hazmat.primitives import serialization
    if not os.path.exists(key_path):
        raise SystemExit(f'{key_path}: no signing key (made once by --keygen; LCD_CONTENT_KEY or --key for another place)')
    with open(key_path, 'rb') as f:
        private = serialization.load_pem_private_key(f.read(), password=None)
    with open(PUBLIC_KEY, encoding='ascii') as f:
        wanted = f.read().strip()
    if public_hex(private) != wanted:
        raise SystemExit(f'{key_path} is not the key of {PUBLIC_KEY}: the game would refuse what it signs')
    return private


def main():
    ask = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ask.add_argument('--out', default=OUT, help='the bucket\'s copy on this disk')
    ask.add_argument('--key', default=KEY, help='the private signing key')
    ask.add_argument('--keygen', action='store_true', help='make the signing key, once, and stop')
    ask.add_argument('ids', nargs='*', help='only these packages (the catalogue keeps the others it had)')
    args = ask.parse_args()
    if args.keygen:
        return keygen(args.key)
    private = signer(args.key)

    shipped = set(os.listdir(SHIPPED)) if os.path.isdir(SHIPPED) else set()
    there = sorted(d for d in os.listdir(FROM) if os.path.isfile(os.path.join(FROM, d, 'mod.json')))
    wanted = args.ids or [d for d in there if d not in shipped]
    for package_id in wanted:
        if package_id not in there:
            raise SystemExit(f'{package_id}: no such package in {FROM}')
        if package_id in shipped:
            raise SystemExit(f'{package_id}: ships with the game, so it is not downloaded')

    os.makedirs(args.out, exist_ok=True)
    catalogue_path = os.path.join(args.out, 'catalogue.json')
    entries = {}
    before = None
    if os.path.exists(catalogue_path):
        with open(catalogue_path, encoding='utf-8') as f:
            before = json.load(f)
        if args.ids:
            entries = {e['id']: e for e in before['packages'] if e['id'] in there and e['id'] not in shipped}

    with tempfile.TemporaryDirectory(dir=args.out, prefix='.packing-') as work:
        for n, package_id in enumerate(wanted, 1):
            entries[package_id] = pack(package_id, args.out, work)
            e = entries[package_id]
            print(f'[{n}/{len(wanted)}] {package_id}: {e["bytes"] / 1e6:.1f} MB, {e["file"]}', flush=True)

    packages = [entries[k] for k in sorted(entries)]
    published = int(before.get('published', 0)) if before else 0
    if not before or 'published' not in before or before['packages'] != packages:
        published += 1
    catalogue = {'format': 1, 'published': published, 'packages': packages}
    text = json.dumps(catalogue, ensure_ascii=False, separators=(',', ':')).encode('utf-8')
    # The signature first, so a catalogue is never there without its own
    for name, data in (('catalogue.json.sig', private.sign(text)), ('catalogue.json', text)):
        made = os.path.join(args.out, name + '.new')
        with open(made, 'wb') as f:
            f.write(data)
        os.replace(made, os.path.join(args.out, name))

    # What the catalogue no longer names: older versions, left for players who are halfway through one
    named = {e['file'] for e in catalogue['packages']}
    named |= {c['preview'] for e in catalogue['packages'] for c in e.get('cars', []) if 'preview' in c}
    old = []
    for top, _, names in os.walk(args.out):
        for name in names:
            rel = os.path.relpath(os.path.join(top, name), args.out).replace(os.sep, '/')
            if rel.startswith(('packages/', 'previews/')) and rel not in named:
                old.append(rel)
    total = sum(e['bytes'] for e in catalogue['packages'])
    print(f'catalogue.json {published}: {len(catalogue["packages"])} packages, {total / 1e9:.2f} GB'
          + (f'; {len(old)} older files no longer named' if old else ''))


if __name__ == '__main__':
    sys.exit(main())
