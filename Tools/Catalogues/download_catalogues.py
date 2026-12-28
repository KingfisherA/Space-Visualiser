"""Downloads the astronomical catalogues the universe view is built from.

usage: download_catalogues.py [--satellites] [--missing] [output dir]    (default: Data Files/Catalogues)

--satellites downloads only satellites.tle: its orbits are good for a few weeks either side of when
they were fitted, so refresh them often.
--missing downloads only the files that aren't there yet.

The files are saved as published (VizieR tables as tab-separated text, with only the columns used),
and Space Visualiser parses them when it starts (src/SV/Universe/Catalogue.cpp):

  hygdata_v41.csv  HYG database v4.1 (Nash): ~120,000 stars from Hipparcos, Yale and Gliese, with
                   positions in parsecs, magnitudes, colours and names
                   (github.com/astronexus/HYG-Database)
  psrcat.db        ATNF Pulsar Catalogue (Manchester et al. 2005): every known pulsar, magnetar and
                   isolated neutron star, with DM or independent distances
                   (www.atnf.csiro.au/research/pulsar/psrcat)
  hmxb.tsv         Galactic high-mass X-ray binaries (Fortin et al. 2023), Gaia distances
  lmxb.tsv         Galactic low-mass X-ray binaries (Avakyan et al. 2023)
  ungc.tsv         Updated Nearby Galaxy Catalog (Karachentsev et al. 2013): the ~870 galaxies
                   within ~11 Mpc, with measured distances, sizes, inclinations and types
  2mrs.tsv         2MASS Redshift Survey (Huchra et al. 2012): ~44,000 galaxies to ~300 Mpc, with
                   redshifts, sizes, axis ratios and types
  NGC.csv          OpenNGC (Verga et al.): NGC and IC objects, for galaxies' position angles and
                   the common names of galaxies and nebulae (github.com/mattiaverga/OpenNGC)
  pne.tsv          Planetary nebulae with Gaia EDR3 distances to their central stars (Chornay &
                   Walton 2021), and their sizes from HASH
  hii.tsv          WISE catalogue of Galactic H II regions (Anderson et al. 2014), with distances
  snr.tsv          Galactic supernova remnants with distances (Ranasinghe & Leahy 2023)
  clusters.tsv     Open clusters with Gaia DR3 distances (Hunt & Reffert 2023): drawn as clusters
                   of stars, and for the distances of the nebulae lit by them that the other
                   catalogues don't measure (such as the Lagoon and Eagle nebulae)
  globulars.tsv    Galactic globular clusters (Harris 1996, 2010 edition): distances, absolute
                   magnitudes and structure (core and half-light radii, concentration)
  constellations.tsv  The 88 constellations' stick figures and names, converted from d3-celestial
                   (Olaf Frohn, BSD licence; github.com/ofrohn/d3-celestial): a line "F <abbr>" then
                   "<ra> <dec>;..." per polyline (degrees), and a line "N <abbr> <name> <ra> <dec>" for
                   each name and where it is placed
  exoplanets.csv   Every confirmed exoplanet, from the NASA Exoplanet Archive's composite parameters
                   table (pscomppars): orbits, sizes, masses, temperatures and their stars
                   (exoplanetarchive.ipac.caltech.edu)
  smallbodies.csv  Asteroids and trans-Neptunian objects brighter than absolute magnitude 15 from
                   the JPL Small-Body Database (~85,000), with their osculating orbital elements:
                   the asteroid belt, the Trojans and the Kuiper belt (ssd-api.jpl.nasa.gov)
  satellites.tle   Earth satellites' current two-line element sets from CelesTrak: the space
                   stations and the ~150 brightest satellites (celestrak.org)

VizieR tables come from the first of several mirrors that answers. Needs only Python 3.
"""
import io
import os
import sys
import tarfile
import time
import urllib.parse
import urllib.request

VIZIER_MIRRORS = [
    'https://vizier.cfa.harvard.edu/viz-bin/asu-tsv',
    'https://vizier.cds.unistra.fr/viz-bin/asu-tsv',
    'http://vizier.nao.ac.jp/viz-bin/asu-tsv',
]

HYG_URL = 'https://raw.githubusercontent.com/astronexus/HYG-Database/main/hyg/CURRENT/hygdata_v41.csv'
PSRCAT_URL = 'https://www.atnf.csiro.au/research/pulsar/psrcat/downloads/psrcat_pkg.tar.gz'
OPENNGC_URL = 'https://raw.githubusercontent.com/mattiaverga/OpenNGC/master/database_files/NGC.csv'

