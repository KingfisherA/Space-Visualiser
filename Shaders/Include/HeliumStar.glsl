#ifndef SV_HELIUM_STAR_GLSL
#define SV_HELIUM_STAR_GLSL

#include "Maths/NoiseFunction.glsl"
#include "SolarActivity.glsl"
#include "StylisedStar.glsl"

// The star as SOHO's EIT images the Sun in the light of ionised helium (He II, 30.4 nm): the upper
// chromosphere and transition region, at 60,000 to 80,000 K. Not in that instrument's fixed orange
// false colour, but in the star's own (HeliumRamp), so the Sun is nearly white.
//
//  - The surface (Star.frag): a mottled disc (the chromospheric network, bright grains
//    around darker cells), crossed by dark winding filament channels, with active regions that
//    glow yellow to white in clumps, and flares whiter still.
//  - Over the limb (Corona.frag, laid over the stylised corona): a ragged fringe of spicules, a
//    soft red glow, hedgerow prominences where the disc's filaments cross the limb, and the
//    occasional huge eruptive prominence: a stranded arch a third of a stellar radius high.
//
// Colours are display values (0 to 1). Positions are unit vectors in the star's model space (y is
// its rotation axis), so everything turns with the star, and time is uFrame.times.y.

// Time scales, in units of uFrame.times.y
const float HELIUM_CHURN_RATE = 1.2;
const float HELIUM_SPICULE_RATE = 14.0;
const float HELIUM_PROMINENCE_RATE = 2.0;

// The network's grains: base spatial frequency (on the unit sphere), octaves, and the mean each
// fades to when it shrinks under a pixel
const float HELIUM_GRAIN_FREQUENCY = 24.0;
const int HELIUM_GRAIN_OCTAVES = 3;
const float HELIUM_GRAIN_MEAN = 0.42;

// Eruptive prominences: sites on a grid of this many cells per stellar radius over model space
// (as the flares' sites, SolarActivity.glsl), each raising an arch for a cycle
const float HELIUM_ERUPTION_CELLS = 2.0;
const float HELIUM_ERUPTION_RATE = 0.12;  // Cycles per unit of time
const float HELIUM_ERUPTION_CHANCE = 0.5; // Of a site staying quiet for a cycle
// An arch is seen while its site is within this of the plane of the sky through the star's centre
// (stellar radii), and is at most this wide (half its span along the limb). Together under half a
// cell, so the 2 x 2 x 2 cells around a point hold every arch that reaches it.
const float HELIUM_ERUPTION_DEPTH = 0.2;
const float HELIUM_ERUPTION_SPAN = 0.13;
// The tallest arch (stellar radii above the limb)
const float HELIUM_ERUPTION_HEIGHT = 0.36;

// The colour table follows the star's temperature, through its stylised colour (StylisedColour in
// StylisedStar.glsl: white for the Sun, bluer for hotter stars, orange to red for cooler ones). The
// darker the gas the cooler it is drawn, reddened by up to HELIUM_REDDENING (per channel, at full
// strength), so the Sun is a pale disc with warm, dusky channels, and a cool star the deep orange of
// the false colour images.
const vec3 HELIUM_REDDENING = vec3(1.0, 0.62, 0.34);

// The star's colour reddened by `amount` (0 none, 1 HELIUM_REDDENING)
vec3 HeliumWarm(vec3 colour, float amount)
{
    return colour * pow(HELIUM_REDDENING, vec3(amount));
}

// Maps a brightness (0 dark, 0.5 the disc's body, 1 bright grains, 2.3 and over white) to a colour.
// `colour` is the star's stylised colour.
vec3 HeliumRamp(vec3 colour, float brightness)
{
    // Dark channels, the disc's body, the bright grains, hot plage, and white
    vec3 deep = HeliumWarm(colour, 1.6) * 0.3;
    vec3 body = HeliumWarm(colour, 0.45) * 0.84;
    vec3 bright = HeliumWarm(colour, 0.15);
    vec3 hot = mix(colour, vec3(1.0), 0.5);

    vec3 c = mix(deep, body, smoothstep(0.0, 0.5, brightness));
    c = mix(c, bright, smoothstep(0.45, 0.95, brightness));
    c = mix(c, hot, smoothstep(0.9, 1.5, brightness));
    return mix(c, vec3(1.0), smoothstep(1.4, 2.3, brightness));
}

