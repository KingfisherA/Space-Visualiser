"""Builds 8192x4096 maps of Earth (day, night, water and clouds), Jupiter's map (4096x2048) and Earth's
relief (4096x2048), from NASA's and NOAA's global images (about 330 MB is fetched in all), as BC7 DDS
files (see encode_bc7.py, whose encoder this needs).

usage: make_earth_maps.py <cache dir> <texture dir> [day] [night] [relief] [clouds] [jupiter]

They are written beside the 1536x768 maps, which Space Visualiser falls back to without them:
equirectangular, east-positive and centred on longitude 0, the layout Shaders/Planet.frag expects.

Sources:
  day:     Blue Marble: Next Generation, July 2004, 2 km per pixel (NASA Earth Observatory, Reto
           Stockli). Its seas are painted a flat near-black blue: they are coloured from the version with
           the sea bed's relief, so shelves and shallows show
  night:   Black Marble 2016, 3 km per pixel (NASA Earth Observatory, Joshua Stevens, using Suomi NPP
           VIIRS data from Miguel Roman)
  relief:  ETOPO1's elevations (NOAA), through NOAA CoastWatch's ERDDAP server: the land's normals, as
           make_normal_maps.py's, and what is water (its specular map)
  clouds:  Blue Marble: Clouds, 2001 (NASA Goddard Space Flight Center, Reto Stockli), from the Internet
           Archive, as NASA no longer has it online
  jupiter: Cassini's map of Jupiter, December 2000 (NASA/JPL/Space Science Institute, PIA07782): 3601
           pixels wide, so a larger map would show no more
"""
import base64
import hashlib
import os
import sys
import urllib.request

import numpy as np
from PIL import Image

from encode_bc7 import save_bc7
from make_planet_maps import to_linear, to_srgb

Image.MAX_IMAGE_PIXELS = None
BMNG = 'https://assets.science.nasa.gov/content/dam/science/esd/eo/images/bmng/'
DAY = BMNG + 'bmng-base/july/world.200407.3x21600x10800.jpg'
SEA = BMNG + 'bmng-topography-bathymetry/july/world.topo.bathy.200407.3x21600x10800.jpg'
NIGHT = 'https://assets.science.nasa.gov/content/dam/science/esd/eo/images/imagerecords/144000/144898/BlackMarble_2016_3km.jpg'
JUPITER = 'https://assets.science.nasa.gov/content/dam/science/psd/photojournal/pia/pia07/pia07782/PIA07782.jpg'
ELEVATION = 'https://coastwatch.pfeg.noaa.gov/erddap/griddap/etopo180.nc?altitude%5B(-90.0):2:(90.0)%5D%5B(-180.0):2:(180.0)%5D'
CLOUDS = 'https://web.archive.org/web/20231213022202id_/https://eoimages.gsfc.nasa.gov/images/imagerecords/57000/57747/cloud_combined_8192.tif'
# (SHA-1, the same in every whole copy the archive has; it sometimes sends the file cut short)
CLOUDS_DIGEST = 'K7EFQ6TC6OUBAZZZMVA23FRS4UPSO5VE'

SIZE = (8192, 4096)
RELIEF_SIZE = JUPITER_SIZE = (4096, 2048)
RADIUS = 6371000.0
# As make_normal_maps.py's, but steeper: Earth's relief is gentle for its size
EXAGGERATION = 8.0


def fetch(url, cache, name=None, digest=None):
    name = name or url.split('?')[0].rsplit('/', 1)[1]
    path = os.path.join(cache, name)
    if not os.path.exists(path):
        print('fetching', url, flush=True)
        request = urllib.request.Request(url, headers={'User-Agent': 'Mozilla/5.0'})
        with urllib.request.urlopen(request, timeout=300) as response:
            data = response.read()
        if digest is not None and base64.b32encode(hashlib.sha1(data).digest()).decode() != digest:
            raise IOError(f'{url} is not the file expected (it may have been cut short): try again')
        os.makedirs(cache, exist_ok=True)
        with open(path + '.part', 'wb') as file:
            file.write(data)
        os.replace(path + '.part', path)
    return path


def load(url, cache, size=SIZE):
    return Image.open(fetch(url, cache)).convert('RGB').resize(size, Image.LANCZOS)