# Output file: (VizieR table, columns). Each table also gets J2000 positions in decimal degrees
# computed by VizieR (_RAJ2000, _DEJ2000), whatever frame it was published in.
VIZIER_TABLES = {
    'ungc.tsv': ('J/AJ/145/101/catalog', 'Name,a26,b/a,Bmag,TT,Mcl,Dist,A26,i,BMag'),
    '2mrs.tsv': ('J/ApJS/199/26/table3', 'ID,Ktmag,Riso,b/a,type,cz,CAT'),
    'pne.tsv': ('J/A+A/656/A110/tablea1', 'PNG,Name,pnRAdeg,pnDEdeg,pnRad,pnStat,rcomb,Rel'),
    'hii.tsv': ('J/ApJS/212/1/wisecat', 'WISE,Cl,Rad,HIIName,Dist'),
    'snr.tsv': ('J/ApJS/265/53/table1', 'SNR,Size1,Size2,Type,X,Age'),
    'clusters.tsv': ('J/A+A/673/A114/clusters', 'Name,Type,rt,dist50,N,r50pc,logAge50,AV50'),
    'globulars.tsv': ('VII/202/catalog', 'ID,Name,Rsun,MVt,c,Rc,Rh,[Fe/H]'),
    'hmxb.tsv': ('J/A+A/671/A149/tablea', 'ID,Class,Mx,PerSpin,Dist'),
    'lmxb.tsv': ('J/A+A/675/A199/lmxbcat', 'Name,AName,XrayType,Ppulse,MeanDist'),
}

D3_CELESTIAL_URL = 'https://raw.githubusercontent.com/ofrohn/d3-celestial/master/data/'
EXOPLANET_TAP_URL = 'https://exoplanetarchive.ipac.caltech.edu/TAP/sync'
EXOPLANET_COLUMNS = ('pl_name,hostname,hip_name,hd_name,gaia_dr3_id,ra,dec,sy_dist,sy_pnum,pl_orbsmax,pl_orbper,'
                     'pl_orbeccen,pl_orbincl,pl_orblper,pl_tranmid,pl_rade,pl_bmasse,pl_eqt,st_teff,st_rad,st_mass,'
                     'st_lum,disc_year,discoverymethod')
SBDB_QUERY_URL = 'https://ssd-api.jpl.nasa.gov/sbdb_query.api'
# Asteroids (not comets) brighter than this absolute magnitude
SMALL_BODY_MAX_H = 15
SMALL_BODY_FIELDS = 'full_name,a,e,i,om,w,ma,epoch,H,class'

CELESTRAK_GP_URL = 'https://celestrak.org/NORAD/elements/gp.php'
# CelesTrak's groups of satellites: the space stations, and the brightest satellites
SATELLITE_GROUPS = ('stations', 'visual')

TIMEOUT = 120  # Seconds
RETRY_WAITS = (5, 20)  # Seconds before each further attempt at a file


def fetch(url):
    request = urllib.request.Request(url, headers={'User-Agent': 'SpaceVisualiser-catalogues/1.0'})
    with urllib.request.urlopen(request, timeout=TIMEOUT) as response:
        return response.read()


def fetch_vizier(table, columns):
    query = urllib.parse.urlencode({
        '-source': table,
        '-out': columns,
        '-out.add': '_RAJ,_DEJ',
        '-oc.form': 'd',
        '-out.max': 'unlimited',
    })
    errors = []
    for mirror in VIZIER_MIRRORS:
        try:
            data = fetch(f'{mirror}?{query}')
            text = data.decode('utf-8', 'replace')
            if '#INFO\tError' in text or '_RAJ2000' not in text:
                raise RuntimeError('no table in the response')
            return data
        except Exception as error:  # Try the next mirror
            errors.append(f'{mirror}: {error}')
    raise RuntimeError(f'{table} could not be downloaded:\n  ' + '\n  '.join(errors))


def fetch_small_bodies():
    import csv
    import json
    query = urllib.parse.urlencode({
        'fields': SMALL_BODY_FIELDS,
        'sb-kind': 'a',
        'sb-cdata': json.dumps({'AND': [f'H|LT|{SMALL_BODY_MAX_H}']}),
        'full-prec': 'true',
    })
    response = json.loads(fetch(f'{SBDB_QUERY_URL}?{query}'))
    output = io.StringIO()
    writer = csv.writer(output, lineterminator='\n')
    writer.writerow(response['fields'])
    for row in response['data']:
        writer.writerow(['' if value is None else str(value).strip() for value in row])
    return output.getvalue().encode('utf-8')


