#ifndef SV_STYLISED_STAR_GLSL
#define SV_STYLISED_STAR_GLSL

#include "Maths/NoiseFunction.glsl"
#include "SolarActivity.glsl"
#include "Dither.glsl"

// The stylised ("cinematic") star, shared by every star drawn this way: the Sun (Star.frag and
// Corona.frag), the catalogue's stars close up (the same shaders), and the star test
// (StarSystem.frag).
//
//  - The surface: a churning disc in the star's colour, threaded by fine, curling bright filaments
//    and drifting clouds, darker in broad basins, with a thin bright rim.
//  - The corona, as a total eclipse shows it: a bright inner ring, broad white petals (helmet
//    streamers) that billow and narrow to rounded tips, combed into fine striations, and the thin
//    red chromosphere and pink prominences of hydrogen's Balmer emission at the limb.
//
// It isn't physical. Colours are display values (0 to 1). A star's colour comes from its
// temperature, relative to the Sun's (StylisedColour), so the Sun is white, hotter stars blue and
// cooler ones orange to red. Positions are unit vectors in the star's model space (y is its
// rotation axis), so everything turns with the star, and time is uFrame.times.y (about 20 s).

// Time scales, in units of uFrame.times.y
const float STYLISED_CHURN_RATE = 1.5;    // The surface's turbulence
const float STYLISED_CLOUD_RATE = 0.6;    // The bright clouds over the surface
const float STYLISED_STREAMER_RATE = 0.6; // The corona's petals
const float STYLISED_SPICULE_RATE = 20.0;
const float STYLISED_PROMINENCE_RATE = 3.0;

// The filaments: base spatial frequency (on the unit sphere), octaves, and the mean each fades to
// when it shrinks under a pixel
const float STYLISED_FILAMENT_FREQUENCY = 15.0;
const int STYLISED_FILAMENT_OCTAVES = 4;
const float STYLISED_FILAMENT_MEAN = 0.08;

// How far the petals bend as they rise (radians per stellar radius of height)
const float STYLISED_STREAMER_BEND = 0.35;
// The hydrogen emission's colour (pink-red, as eclipse photographs show H-alpha with some H-beta),
// and its brightest, nearly white pink
const vec3 STYLISED_HYDROGEN = vec3(1.0, 0.16, 0.32);
const vec3 STYLISED_HYDROGEN_CORE = vec3(1.0, 0.62, 0.82);
// The chromosphere's scale height and the prominences' typical height (stellar radii)
const float STYLISED_CHROMOSPHERE_HEIGHT = 0.005;
const float STYLISED_PROMINENCE_HEIGHT = 0.05;

// A star's stylised colour from its blackbody colour (linear, any brightness) and the Sun's: their
// ratio, so the Sun is white, softened a little (but deepened in the coolest stars, so that red ones are
// red), with its brightest channel 1. Mirrored by StylisedStarColour in src/SV/Universe/Star.cpp.
vec3 StylisedColour(vec3 blackbody, vec3 sunBlackbody)
{
    vec3 ratio = max(blackbody / max(sunBlackbody, vec3(1e-6)), vec3(1e-6));
    ratio /= max(max(ratio.r, ratio.g), ratio.b);
    return pow(ratio, vec3(mix(1.6, 0.6, smoothstep(0.15, 0.7, ratio.b))));
}

// The palette: the darkest gas, the surface's body, and the bright filaments (nearly white)
vec3 StylisedDeep(vec3 colour)
{
    return colour * mix(colour, vec3(1.0), 0.4) * 0.68;
}
vec3 StylisedBody(vec3 colour)
{
    return pow(colour, vec3(1.4)) * 0.86;
}
vec3 StylisedHighlight(vec3 colour)
{
    return mix(colour, vec3(1.0), 0.6);
}

// Maps a brightness (0 dark, 0.5 the surface's body, 1 and over bright to white) to a colour
vec3 StylisedRamp(vec3 colour, float brightness)
{
    vec3 c = mix(StylisedDeep(colour), StylisedBody(colour), smoothstep(0.0, 0.55, brightness));
    c = mix(c, StylisedHighlight(colour), smoothstep(0.5, 1.1, brightness));
    return mix(c, vec3(1.0), smoothstep(1.1, 1.8, brightness));
}