// The surface at p (a unit vector in model space), seen at mu (the cosine of the angle from the
// line of sight to the normal), as a display colour. `footprint` is a pixel on the unit sphere.
vec3 HeliumSurface(vec3 p, float mu, vec3 colour, float time, float flareActivity, float footprint)
{
    float churn = time * HELIUM_CHURN_RATE;

    // The surface flows in broad eddies: warp everything below by a slowly turning field
    vec3 warp = vec3(snoise(vec4(p * 2.5, churn * 0.3)), snoise(vec4(p * 2.5 + 17.0, churn * 0.3)),
                     snoise(vec4(p * 2.5 + 31.0, churn * 0.3)));
    vec3 q = p + 0.06 * warp;

    // Broad swells in brightness
    float broad = noise(vec4(q * 3.0 + 5.0, churn * 0.25), 3, 1.0, 0.55);

    // The network: bright grains crowding around darker cells, at several scales. Each octave
    // fades to its mean as it shrinks under a pixel.
    float grains = 0.0;
    float frequency = HELIUM_GRAIN_FREQUENCY;
    float amplitude = 0.5;
    vec3 g = q;
    for (int i = 0; i < HELIUM_GRAIN_OCTAVES; i++)
    {
        float n = snoise(vec4(g * frequency + float(i) * 7.3, churn * (1.0 + 0.7 * float(i))));
        float grain = smoothstep(-0.15, 0.75, n);
        grains += mix(HELIUM_GRAIN_MEAN, grain, StylisedResolved(frequency, footprint)) * amplitude;
        g += warp.yzx * (0.2 / frequency) * n;
        frequency *= 2.2;
        amplitude *= 0.62;
    }

    // Dark channels: the filaments (prominences as they cross the limb, SolarActivity.glsl), and
    // broader winding lanes and patches of cooler, absorbing gas
    float lanes = smoothstep(0.8, 0.96, StylisedRidge(vec4(q * 2.4 + 50.0, churn * 0.08))) *
                  smoothstep(-0.25, 0.3, snoise(vec4(q * 1.4 + 60.0, churn * 0.06)));
    float patches = smoothstep(0.4, 0.85, noise(vec4(q * 2.2 + 80.0, churn * 0.1), 3, 1.0, 0.55));
    float dark = max(max(Filaments(p, time, 0.05), 0.85 * lanes), 0.6 * patches);
    // Their edges are frayed by the grains
    dark *= 0.75 + 0.5 * grains;

    // Active regions: yellow plage in clumps, with white cores
    float activityNoise = ActivityNoise(p, time);
    float plage = smoothstep(0.08, 0.36, activityNoise);
    float core = smoothstep(0.26, 0.6, activityNoise);
    float clumps = 0.5 + 0.5 * noise(vec4(q * 13.0 + 9.0, churn * 0.6), 3, 1.0, 0.55);
    clumps = mix(0.5, clumps, StylisedResolved(26.0, footprint));
    float threads = pow(StylisedRidge(vec4(q * 30.0 + 3.0, churn)), 5.0) * StylisedResolved(60.0, footprint);

    float brightness = 0.4 + 0.2 * broad + 0.66 * grains;
    brightness *= 1.0 - 0.5 * clamp(dark, 0.0, 1.0) * (1.0 - plage);
    brightness += plage * (0.15 + 0.75 * clumps * clumps) + core * (0.5 + 1.6 * clumps + 0.8 * threads);

    // Flares: a white glow over the active region, threaded by bright ribbons
    if (flareActivity > 0.0)
    {
        float flare = Flares(p, time, activityNoise) * flareActivity;
        float ribbons = 0.4 + 0.6 * pow(StylisedRidge(vec4(q * 40.0 + 3.0, time * 10.0)), 4.0);
        brightness += flare * (1.0 + 5.0 * flare * ribbons);
    }

    // The limb, seen through more of the thin glowing layer, is brighter, with a thin bright rim
    // (no thinner than a pixel or two)
    brightness *= 1.0 + 0.3 * pow(1.0 - mu, 3.0);
    float rimWidth = max(0.025, 2.0 * footprint * max(mu, 0.05));
    brightness += 0.25 * exp(-mu / rimWidth);

    return HeliumRamp(colour, brightness);
}

