#ifndef SV_RINGS_GLSL
#define SV_RINGS_GLSL

// Planetary ring optics, shared by the ring shader (the rings as seen) and the planet shader (ring
// shadows and ringshine).
//
// Before including, define:
//   RING_MAP                 sampler2D: the ring map (half floats), a radial profile of the rings of
//                            macroscopic particles from the inner to the outer radius (only v = 0.5 is read).
//                            A = opacity seen face on, RGB = the particles' albedo (gamma 2.2)
//                            multiplied by the opacity. See src/SV/Universe/Rings.hpp.
//   TRANSMITTANCE_TEXTURE    the planet's precomputed atmospheric transmittance
// and include Atmosphere/Parameters.glsl (for ATMOSPHERE). The faint dusty rings have a separate
// dust map, sampled by the ring shader (see DustOpticalDepth).
//
// Coordinates are "planet space": centred on the planet, y along its rotation axis (the ring plane
// is y = 0), in units of the equatorial radius. The planet is an oblate spheroid; dividing y by the
// polar ratio ("sphere space") turns it into the unit sphere, where the spherical atmosphere and
// shadow tests are done.

vec3 ToSphereSpace(vec3 p, float polarRatio)
{
    return vec3(p.x, p.y / polarRatio, p.z);
}

vec3 FromSphereSpace(vec3 p, float polarRatio)
{
    return vec3(p.x, p.y * polarRatio, p.z);
}

// Henyey-Greenstein phase function, normalised to an average of 1 over the sphere.
// cosTheta is the cosine of the scattering angle (1 = straight on, forwards).
float HenyeyGreenstein(float cosTheta, float g)
{
    float g2 = g * g;
    return (1.0 - g2) / pow(max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4), 1.5);
}

// Ring particles are of two kinds:
//  - Macroscopic (cm to m) icy bodies, which reflect light back towards the Sun like rough moons.
//  - Micron sized dust, which diffracts light strongly forwards. Dusty, optically thin regions (the
//    D, C and F rings and the Cassini Division) therefore glow when seen against the Sun, while the
//    dense B ring blocks the light and goes dark (as in Cassini's "In Saturn's Shadow" mosaic).
//
// The macroscopic particles scatter as Lambert spheres (full when seen from the Sun's direction,
// crescents at high phase), plus a little light scattered between particles that softens the dark
// crescents. Seen with the Sun behind, the rings brighten sharply: the opposition surge, from the
// particles hiding their own shadows and coherent backscattering (Hapke 2002; Saturn's rings
// brighten by about half in the last few degrees, French et al. 2007).
const float RING_PARTICLE_DIFFUSE = 0.15;
const float RING_SURGE_AMPLITUDE = 0.6;
const float RING_SURGE_WIDTH = 0.03; // tan(phase / 2) at the half width
const float RING_DUST_G = 0.6;
const float RING_DUST_ALBEDO = 0.8;
// Fraction of the dust's scattering in its narrow diffraction peak (the aureole)
const float RING_DUST_AUREOLE = 0.5;

// Phase function of micron sized dust: a broad forward lobe, plus a narrow diffraction peak that
// makes a bright aureole (a hotspot) around the Sun when it shines through the rings. The peak is
// no narrower than the Sun's disc, which it blurs.
float DustPhase(float cosTheta, float sunAngularRadius)
{
    float gAureole = 1.0 - max(2.0 * sunAngularRadius, 0.05);
    return mix(HenyeyGreenstein(cosTheta, RING_DUST_G), HenyeyGreenstein(cosTheta, gAureole), RING_DUST_AUREOLE);
}

// Phase function of the macroscopic particles, normalised to an average of 1 over the sphere.
// cosTheta is the cosine of the scattering angle (as for HenyeyGreenstein).
float ParticlePhase(float cosTheta)
{
    float phaseAngle = min(acos(clamp(-cosTheta, -1.0, 1.0)), PI - 1e-3);
    float lambertSphere = 8.0 / (3.0 * PI) * (sin(phaseAngle) + (PI - phaseAngle) * cos(phaseAngle));
    float surge = 1.0 + RING_SURGE_AMPLITUDE / (1.0 + tan(0.5 * phaseAngle) / RING_SURGE_WIDTH);
    return mix(lambertSphere, 1.0, RING_PARTICLE_DIFFUSE) * surge;
}

