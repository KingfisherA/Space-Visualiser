"""Makes the maps that come from ready-made ones: Venus, Uranus, Neptune, Saturn's rings, and the small maps
of Earth that make_earth_maps.py starts from (about 15 MB is fetched).

usage: make_base_maps.py <cache dir> <texture dir> [venus] [uranus] [neptune] [rings] [day] [night] [water] [credits]

They are written in <texture dir>/Solar System, where Space Visualiser looks for them: equirectangular,
east-positive and centred on longitude 0, the layout Shaders/Planet.frag expects.

Sources:
  Solar System Scope (solarsystemscope.com/textures), CC BY 4.0: credit it wherever they are used (see
  CREDITS, which is written beside the maps)
    venus:    its atmosphere, in the paler yellow of the cloud tops
    uranus:   in a deeper blue, with half the contrast. (Artwork: Uranus is almost featureless)
    neptune:  as it is, but smaller. (Artwork, after Voyager 2's images)
    rings:    the colour and opacity of Saturn's rings from 71,340 to 141,000 km (see Planet.cpp)
    water:    what is sea, lake or river
  NASA, from the Internet Archive, as NASA no longer has them online
    day:      Blue Marble, 2002, with its sea ice (NASA Goddard Space Flight Center, Reto Stockli)
    night:    Earth's City Lights, 1994-1995 (NASA Goddard Space Flight Center, Craig Mayhew and Robert
              Simmon, using data from the Defense Meteorological Satellite Program)
"""
import os
import sys

import numpy as np
from PIL import Image

from make_earth_maps import fetch

SCOPE = 'https://www.solarsystemscope.com/textures/download/'
ARCHIVE = 'https://web.archive.org/web/2020id_/https://eoimages.gsfc.nasa.gov/images/imagerecords/'
# (With the files' SHA-1, as the archive sometimes sends them cut short)
DAY = (ARCHIVE + '57000/57730/land_ocean_ice_2048.jpg', 'YU6UIKQAMBOA7SBSCPKP5PYFFYHMI6RF')
NIGHT = (ARCHIVE + '55000/55167/earth_lights_lrg.jpg', '2GR26HU54L62PAGSFKDTOQXP5YTMN62Z')

SIZE = (1536, 768)
EARTH = 'Earth/NASA/1536x768/'
GAMMA = 2.2  # Shaders/Planet.frag's

# Each of Venus' red, green and blue (0 to 255) from those of the source, and a constant
VENUS_COLOUR = np.array([[-0.052, 0.115, -0.067, 253.44], [-0.643, 0.815, 0.033, 199.32], [-0.520, 0.327, 0.694, 110.49]])
# The area-weighted mean linear colour that Uranus' surfaceAlbedo (Planet.cpp) is for
URANUS_COLOUR = np.array([0.313, 0.506, 0.829])
# The darkest colour of the city lights map that is a light, and not its moonlit ground (0 to 255)
GROUND = 40.0

CREDITS = '''The maps of Venus, Uranus and Neptune, Saturn's rings and Earth's water are adapted from those of Solar
System Scope: resized, and the colours of Venus and Uranus changed.

  Solar System Scope, CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/)
  https://www.solarsystemscope.com/textures/
'''


def scope(name, cache):
    return Image.open(fetch(SCOPE + name, cache))


def pixels(image, size=SIZE):
    return np.asarray(image.convert('RGB').resize(size, Image.LANCZOS), dtype=np.float32)


def save(image, out_dir, relative):
    """An image, or an array of 0 to 255"""
    if isinstance(image, np.ndarray):
        image = Image.fromarray((np.clip(image, 0, 255) + 0.5).astype(np.uint8))
    path = os.path.join(out_dir, 'Solar System', *relative.split('/'))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    image.save(path, **({'quality': 95} if path.endswith('.jpg') else {}))
    print(path, f'{image.width}x{image.height}', flush=True)


def make_venus(cache, out_dir):
    source = pixels(scope('4k_venus_atmosphere.jpg', cache))
    save(source @ VENUS_COLOUR[:, :3].T + VENUS_COLOUR[:, 3], out_dir, 'Venus/Venus Clouds 1536x768.jpg')


def make_uranus(cache, out_dir):
    linear = (pixels(scope('2k_uranus.jpg', cache)) / 255.0) ** GAMMA
    weight = np.cos(np.radians(90.0 - (np.arange(SIZE[1]) + 0.5) * 180.0 / SIZE[1]))
    mean = (linear.mean(axis=1) * weight[:, None]).sum(axis=0) / weight.sum()
    linear = (mean + 0.5 * (linear - mean)) * URANUS_COLOUR / mean
    save(np.clip(linear, 0, 1) ** (1 / GAMMA) * 255.0, out_dir, 'Uranus/Uranus 1536x768.jpg')


def make_neptune(cache, out_dir):
    save(pixels(scope('2k_neptune.jpg', cache), (1024, 512)), out_dir, 'Neptune/Neptune 1024x512.jpg')


def make_rings(cache, out_dir):
    # Every row is the same profile, from the inner edge to the outer
    profile = np.asarray(scope('8k_saturn_ring_alpha.png', cache).convert('RGBA'), dtype=np.float32).mean(axis=0)
    save(np.repeat(profile[None], 4, axis=0), out_dir, 'Saturn/Saturn Rings 8192x4.png')


def make_day(cache, out_dir):
    save(pixels(Image.open(fetch(DAY[0], cache, digest=DAY[1]))), out_dir, EARTH + 'Earth.jpg')


def make_night(cache, out_dir):
    source = np.asarray(Image.open(fetch(NIGHT[0], cache, digest=NIGHT[1])).convert('RGB'), dtype=np.float32)
    # (The ground is a dark blue, so its red and green are low; the lights are pale yellow)
    lights = np.maximum(source.min(axis=2) - GROUND, 0.0)
    save(np.asarray(Image.fromarray(lights).resize(SIZE, Image.LANCZOS)), out_dir, EARTH + 'Earth Night.jpg')


def make_water(cache, out_dir):
    save(pixels(scope('8k_earth_specular_map.tif', cache))[..., 0], out_dir, EARTH + 'Earth Specular Map.jpg')


def make_credits(cache, out_dir):
    path = os.path.join(out_dir, 'Solar System', 'Solar System Scope credits.txt')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as file:
        file.write(CREDITS)
    print(path)


# name: (maker, the file it writes in Solar System)
MAPS = {
    'venus': (make_venus, 'Venus/Venus Clouds 1536x768.jpg'),
    'uranus': (make_uranus, 'Uranus/Uranus 1536x768.jpg'),
    'neptune': (make_neptune, 'Neptune/Neptune 1024x512.jpg'),
    'rings': (make_rings, 'Saturn/Saturn Rings 8192x4.png'),
    'day': (make_day, EARTH + 'Earth.jpg'),
    'night': (make_night, EARTH + 'Earth Night.jpg'),
    'water': (make_water, EARTH + 'Earth Specular Map.jpg'),
    'credits': (make_credits, 'Solar System Scope credits.txt'),
}


def main():
    cache, out_dir = sys.argv[1:3]
    for name in sys.argv[3:] or list(MAPS):
        MAPS[name][0](cache, out_dir)


if __name__ == '__main__':
    main()
