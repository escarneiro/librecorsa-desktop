"""
Sets up what the converter of other games' cars and circuits runs on, in a folder of its own, for the Mods panel
(native/app/converter.cpp). The player needs any Python from 3.8 on; the rest is fetched here once:

  uv, a single program, from the Python package index, its checksum pinned below; with it
  the Python the converters are written for, and their pinned packages, Node.js among them (requirements.txt).

    python prepare.py <tools folder>

The folder then holds `converter/` (a copy of this script's own folder, as the converters write beside themselves),
`env/`, `python/` and `uv/`, and `tools.json`, written last, which says where the programs are. Nothing is put
anywhere else. Run again after the program was updated it fetches only what changed.

What it prints is what the converters print: `==> step`, `progress: N% what`, and `failed: why` at the end of a run
that failed.
"""
import hashlib
import json
import os
import platform
import shutil
import subprocess
import sys
import urllib.request
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
WINDOWS = os.name == 'nt'

UV = '0.14.0'
UV_FROM = 'https://files.pythonhosted.org/packages/'
# (system, machine): the wheel's place, its size and its SHA-256
UV_WHEELS = {
    ('Linux', 'x86_64'): (
        '82/2e/71128f4d8235d7d82560f0c9ab305f26880a2122e4402f464dff7aae14f1/'
        'uv-0.14.0-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl',
        17846710, 'db600d1278ae358b79cad74f956e1e147a9d234303dbf67c2749bb9f0446bb66'),
    ('Linux', 'aarch64'): (
        'c3/9c/539451da25a0501c0512317f41678d73a97601e29693ea0737a4b3967c24/'
        'uv-0.14.0-py3-none-manylinux2014_aarch64.manylinux_2_17_aarch64.musllinux_1_1_aarch64.whl',
        18352234, '8e0f49f43a6b8dffa1101e53543e751f8ef2b89e2554b820dfd556bc4a4ae3c3'),
    ('Windows', 'x86_64'): (
        'bf/58/06a44d31faa6c149eb8ff52b5f8788a1a7ab49a99600d648c49c96d0f53d/uv-0.14.0-py3-none-win_amd64.whl',
        15904029, 'bf2aa77b0798ddc74520593c4a89f37deca603761eec08a792587a934f42ecb3'),
    ('Darwin', 'x86_64'): (
        'cc/44/25800c67dc2bfc113b878c51d46efb9de2db785315106197530caa393fdf/uv-0.14.0-py3-none-macosx_10_12_x86_64.whl',
        17877333, '278b26679b8213678e50c675d44fe374086ae4451c10503021fba1745af1317f'),
    ('Darwin', 'aarch64'): (
        '4f/b6/53273f03693939d28b735d44d37dadd578187efefab8f91e1b3fdfb5dbfe/uv-0.14.0-py3-none-macosx_11_0_arm64.whl',
        14868923, 'facb765f1064d5831935155ff350e181a691aeb57671edac3df03e4fc19c43ee'),
}
# What those packages need themselves, as the index had it on this day: the same everywhere
AS_OF = '2026-12-29T00:00:00Z'


class Failed(Exception):
    pass


def say(line):
    print(line, flush=True)


def machine():
    m = platform.machine().lower()
    # Windows' own on ARM runs x86-64 programs, for which more of the packages are built
    if platform.system() == 'Windows' and m in ('amd64', 'arm64', 'x86', 'i386', 'i686'):
        return 'x86_64'
    return {'amd64': 'x86_64', 'arm64': 'aarch64'}.get(m, m)


def fetch_uv(tools):
    exe = os.path.join(tools, 'uv', UV, 'uv.exe' if WINDOWS else 'uv')
    if os.path.isfile(exe):
        return exe
    say('==> Fetching uv')
    system = platform.system()
    wheel = UV_WHEELS.get((system, machine()))
    if wheel is None:
        raise Failed('the converter has no tools for this computer (%s, %s)' % (system, platform.machine()))
    place, size, checksum = wheel
    shutil.rmtree(os.path.join(tools, 'uv'), ignore_errors=True)
    os.makedirs(os.path.dirname(exe))
    archive = os.path.join(tools, 'uv', 'uv.whl')
    digest, done, said = hashlib.sha256(), 0, -10
    try:
        with urllib.request.urlopen(UV_FROM + place, timeout=60) as answer, open(archive, 'wb') as out:
            while True:
                piece = answer.read(1 << 18)
                if not piece:
                    break
                out.write(piece)
                digest.update(piece)
                done += len(piece)
                if done > size:
                    break
                percent = 100 * done // size
                if percent >= said + 10:
                    said = percent
                    say('progress: %d%% uv' % percent)
    except OSError as why:
        raise Failed('uv could not be downloaded: %s' % why)
    if done != size or digest.hexdigest() != checksum:
        os.remove(archive)
        raise Failed('the uv that was downloaded is not the one expected, so it was thrown away: try again')
    name = os.path.basename(exe)
    with zipfile.ZipFile(archive) as z:
        inside = [n for n in z.namelist() if n.endswith('.data/scripts/' + name)]
        with z.open(inside[0]) as src, open(exe + '.new', 'wb') as out:
            shutil.copyfileobj(src, out)
    os.chmod(exe + '.new', 0o755)
    os.replace(exe + '.new', exe)
    os.remove(archive)
    return exe