// The eruptive prominences over the limb at `point` (on the plane of the sky through the star's
// centre, in model space and stellar radii), seen along `ray` (model space): stranded arches
// standing on the limb. Returns their brightness.
float HeliumEruptions(vec3 point, vec3 ray, float time)
{
    vec3 q = normalize(point) * HELIUM_ERUPTION_CELLS;
    vec3 first = floor(q - 0.5);
    float light = 0.0;

    for (int i = 0; i < 8; i++)
    {
        vec3 cell = first + vec3(float(i & 1), float((i >> 1) & 1), float(i >> 2));
        float cycle = time * HELIUM_ERUPTION_RATE + Hash44(vec4(cell, 1.5)).w * 50.0;
        vec4 hash = Hash44(vec4(cell, floor(cycle)) + 2.5);
        vec3 site = normalize(cell + hash.xyz);
        if (hash.w < HELIUM_ERUPTION_CHANCE || any(notEqual(floor(site * HELIUM_ERUPTION_CELLS), cell)))
            continue;
        vec4 shape = Hash44(vec4(cell, floor(cycle)) + 11.5);

        // Seen only near the limb: fading as the star's rotation carries the site off it
        float depth = dot(site, ray);
        float near = 1.0 - smoothstep(0.4 * HELIUM_ERUPTION_DEPTH, HELIUM_ERUPTION_DEPTH, abs(depth));
        if (near <= 0.0)
            continue;

        // It rises through its cycle, then lifts off and fades
        float u = fract(cycle);
        float life = smoothstep(0.0, 0.25, u) * (1.0 - smoothstep(0.7, 1.0, u));
        float size = mix(0.25, 1.0, shape.x * shape.x);
        float top = HELIUM_ERUPTION_HEIGHT * size * (0.55 + 0.6 * u);
        float span = HELIUM_ERUPTION_SPAN * mix(0.6, 1.0, size);

        // Across and up from its foot on the limb
        vec3 onSky = site - ray * depth;
        vec3 up = normalize(onSky);
        vec3 across = cross(ray, up);
        vec3 d = point - up;
        float y = dot(d, up);
        float x = dot(d, across) + (shape.y - 0.5) * 0.8 * y; // Leaning
        if (y < -0.02)
            continue;

        // An arch: an ellipse standing on the limb, of ragged thickness, heavier in one leg
        vec2 e = vec2(x / span, y / top);
        float r = length(e);
        float along = atan(e.x, e.y); // 0 at the top, +-pi/2 at the feet
        float seed = shape.z * 40.0;
        float wobble = 0.12 * snoise(vec4(along * 1.5, seed, time * HELIUM_PROMINENCE_RATE * 0.3, 0.0));
        float width = mix(0.1, 0.22, shape.w) * (1.0 + 0.5 * sin(along + shape.y * 6.283));
        float arch = exp(-pow((r - 1.0 + wobble) / width, 2.0));
        if (arch < 0.003)
            continue;

        // Strands along it, and knots of gas draining down its legs
        float strands = 0.35 + 0.65 * pow(StylisedRidge(vec4(r * 9.0 / width * 0.15, along * 0.8, seed,
                                                              time * HELIUM_PROMINENCE_RATE * 0.2)), 3.0);
        float knots = 0.55 + 0.45 * snoise(vec4(along * 5.0 - sign(along) * time * HELIUM_PROMINENCE_RATE, r * 6.0, seed, 0.0));
        // A fainter veil of gas hung inside the arch
        float veil = 0.18 * (1.0 - smoothstep(0.5, 1.0, r)) *
                     (0.5 + 0.5 * snoise(vec4(e * 4.0, seed, time * HELIUM_PROMINENCE_RATE * 0.2)));

        light += (arch * strands * knots * 1.6 + veil) * near * life * mix(0.6, 1.0, size);
    }
    return light;
}

// The helium emission over the limb, as a display colour and its opacity over the corona behind
// (rgb, a). `direction` is the direction on the sky from the star's centre (a unit vector across
// `ray`, the line of sight), `toModel` turns world directions into the star's model space, and
// `b` is the ray's closest approach to the centre, in stellar radii (1 at the limb). `pixelHeight`
// is a pixel in stellar radii there, and `intensity` scales the emission.
vec4 HeliumEmission(vec3 direction, vec3 ray, mat3 toModel, float b, vec3 colour, float intensity, float time, float pixelHeight)
{
    float height = max(b - 1.0, 0.0);
    if (intensity <= 0.0 || height > 0.9)
        return vec4(0.0);
    vec3 limb = toModel * direction;

    // A soft red glow hugging the limb
    float glow = 0.3 * exp(-height / 0.1) + 0.12 * exp(-height / 0.35);

    // The chromosphere's ragged fringe of spicules and small jets. Widened to at least a pixel,
    // keeping its total light, so it doesn't flicker when small.
    float spicules = 0.5 + 0.5 * snoise(vec4(limb * 150.0, time * HELIUM_SPICULE_RATE));
    float jets = pow(0.5 + 0.5 * snoise(vec4(limb * 45.0, time * HELIUM_SPICULE_RATE * 0.2 + 20.0)), 3.0);
    float scaleHeight = 0.006 + 0.012 * spicules + 0.03 * jets;
    float widened = max(scaleHeight, pixelHeight);
    float fringe = exp(-height / widened) * scaleHeight / widened * (0.5 + 0.8 * spicules);

    // Hedgerow prominences: the disc's filaments seen over the limb, with ragged tops
    float prominenceTime = time * HELIUM_PROMINENCE_RATE;
    float top = 0.07 * (0.5 + snoise(vec4(limb * 9.0, prominenceTime * 0.1 + 70.0)) +
                        0.5 * snoise(vec4(limb * 30.0, prominenceTime * 0.2 + 80.0)));
    float body = 1.0 - smoothstep(0.3, 1.0, height / max(top, 1e-4));
    float threads = 0.5 + 0.5 * noise(vec4(limb * 50.0, height * 6.0 - prominenceTime), 2, 1.0, 0.5);
    float knots = 0.5 + 0.5 * noise(vec4(limb * 12.0, height * 12.0 - prominenceTime), 2, 1.0, 0.5);
    float hedgerows = Filaments(limb, time, 0.14) * body * threads * knots * 3.0;

    // Eruptive prominences
    float eruptions = HeliumEruptions(toModel * (direction * b), toModel * ray, time);

    float emission = (glow + 1.2 * fringe + 1.4 * hedgerows + 2.4 * eruptions) * intensity;
    // The glow is red, and the denser gas climbs the false colour table
    return vec4(HeliumRamp(colour, 0.12 + 0.75 * emission), 1.0 - exp(-2.2 * emission));
}

#endif // SV_HELIUM_STAR_GLSL