// Chandrasekhar's H function for isotropic scattering, per colour channel (Hapke's approximation,
// within 4%)
vec3 ChandrasekharH(float x, vec3 albedo)
{
    return (1.0 + 2.0 * x) / (1.0 + 2.0 * x * sqrt(max(1.0 - albedo, 0.0)));
}

struct RingSample
{
    vec3 albedo;        // Single scattering albedo of the ring particles
    float opticalDepth; // Normal optical depth
    float dustFraction; // Fraction of the optical depth due to dust
};

// radius in equatorial radii. lod is the ring map's mip level (the ring map wraps nothing, so the
// level is chosen by the caller: implicit derivatives are not valid in loops or branches).
RingSample SampleRings(float radius, float innerRadius, float outerRadius, float lod)
{
    float u = (radius - innerRadius) / (outerRadius - innerRadius);
    vec4 texel = textureLod(RING_MAP, vec2(u, 0.5), lod); // Transparent outside the rings

    RingSample ring;
    float opacity = min(texel.a, 0.995);
    ring.opticalDepth = -log(1.0 - opacity);
    // (The map is of half floats, so the albedo holds however thin the ring)
    ring.albedo = min(pow(texel.rgb / max(texel.a, 1e-4), vec3(2.2)), vec3(0.9));
    // Thin rings are dustier than dense ones. Rings of dark particles (Uranus' and Neptune's) are
    // dust poor where they are dense; their dust is in the dust map.
    ring.dustFraction = (0.02 + 0.28 * (1.0 - smoothstep(0.05, 0.6, ring.opticalDepth))) *
                        smoothstep(0.05, 0.3, max(ring.albedo.r, max(ring.albedo.g, ring.albedo.b)));
    return ring;
}

// Bidirectional reflectance of a ring layer as I/F, from scattering in a thin plane parallel slab
// (Chandrasekhar 1960; as used for Saturn's rings by Cuzzi et al.).
//   toSun, toViewer: unit vectors in planet space (the ring normal is +-y)
// Light reaching the viewer on the lit face is diffusely reflected; on the unlit face it is
// diffusely transmitted through the layer. Single scattering is exact for the slab; light
// scattered more than once (which brightens the dense, bright B ring by a third or more) is that
// of a semi-infinite isotropic layer, H(mu) H(mu0) - 1, faded out as the layer thins (as tau^2,
// the chance of a second scattering) and, on the unlit face, as the light diffuses through it.
vec3 RingReflectance(RingSample ring, vec3 toSun, vec3 toViewer, float sunAngularRadius)
{
    float mu0 = max(abs(toSun.y), 1e-3);    // Incidence
    float mu = max(abs(toViewer.y), 1e-3);  // Emission
    float tau = ring.opticalDepth;

    // Scattering angle: 0 when looking towards the Sun through the rings (forward scattering)
    float cosTheta = -dot(toSun, toViewer);
    vec3 particleAlbedo = (1.0 - ring.dustFraction) * ring.albedo;
    vec3 albedoPhase = particleAlbedo * ParticlePhase(cosTheta) +
                       ring.dustFraction * RING_DUST_ALBEDO * DustPhase(cosTheta, sunAngularRadius);

    bool litFace = toSun.y * toViewer.y > 0.0;
    float slab;
    if (litFace)
    {
        slab = mu0 / (mu + mu0) * (1.0 - exp(-tau * (1.0 / mu + 1.0 / mu0)));
    }
    else if (abs(mu - mu0) > 1e-3)
    {
        slab = mu0 / (mu - mu0) * (exp(-tau / mu) - exp(-tau / mu0));
    }
    else
    {
        slab = tau / mu * exp(-tau / mu);
    }

    float thickness = 1.0 - exp(-tau * (1.0 / mu + 1.0 / mu0));
    float multipleShare = thickness * thickness * (litFace ? 1.0 : exp(-tau));
    vec3 multiple = particleAlbedo * mu0 / (mu + mu0) *
                    (ChandrasekharH(mu, particleAlbedo) * ChandrasekharH(mu0, particleAlbedo) - 1.0);
    return 0.25 * (albedoPhase * slab + multiple * multipleShare);
}

