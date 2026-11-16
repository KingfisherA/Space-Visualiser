"""Reads reduced copies of large global mosaics (USGS Astrogeology's multi-gigabyte GeoTIFFs) over
HTTP without downloading them: only the header and the rows needed are fetched, by range request.

Handles classic and BigTIFF files that are uncompressed and stored in strips (as the USGS global
mosaics are), with any number of bands of 8-bit, 16-bit or 32-bit samples.

    image = read_reduced(url, width, height, cache_dir, rows_per_output=2)

returns a float64 array (height, width, bands) of the mosaic box-filtered across to `width` columns
and averaged over `rows_per_output` evenly spaced source rows for each output row. The result is
cached in cache_dir as a .npy file named after the URL and size.
"""
import os
import http.client
import struct
import threading
import time
import urllib.parse
from concurrent.futures import ThreadPoolExecutor

import numpy as np

TYPE_SIZES = {1: 1, 2: 1, 3: 2, 4: 4, 6: 1, 7: 1, 8: 2, 9: 4, 11: 4, 12: 8, 16: 8, 17: 8}
TYPE_FORMATS = {1: 'B', 3: 'H', 4: 'I', 6: 'b', 8: 'h', 9: 'i', 11: 'f', 12: 'd', 16: 'Q', 17: 'q'}


_connections = threading.local()


def _connection(host, fresh=False):
    """This thread's kept-alive connection to host (one DNS lookup per thread, not per request)"""
    pool = getattr(_connections, 'pool', None)
    if pool is None:
        pool = _connections.pool = {}
    if fresh and host in pool:
        pool.pop(host).close()
    if host not in pool:
        pool[host] = http.client.HTTPSConnection(host, timeout=120)
    return pool[host]


def fetch(url, start, length, attempts=10):
    """Bytes start to start + length of url, retrying (with growing waits) through network hiccups"""
    parts = urllib.parse.urlsplit(url)
    headers = {'Range': f'bytes={start}-{start + length - 1}', 'Connection': 'keep-alive'}
    for attempt in range(attempts):
        try:
            connection = _connection(parts.netloc, fresh=attempt > 0)
            connection.request('GET', parts.path, headers=headers)
            response = connection.getresponse()
            data = response.read()
            if response.status == 206 and len(data) == length:
                return data
        except (OSError, http.client.HTTPException):
            if attempt == attempts - 1:
                raise
        time.sleep(min(2 ** attempt, 60))
    raise IOError(f'short read from {url} at {start}')


class RemoteTiff:
    def __init__(self, url):
        self.url = url
        head = fetch(url, 0, 16)
        self.endian = '<' if head[:2] == b'II' else '>'
        magic = struct.unpack(self.endian + 'H', head[2:4])[0]
        self.big = magic == 43
        if self.big:
            ifd = struct.unpack(self.endian + 'Q', head[8:16])[0]
            count = struct.unpack(self.endian + 'Q', fetch(url, ifd, 8))[0]
            raw = fetch(url, ifd + 8, count * 20)
            entries = [raw[i * 20:(i + 1) * 20] for i in range(count)]
        else:
            ifd = struct.unpack(self.endian + 'I', head[4:8])[0]
            count = struct.unpack(self.endian + 'H', fetch(url, ifd, 2))[0]
            raw = fetch(url, ifd + 2, count * 12)
            entries = [raw[i * 12:(i + 1) * 12] for i in range(count)]
        self.tags = {}
        for entry in entries:
            self.tags.update([self.parse_entry(entry)])
        tag = lambda key, default=None: self.tags.get(key, [default])
        self.width, self.height = tag(256)[0], tag(257)[0]
        self.bits = tag(258, 8)[0]
        self.bands = tag(277, 1)[0]
        self.planar = tag(284, 1)[0]
        self.rows_per_strip = tag(278, self.height)[0]
        self.format = tag(339, 1)[0]  # 1 unsigned, 2 signed, 3 float
        assert tag(259, 1)[0] == 1, 'compressed TIFFs are not supported'
        assert 322 not in self.tags, 'tiled TIFFs are not supported'
        self.offsets = self.tags[273]
        kind = {1: 'u', 2: 'i', 3: 'f'}[self.format]
        self.dtype = np.dtype(f'{"<" if self.endian == "<" else ">"}{kind}{self.bits // 8}')

    def parse_entry(self, entry):
        e = self.endian
        if self.big:
            tag, kind, count = struct.unpack(e + 'HHQ', entry[:12])
            inline, value = 8, entry[12:20]
        else:
            tag, kind, count = struct.unpack(e + 'HHI', entry[:8])
            inline, value = 4, entry[8:12]
        size = TYPE_SIZES.get(kind, 1) * count
        if size > inline:
            offset = struct.unpack(e + ('Q' if self.big else 'I'), value)[0]
            value = fetch(self.url, offset, size)
        if kind == 2:
            return tag, [value[:size].decode('latin-1')]
        return tag, list(struct.unpack(e + TYPE_FORMATS[kind] * count, value[:size]))

    def row(self, y):
        """Source row y as (width, bands)"""
        sample = self.bits // 8
        within = y % self.rows_per_strip
        strip = y // self.rows_per_strip
        if self.planar == 2:
            per_band = len(self.offsets) // self.bands
            bands = []
            for b in range(self.bands):
                start = self.offsets[b * per_band + strip] + within * self.width * sample
                bands.append(np.frombuffer(fetch(self.url, start, self.width * sample), self.dtype))
            return np.stack(bands, axis=1)
        length = self.width * self.bands * sample
        start = self.offsets[strip] + within * length
        return np.frombuffer(fetch(self.url, start, length), self.dtype).reshape(self.width, self.bands)


def read_reduced(url, width, height, cache_dir, rows_per_output=2, threads=16, nodata=None):
    """(nodata: a sample value left out of the averages; output pixels with no data are NaN)"""
    name = url.rsplit('/', 1)[-1].rsplit('.', 1)[0]
    path = os.path.join(cache_dir, f'{name}_{width}x{height}x{rows_per_output}.npy')
    if os.path.exists(path):
        return np.load(path)
    tiff = RemoteTiff(url)
    print(f'reading {height * rows_per_output} of the {tiff.height} rows ({tiff.width} wide, {tiff.bands} bands, '
          f'{tiff.bits}-bit) of {url}', flush=True)
    edges = np.linspace(0, tiff.width, width + 1).astype(int)

    def reduce_row(y):
        total = np.zeros((width, tiff.bands))
        count = np.zeros((width, tiff.bands))
        for k in range(rows_per_output):
            source = min(tiff.height - 1, int((y + (k + 0.5) / rows_per_output) * tiff.height / height))
            raw = tiff.row(source)
            valid = np.ones(raw.shape) if nodata is None else (raw != nodata).astype(np.float64)
            row = np.where(valid > 0, raw.astype(np.float64), 0.0)
            for values, out in ((row, total), (valid, count)):
                sums = np.concatenate([np.zeros((1, tiff.bands)), np.cumsum(values, axis=0)], axis=0)
                out += sums[edges[1:]] - sums[edges[:-1]]
        with np.errstate(invalid='ignore', divide='ignore'):
            return np.where(count > 0, total / count, np.nan)

    with ThreadPoolExecutor(threads) as pool:
        image = np.stack(list(pool.map(reduce_row, range(height))))
    os.makedirs(cache_dir, exist_ok=True)
    np.save(path, image)
    return image