def run(args, env, what):
    try:
        done = subprocess.run(args, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              encoding='utf-8', errors='replace')
    except OSError as why:
        raise Failed('%s: %s' % (what, why))
    said = done.stdout.strip()
    if said:
        say(said)
    if done.returncode:
        lines = [line.strip() for line in said.splitlines() if line.strip()]
        why = next((line for line in lines if line.lower().startswith('error:')), lines[-1] if lines else '')
        raise Failed('%s%s' % (what, ': ' + why if why else ''))
    return said


def make_environment(tools, wanted):
    uv = fetch_uv(tools)
    env = {k: v for k, v in os.environ.items() if not k.startswith(('UV_', 'PYTHON', 'VIRTUAL_ENV', 'CONDA'))}
    env.update(UV_CACHE_DIR=os.path.join(tools, 'cache'), UV_PYTHON_INSTALL_DIR=os.path.join(tools, 'python'),
               UV_NO_CONFIG='1', UV_NO_PROGRESS='1', UV_PYTHON_INSTALL_BIN='0', UV_PYTHON_INSTALL_REGISTRY='0')
    where = os.path.join(tools, 'env')
    python = os.path.join(where, 'Scripts', 'python.exe') if WINDOWS else os.path.join(where, 'bin', 'python')
    shutil.rmtree(where, ignore_errors=True)
    say('==> Fetching Python ' + wanted['python'])
    run([uv, 'venv', '--quiet', '--managed-python', '--python', wanted['python'], where], env, 'Python could not be fetched')
    say('==> Fetching the packages the converter uses')
    files = [a for r in wanted['requirements'] for a in ('-r', os.path.join(HERE, *r.split('/')))]
    run([uv, 'pip', 'install', '--python', python, '--exclude-newer', AS_OF, *files], env, 'the packages could not be fetched')
    say('==> Checking them')
    node = run([python, '-c', 'import os, nodejs_wheel as n; d = os.path.dirname(n.__file__); print(os.path.join(d, "node.exe") '
                'if os.name == "nt" else os.path.join(d, "bin", "node"))'], env, 'Node.js was not found among the packages')
    run([python, '-c', 'import numpy, scipy.spatial, cv2, PIL.Image, skimage, fsb5, soundfile'], env,
        "the converter's packages do not start on this computer")
    run([node, '--version'], env, 'Node.js does not start on this computer')
    # 300 MB that are in the environment already
    shutil.rmtree(os.path.join(tools, 'cache'), ignore_errors=True)
    return python, node


def main():
    tools = os.path.abspath(sys.argv[1])
    os.makedirs(tools, exist_ok=True)
    with open(os.path.join(HERE, 'desktop.json'), encoding='utf-8') as f:
        wanted = json.load(f)
    record = os.path.join(tools, 'tools.json')
    try:
        with open(record, encoding='utf-8') as f:
            have = json.load(f)
    except (OSError, ValueError):
        have = {}
    # Until all of it is there again, none of it is
    if os.path.exists(record):
        os.remove(record)
    if have.get('packages') == wanted['packages'] and all(os.path.isfile(have.get(k, '')) for k in ('python', 'node')):
        python, node = have['python'], have['node']
    else:
        python, node = make_environment(tools, wanted)
    copy = os.path.join(tools, 'converter')
    shutil.rmtree(copy, ignore_errors=True)
    shutil.copytree(HERE, copy, ignore=shutil.ignore_patterns('__pycache__'), copy_function=shutil.copyfile)
    with open(record + '.new', 'w', encoding='utf-8') as f:
        json.dump({'id': wanted['id'], 'packages': wanted['packages'], 'python': python, 'node': node}, f, indent=1)
    os.replace(record + '.new', record)
    say('done: the converter is ready')


if __name__ == '__main__':
    try:
        main()
    except (Failed, OSError, zipfile.BadZipFile) as why:
        print('failed: %s' % why, file=sys.stderr, flush=True)
        sys.exit(1)