// Fraction of light from the planet's Sun-facing side that passes the ring layer, seen at emission
// cosine mu
float RingTransmittance(RingSample ring, float mu)
{
    return exp(-ring.opticalDepth / max(mu, 1e-3));
}

// Transmittance of sunlight past the planet, towards the point p (planet space). Accounts for the
// Sun's angular radius (a soft penumbra) and the planet's atmosphere (which reddens and dims the
// light grazing the limb).
vec3 PlanetShadow(vec3 p, vec3 toSun, float polarRatio, float sunAngularRadius)
{
    vec3 origin = ToSphereSpace(p, polarRatio);
    vec3 direction = normalize(ToSphereSpace(toSun, polarRatio));
    float tClosest = -dot(origin, direction);
    if (tClosest <= 0.0)
        return vec3(1.0); // Moving away from the planet

    // Closest approach of the ray to the planet's centre, in planet radii
    float closest = length(origin + direction * tClosest);
    float penumbra = max(tClosest * tan(sunAngularRadius), 1e-3);
    float visible = smoothstep(1.0 - penumbra, 1.0 + penumbra, closest);

    AtmosphereParameters atmosphere = ATMOSPHERE;
    float topRatio = atmosphere.top_radius / atmosphere.bottom_radius;
    if (closest >= topRatio)
        return vec3(visible);

    // The ray crosses the atmosphere twice (horizontally at its lowest point)
    float r = clamp(closest * atmosphere.bottom_radius, atmosphere.bottom_radius, atmosphere.top_radius);
    vec3 halfTransmittance = GetTransmittanceToTopAtmosphereBoundary(atmosphere, TRANSMITTANCE_TEXTURE, r, 0.0);
    return visible * halfTransmittance * halfTransmittance;
}

// Transmittance of sunlight through the rings onto the point p (planet space)
vec3 RingShadow(vec3 p, vec3 toSun, float innerRadius, float outerRadius, float sunAngularRadius)
{
    float t = -p.y / toSun.y;
    if (t <= 0.0 || abs(toSun.y) < 1e-4)
        return vec3(1.0); // The rings are not between the point and the Sun

    vec3 hit = p + toSun * t;
    float hitRadius = length(hit.xz);
    // Blur by the Sun's size seen through the rings (the shadow's penumbra), and by the pixel's
    // footprint so the fine structure doesn't alias. Called in uniform control flow, for fwidth.
    float blur = max(t * tan(sunAngularRadius), fwidth(hitRadius)) / (outerRadius - innerRadius);
    float lod = log2(max(blur * float(textureSize(RING_MAP, 0).x), 1.0));
    RingSample ring = SampleRings(hitRadius, innerRadius, outerRadius, lod);
    return vec3(RingTransmittance(ring, abs(toSun.y)));
}

// The planet's mean albedo (linear), from its diffuse map's coarsest mip level (a texel of the map's
// mean display colour) and the map's albedo scale. Lights the rings with planetshine.
vec3 GlobeAlbedo(sampler2D diffuseMap, float albedoScale)
{
    return pow(textureLod(diffuseMap, vec2(0.5), 16.0).rgb, vec3(2.2)) * albedoScale;
}

// I/F of the rings at p (planet space, in the ring plane) lit by the planet's day side
// ("Saturnshine"), relative to the solar irradiance. The planet is a Lambert sphere of albedo
// `globeAlbedo`, so its geometric albedo is 2/3 of that; it lights the point with its phase at the
// point. The half of its disc above the ring plane lights the north face and the half below the
// south face, each from the elevation of its centroid (4 / 3 pi of the disc's angular radius).
// This is most of the light on the unlit face near the planet, and on rings in the planet's shadow.
vec3 PlanetshineReflectance(RingSample ring, vec3 p, vec3 toSun, vec3 toViewer, vec3 globeAlbedo)
{
    float d = max(length(p), 1.0);
    vec3 outwards = p / d;
    float phaseAngle = acos(clamp(dot(toSun, outwards), -1.0, 1.0));
    float phase = (sin(phaseAngle) + (PI - phaseAngle) * cos(phaseAngle)) / PI;
    vec3 irradiance = (2.0 / 3.0) * globeAlbedo * phase / (d * d);

    float discRadius = asin(1.0 / d);
    float elevation = tan(4.0 / (3.0 * PI) * discRadius);
    vec3 fromAbove = normalize(vec3(-outwards.x, elevation, -outwards.z));
    vec3 fromBelow = normalize(vec3(-outwards.x, -elevation, -outwards.z));
    // (The disc's size, rather than the Sun's, blurs the dust's forward peak, up to its broad lobe)
    float sourceRadius = min(discRadius, 0.25);
    return 0.5 * irradiance * (RingReflectance(ring, fromAbove, toViewer, sourceRadius) +
                               RingReflectance(ring, fromBelow, toViewer, sourceRadius));
}

