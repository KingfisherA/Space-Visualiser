#!/usr/bin/env python3
"""Downloads and builds Space Visualiser's textures and catalogues, by running the scripts of
Tools/Catalogues and Tools/Textures.

usage: setup_data_files.py [--catalogues | --textures] [--force] [--list] [--cache <dir>] [<data dir>]

They are written to <data dir>/Catalogues and <data dir>/Textures, by default those of
~/dev/Space-Visualiser-Data-Files, where cmake.sh looks for them.

  --catalogues, --textures   only these
  --force                    makes the files that are already there again (otherwise only the missing ones
                             are made, and the satellites' orbits refreshed once they are a day old)
  --list                     says what would be done, and does nothing
  --cache <dir>              where downloads are kept, so that they aren't fetched again. It can be deleted
                             afterwards. (Default: ~/Library/Caches/Space Visualiser Data on macOS,
                             otherwise ~/.cache/space-visualiser-data)

A step that fails (usually a server that doesn't answer) doesn't stop the others: run this again for what
is left. Making everything fetches several GB.

The textures need numpy, Pillow and SciPy, and the encoder bc7enc (see Textures/encode_bc7.py). If
bc7enc isn't in the PATH or named by BC7ENC, it is built in the cache, which needs git and a C++ compiler.
"""
import argparse
import importlib.util
import os
import shutil
import subprocess
import sys
import time
import urllib.request

TOOLS = os.path.dirname(os.path.abspath(__file__))
DATA_FILES = os.path.join(os.path.expanduser('~'), 'dev', 'Space-Visualiser-Data-Files')
CACHE = os.path.join(os.path.expanduser('~'), *(('Library', 'Caches', 'Space Visualiser Data') if sys.platform == 'darwin'
                                                else ('.cache', 'space-visualiser-data')))

BC7ENC_URL = 'https://github.com/richgel999/bc7enc_rdo'
BC7ENC_COMMIT = 'b9438627eef73a1157e84201b6fa6eb2ffd6d9f0'
BC7ENC_SOURCES = ['bc7enc.cpp', 'bc7decomp.cpp', 'bc7decomp_ref.cpp', 'lodepng.cpp', 'test.cpp', 'rgbcx.cpp', 'utils.cpp',
                  'ert.cpp', 'rdo_bc_encoder.cpp']

SATURN_URL = ('https://pds-atmospheres.nmsu.edu/PDS/data/PDS4/co_iss_global-maps/data_derived/'
              'Cassini_ISS_RGB_Saturn_global_color_map_original.fits')

EARTH = 'Earth/NASA/1536x768/'
# (Compressed as they are. The rings are loaded from their PNG.)
COMPRESSED = ['Venus/Venus Clouds 1536x768.jpg', 'Saturn/Saturn Cassini ISS 1536x768.png', 'Uranus/Uranus 1536x768.jpg',
              'Neptune/Neptune 1024x512.jpg']
# The moons with 8192x4096 maps
LARGE_MOONS = ['Moon', 'Europa', 'Ganymede', 'Callisto']
SATELLITES_MAX_AGE = 24 * 3600  # Seconds


class Step:
    """A script to run (its path in Tools and arguments), the files it makes and those it needs"""
    def __init__(self, name, script, arguments, outputs, needs=(), prepare=None):
        self.name, self.arguments, self.outputs, self.needs, self.prepare = name, arguments, outputs, needs, prepare
        self.script = os.path.join(TOOLS, *script.split('/'))

    def is_done(self):
        return all(is_file(path) for path in self.outputs)

    def missing(self):
        return [path for path in self.needs if not is_file(path)]

    def run(self):
        if self.prepare:
            self.prepare()
        subprocess.run([sys.executable, '-u', self.script, *self.arguments], check=True)


def is_file(path):
    return os.path.isfile(path) and os.path.getsize(path) > 0


def catalogue_steps(directory, force):
    script = 'Catalogues/download_catalogues.py'
    sys.path.insert(0, os.path.join(TOOLS, 'Catalogues'))
    from download_catalogues import VIZIER_TABLES
    names = ['satellites.tle', 'hygdata_v41.csv', 'psrcat.db', 'NGC.csv', 'constellations.tsv', 'exoplanets.csv',
             'smallbodies.csv', *VIZIER_TABLES]
    everything = Step('Catalogues', script, [directory], [os.path.join(directory, name) for name in names])
    satellites = os.path.join(directory, 'satellites.tle')
    # (CelesTrak refuses to send the same orbits again within hours)
    if not force and everything.is_done() and time.time() - os.path.getmtime(satellites) > SATELLITES_MAX_AGE:
        return [Step('Satellites (refreshed)', script, ['--satellites', directory], [])]
    return [everything]