def old_map(out_dir, name):
    return Image.open(os.path.join(out_dir, 'Solar System/Earth/NASA/1536x768', name))


def save(image, out_dir, relative, kind):
    save_bc7(image, os.path.join(out_dir, 'Solar System', relative), kind)


def elevation(cache):
    """Metres above the sea, north first (rows, columns), 2 arc minutes apart"""
    path = fetch(ELEVATION, cache, 'etopo180_2.nc')
    from scipy.io import netcdf_file  # (Classic netCDF, as ERDDAP writes)
    with netcdf_file(path, 'r', mmap=False) as file:
        height = np.array(file.variables['altitude'][:], dtype=np.float32)
        latitude = np.array(file.variables['latitude'][:])
    if latitude[0] < latitude[-1]:
        height = height[::-1]
    return height


def resample(height, size):
    # Its samples are on the grid's lines (the first and last columns the same place): to pixels' centres
    image = Image.fromarray(height)
    return np.asarray(image.resize(size, Image.BICUBIC, box=(0.5, 0.5, image.width - 0.5, image.height - 0.5)), dtype=np.float32)


def make_day(cache, out_dir):
    day = to_linear(np.asarray(load(DAY, cache), dtype=np.float32) / 255.0)
    sea = to_linear(np.asarray(load(SEA, cache), dtype=np.float32) / 255.0)
    water = np.clip(-resample(elevation(cache), SIZE) / 30.0, 0.0, 1.0)[..., None]
    # (The sea bed shaded only faintly: from above, deep water is an even, dark blue)
    deep = np.array([0.006, 0.019, 0.052], dtype=np.float32)
    linear = day * (1 - water) + (0.72 * deep + 0.28 * sea) * water
    # The Arctic's sea ice, which this map leaves out, from the old one
    old = to_linear(np.asarray(old_map(out_dir, 'Earth.jpg').convert('RGB').resize(SIZE, Image.BICUBIC), dtype=np.float32) / 255.0)
    north = np.clip((90.0 - (np.arange(SIZE[1]) + 0.5) * 180.0 / SIZE[1] - 68.0) / 6.0, 0, 1)[:, None, None]
    ice = np.clip((old.min(axis=2, keepdims=True) - 0.35) / 0.3, 0, 1) * north * water
    linear = linear * (1 - ice) + 0.85 * old * ice
    save((to_srgb(np.clip(linear, 0, 1)) * 255 + 0.5).astype(np.uint8), out_dir, 'Earth/NASA/8192x4096/Earth.dds', 'colour')


def make_night(cache, out_dir):
    night = np.asarray(load(NIGHT, cache), dtype=np.float32) / 255.0
    # Only the lights: its land and sea are drawn in a dim moonlit blue
    # (and its snow is grey: lights are golden, or white only where they are brightest)
    red, blue = night[..., 0], night[..., 2]
    golden = np.clip((red / np.maximum(blue, 0.02) - 1.12) / 0.3, 0, 1)
    lights = np.clip(1.7 * (red - 0.5 * blue) - 0.12, 0, 1) * np.maximum(golden, np.clip((red - 0.7) / 0.15, 0, 1))
    # The old map has the fainter towns, which can't be told from the ground here
    old = np.asarray(old_map(out_dir, 'Earth Night.jpg').convert('L').resize(SIZE, Image.BICUBIC), dtype=np.float64) / 255.0
    lights = np.maximum(lights, 0.8 * old)
    save((lights * 255 + 0.5).astype(np.uint8), out_dir, 'Earth/NASA/8192x4096/Earth Night.dds', 'mask')