// 1 while noise of this frequency is resolved, falling to 0 as its features shrink under a pixel
// (`footprint`, in the same units)
float StylisedResolved(float frequency, float footprint)
{
    return 1.0 - smoothstep(0.3, 0.8, frequency * footprint);
}

// Ridged noise: 1 along thin, tangled lines
float StylisedRidge(vec4 position)
{
    return 1.0 - abs(snoise(position));
}

// What kind of star it is, which its surface and corona follow (each 0 to 1)
struct StarStyle
{
    float giant;  // A giant or supergiant: a few huge cells of convection, in a loose, ragged atmosphere
    float spotted; // A cool dwarf: large dark spots, and bright flares
    float hot;    // A hot star: no convection, so a smooth surface, blowing a strong, even wind
};

// From its temperature (K) and how many granules of convection there are to its radius (0 for unknown)
StarStyle GetStarStyle(float temperature, float granules)
{
    StarStyle style;
    style.hot = smoothstep(8000.0, 14000.0, temperature);
    style.giant = granules > 0.0 ? (1.0 - smoothstep(1.0, 5.5, log2(granules))) * (1.0 - style.hot) : 0.0;
    style.spotted = (1.0 - smoothstep(3300.0, 4600.0, temperature)) * (1.0 - style.giant);
    return style;
}

// ---- Arches of hydrogen (prominences) ----------------------------------------------------------
// Arcades of loops of cooler gas held up by the magnetic field, standing on the surface: seen in three
// dimensions, bright past the limb and dark across the face. Each lasts for ARCH_LIFETIME before another
// rises somewhere else.
const int ARCHES = 7;
const float ARCH_LIFETIME = 1.6;    // In units of uFrame.times.y (about 30 s)
const float ARCH_REACH = 0.34;      // The furthest they reach from the surface, at most (stellar radii)
const int ARCH_STEPS = 24;

// Their gas along a ray from `from` in `direction` (model space, stellar radii), between two distances
// along it: x = how much, y = how hot
vec2 StylisedArches(vec3 from, vec3 direction, float tNear, float tFar, float time, float footprint, float dither)
{
    vec2 total = vec2(0.0);
    for (int i = 0; i < ARCHES; i++)
    {
        float phase = time / ARCH_LIFETIME + float(i) * 0.6180;
        float cycle = floor(phase);
        float age = phase - cycle;
        float strength = smoothstep(0.0, 0.25, age) * (1.0 - smoothstep(0.7, 1.0, age));
        vec4 h = Hash44(vec4(cycle, float(i) * 7.0, 13.0, 29.0));
        vec4 h2 = Hash44(vec4(cycle, float(i) * 11.0, 41.0, 3.0));
        // Where it stands, and which way it arches (roughly along the star's rotation)
        float latitude = 1.5 * (h.x - 0.5);
        float longitude = 6.2831853 * h.y;
        vec3 up = vec3(cos(latitude) * cos(longitude), sin(latitude), cos(latitude) * sin(longitude));
        vec3 east = normalize(cross(vec3(0.0, 1.0, 0.0), up));
        float turn = 2.4 * (h.z - 0.5);
        vec3 along = east * cos(turn) + cross(up, east) * sin(turn);
        vec3 across = cross(up, along);
        float radius = mix(0.05, 0.17, h.w * h.w) * (0.7 + 0.3 * strength);
        float tall = mix(0.8, 1.6, h2.x);
        vec3 centre = up * (1.0 - 0.15 * radius);

        // Only the stretch of the ray through the sphere around it
        float bounds = radius * tall * 1.5;
        vec3 offset = from - centre;
        float b = dot(offset, direction);
        float c = dot(offset, offset) - bounds * bounds;
        float discriminant = b * b - c;
        if (discriminant <= 0.0)
            continue;
        float root = sqrt(discriminant);
        float t0 = max(-b - root, tNear), t1 = min(-b + root, tFar);
        if (t1 <= t0)
            continue;
        float dt = (t1 - t0) / float(ARCH_STEPS);
        float width = max(0.16 * radius, 1.2 * footprint);
        float sum = 0.0, heat = 0.0;
        for (int k = 0; k < ARCH_STEPS; k++)
        {
            vec3 q = offset + direction * (t0 + (float(k) + dither) * dt);
            vec3 local = vec3(dot(q, along), dot(q, up) / tall, dot(q, across));
            float ring = length(local.xy);
            float angle = atan(local.y, local.x);
            // It leans and sways, more the higher it is
            float sway = local.z - 0.25 * radius * sin(3.0 * angle + 6.2831853 * h2.y + 2.0 * time) * (local.y / radius);
            float loops = (ring - radius) / width;
            float sheet = sway / (2.2 * width);
            float shape = exp(-loops * loops - sheet * sheet);
            if (shape < 0.01 || local.y < -0.3 * radius)
                continue;
            // Threads along the loops, with knots of gas draining down them
            float threads = 0.5 + 0.5 * sin(9.0 * sheet + 5.0 * loops + 4.0 * snoise(vec4(angle * 1.5, 1.5 * sheet, float(i), time * 0.8)));
            float knots = 0.5 + 0.5 * snoise(vec4(angle * 4.0 + 3.0 * abs(local.x) / radius - 6.0 * time, 2.5 * sheet, 1.5 * loops, float(i) * 5.0));
            float gas = shape * (0.15 + 1.1 * threads * threads) * (0.35 + 1.1 * knots);
            sum += gas;
            heat += gas * knots;
        }
        total.x += strength * sum * dt / width;
        total.y += strength * heat * dt / width;
    }
    return vec2(total.x, total.y / max(total.x, 1e-4));
}

