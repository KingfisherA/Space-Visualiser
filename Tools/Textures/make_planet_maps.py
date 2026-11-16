"""Builds 4096x2048 maps of Mercury and Mars from the USGS Astrogeology global mosaics made for NASA's
Planetary Data System, reading only the rows needed (remote_tiff.py) rather than the whole
multi-gigabyte files (about 650 MB is fetched in all).

usage: make_planet_maps.py <cache dir> <texture dir> [names...]

Each map is written to <texture dir>/Solar System/<Planet>/<Planet> 4096x2048.jpg as an
equirectangular, east-positive map centred on longitude 0, the layout Shaders/Planet.frag expects.
Space Visualiser loads the largest map that fits its texture budget, so the 1536x768 maps can stay
beside these as a fallback.

Sources (asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/):
  Mercury: MESSENGER MDIS basemap (BDR), 166 m per pixel, tinted with Mercury's colour. (The 2013
           global mosaic has a band imaged at low sun, its shadows baked in; the basemap is
           photometrically normalised.)
  Mars:    Viking global colour mosaic, 925 m per pixel, recoloured by brightness (MARS_PALETTE):
           its colour balance makes the dark regions navy blue
"""
import os
import sys

import numpy as np
from PIL import Image

from remote_tiff import read_reduced

USGS = 'https://asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/'
SIZE = (4096, 2048)

# Mars' colour (linear RGB, scaled by luminance) by the percentile of a point's brightness: the dark
# regions brownish grey, the bright deserts orange. From the colours of the 1536x768 map at each
# brightness, so the two look alike. Ice (bright, and near grey in the mosaic, where the ground is
# strongly coloured) is kept white (see recolour).
MARS_PALETTE = [
    (2.0, (1.0, 0.43, 0.241)), (10.0, (1.0, 0.313, 0.147)), (25.0, (1.0, 0.268, 0.1)),
    (50.0, (1.0, 0.262, 0.083)), (75.0, (1.0, 0.266, 0.071)), (90.0, (1.0, 0.274, 0.06)),
    (98.0, (1.0, 0.305, 0.071)), (99.9, (1.0, 0.527, 0.341)),
]


# name: (source, tint (linear RGB) for greyscale sources, or a palette for colour ones, or None,
#        mean brightness)
#   mean brightness: the area-weighted mean linear luminance of the 1536x768 map, matched so that
#   the planet's surfaceAlbedo (Planet.cpp: the reflectance of the map's white) holds for either map
MAPS = {
    'Mercury': ('Mercury_MESSENGER_MDIS_Basemap_BDR_Mosaic_Global_166m.tif', (1.0, 0.94, 0.88), 0.170),
    'Mars': ('Mars_Viking_ClrMosaic_global_925m.tif', MARS_PALETTE, 0.146),
}


def recolour(linear, palette):
    """Each pixel coloured from the palette by its brightness percentile, keeping its luminance"""
    weights = np.array([0.2126, 0.7152, 0.0722])
    luminance = linear @ weights
    ranks = np.searchsorted(np.sort(luminance.ravel()), luminance) * 100.0 / luminance.size
    points = np.array([p for p, _ in palette])
    colours = np.array([c for _, c in palette])
    colours = colours / (colours @ weights)[:, None]  # Unit luminance
    colour = np.stack([np.interp(ranks, points, colours[:, c]) for c in range(3)], axis=2)
    # The polar caps: bright and unsaturated
    brightest = linear.max(axis=2)
    saturation = (brightest - linear.min(axis=2)) / np.maximum(brightest, 1e-6)
    relative = luminance / np.percentile(luminance, 99.0)
    ice = np.clip((0.45 - saturation) / 0.2, 0, 1) * np.clip((relative - 0.35) / 0.3, 0, 1)
    white = np.array([1.0, 0.95, 0.92]) / (np.array([1.0, 0.95, 0.92]) @ weights)
    colour = colour * (1 - ice[..., None]) + white * ice[..., None]
    return colour * luminance[..., None]


def to_srgb(linear):
    return np.where(linear <= 0.0031308, 12.92 * linear, 1.055 * np.power(linear, 1 / 2.4) - 0.055)


def to_linear(srgb):
    return np.where(srgb <= 0.04045, srgb / 12.92, np.power((srgb + 0.055) / 1.055, 2.4))


def fill_gaps(image):
    """Fills NaNs (no data) from their surroundings, by repeated averaging of the known neighbours"""
    missing = np.isnan(image)
    if not missing.any():
        return image
    filled = np.where(missing, np.nanmean(image), image)
    for _ in range(300):
        padded = np.pad(filled, ((1, 1), (0, 0), (0, 0)), mode='edge')
        average = (np.roll(filled, 1, axis=1) + np.roll(filled, -1, axis=1) + padded[:-2] + padded[2:]) / 4.0
        filled = np.where(missing, average, image)
    return filled


def make(name, cache, out_dir):
    source, tint, mean = MAPS[name]
    # (0 is no data)
    image = fill_gaps(read_reduced(USGS + source, SIZE[0], SIZE[1], cache, nodata=0)) / 255.0
    if image.shape[2] == 1:
        # A greyscale display image: tinted in linear light
        linear = to_linear(image[..., 0])[..., None] * np.array(tint)[None, None, :]
    else:
        linear = to_linear(image[..., :3])
        if tint is not None:
            linear = recolour(linear, tint)
    # Brightest points (bar a few specks) at white, as the moon maps, then at the old map's mean
    linear = np.clip(linear / np.percentile(linear.max(axis=2), 99.8), 0.0, 1.0)
    weight = np.cos(np.radians(np.linspace(90, -90, linear.shape[0])))[:, None]
    for _ in range(4):  # (Clipping lowers the mean a little: repeat)
        luminance = linear @ np.array([0.2126, 0.7152, 0.0722])
        linear = np.clip(linear * mean / ((luminance * weight).sum() / (weight.sum() * linear.shape[1])), 0.0, 1.0)
    out = (to_srgb(linear) * 255.0 + 0.5).astype(np.uint8)
    path = os.path.join(out_dir, 'Solar System', name, f'{name} {SIZE[0]}x{SIZE[1]}.jpg')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.fromarray(out).save(path, quality=92)
    print(name, path, flush=True)


def main():
    cache, out_dir = sys.argv[1:3]
    for name in sys.argv[3:] or list(MAPS):
        make(name, cache, out_dir)


if __name__ == '__main__':
    main()
