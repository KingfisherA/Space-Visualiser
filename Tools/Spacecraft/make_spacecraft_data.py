"""Generates src/SV/Universe/SpacecraftData.cpp: the paths of spacecraft through the solar system.

usage: make_spacecraft_data.py <cache dir> <output .cpp>

1. Asks JPL Horizons (ssd.jpl.nasa.gov/api/horizons.api) for each spacecraft's heliocentric
   position and velocity (ecliptic J2000, AU and AU/day) every day of its mission, as far as
   Horizons has it (its range is taken from Horizons' error if the dates asked for are outside it).
   Responses are cached.
2. Where a day's samples don't follow the path closely enough (a cubic Hermite curve through the
   days either side misses the sample by more than TOLERANCE_KM: planetary flybys and orbits), asks
   for samples every hour there, then every five minutes, then every minute.
3. Near each planet, moves the path by the error of the app's own position for the planet (its
   system's barycentre from Standish's elements, as src/SV/Universe/SolarSystem.cpp places it, less
   JPL's true barycentre), fully within CORRECTION_NEAR of the planet and fading out by
   CORRECTION_FAR. The app's planets are off by up to 0.5 million km (Neptune in 1989), so without
   this Voyager 2 would miss the Neptune that is drawn by 15 of its radii.
4. Thins the samples to those the app needs: the fewest from which Hermite interpolation (as
   Spacecraft.cpp does) gives every sample to within TOLERANCE_KM.
5. Writes them to the .cpp, with each spacecraft's facts.

Needs only Python 3.
"""
import json
import math
import os
import re
import sys
import time
import urllib.parse
import urllib.request

KM_PER_AU = 149597870.7
TOLERANCE_KM = 300.0
J2000_JD = 2451545.0
TT_MINUS_UTC_DAYS = 69.184 / 86400.0
# Finer steps (days) tried where the daily samples don't follow the path
REFINEMENTS = [1.0 / 24.0, 5.0 / 1440.0, 1.0 / 1440.0]

# NAIF id, name, the dates asked for (Horizons narrows them to what it has), mass at launch (kg),
# size (m, its largest dimension), and a description
SPACECRAFT = [
    ('-31', 'Voyager 1', '1977-09-06', '2050-01-01', 825.5, 3.7,
     'Launched in 1977, it flew past Jupiter and Saturn (and Titan) and in 2012 became the first '
     'spacecraft to leave the heliosphere for interstellar space. The most distant human-made object.'),
    ('-32', 'Voyager 2', '1977-08-21', '2050-01-01', 825.5, 3.7,
     'Launched in 1977: the only spacecraft to visit Uranus (1986) and Neptune (1989), after Jupiter '
     'and Saturn. It reached interstellar space in 2018.'),
    ('-23', 'Pioneer 10', '1972-03-04', '2050-01-01', 258.0, 2.7,
     'The first spacecraft to cross the asteroid belt and fly past Jupiter (1973). Contact was lost in '
     '2003; it carries a plaque for anyone who finds it.'),
    ('-24', 'Pioneer 11', '1973-04-07', '2050-01-01', 259.0, 2.7,
     'The first spacecraft to fly past Saturn (1979), after Jupiter. Contact was lost in 1995.'),
    ('-98', 'New Horizons', '2006-01-20', '2050-01-01', 478.0, 2.7,
     'The first visit to Pluto and Charon (July 2015), then to the Kuiper belt object Arrokoth (2019), '
     'the most distant world yet explored up close.'),
    ('-82', 'Cassini', '1997-10-16', '2017-09-15', 5712.0, 6.8,
     'Thirteen years orbiting Saturn (2004 to 2017), with the Huygens probe landed on Titan in 2005. '
     'It ended by diving into Saturn.'),
    ('-61', 'Juno', '2011-08-06', '2050-01-01', 3625.0, 20.0,
     'In a long polar orbit around Jupiter since 2016, mapping its gravity, magnetic field and deep '
     'atmosphere, and flying past its large moons.'),
    ('-96', 'Parker Solar Probe', '2018-08-13', '2050-01-01', 685.0, 3.0,
     'Flying through the Sun\'s corona: the closest any spacecraft has come to the Sun (6.2 million km '
     'from its surface) and the fastest, at 690,000 km/h.'),
    ('-170', 'James Webb Space Telescope', '2021-12-26', '2050-01-01', 6161.0, 21.2,
     'The largest space telescope, in a halo orbit around the Sun-Earth L2 point, 1.5 million km from '
     'Earth, seeing in the infrared.'),
]