def fetch_constellations():
    import json
    lines = json.loads(fetch(D3_CELESTIAL_URL + 'constellations.lines.json'))
    names = json.loads(fetch(D3_CELESTIAL_URL + 'constellations.json'))
    output = ['# The constellations\' figures and names (d3-celestial, Olaf Frohn, BSD licence)']
    for feature in lines['features']:
        for polyline in feature['geometry']['coordinates']:
            points = ';'.join(f'{ra % 360.0:.4f} {dec:.4f}' for ra, dec in polyline)
            output.append(f'F\t{feature["id"]}\t{points}')
    for feature in names['features']:
        ra, dec = feature['geometry']['coordinates']
        output.append(f'N\t{feature["id"]}\t{feature["properties"]["name"]}\t{ra % 360.0:.4f}\t{dec:.4f}')
    return ('\n'.join(output) + '\n').encode('utf-8')


def fetch_satellites():
    """The satellites of SATELLITE_GROUPS as one file of element sets (name line and two lines each),
    each satellite once"""
    seen = set()
    output = []
    for group in SATELLITE_GROUPS:
        text = fetch(f'{CELESTRAK_GP_URL}?{urllib.parse.urlencode({"GROUP": group, "FORMAT": "tle"})}')
        lines = [line.rstrip() for line in text.decode('ascii', 'replace').splitlines() if line.strip()]
        for i in range(len(lines) - 2):
            name, line1, line2 = lines[i], lines[i + 1], lines[i + 2]
            if not (line1.startswith('1 ') and line2.startswith('2 ')) or name[:2] in ('1 ', '2 '):
                continue
            number = line1[2:7]
            if number not in seen:
                seen.add(number)
                output += [name.strip(), line1, line2]
    if not output:
        raise RuntimeError('CelesTrak returned no element sets')
    return ('\n'.join(output) + '\n').encode('ascii')


def fetch_exoplanets():
    query = urllib.parse.urlencode({'query': f'select {EXOPLANET_COLUMNS} from pscomppars', 'format': 'csv'})
    return fetch(f'{EXOPLANET_TAP_URL}?{query}')


def save(directory, name, data):
    path = os.path.join(directory, name)
    with open(path + '.part', 'wb') as file:
        file.write(data)
    os.replace(path + '.part', path)
    rows = data.count(b'\n')
    print(f'  {name}: {len(data) / 1e6:.1f} MB, {rows} lines', flush=True)


def fetch_pulsars():
    with tarfile.open(fileobj=io.BytesIO(fetch(PSRCAT_URL)), mode='r:gz') as archive:
        member = next(m for m in archive.getmembers() if m.name.endswith('/psrcat.db'))
        return archive.extractfile(member).read()


# Output file: (what it is, what fetches it)
CATALOGUES = {
    'satellites.tle': ('CelesTrak satellites', fetch_satellites),
    'hygdata_v41.csv': ('HYG stars', lambda: fetch(HYG_URL)),
    'psrcat.db': ('ATNF pulsars', fetch_pulsars),
    'NGC.csv': ('OpenNGC', lambda: fetch(OPENNGC_URL)),
    'constellations.tsv': ('Constellations', fetch_constellations),
    'exoplanets.csv': ('NASA Exoplanet Archive', fetch_exoplanets),
    'smallbodies.csv': ('JPL small bodies', fetch_small_bodies),
    **{name: (f'VizieR {table}', lambda table=table, columns=columns: fetch_vizier(table, columns))
       for name, (table, columns) in VIZIER_TABLES.items()},
}


def download(directory, name):
    """Whether it was downloaded, trying again after a while if a server doesn't answer"""
    title, fetch_catalogue = CATALOGUES[name]
    print(title, flush=True)
    for wait in (*RETRY_WAITS, None):
        try:
            save(directory, name, fetch_catalogue())
            return True
        except Exception as error:
            print(f'  failed: {error}', flush=True)
        if wait is not None:
            print(f'  trying again in {wait} seconds', flush=True)
            time.sleep(wait)
    return False


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    arguments = sys.argv[1:]
    options = [argument for argument in arguments if argument in ('--satellites', '--missing')]
    arguments = [argument for argument in arguments if argument not in options]
    directory = arguments[0] if arguments else os.path.join(root, 'Data Files', 'Catalogues')
    os.makedirs(directory, exist_ok=True)
    print(f'Downloading catalogues to "{directory}"')

    names = ['satellites.tle'] if '--satellites' in options else list(CATALOGUES)
    if '--missing' in options:
        there = lambda path: os.path.isfile(path) and os.path.getsize(path) > 0
        names = [name for name in names if not there(os.path.join(directory, name))]
    failed = [name for name in names if not download(directory, name)]
    if failed:
        sys.exit('Not downloaded: ' + ', '.join(failed) + ' (--missing tries only these again)')
    print('Done')


if __name__ == '__main__':
    main()