def download(url, path):
    if is_file(path):
        return
    print('downloading', url, flush=True)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    request = urllib.request.Request(url, headers={'User-Agent': 'Mozilla/5.0'})
    with urllib.request.urlopen(request, timeout=120) as response, open(path + '.part', 'wb') as file:
        shutil.copyfileobj(response, file)
        length = response.headers.get('Content-Length')
        if length is not None and file.tell() != int(length):
            raise IOError(f'{url} was cut short')
    os.replace(path + '.part', path)


def texture_steps(directory, cache):
    sys.path.insert(0, os.path.join(TOOLS, 'Textures'))
    import make_base_maps
    import make_moon_maps
    import make_normal_maps
    import make_planet_maps
    path = lambda relative: os.path.join(directory, 'Solar System', *relative.split('/'))
    common = [cache, directory]
    steps = []

    # (Before those that need them)
    names = {'rings': "Saturn's rings", 'day': 'Earth day (small)', 'night': 'Earth night (small)', 'water': 'Earth water (small)'}
    for name, (_, output) in make_base_maps.MAPS.items():
        steps.append(Step(names.get(name, name.capitalize()), 'Textures/make_base_maps.py', [*common, name], [path(output)]))

    for name, (planet, _, _, size, _, _) in make_moon_maps.MAPS.items():
        folder = planet if name == planet else f'{planet}/Moons'
        large = name in LARGE_MOONS
        width, height = (8192, 4096) if large else size
        steps.append(Step(name, 'Textures/make_moon_maps.py', [*common, *(['--size', '8192x4096'] if large else []), name],
                          [path(f'{folder}/{name} {width}x{height}.dds')]))
    width, height = make_planet_maps.SIZE
    for name in make_planet_maps.MAPS:
        steps.append(Step(name, 'Textures/make_planet_maps.py', [*common, name], [path(f'{name}/{name} {width}x{height}.dds')]))
    width, height = make_normal_maps.SIZE
    for name, (folder, *_) in make_normal_maps.MAPS.items():
        steps.append(Step(f'{name} relief', 'Textures/make_normal_maps.py', [*common, name],
                          [path(f'{folder}/{name} Normal {width}x{height}.dds')]))

    earth = lambda name: path(f'Earth/NASA/8192x4096/{name}.dds')
    for kind, outputs, needs in (('day', [earth('Earth')], ['Earth.jpg']),
                                 ('night', [earth('Earth Night')], ['Earth Night.jpg']),
                                 ('relief', [earth('Earth Specular Map'), path('Earth/NASA/Earth Normal 4096x2048.dds')],
                                  ['Earth Specular Map.jpg']),
                                 ('clouds', [earth('Earth Clouds')], [])):
        steps.append(Step(f'Earth {kind}', 'Textures/make_earth_maps.py', [*common, kind], outputs,
                          [path(EARTH + name) for name in needs]))

    steps.append(Step('Jupiter', 'Textures/make_jupiter_map.py', common,
                      [path('Jupiter/Jupiter Cassini Juno 8192x4096.dds'), path('Jupiter/Jupiter Cassini Juno 1536x768.jpg')]))

    source, saturn = os.path.join(cache, SATURN_URL.rsplit('/', 1)[1]), path('Saturn/Saturn Cassini ISS 1536x768.png')

    def prepare_saturn():
        download(SATURN_URL, source)
        os.makedirs(os.path.dirname(saturn), exist_ok=True)
    steps.append(Step('Saturn', 'Textures/make_saturn_map.py', [source, saturn, '1536', '768'], [saturn], prepare=prepare_saturn))

    for relative in COMPRESSED:
        image = path(relative)
        compressed = os.path.splitext(image)[0] + '.dds'
        steps.append(Step(f'{relative.split("/")[0]} (compressed)', 'Textures/encode_bc7.py', [image, compressed], [compressed], [image]))
    return steps


