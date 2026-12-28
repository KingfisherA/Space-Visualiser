"""Builds Jupiter's map from the images of Cassini and Juno (about 200 MB is fetched).

usage: make_jupiter_map.py <cache dir> <texture dir>

Writes <texture dir>/Solar System/Jupiter/Jupiter Cassini Juno 8192x4096.dds (BC7: see encode_bc7.py,
whose encoder this needs) and Jupiter Cassini Juno 1536x768.jpg, with their credits: equirectangular,
east-positive and centred on longitude 0 (System III), with planetocentric latitudes, the layout
Shaders/Planet.frag expects.

The source is Bjorn Jonsson's merged map of 2018 (planetary.org/space-images/merged-cassini-and-juno):
Cassini's clouds of December 2000, with JunoCam's poles. It is 14400x7200, but its Cassini part was
enlarged from 7560x3780, so more than 8192x4096 would add little.
  NASA / JPL-Caltech / SSI / SwRI / MSSS / ASI / INAF / JIRAM / Bjorn Jonsson (CC BY 3.0: credit it
  wherever the map is used)
"""
import os
import sys

import numpy as np
from PIL import Image

from encode_bc7 import save_bc7
from make_earth_maps import fetch

Image.MAX_IMAGE_PIXELS = None
MERGED = 'https://planetary.s3.amazonaws.com/assets/images/5-jupiter/2018/jupiter_map_css_plus_juno_bj.png'

CREDITS = '''Jupiter's map (Jupiter Cassini Juno) is adapted from this one: its colours balanced, its size reduced and
its latitudes made planetocentric.

Merged Cassini and Juno global map of Jupiter
  NASA / JPL-Caltech / SSI / SwRI / MSSS / ASI / INAF / JIRAM / Bj\u00f6rn J\u00f3nsson, CC BY 3.0
  (https://creativecommons.org/licenses/by/3.0/)
  https://www.planetary.org/space-images/merged-cassini-and-juno
'''

SIZE = (8192, 4096)
SMALL_SIZE = (1536, 768)
GAMMA = 2.2  # Shaders/Planet.frag's
POLAR_RATIO = 66854.0 / 71492.0
# The area-weighted mean linear colour of Cassini's own global map (PIA07782), which the planet's
# surfaceAlbedo (Planet.cpp) is for
MEAN_COLOUR = np.array([0.623, 0.542, 0.410])


def latitudes(height):
    return 90.0 - (np.arange(height) + 0.5) * 180.0 / height


def load_merged(cache):
    """Its rows moved from planetographic latitudes to planetocentric, before it is made smaller"""
    image = Image.open(fetch(MERGED, cache)).convert('RGB')
    height = image.height
    source = np.asarray(image.resize((SIZE[0], height), Image.LANCZOS), dtype=np.float32) / 255.0
    graphic = np.degrees(np.arctan(np.tan(np.radians(latitudes(height))) / POLAR_RATIO ** 2))
    rows = np.clip((90.0 - graphic) * height / 180.0 - 0.5, 0, height - 1)
    above = np.minimum(rows.astype(int), height - 2)
    blend = (rows - above)[:, None, None].astype(np.float32)
    centric = source[above] * (1 - blend) + source[above + 1] * blend
    channels = [Image.fromarray(centric[:, :, i]).resize(SIZE, Image.LANCZOS) for i in range(3)]
    return np.clip(np.stack([np.asarray(channel) for channel in channels], axis=2), 0, 1)


def mean_colour(linear):
    weight = np.cos(np.radians(latitudes(linear.shape[0])))
    return (linear.mean(axis=1) * weight[:, None]).sum(axis=0) / weight.sum()


def balance(image, target):
    """To a mean linear colour, the brightest clouds compressed rather than clipped"""
    linear = image ** GAMMA
    shoulder = lambda a: np.where(a > 0.6, 0.6 + 0.4 * np.tanh((a - 0.6) / 0.4), a)
    # (Every fourth pixel is plenty for the mean)
    sample, gain = linear[::4, ::4], np.ones(3, dtype=np.float32)
    for _ in range(12):
        gain = (gain * target / mean_colour(shoulder(sample * gain))).astype(np.float32)
    return shoulder(linear * gain) ** (1 / GAMMA)


def main():
    cache, out_dir = sys.argv[1:3]
    image = balance(load_merged(cache), MEAN_COLOUR)
    out = Image.fromarray((np.clip(image, 0, 1) * 255.0 + 0.5).astype(np.uint8))
    folder = os.path.join(out_dir, 'Solar System', 'Jupiter')
    save_bc7(out, os.path.join(folder, f'Jupiter Cassini Juno {SIZE[0]}x{SIZE[1]}.dds'))
    small = os.path.join(folder, f'Jupiter Cassini Juno {SMALL_SIZE[0]}x{SMALL_SIZE[1]}.jpg')
    out.resize(SMALL_SIZE, Image.LANCZOS).save(small, quality=92)
    print(small)
    with open(os.path.join(folder, 'Jupiter Cassini Juno credits.txt'), 'w', encoding='utf-8') as file:
        file.write(CREDITS)


if __name__ == '__main__':
    main()
