"""Builds surface relief (normal) maps from global elevation models, reading only the rows needed
(remote_tiff.py) from the USGS Astrogeology mosaics made for NASA's Planetary Data System.

usage: make_normal_maps.py <cache dir> <texture dir> [names...]

Each map is written beside the body's surface map, as
<texture dir>/Solar System/<Planet>/[Moons/]<Body> Normal 2048x1024.png: equirectangular,
east-positive and centred on longitude 0 (as the surface maps), holding the surface normal in the
local east, north, up frame as RGB = (normal + 1) / 2, with slopes steepened by EXAGGERATION so that
gentle ones survive 8-bit storage and show at the low sun angles near the terminator.

Sources (asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/), about 650 MB read in all:
  Moon:    LRO LOLA global elevation model, 118 m per pixel (2014)
  Mars:    MGS MOLA global elevation model, 463 m per pixel
  Mercury: MESSENGER global elevation model, 665 m per pixel (USGS, v2)
"""
import os
import sys

import numpy as np
from PIL import Image

from remote_tiff import read_reduced

USGS = 'https://asc-pds-services.s3.us-west-2.amazonaws.com/mosaic/'
SIZE = (2048, 1024)
EXAGGERATION = 3.0

# name: (folder under Solar System, source, metres per stored unit, radius (m))
MAPS = {
    'Moon': ('Earth/Moons', 'Lunar_LRO_LOLA_Global_LDEM_118m_Mar2014.tif', 0.5, 1737400.0),
    'Mars': ('Mars', 'Mars_MGS_MOLA_DEM_mosaic_global_463m.tif', 1.0, 3396190.0),
    'Mercury': ('Mercury', 'Mercury_Messenger_USGS_DEM_Global_665m_v2.tif', 0.5, 2439400.0),
}


def fill_gaps(height):
    """Fills NaNs (no data) from their surroundings, by repeated averaging of the known neighbours"""
    missing = np.isnan(height)
    if not missing.any():
        return height
    filled = np.where(missing, np.nanmean(height), height)
    for _ in range(200):
        padded = np.pad(filled, ((1, 1), (0, 0)), mode='edge')
        average = (np.roll(filled, 1, axis=1) + np.roll(filled, -1, axis=1) + padded[:-2] + padded[2:]) / 4.0
        filled = np.where(missing, average, height)
    return filled


def make(name, cache, out_dir):
    folder, source, scale, radius = MAPS[name]
    height = read_reduced(USGS + source, SIZE[0], SIZE[1], cache, nodata=-32768)[..., 0] * scale
    height = fill_gaps(height)

    w, h = SIZE
    latitude = np.radians(90.0 - (np.arange(h) + 0.5) * 180.0 / h)[:, None]
    east_step = 2.0 * np.pi * radius * np.maximum(np.cos(latitude), 1e-3) / w
    north_step = np.pi * radius / h
    # Central differences, wrapping in longitude (row 0 is the north)
    d_east = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) / (2.0 * east_step)
    padded = np.pad(height, ((1, 1), (0, 0)), mode='edge')
    d_north = (padded[:-2] - padded[2:]) / (2.0 * north_step)

    normal = np.stack([-d_east * EXAGGERATION, -d_north * EXAGGERATION, np.ones_like(height)], axis=2)
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    out = ((normal * 0.5 + 0.5) * 255.0 + 0.5).astype(np.uint8)
    path = os.path.join(out_dir, 'Solar System', folder, f'{name} Normal {w}x{h}.png')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.fromarray(out).save(path, optimize=True)
    print(f'{name:8s} {path}  steepest slope {np.degrees(np.arccos(normal[..., 2].min())):.1f} degrees '
          f'(exaggerated {EXAGGERATION}x)', flush=True)


def main():
    cache, out_dir = sys.argv[1:3]
    for name in sys.argv[3:] or list(MAPS):
        make(name, cache, out_dir)


if __name__ == '__main__':
    main()
