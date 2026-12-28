"""Compresses the planet and moon maps to BC7, with their mip maps, in the DDS files Space Visualiser
prefers to JPEGs and PNGs: a quarter of the memory, and nothing to decode when they are loaded.

usage: encode_bc7.py <image> <output .dds> [--kind colour|mask|relief]
       encode_bc7.py --all <texture dir>      (every map there is no DDS file of yet: the largest version
                                               of each, beside it)
       encode_bc7.py --check <texture dir>    (the sizes and formats of every DDS file)

Kinds of map differ in how their mip maps are averaged:
  colour  display colours: averaged in linear light (Shaders/Planet.frag's gamma, 2.2)
  mask    values used as they are (Earth's clouds, water and city lights): averaged as they are.
          Encoded without rate-distortion optimisation, which lifts black a little: the unlit ground
          would show, in bands, at the night side's exposure
  relief  normals: averaged, then made unit length again. Encoded without rate-distortion optimisation,
          whose errors would show in the lighting

Needs numpy, Pillow and the encoder bc7enc, from github.com/richgel999/bc7enc_rdo (made with commit
b9438627eef73a1157e84201b6fa6eb2ffd6d9f0), in the PATH or named by the BC7ENC environment variable:
  clang++ -O3 -std=c++17 -fno-strict-aliasing bc7enc.cpp bc7decomp.cpp bc7decomp_ref.cpp lodepng.cpp \\
      test.cpp rgbcx.cpp utils.cpp ert.cpp rdo_bc_encoder.cpp -o bc7enc
(with OpenMP, -fopenmp, it uses every core: then run these scripts one at a time)
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None
HEADER_SIZE = 148  # "DDS ", DDS_HEADER and DDS_HEADER_DXT10
DXGI_FORMAT_BC7_UNORM = 98
GAMMA = 2.2
# Rate-distortion optimisation: slightly worse blocks that repeat more, so that packages compress the
# files to about 60% of what they would otherwise be. The maps stay at about 40 dB or more.
RDO = ['-z0.5', '-zc256']


def header(width, height, levels):
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000  # Caps, height, width, format, mip maps, linear size
    caps = 0x1000 | 0x400000 | 0x8  # Texture, mip maps, complex
    base = (width + 3) // 4 * ((height + 3) // 4) * 16
    data = b'DDS ' + struct.pack('<7I', 124, flags, height, width, base, 0, levels) + bytes(44)
    data += struct.pack('<2I4s5I', 32, 0x4, b'DX10', 0, 0, 0, 0, 0)
    data += struct.pack('<5I', caps, 0, 0, 0, 0)
    data += struct.pack('<5I', DXGI_FORMAT_BC7_UNORM, 3, 0, 1, 0)  # 2D, one image
    assert len(data) == HEADER_SIZE
    return data


def halve(level):
    """The next mip level: the mean of each 2x2 pixels (or of 2x1, once one side is a single pixel)"""
    h, w = level.shape[:2]
    if h > 1:
        level = (level[0:h // 2 * 2:2] + level[1:h // 2 * 2:2]) * 0.5
    if w > 1:
        level = (level[:, 0:w // 2 * 2:2] + level[:, 1:w // 2 * 2:2]) * 0.5
    return level


def mip_levels(image, kind):
    """The mip chain of an 8-bit (H, W, 3) image, down to 1x1, as 8-bit images"""
    level = image.astype(np.float32) / 255.0
    if kind == 'colour':
        level = level ** GAMMA
    elif kind == 'relief':
        level = level * 2.0 - 1.0
    yield image
    while max(level.shape[:2]) > 1:
        level = halve(level)
        if kind == 'colour':
            out = level ** (1.0 / GAMMA)
        elif kind == 'relief':
            out = level / np.maximum(np.linalg.norm(level, axis=2, keepdims=True), 1e-6) * 0.5 + 0.5
        else:
            out = level
        yield (np.clip(out, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)


def encoder():
    path = os.environ.get('BC7ENC') or shutil.which('bc7enc')
    if not path:
        sys.exit('bc7enc was not found: see the top of Tools/Textures/encode_bc7.py')
    return path


def encode_level(image, folder, options):
    """The level's blocks, and how close they are to it (PSNR in dB)"""
    h, w = image.shape[:2]
    source, blocks, unpacked = (os.path.join(folder, name) for name in ('level.png', 'level.dds', 'unpacked.png'))
    padded = np.pad(image, ((0, -h % 4), (0, -w % 4), (0, 0)), mode='edge')
    Image.fromarray(padded).save(source, compress_level=1)
    subprocess.run([encoder(), '-u4', *options, source, blocks, unpacked], check=True, stdout=subprocess.DEVNULL)
    with open(blocks, 'rb') as file:
        data = file.read()[HEADER_SIZE:]
    assert len(data) == padded.shape[0] * padded.shape[1], 'bc7enc wrote a file of another size'
    decoded = np.asarray(Image.open(unpacked).convert('RGB'))[:h, :w].astype(np.float32)
    error = float(np.mean((decoded - image) ** 2))
    return data, 10.0 * np.log10(255.0 ** 2 / max(error, 1e-9))