# Standish's table 1 (1800 to 2050), as SolarSystem.cpp has it: a (AU), e, I, L, long. peri., long. node
# (degrees), each with its rate per Julian century. Earth's is the Earth-Moon barycentre.
ELEMENTS = {
    '1': [0.38709927, 0.00000037, 0.20563593, 0.00001906, 7.00497902, -0.00594749, 252.25032350, 149472.67411175, 77.45779628, 0.16047689, 48.33076593, -0.12534081],
    '2': [0.72333566, 0.00000390, 0.00677672, -0.00004107, 3.39467605, -0.00078890, 181.97909950, 58517.81538729, 131.60246718, 0.00268329, 76.67984255, -0.27769418],
    '3': [1.00000261, 0.00000562, 0.01671123, -0.00004392, -0.00001531, -0.01294668, 100.46457166, 35999.37244981, 102.93768193, 0.32327364, 0.0, 0.0],
    '4': [1.52371034, 0.00001847, 0.09339410, 0.00007882, 1.84969142, -0.00813131, -4.55343205, 19140.30268499, -23.94362959, 0.44441088, 49.55953891, -0.29257343],
    '5': [5.20288700, -0.00011607, 0.04838624, -0.00013253, 1.30439695, -0.00183714, 34.39644051, 3034.74612775, 14.72847983, 0.21252668, 100.47390909, 0.20469106],
    '6': [9.53667594, -0.00125060, 0.05386179, -0.00050991, 2.48599187, 0.00193609, 49.95424423, 1222.49362201, 92.59887831, -0.41897216, 113.66242448, -0.28867794],
    '7': [19.18916464, -0.00196176, 0.04725744, -0.00004397, 0.77263783, -0.00242939, 313.23810451, 428.48202785, 170.95427630, 0.40805281, 74.01692503, 0.04240589],
    '8': [30.06992276, 0.00026291, 0.00859048, 0.00005105, 1.77004347, 0.00035372, -55.12002969, 218.45945325, 44.96476227, -0.32241464, 131.78422574, -0.00508664],
    '9': [39.48211675, -0.00031596, 0.24882730, 0.00005170, 17.14001206, 0.00004818, 238.92903833, 145.20780515, 224.06891629, -0.04062942, 110.30393684, -0.01183482],
}
# Within CORRECTION_NEAR of a planet's barycentre (AU) a path is moved by all of the app's error for it,
# fading to none by CORRECTION_FAR: wide for the giants, whose moons spacecraft tour
CORRECTION_NEAR = {'1': 0.003, '2': 0.005, '3': 0.005, '4': 0.005, '5': 0.05, '6': 0.05, '7': 0.02, '8': 0.02, '9': 0.002}
CORRECTION_FAR = {k: 8.0 * v for k, v in CORRECTION_NEAR.items()}
DEG = math.pi / 180

MONTHS = {m: i + 1 for i, m in enumerate(['JAN', 'FEB', 'MAR', 'APR', 'MAY', 'JUN', 'JUL', 'AUG', 'SEP', 'OCT', 'NOV', 'DEC'])}


def get(query, path):
    if os.path.exists(path) and os.path.getsize(path) > 0:
        return open(path).read()
    url = 'https://ssd.jpl.nasa.gov/api/horizons.api?' + urllib.parse.urlencode(query)
    for attempt in range(5):
        try:
            data = json.loads(urllib.request.urlopen(url, timeout=300).read().decode())
            text = data.get('result', '') + data.get('error', '')
            os.makedirs(os.path.dirname(path), exist_ok=True)
            open(path, 'w').write(text)
            return text
        except Exception as error:
            print('retrying', url[:120], error, flush=True)
            time.sleep(5 * (attempt + 1))
    raise RuntimeError('could not download ' + url)


def horizons_time(jd):
    return "'JD%.6f'" % jd


def jd_of(date):
    """Julian day (TDB, near enough) of YYYY-MM-DD at 00:00."""
    y, m, d = (int(x) for x in date.split('-'))
    a = (14 - m) // 12
    y2, m2 = y + 4800 - a, m + 12 * a - 3
    jdn = d + (153 * m2 + 2) // 5 + 365 * y2 + y2 // 4 - y2 // 100 + y2 // 400 - 32045
    return jdn - 0.5


def vectors(code, start_jd, stop_jd, step_days, cache):
    """Samples (jd, x, y, z, vx, vy, vz) from start to stop, or the range Horizons has instead."""
    step = '%d m' % max(1, round(step_days * 1440)) if step_days < 1.0 else '%d d' % round(step_days)
    query = {'format': 'json', 'COMMAND': f"'{code}'", 'OBJ_DATA': 'NO', 'MAKE_EPHEM': 'YES', 'EPHEM_TYPE': 'VECTORS',
             'CENTER': "'500@10'", 'START_TIME': horizons_time(start_jd), 'STOP_TIME': horizons_time(stop_jd),
             'STEP_SIZE': f"'{step}'", 'REF_PLANE': 'ECLIPTIC', 'REF_SYSTEM': 'J2000', 'VEC_TABLE': '2',
             'OUT_UNITS': 'AU-D', 'CSV_FORMAT': 'YES', 'VEC_LABELS': 'NO'}
    name = '%s_%.4f_%.4f_%s.txt' % (code, start_jd, stop_jd, step.replace(' ', ''))
    text = get(query, os.path.join(cache, name))
    if '$$SOE' not in text:
        return None, text
    rows = []
    for line in text.split('$$SOE')[1].split('$$EOE')[0].strip().splitlines():
        fields = [f.strip() for f in line.split(',')]
        rows.append((float(fields[0]), *(float(f) for f in fields[2:8])))
    return rows, text