def make_relief(cache, out_dir):
    height = elevation(cache)
    water = np.clip(0.5 - resample(height, SIZE) / 12.0, 0, 1)
    # (Land below the sea, such as by the Caspian, is not water: only where the old map has some within reach)
    old = np.asarray(old_map(out_dir, 'Earth Specular Map.jpg').convert('L').resize(SIZE, Image.BICUBIC), dtype=np.float64) / 255.0
    near = np.clip(old / max(np.percentile(old, 60), 1e-3), 0, 1)
    save((np.maximum(np.minimum(water, np.clip(near * 3, 0, 1)), near * (near > 0.6)) * 255 + 0.5).astype(np.uint8), out_dir,
         'Earth/NASA/8192x4096/Earth Specular Map.dds', 'mask')

    w, h = RELIEF_SIZE
    land = np.maximum(resample(height, RELIEF_SIZE), 0.0)
    latitude = np.radians(90.0 - (np.arange(h) + 0.5) * 180.0 / h)[:, None]
    east_step = 2.0 * np.pi * RADIUS * np.maximum(np.cos(latitude), 0.05) / w
    north_step = np.pi * RADIUS / h
    d_east = (np.roll(land, -1, axis=1) - np.roll(land, 1, axis=1)) / (2.0 * east_step)
    padded = np.pad(land, ((1, 1), (0, 0)), mode='edge')
    d_north = (padded[:-2] - padded[2:]) / (2.0 * north_step)
    normal = np.stack([-d_east * EXAGGERATION, -d_north * EXAGGERATION, np.ones_like(land)], axis=2)
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    save(((normal * 0.5 + 0.5) * 255.0 + 0.5).astype(np.uint8), out_dir, f'Earth/NASA/Earth Normal {w}x{h}.dds', 'relief')


def make_clouds(cache, out_dir):
    image = Image.open(fetch(CLOUDS, cache, digest=CLOUDS_DIGEST)).convert('L')
    save(np.asarray(image.resize(SIZE, Image.LANCZOS)), out_dir, 'Earth/NASA/8192x4096/Earth Clouds.dds', 'mask')


def zonal(image):
    """The mean colour at each latitude, blurred a little"""
    from scipy.ndimage import gaussian_filter1d
    return gaussian_filter1d(image.mean(axis=1, keepdims=True), 8, axis=0, mode='nearest')


def make_jupiter(cache, out_dir):
    new = np.asarray(load(JUPITER, cache, JUPITER_SIZE), dtype=np.float64)
    old = np.asarray(Image.open(os.path.join(out_dir, 'Solar System/Jupiter/Jupiter Cassini 1536x768.jpg')).convert('RGB'), dtype=np.float64)
    # Turned to the old map's longitudes, whichever way they differ (the peak of their correlation)
    small = np.asarray(Image.fromarray(new.astype(np.uint8)).resize((1536, 768), Image.LANCZOS), dtype=np.float64).mean(axis=2)
    a = np.fft.rfft(small - small.mean(axis=1, keepdims=True), axis=1)
    b = np.fft.rfft(old.mean(axis=2) - old.mean(axis=2).mean(axis=1, keepdims=True), axis=1)
    correlation = np.fft.irfft((np.conj(a) * b).sum(axis=0), n=1536)
    shift = int(np.argmax(correlation))
    score = correlation.max() / np.sqrt((np.abs(a) ** 2).sum() * (np.abs(b) ** 2).sum()) * 1536 / 2
    print(f'Jupiter: turned by {shift * 360 / 1536:.1f} degrees, correlation {score:.2f}')
    new = np.roll(new, round(shift * JUPITER_SIZE[0] / 1536), axis=1)
    # With the old map's colours at each latitude, and with its poles, which this one smears
    old = np.asarray(Image.fromarray(old.astype(np.uint8)).resize(JUPITER_SIZE, Image.BICUBIC), dtype=np.float64)
    new = new * (zonal(old) + 1.0) / (zonal(new) + 1.0)
    latitude = np.abs(90.0 - (np.arange(JUPITER_SIZE[1]) + 0.5) * 180.0 / JUPITER_SIZE[1])
    polar = np.clip((latitude - 48.0) / 10.0, 0, 1)[:, None, None]
    new = np.clip(new * (1 - polar) + old * polar, 0, 255)
    save(new.astype(np.uint8), out_dir, 'Jupiter/Jupiter Cassini 4096x2048.dds', 'colour')


MAKERS = {'day': make_day, 'night': make_night, 'relief': make_relief, 'clouds': make_clouds, 'jupiter': make_jupiter}


def main():
    cache, out_dir = sys.argv[1:3]
    for name in sys.argv[3:] or list(MAKERS):
        MAKERS[name](cache, out_dir)


if __name__ == '__main__':
    main()