def save_bc7(image, path, kind='colour'):
    """Writes an 8-bit image (a PIL image or an array, grey or RGB) as a DDS file"""
    image = np.asarray(image if isinstance(image, np.ndarray) else image.convert('RGB'))
    if image.ndim == 2:
        image = np.repeat(image[..., None], 3, axis=2)
    h, w = image.shape[:2]
    if w % 4 or h % 4:
        raise ValueError(f'{path}: {w}x{h} is not a multiple of 4 each way')
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    options = RDO if kind == 'colour' else []
    with tempfile.TemporaryDirectory() as folder:
        levels = [encode_level(level, folder, options) for level in mip_levels(image, kind)]
    with open(path + '.part', 'wb') as file:
        file.write(header(w, h, len(levels)))
        for data, _ in levels:
            file.write(data)
    os.replace(path + '.part', path)
    print(f'{path}  {w}x{h}, {kind}, {levels[0][1]:.1f} dB, {os.path.getsize(path) / 1e6:.1f} MB', flush=True)


def kind_of(path):
    name = os.path.basename(path)
    if ' Normal ' in name:
        return 'relief'
    return 'mask' if re.match(r'Earth (Clouds|Night|Specular Map)\.', name) else 'colour'


def encode_all(directory):
    """The largest version of each map without a DDS file as large. Versions differ only in the size
    ("1536x768") in their path (see AsyncTexture.cpp's ResolveTexturePath)."""
    size = re.compile(r'(\d+)x(\d+)')
    best = {}
    for folder, _, files in os.walk(directory):
        for name in files:
            path = os.path.join(folder, name)
            stem, extension = os.path.splitext(os.path.relpath(path, directory))
            # (The rings are a profile, converted to another format when they are loaded)
            if extension.lower() not in ('.jpg', '.png', '.dds') or name.startswith('.') or 'Rings' in name:
                continue
            sizes = size.findall(stem)
            pixels = int(sizes[-1][0]) * int(sizes[-1][1]) if sizes else 0
            # (A DDS file counts as larger than an image of its size)
            entry = (pixels, extension.lower() == '.dds', path)
            key = size.sub('*', stem)
            best[key] = max(best.get(key, entry), entry)
    for _, compressed, path in sorted(best.values(), key=lambda entry: entry[2]):
        if not compressed:
            save_bc7(Image.open(path), os.path.splitext(path)[0] + '.dds', kind_of(path))


def check(directory):
    total = 0
    for folder, _, files in sorted(os.walk(directory)):
        for name in sorted(files):
            if name.endswith('.dds'):
                path = os.path.join(folder, name)
                with open(path, 'rb') as file:
                    data = file.read(HEADER_SIZE)
                height, width, _, _, levels = struct.unpack('<5I', data[12:32])
                blocks = sum(max((width >> i) + 3, 4) // 4 * (max((height >> i) + 3, 4) // 4) for i in range(levels))
                ok = data == header(width, height, levels) and os.path.getsize(path) == HEADER_SIZE + blocks * 16
                total += os.path.getsize(path)
                print('ok ' if ok else 'BAD', f'{width}x{height}', levels, os.path.relpath(path, directory))
    print(f'{total / 1e6:.0f} MB in all')


def main():
    args = sys.argv[1:]
    if len(args) == 2 and args[0] == '--all':
        encode_all(args[1])
    elif len(args) == 2 and args[0] == '--check':
        check(args[1])
    elif len(args) in (2, 4) and not args[0].startswith('--'):
        kind = args[3] if len(args) == 4 and args[2] == '--kind' else kind_of(args[0])
        save_bc7(Image.open(args[0]), args[1], kind)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