// The light the main rings at p (planet space) send towards the viewer: rgb = radiance (in the
// units ToneMap expects), a = opacity. `sunlight` is the sunlight reaching p past the planet
// (PlanetShadow).
vec4 RingLight(RingSample ring, vec3 p, vec3 toSun, vec3 toViewer, float sunAngularRadius, vec3 sunlight, vec3 globeAlbedo)
{
    vec3 reflectance = RingReflectance(ring, toSun, toViewer, sunAngularRadius) * sunlight +
                       PlanetshineReflectance(ring, p, toSun, toViewer, globeAlbedo);
    vec3 radiance = reflectance * ATMOSPHERE.solar_irradiance / PI;
    return vec4(radiance, 1.0 - RingTransmittance(ring, abs(toViewer.y)));
}

// The ray from the camera through `point` (both in planet space), camera + s (point - camera),
// against the planet (the unit sphere in sphere space). s is unchanged by squashing to sphere space,
// so the ring shader (point on the rings, s = 1) and the planet shader agree on what is in front.
//   sGround: where the ray reaches the ground, or (if it misses) its closest approach
//   closest: the closest approach to the planet's centre, in radii (in sphere space)
void GlobeRay(vec3 camera, vec3 point, float polarRatio, out float sGround, out float closest)
{
    vec3 origin = ToSphereSpace(camera, polarRatio);
    vec3 along = ToSphereSpace(point - camera, polarRatio);
    float a = max(dot(along, along), 1e-20);
    float b = dot(origin, along);
    float sClosest = -b / a;
    closest = length(origin + along * sClosest);
    float halfChord2 = (1.0 - closest * closest) / a;
    sGround = halfChord2 >= 0.0 ? sClosest - sqrt(halfChord2) : sClosest;
}

// The share of a pixel covered by the planet's ground, from the ray's closest approach and its
// change across the pixel (fwidth, taken in uniform control flow), so the limb is antialiased
float GroundCoverage(float sGround, float closest, float closestWidth)
{
    if (sGround <= 0.0)
        return 0.0; // Behind the camera
    return clamp((1.0 - closest) / max(closestWidth, 1e-7) + 0.5, 0.0, 1.0);
}

// Random numbers in [0, 1) from integers (Hugo Elias' hash)
float RingHash(int n)
{
    uint x = uint(n);
    x = (x << 13u) ^ x;
    x = x * (x * x * 15731u + 789221u) + 1376312589u;
    return float(x & 0x7fffffffu) / 2147483647.0;
}

// Smooth 1D value noise in [-1, 1]
float RingNoise(float x)
{
    float cell = floor(x);
    float t = x - cell;
    t = t * t * (3.0 - 2.0 * t);
    int i = int(cell);
    return mix(RingHash(i), RingHash(i + 1), t) * 2.0 - 1.0;
}