def available_range(text):
    """The dates Horizons says it has, from its error: (after, before) as Julian days, either None."""
    def parse(match):
        y, mon, d = match.group(1), match.group(2), match.group(3)
        return jd_of('%s-%02d-%s' % (y, MONTHS[mon.upper()], d)) + 1.0
    first = re.search(r'prior to A\.D\. (\d{4})-([A-Za-z]{3})-(\d{2})', text)
    last = re.search(r'after A\.D\. (\d{4})-([A-Za-z]{3})-(\d{2})', text)
    return (parse(first) if first else None, parse(last) - 2.0 if last else None)


def standish(body, jd):
    """Heliocentric ecliptic J2000 position (AU) from Standish's elements, as the app computes it."""
    e_ = ELEMENTS[body]
    T = (jd - J2000_JD) / 36525.0
    a, e, inc, L, peri, node = (e_[2 * k] + e_[2 * k + 1] * T for k in range(6))
    M = math.remainder(L - peri, 360.0) * DEG
    w = (peri - node) * DEG
    inc, node = inc * DEG, node * DEG
    E = M + e * math.sin(M)
    for _ in range(10):
        E -= (E - e * math.sin(E) - M) / (1 - e * math.cos(E))
    x, y = a * (math.cos(E) - e), a * math.sqrt(1 - e * e) * math.sin(E)
    cw, sw, cn, sn, ci, si = math.cos(w), math.sin(w), math.cos(node), math.sin(node), math.cos(inc), math.sin(inc)
    return [(cw * cn - sw * sn * ci) * x + (-sw * cn - cw * sn * ci) * y,
            (cw * sn + sw * cn * ci) * x + (-sw * sn + cw * cn * ci) * y,
            (sw * si) * x + (cw * si) * y]


def smoothstep(edge0, edge1, x):
    t = min(max((x - edge0) / (edge1 - edge0), 0.0), 1.0)
    return t * t * (3 - 2 * t)


class Barycentres:
    """The planets' true barycentres (JPL), daily over a span, interpolated."""

    def __init__(self, start_jd, stop_jd, cache):
        self.rows = {}
        for body in ELEMENTS:
            rows, text = vectors(body, start_jd - 2, stop_jd + 2, 1.0, cache)
            if rows is None:
                raise RuntimeError(f'Horizons has no vectors for barycentre {body}:\n{text[-400:]}')
            self.rows[body] = rows

    def at(self, body, jd):
        rows = self.rows[body]
        i = min(max(int(jd - rows[0][0]), 0), len(rows) - 2)
        return hermite(rows[i], rows[i + 1], jd)


def correction(barycentres, position, jd):
    """How far the app's planets are off near this point of a path (AU): weighted by nearness."""
    total = [0.0, 0.0, 0.0]
    for body in ELEMENTS:
        true = barycentres.at(body, jd)
        distance = math.dist(position, true)
        weight = 1.0 - smoothstep(CORRECTION_NEAR[body], CORRECTION_FAR[body], distance)
        if weight <= 0.0:
            continue
        app = standish(body, jd)
        for i in range(3):
            total[i] += weight * (app[i] - true[i])
    return total


def corrected(rows, barycentres):
    """The samples moved by the app's planets' errors near them (velocities by the correction's rate)."""
    out = []
    h = 1.0 / 1440.0  # A minute
    for r in rows:
        p, v = list(r[1:4]), list(r[4:7])
        c = correction(barycentres, p, r[0])
        if c == [0.0, 0.0, 0.0]:
            out.append(r)
            continue
        before = correction(barycentres, [p[i] - v[i] * h for i in range(3)], r[0] - h)
        after = correction(barycentres, [p[i] + v[i] * h for i in range(3)], r[0] + h)
        out.append((r[0], *(p[i] + c[i] for i in range(3)), *(v[i] + (after[i] - before[i]) / (2 * h) for i in range(3))))
    return out


def hermite(a, b, t):
    """Position at time t between samples a and b (cubic Hermite on positions and velocities)."""
    h = b[0] - a[0]
    s = (t - a[0]) / h
    h00, h10, h01, h11 = 2 * s**3 - 3 * s**2 + 1, s**3 - 2 * s**2 + s, -2 * s**3 + 3 * s**2, s**3 - s**2
    return [h00 * a[1 + i] + h10 * h * a[4 + i] + h01 * b[1 + i] + h11 * h * b[4 + i] for i in range(3)]