// Where a line of sight to the surface point p (towards the viewer along `toViewer`) crosses a layer
// `height` above it
vec3 LayerAbove(vec3 p, vec3 toViewer, float mu, float height)
{
    return normalize(p + toViewer * (sqrt(mu * mu + 2.0 * height) - mu));
}

// The surface at p (a unit vector in model space), seen at mu (the cosine of the angle from the
// line of sight to the normal, `toViewer` being the way back along it), as a display colour.
// `footprint` is a pixel on the unit sphere. The filaments and clouds float a little above the surface,
// so they slide over it as the star turns, and shade it.
const float STYLISED_FILAMENT_HEIGHT = 0.006;
const float STYLISED_CLOUD_HEIGHT = 0.02;
vec3 StylisedSurface(vec3 p, float mu, vec3 toViewer, vec3 colour, StarStyle style, float time, float footprint)
{
    float churn = time * STYLISED_CHURN_RATE * mix(1.0, 0.45, style.giant);
    vec3 filamentPoint = LayerAbove(p, toViewer, mu, STYLISED_FILAMENT_HEIGHT);
    vec3 cloudPoint = LayerAbove(p, toViewer, mu, STYLISED_CLOUD_HEIGHT);

    // The surface flows in broad eddies: warp everything below by a slowly turning field
    vec3 warp = vec3(snoise(vec4(p * 2.0, churn * 0.4)), snoise(vec4(p * 2.0 + 17.0, churn * 0.4)),
                     snoise(vec4(p * 2.0 + 31.0, churn * 0.4)));
    vec3 q = p + 0.07 * warp;
    // and in smaller eddies, which curl the filaments
    vec3 eddies = vec3(snoise(vec4(q * 7.0 + 3.0, churn * 0.8)), snoise(vec4(q * 7.0 + 23.0, churn * 0.8)),
                       snoise(vec4(q * 7.0 + 43.0, churn * 0.8)));

    // Broad mottling: darker basins between brighter swells
    float mottle = noise(vec4(q * 2.4 + 5.0, churn * 0.3), 3, 1.0, 0.55);

    // Filaments: bright, tangled threads at several scales, each octave curled by the one before.
    // Each fades to its mean as it shrinks under a pixel.
    float filaments = 0.0;
    float frequency = STYLISED_FILAMENT_FREQUENCY * mix(1.0, 0.4, style.giant);
    float amplitude = 1.0;
    vec3 f = q + (filamentPoint - p) + 0.04 * eddies;
    for (int i = 0; i < STYLISED_FILAMENT_OCTAVES; i++)
    {
        float ridge = StylisedRidge(vec4(f * frequency + float(i) * 5.3, churn * (1.0 + 0.6 * float(i))));
        float thread = pow(ridge, 12.0);
        filaments += mix(STYLISED_FILAMENT_MEAN, thread, StylisedResolved(frequency, footprint)) * amplitude;
        f += warp.zxy * (0.25 / frequency) * ridge;
        frequency *= 2.15;
        amplitude *= 0.5;
    }
    // Fewer in the dark basins
    filaments *= smoothstep(-0.7, 0.35, mottle);
    // (Only faint wisps of them on hot stars)
    filaments *= mix(1.0, 0.22, style.hot);

    // Bright clouds drifting over the surface, gathering towards the limb
    float cloudNoise = noise(vec4(cloudPoint * 1.7 + 40.0, time * STYLISED_CLOUD_RATE), 3, 1.0, 0.5);
    float clouds = smoothstep(0.05, 0.55, cloudNoise) * mix(0.5, 1.0, 1.0 - mu) * mix(1.0, 0.45, style.hot);

    float brightness = 0.42 + 0.5 * mix(1.0, 0.45, style.hot) * mottle + 1.0 * filaments + 0.8 * clouds;
    // The clouds' shade under them, and hot stars' light evener
    brightness -= 0.12 * smoothstep(0.05, 0.55, noise(vec4(p * 1.7 + 40.0, time * STYLISED_CLOUD_RATE), 2, 1.0, 0.5)) * (1.0 - style.hot);
    brightness += 0.12 * style.hot;
    if (style.giant > 0.0)
    {
        // A giant's few huge cells: hot gas welling up in their middles, sinking along dark lanes
        float cells = 1.0 - abs(snoise(vec4(q * 1.35 + 0.35 * warp, churn * 0.12)));
        float smaller = 1.0 - abs(snoise(vec4(q * 3.1 + 0.5 * eddies * 0.4 + 9.0, churn * 0.2)));
        float lanes = pow(cells, 5.0) + 0.45 * pow(smaller, 6.0);
        float welling = snoise(vec4(q * 1.1 + 60.0, churn * 0.1));
        brightness += style.giant * (0.32 * welling - 0.55 * lanes - 0.05);
    }
    if (style.spotted > 0.0)
    {
        // Large, dark spots, and flares flashing over their edges
        float spotNoise = noise(vec4(p * 1.9 + 21.0, time * 0.12), 3, 1.0, 0.5);
        float spots = smoothstep(0.22, 0.42, spotNoise);
        brightness -= style.spotted * 0.75 * spots * (0.75 + 0.25 * smoothstep(0.42, 0.6, spotNoise));
        filaments *= 1.0 - spots;
        float edge = exp(-pow((spotNoise - 0.24) / 0.05, 2.0));
        float flash = smoothstep(0.55, 0.85, snoise(vec4(p * 3.5, time * 2.2 + 5.0)));
        brightness += style.spotted * 1.8 * edge * flash;
    }
    // Brighter towards the limb, and a thin bright rim (no thinner than a pixel or two)
    brightness += 0.3 * pow(1.0 - mu, 3.0);
    float rimWidth = max(0.03, 2.0 * footprint * max(mu, 0.05));
    brightness += 0.8 * exp(-mu / rimWidth);

    vec3 surface = StylisedRamp(colour, brightness);

    // The inner corona hazes the disc's edge
    float veil = 0.35 * pow(1.0 - mu, 5.0) + 0.35 * clouds * pow(1.0 - mu, 2.0);
    surface += (StylisedHighlight(colour) - surface) * clamp(veil, 0.0, 1.0);

    // Arches standing over it, dark against its light (but for their hottest gas)
    if (footprint < 0.012 && style.hot < 0.99)
    {
        vec2 gas = StylisedArches(p, toViewer, 0.0, min(2.0 * mu + ARCH_REACH, 0.9), time, footprint, InterleavedGradientNoise(gl_FragCoord.xy));
        float depth = gas.x * (1.0 - style.hot) * (1.0 - smoothstep(0.006, 0.012, footprint));
        vec3 seen = mix(StylisedDeep(colour) * vec3(0.55, 0.3, 0.28), STYLISED_HYDROGEN_CORE, smoothstep(0.65, 1.0, gas.y) * 0.8);
        surface = mix(surface, seen, 0.8 * (1.0 - exp(-1.3 * depth)));
    }
    return surface;
}