def build_encoder(cache):
    """The path of bc7enc, built if there is none"""
    found = os.environ.get('BC7ENC') or shutil.which('bc7enc')
    if found:
        return found
    folder = os.path.join(cache, 'bc7enc')
    binary = os.path.join(folder, 'bc7enc.exe' if os.name == 'nt' else 'bc7enc')
    if is_file(binary):
        return binary
    compiler = next((name for name in ('clang++', 'g++') if shutil.which(name)), None)
    if not compiler or not shutil.which('git'):
        sys.exit('The textures need bc7enc, and building it needs git and clang++ or g++ (see Tools/Textures/encode_bc7.py)')
    print('Building bc7enc', flush=True)
    source = os.path.join(folder, 'source')
    os.makedirs(source, exist_ok=True)
    git = lambda *arguments: subprocess.run(['git', '-C', source, *arguments], check=True)
    git('init', '-q')
    git('fetch', '-q', '--depth', '1', BC7ENC_URL, BC7ENC_COMMIT)
    git('checkout', '-q', '--force', 'FETCH_HEAD')

    # With OpenMP, where there is one, it uses every core
    openmp = ['-fopenmp']
    if sys.platform == 'darwin':
        library = next((path for path in ('/opt/homebrew/opt/libomp', '/usr/local/opt/libomp') if os.path.isdir(path)), None)
        openmp = ['-Xpreprocessor', '-fopenmp', f'-I{library}/include', f'-L{library}/lib', '-lomp'] if library else []
    unfinished = os.path.join(folder, 'unfinished-' + os.path.basename(binary))
    command = [compiler, '-O3', '-std=c++17', '-fno-strict-aliasing', '-w', *BC7ENC_SOURCES, '-o', unfinished]
    if not openmp or subprocess.run([*command, *openmp], cwd=source).returncode != 0:
        print('Building bc7enc without OpenMP: the maps will take longer', flush=True)
        subprocess.run(command, cwd=source, check=True)
    os.replace(unfinished, binary)
    return binary


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    only = parser.add_mutually_exclusive_group()
    only.add_argument('--catalogues', action='store_true')
    only.add_argument('--textures', action='store_true')
    parser.add_argument('--force', action='store_true')
    parser.add_argument('--list', action='store_true')
    parser.add_argument('--cache', default=CACHE)
    parser.add_argument('data_dir', nargs='?', default=DATA_FILES)
    options = parser.parse_args()
    data, cache = (os.path.abspath(os.path.expanduser(path)) for path in (options.data_dir, options.cache))
    textures = os.path.join(data, 'Textures')

    steps = []
    if not options.textures:
        steps += catalogue_steps(os.path.join(data, 'Catalogues'), options.force)
    if not options.catalogues:
        needed = {'numpy': 'numpy', 'PIL': 'Pillow', 'scipy': 'scipy'}
        absent = [package for module, package in needed.items() if importlib.util.find_spec(module) is None]
        if absent:
            sys.exit(f'The textures need {", ".join(absent)}: {sys.executable} -m pip install {" ".join(absent)}')
        steps += texture_steps(textures, cache)

    to_do = [step for step in steps if options.force or not step.outputs or not step.is_done()]
    print(f'Data files: {data}\nDownloads:  {cache}\n{len(steps) - len(to_do)} of {len(steps)} steps already done', flush=True)
    if options.list:
        for step in to_do:
            print(' ', step.name)
        return
    failed = run(to_do, cache)
    if failed:
        print('\nNot done (run this again to retry):')
        for name, reason in failed:
            print(f'  {name}: {reason}')
        sys.exit(1)
    print('\nDone')


def run(steps, cache):
    """Runs the steps, one at a time as the encoder uses every core. Returns the names of those that
    failed, and why."""
    failed = []
    encoder = None
    os.environ['PYTHONDONTWRITEBYTECODE'] = '1'
    # (Leaving a core free, and not spinning on the others between maps)
    os.environ.setdefault('OMP_NUM_THREADS', str(max(1, (os.cpu_count() or 2) - 1)))
    os.environ.setdefault('OMP_WAIT_POLICY', 'passive')
    for i, step in enumerate(steps):
        print(f'\n[{i + 1}/{len(steps)}] {step.name}', flush=True)
        missing = step.missing()
        if missing:
            failed.append((step.name, 'needs ' + ', '.join(os.path.basename(path) for path in missing)))
            print('  skipped:', failed[-1][1], flush=True)
            continue
        try:
            if encoder is None and os.sep + 'Textures' + os.sep in step.script:
                encoder = os.environ['BC7ENC'] = build_encoder(cache)
            step.run()
            if not step.is_done():
                raise IOError('it did not write ' + ', '.join(os.path.basename(p) for p in step.outputs if not is_file(p)))
        except subprocess.CalledProcessError as error:
            failed.append((step.name, f'{os.path.basename(step.script)} failed (see above)' if encoder or 'Catalogues' in step.script
                           else f'bc7enc could not be built ({error})'))
        except OSError as error:
            failed.append((step.name, str(error)))
        if failed and failed[-1][0] == step.name:
            print('  failed:', failed[-1][1], flush=True)
    return failed


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        sys.exit('\nStopped. Run this again to carry on.')