def error_km(a, b, sample):
    p = hermite(a, b, sample[0])
    return math.dist(p, sample[1:4]) * KM_PER_AU


def fetch(code, start, stop, cache):
    start_jd, stop_jd = jd_of(start), jd_of(stop)
    rows, text = vectors(code, start_jd, stop_jd, 1.0, cache)
    if rows is None:
        first, last = available_range(text)
        start_jd = max(start_jd, first) if first else start_jd
        stop_jd = min(stop_jd, last) if last else stop_jd
        rows, text = vectors(code, start_jd, stop_jd, 1.0, cache)
        if rows is None:
            raise RuntimeError(f'Horizons has no vectors for {code}:\n{text[-800:]}')

    # Refine where the daily samples bend too sharply to follow
    for step in REFINEMENTS:
        bad = [i for i in range(1, len(rows) - 1) if error_km(rows[i - 1], rows[i + 1], rows[i]) > TOLERANCE_KM]
        if not bad:
            break
        windows = []
        for i in bad:
            lo, hi = rows[max(i - 2, 0)][0], rows[min(i + 2, len(rows) - 1)][0]
            if windows and lo <= windows[-1][1]:
                windows[-1][1] = max(windows[-1][1], hi)
            else:
                windows.append([lo, hi])
        print(f'  {len(windows)} windows refined to {step * 1440:.0f} min', flush=True)
        extra = []
        for lo, hi in windows:
            fine, _ = vectors(code, lo, hi, step, cache)
            if fine:
                extra += fine
        merged = {round(r[0], 7): r for r in rows}
        for r in extra:
            merged[round(r[0], 7)] = r
        rows = [merged[k] for k in sorted(merged)]
    return rows


def thin(rows):
    """The fewest samples from which Hermite interpolation gives every one within the tolerance."""
    kept = [rows[0]]
    i = 0
    while i < len(rows) - 1:
        # The furthest j such that every sample between i and j is followed: grow by doubling, then
        # back off to the last that works
        def works(j):
            return all(error_km(rows[i], rows[j], rows[k]) <= TOLERANCE_KM for k in range(i + 1, j))
        step = 1
        j = i + 1
        while j + step < len(rows) and works(j + step):
            j += step
            step *= 2
        while step > 1:
            step //= 2
            if j + step < len(rows) and works(j + step):
                j += step
        kept.append(rows[j])
        i = j
    return kept


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    cache, output = sys.argv[1], sys.argv[2]
    arrays, entries = [], []
    for code, name, start, stop, mass, size, description in SPACECRAFT:
        print(name, flush=True)
        rows = fetch(code, start, stop, os.path.join(cache, 'horizons'))
        rows = corrected(rows, Barycentres(rows[0][0], rows[-1][0], os.path.join(cache, 'horizons')))
        kept = thin(rows)
        print(f'  {len(rows)} samples, {len(kept)} kept', flush=True)
        ident = re.sub(r'[^A-Z0-9]+', '_', name.upper()).strip('_')
        lines = [f'\t\tconst SpacecraftSample {ident}[] = {{']
        for r in kept:
            days = r[0] - J2000_JD - TT_MINUS_UTC_DAYS
            lines.append('\t\t\t{ %.6f, %.11g, %.11g, %.11g, %.11g, %.11g, %.11g },' % (days, *r[1:7]))
        lines.append('\t\t};')
        arrays.append('\n'.join(lines))
        escaped = description.replace('"', '\\"')
        entries.append(f'\t\t\t{{ "{name}", "{escaped}", {mass}, {size}, {ident}, std::size({ident}) }},')

    text = f'''// Generated by Tools/Spacecraft/make_spacecraft_data.py from JPL Horizons: do not edit.
// Heliocentric positions (AU) and velocities (AU/day), ecliptic J2000, at times in days since
// J2000.0 (UTC), thinned to those cubic Hermite interpolation follows to within {TOLERANCE_KM:.0f} km.
// Near the planets they are moved by the errors of the app's positions for the planets (Standish's
// elements), so flybys pass the planets as drawn.
#include "SpacecraftData.hpp"

#include <iterator>

namespace SV::Universe
{{
	namespace
	{{
{chr(10).join(arrays)}
	}}

	const std::vector<SpacecraftData>& GetSpacecraftData()
	{{
		static const std::vector<SpacecraftData> spacecraft = {{
{chr(10).join(entries)}
		}};
		return spacecraft;
	}}
}}
'''
    open(output, 'w').write(text)
    print('wrote', output)


if __name__ == '__main__':
    main()