// The corona and the hydrogen emission around a star, as a display colour (to add over the sky).
// `direction` is the direction on the sky from the star's centre (a unit vector across `ray`, the
// line of sight), `toModel` turns world directions into the star's model space, and `b` is the
// ray's closest approach to the centre, in stellar radii (1 at the limb). `pixelHeight` is a pixel
// in stellar radii there, and `hydrogen` the brightness of the Balmer emission (0 for none).
vec3 StylisedCorona(vec3 direction, vec3 ray, mat3 toModel, float b, vec3 colour, StarStyle style, float hydrogen, float time, float pixelHeight)
{
    float height = max(b - 1.0, 0.0);
    float pixelAngle = pixelHeight / b;
    float drift = time * STYLISED_STREAMER_RATE;
    vec3 limb = toModel * direction;

    // The petals bend as they rise, following the field: turn the direction on the sky by an angle
    // growing with height
    float bendNoise = noise(vec4(limb * 1.3 + 31.0, drift * 0.5), 2, 1.0, 0.5);
    float bendAngle = STYLISED_STREAMER_BEND * bendNoise * height;
    vec3 bent = toModel * (direction * cos(bendAngle) + cross(ray, direction) * sin(bendAngle));

    // Seen in depth: petals in front of the star's edge and behind it, which part as it turns
    vec3 rayModel = toModel * ray;
    vec3 inFront = normalize(bent - 0.55 * rayModel), behind = normalize(bent + 0.5 * rayModel);

    // Petals: broad lobes over the limb that narrow to rounded tips as they rise
    float petalNoise = noise(vec4(bent * 1.5 + 7.0, drift - 0.3 * height), 3, 1.0, 0.5);
    float petals = smoothstep(-0.3 + 0.35 * height, 0.4 + 0.2 * height, petalNoise);
    // Each reaches its own height (0.5 to 1.4 stellar radii), ending in a rounded, fading tip
    float reach = 0.5 + 0.9 * smoothstep(-0.5, 0.5, noise(vec4(limb * 2.0 + 50.0, drift * 0.5), 2, 1.0, 0.5));
    petals *= 1.0 - smoothstep(0.45, 1.0, height / reach);
    // (Those in front and behind are further from the star than they look, so fainter)
    float depths = smoothstep(-0.05 + 0.35 * height, 0.55 + 0.2 * height, noise(vec4(inFront * 1.5 + 7.0, drift - 0.3 * height), 2, 1.0, 0.5)) +
                   smoothstep(-0.05 + 0.35 * height, 0.55 + 0.2 * height, noise(vec4(behind * 1.5 + 7.0, drift - 0.3 * height), 2, 1.0, 0.5));
    petals = 0.8 * petals + 0.4 * depths * exp(-0.9 * height);
    // Their edges billow: soft clouds that change with height, drifting outwards
    float billow = 0.55 + 0.65 * smoothstep(-0.5, 0.5, noise(vec4(bent * (3.0 + 2.0 * height) + 3.0, 3.0 * height - drift * 0.7), 3, 1.0, 0.5));
    // Fine striations, combed out along the field (fading out as they shrink under a pixel)
    float rays = 0.6 * snoise(vec4(bent * 22.0, drift * 0.3 + 5.0)) * StylisedResolved(22.0, pixelAngle) +
                 0.4 * snoise(vec4(bent * 60.0, drift * 0.3 + 9.0)) * StylisedResolved(60.0, pixelAngle);
    float striation = 1.0 + 0.12 * rays * smoothstep(0.0, 0.1, height);

    // A bright ring hugging the limb, and the petals reaching out a stellar radius or more
    float inner = 0.9 * exp(-height / 0.05) + 0.8 * exp(-height / 0.25);
    float outer = 1.7 * petals * billow * exp(-height / 0.6);
    // A hot star's wind: an even glow combed outwards, rather than petals held in by a magnetic field
    float wind = (1.0 + 0.5 * rays) * (0.75 + 0.5 * petalNoise) * 1.1 * exp(-height / 0.75);
    outer = mix(outer, wind, 0.85 * style.hot);
    // A giant's: its outer layers barely held, billowing in a loose, ragged haze close to it
    float ragged = 0.5 + 0.5 * noise(vec4(bent * 4.0 + 13.0, 2.5 * height - drift), 3, 1.0, 0.55);
    outer = mix(outer, 2.6 * ragged * ragged * exp(-height / (0.12 + 0.35 * ragged)), 0.8 * style.giant);
    float light = (inner + outer) * striation;
    // White nearest the limb, in the star's colour further out
    vec3 tint = mix(colour, vec3(1.0), 0.6 * exp(-height / 0.15));
    vec3 corona = vec3(1.0) - exp(-light * tint);

    // The chromosphere and prominences: thin pink-red hydrogen over the corona (little of it neutral
    // enough to glow on hot stars)
    hydrogen *= 1.0 - 0.85 * style.hot;
    if (hydrogen <= 0.0 || height > 6.0 * STYLISED_PROMINENCE_HEIGHT)
        return corona;
    // Close up, arches of it, in depth; from further away, what they add up to
    float close = 1.0 - smoothstep(0.006, 0.012, pixelHeight);
    vec2 arches = close > 0.0 ? StylisedArches(limb * b, rayModel, -1.0, 1.0, time, pixelHeight, InterleavedGradientNoise(gl_FragCoord.xy)) : vec2(0.0);

    // The chromosphere, its edge broken into spicules. Widened to at least a pixel, keeping its
    // total light, so it doesn't flicker when small.
    float spicules = 0.5 + 0.5 * snoise(vec4(limb * 160.0, time * STYLISED_SPICULE_RATE));
    float scaleHeight = STYLISED_CHROMOSPHERE_HEIGHT * (0.6 + 0.9 * spicules);
    float widened = max(scaleHeight, pixelHeight);
    float chromosphere = exp(-height / widened) * scaleHeight / widened * smoothstep(0.2, 0.8, spicules);

    // Prominences: the filaments seen over the limb as hedgerows of hydrogen threaded by the field,
    // with ragged tops (SolarActivity.glsl, as the physical corona draws them)
    float prominenceTime = time * STYLISED_PROMINENCE_RATE;
    float top = STYLISED_PROMINENCE_HEIGHT * (0.5 + snoise(vec4(limb * 9.0, prominenceTime * 0.1 + 70.0)) +
                                              0.5 * snoise(vec4(limb * 30.0, prominenceTime * 0.2 + 80.0)));
    float body = 1.0 - smoothstep(0.3, 1.0, height / max(top, 1e-4));
    float threads = 0.5 + 0.5 * noise(vec4(limb * 50.0, height * 6.0 - prominenceTime), 2, 1.0, 0.5);
    float knots = 0.5 + 0.5 * noise(vec4(limb * 12.0, height * 12.0 - prominenceTime), 2, 1.0, 0.5);
    float prominences = Filaments(limb, time, 0.14) * body * threads * knots * 3.0;

    // Laid over the corona (it outshines it in red), whitening where it is brightest
    float emission = (0.6 * chromosphere + 1.6 * prominences * mix(1.0, 0.35, close) + 0.75 * close * arches.x * (0.5 + arches.y)) * hydrogen;
    vec3 pink = mix(STYLISED_HYDROGEN, STYLISED_HYDROGEN_CORE, smoothstep(1.0, 2.5, emission));
    return mix(corona, pink, 1.0 - exp(-2.0 * emission));
}

#endif // SV_STYLISED_STAR_GLSL