// The rings' structure finer than the ring map's texels (`texelWidth`, radii), which Cassini saw at
// every scale down to a few hundred metres: a factor on the optical depth, 1 on average. Each octave
// fades in only where it is resolved (`pixelWidth` is a pixel's radial footprint), so it doesn't
// shimmer, and where the map's own detail has run out.
float RingFineStructure(float radius, float texelWidth, float pixelWidth)
{
    const float AMPLITUDE = 0.45;
    float frequency = 0.5 / texelWidth; // Cycles per radius
    float amplitude = AMPLITUDE;
    float logDepth = 0.0;
    float variance = 0.0;
    for (int i = 0; i < 5; i++)
    {
        float resolved = 1.0 - smoothstep(0.3, 0.8, frequency * pixelWidth);
        if (resolved <= 0.0)
            break;
        float weight = amplitude * resolved;
        logDepth += weight * RingNoise(radius * frequency + float(i) * 37.1);
        variance += weight * weight;
        frequency *= 2.3;
        amplitude *= 0.7;
    }
    // (Value noise has a variance of about 0.2; this keeps the mean optical depth)
    return exp(logDepth - 0.5 * 0.2 * variance);
}

// Irradiance on the point p (planet space, surface normal `normal`) from sunlight scattered by the
// rings ("ringshine"), relative to the solar irradiance. This lights the night side.
vec3 RingshineIrradiance(vec3 p, vec3 normal, vec3 toSun, float innerRadius, float outerRadius,
                         float polarRatio, float sunAngularRadius)
{
    const int RADIAL_SAMPLES = 4;
    const int AZIMUTH_SAMPLES = 12;
    // A coarse mip: each sample stands for a wide band of the rings
    float lod = log2(float(textureSize(RING_MAP, 0).x) / float(RADIAL_SAMPLES));

    float width = outerRadius - innerRadius;
    vec3 irradiance = vec3(0.0);
    for (int i = 0; i < RADIAL_SAMPLES; i++)
    {
        float radius = innerRadius + (float(i) + 0.5) / float(RADIAL_SAMPLES) * width;
        RingSample ring = SampleRings(radius, innerRadius, outerRadius, lod);
        float area = 2.0 * PI * radius / float(AZIMUTH_SAMPLES) * width / float(RADIAL_SAMPLES);
        for (int j = 0; j < AZIMUTH_SAMPLES; j++)
        {
            float angle = (float(j) + 0.5) / float(AZIMUTH_SAMPLES) * 2.0 * PI;
            vec3 ringPoint = vec3(cos(angle), 0.0, sin(angle)) * radius;
            vec3 toRing = ringPoint - p;
            float distance2 = dot(toRing, toRing);
            toRing *= inversesqrt(distance2);

            // Below the horizon (this also hides the rings behind the planet)
            float cosSurface = dot(normal, toRing);
            if (cosSurface <= 0.0)
                continue;

            vec3 radiance = RingReflectance(ring, toSun, -toRing, sunAngularRadius) *
                            PlanetShadow(ringPoint, toSun, polarRatio, sunAngularRadius);
            irradiance += radiance * cosSurface * abs(toRing.y) * area / distance2;
        }
    }
    // I/F is radiance relative to solar irradiance / pi
    return irradiance / PI;
}

// The dust map's optical depths are in this unit (mirrors SV::Rings::DUST_DEPTH_UNIT)
const float DUST_DEPTH_UNIT = 1e-5;
// The gain exaggerates the faint dusty rings only up to about this optical depth
const float DUST_GAIN_LIMIT = 0.02;

// Normal optical depth per colour channel of the dust (a texel of the dust map), exaggerated by
// `gain` while faint (the optical depths of the dusty rings are about 1e-5, hundreds of times
// fainter than the main rings even against the Sun). Rings already denser than the limit keep their
// true optical depth.
vec3 DustOpticalDepth(vec3 texel, float gain)
{
    vec3 opticalDepth = texel * DUST_DEPTH_UNIT;
    vec3 exaggerated = opticalDepth * gain / (1.0 + opticalDepth * gain / DUST_GAIN_LIMIT);
    return max(opticalDepth, exaggerated);
}

// I/F of an optically thin layer of dust (either face), for a normal optical depth per channel
vec3 DustReflectance(vec3 opticalDepth, vec3 toSun, vec3 toViewer, float sunAngularRadius)
{
    // The dusty rings are hundreds to thousands of km thick (Saturn's E ring and Jupiter's halo
    // more than that), which limits the path through them when seen edge on
    float mu = max(abs(toViewer.y), 0.05);
    return RING_DUST_ALBEDO * DustPhase(-dot(toSun, toViewer), sunAngularRadius) * opticalDepth / (4.0 * mu);
}

#endif // SV_RINGS_GLSL
