#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "Maths/NoiseFunction.glsl"
#include "Procedural.glsl"
#include "Photosphere.glsl"
#include "SkyMap.glsl"
#include "Temporal.glsl"

layout(location = 0) in vec2 vNdc;

// Radiance (HDR)
layout(location = 0) out vec4 fragColour;

// Follows the pixel's ray of light back from the camera through the curved spacetime around a
// black hole or a neutron star (outside either, spacetime is the same: Schwarzschild's). Lengths
// are in Schwarzschild radii (a black hole's horizon is at r = 1) and times in the time light
// takes to cross one.
//
// Light's paths around the object are those of x'' = -3/2 h^2 x / r^5, where h = |x × x'| is
// constant along each path: the Newtonian form of the Schwarzschild orbit equation
// u'' + u = 3/2 u^2 (u = 1 / r). The parameter isn't the light's own time, so only the paths (not
// the speeds along them) mean anything. Each path is followed with RK4 steps sized to the distance
// from the object, until it falls through the horizon, lands on the neutron star or leaves for the sky.
//
// Along the way it collects the light of:
//   - the accretion disc in the XZ plane: either a thin sheet, wherever the ray crosses the plane,
//     or a flared slab of gas sampled along the ray as it passes through. Rays crossing it more
//     than once show the disc's far side bent over and under the object, and (around a black
//     hole) the thin rings of light that circled it close to the photon sphere (r = 1.5).
//   - a black hole's jets: glowing gas flowing out from the poles along the y axis
//   - a neutron star's beams, out from its magnetic poles, and the plasma glowing along its
//     magnetic field lines
//   - the stream of gas a companion filling its Roche lobe spills from L1 onto the disc, and the
//     hot spot where it strikes the disc's edge
// and, where it ends, the neutron star's boiling surface, a companion star (a sphere, or a donor
// filling its Roche lobe: the teardrop of the gravity and the orbit's turning, found by marching
// to its potential's surface) or the sky (lensed: bent around the object): the sky map baked once
// by Shaders/SkyBake.frag, with sharp stars drawn over it. A neutron star's glare is added last,
// from how close the ray came to it, and companions too small to see as discs as points.

const int MAX_COMPANIONS = 3; // Mirrors MAX_COMPANION_STARS in src/SV/Universe/CompactObject.hpp
const int STREAM_POINTS = 64; // Mirrors STREAM_POINTS in src/SV/Universe/TidalDisruption.hpp
const int STREAM_SECTION = 8; // Mirrors STREAM_SECTION there
const int STREAM_SECTIONS = STREAM_POINTS / STREAM_SECTION;

// Mirrors CompactObjectUniforms in src/SV/Universe/CompactObject.cpp (std140)
layout(std140, set = 1, binding = 0) uniform CompactObjectUniforms
{
    vec4 centre;   // xyz = the object's centre (render coordinates), w = time
    vec4 disc;     // x = inner radius, y = outer radius (0 for no disc), z = opacity, w = brightness
    vec4 discLook; // x = Doppler beaming, y = gravitational redshift, z = peak temperature (K), w = turbulence
    vec4 jets;     // x = brightness (0 for none), y = speed (c), z = tan(half opening angle), w = length
    vec4 sky;      // x = star brightness, y = sky brightness, z = pixel angle (radians), w = escape radius
    vec4 star;     // x = the neutron star's radius (0 for a black hole), y = brightness, z = temperature (K), w = cos(hot spot radius)
    vec4 magnetic; // xyz = the magnetic axis (unit), w = hot spot brightness
    vec4 beams;    // x = brightness (0 for none), y = half width (radians), z = length, w = magnetosphere brightness
    vec4 surface;  // xyz = a unit vector across the magnetic axis, turning with the star, w = surface detail
    vec4 glare;    // x = brightness, y = size
    vec4 skyMap;   // x = the angle across a texel of the sky map's first level (0 until it is baked), y = its last level
    vec4 discShape; // x = half thickness (scale height / radius; 0 for a thin sheet), y = brightness falloff, z = colour saturation (0 white, 1 a blackbody's, more: more vivid), w = the companions' colour saturation
    vec4 companion[MAX_COMPANIONS];     // xyz = centre (from the object), w = radius (0 for none; a donor's: its bounding radius)
    vec4 companionLook[MAX_COMPANIONS]; // x = temperature (K), y = brightness, z = 1 for a Roche lobe filling donor, w = irradiation
    // The donor's Roche lobe, in its orbit's units (the separation 1, the centre of mass at the
    // origin, the object at x = share - 1 and the donor at x = share): x = the object's share of
    // their mass, y = L1's x, z = the surface's potential, w = the gravity at the donor's back
    vec4 roche;
    vec4 rocheFrame; // xyz = towards the donor (unit), w = the separation
    vec4 stream[STREAM_POINTS]; // xyz = a point along the stream from L1 to the disc, w = its width
    vec4 streamLook;   // x = brightness (0 for none), y = temperature (K), z = opacity, w = bounding radius
    vec4 streamBounds; // xyz = the bounding sphere's centre, w = the stream's length
    vec4 impact;       // Where the stream strikes the disc: x = its angle (radians), y = its radius, z = 1 if it does
    // The feeding's details (each 0 for none)
    vec4 discDepth;    // x = the spiral arms' strength, y = their winding, z = the rim's height (of its radius), w = the rim's radius
    vec4 streamImpact; // x = the shock and spray, y = the overflow, z = the stream's acceleration, w = the lens flare's brightness
    vec4 donorLight;   // x = the disc's shadow on the donor, y = its half height (tan), z = the nose's glow
    vec4 wind;         // x = brightness, y = focus towards the object, z = reach (the donor's radii)
    vec4 engine;       // x = the curtains' brightness, y = their field lines' L (star radii), z = the corona's brightness, w = its size
    vec4 streamGas[STREAM_POINTS]; // The stream's gas at each point: x = density, y = temperature (of the stream's), z = its texture's place
    vec4 streamSections[STREAM_SECTIONS]; // xyz = the centre of a sphere around each section of the points, w = its radius
    vec4 streamKind;   // x = the stream's point count, y = 1 for a disrupted star's debris, z = the last of its points that has been back round (it crosses the rest)
    vec4 starStretch;  // xyz = the axis the first companion is drawn out along (unit), w = how much (1 for a sphere)
    vec4 jitter;       // TemporalAccumulator::Begin's (Temporal.glsl)
    vec4 blackbody[BLACKBODY_SAMPLES]; // rgb = colour (luminance 1)
} uObject;

// The sky, baked (see SkyMap.glsl)
layout(set = 1, binding = 1) uniform sampler2D uSkyMap;

// Enough for rays that graze a thick disc, which take short steps through it
const int MAX_STEPS = 700;
// Each step moves the ray this fraction of its distance from the object
const float STEP = 0.05;

// The disc's clumps are carried round at each radius's orbital speed, and are remade every
// FLOW_PERIOD (two sets, half a period apart, fading in and out) so they don't wind up forever.
// Mirrors TIME_WRAP in src/SV/Universe/CompactObject.cpp (a multiple of this).
const float FLOW_PERIOD = 30.0;
// The clumps' size: radians along their orbits, and fractions of their radius across them (in
// log r). Long, thin streaks.
const float STREAK_LENGTH = 0.8;
const float STREAK_WIDTH = 0.045;
// Finer filaments over them, much longer and thinner, for the disc's concentric grain
const float FILAMENT_LENGTH = 3.0;
const float FILAMENT_WIDTH = 0.012;
// A thick disc's gas is sampled out to this many scale heights from its midplane, in steps of this
// fraction of one
const float DISC_REACH = 4.0;
const float DISC_STEP = 0.5;
// Peak of the thin disc temperature profile x^-3/4 (1 - x^-1/2)^1/4 (x = r / inner radius), at x = 49/36
const float PROFILE_PEAK = 0.4877;

// The jets' width where they leave the black hole, their colour (X-rays, in false colour) and
// the size of their knots
const float JET_BASE_WIDTH = 0.3;
const vec3 JET_COLOUR = vec3(0.35, 0.5, 1.0);
const float JET_KNOT_SIZE = 6.0;

// The neutron star's surface: boiling plasma, mottled and threaded with bright veins along the
// edges of cells of two sizes (cells per star radius). Its pattern changes at SURFACE_RATE (noise
// units per unit time) and is remade every SURFACE_PERIOD (two sets, half a period apart, fading in
// and out, as the disc's clumps are), so it loops when the time wraps.
const float SURFACE_PERIOD = 600.0;
const float SURFACE_RATE = 0.01;
const float SURFACE_CELLS = 5.0;
const float SURFACE_FINE_CELLS = 13.0;
// The veins' mean brightness, which each fades to as its cells shrink under a pixel
const float SURFACE_VEIN_MEAN = 0.2;
// Its hot spots' colour, and how much brighter they and the glare look when a beam sweeps past the camera
const vec3 HOT_SPOT_COLOUR = vec3(0.8, 0.9, 1.0);
const float PULSE_GAIN = 6.0;
const float GLARE_PULSE_GAIN = 1.5;

// The neutron star's glare, as its light scatters in a camera's lens: a tight, nearly white glow
// at the limb inside a wide blue halo, their widths in star radii (times the glare's size)
const vec3 GLARE_CORE_COLOUR = vec3(0.7, 0.85, 1.0);
const vec3 GLARE_HALO_COLOUR = vec3(0.3, 0.5, 1.0);
const float GLARE_CORE_WIDTH = 0.12;
const float GLARE_HALO_WIDTH = 0.6;
const float GLARE_HALO = 0.35;
// How much of the glare lies over the star's face (at its centre; all of it at the limb)
const float GLARE_OVER_STAR = 0.15;

// The beams (false colour: radio to X-rays): a blue glow around a white core (this fraction of
// the beam's width), with streaks flowing out along them: their length (star radii), speed and
// period (looping as the surface's)
const vec3 BEAM_COLOUR = vec3(0.45, 0.55, 1.0);
const vec3 BEAM_CORE_COLOUR = vec3(0.85, 0.9, 1.0);
const float BEAM_CORE_WIDTH = 0.3;
const float BEAM_STREAK_LENGTH = 3.0;
const float BEAM_FLOW_SPEED = 0.5;
const float BEAM_PERIOD = 200.0;

// The magnetic field lines: closed dipole loops r = L sin^2(angle from the magnetic axis), each at
// its own L (star radii) and angle around the axis. Some of the cells of a grid in (log L, angle
// around the axis) have one, jittered within the cell, so the lines are irregularly spaced. All of
// them are twisted round the axis a little from their middle to their ends (radians), and wobble.
// They fade out by FIELD_LINE_REACH star radii from the centre, so the largest loops show only as
// arcs leaving the poles.
const float FIELD_LINE_INNER = 1.25;   // The smallest loops' L
const float FIELD_LINE_OUTER = 14.0;   // The largest's
const float FIELD_LINE_SPACING = 1.28; // The ratio of L between neighbouring cells
const float FIELD_LINES_AROUND = 10.0;
const float FIELD_LINE_CHANCE = 0.55;  // Of a cell having a line
const float FIELD_LINE_JITTER = 0.3;   // Cells
const float FIELD_LINE_WOBBLE = 0.1;   // Cells
const float FIELD_LINE_TWIST = 0.6;
const float FIELD_LINE_REACH = 7.0;
// The lines' width (star radii, at the star; wider further out): a thin core inside a halo this
// many times wider, which adds this much (relative to the core) to a line's brightness
const float FIELD_LINE_WIDTH = 0.025;
const float FIELD_LINE_HALO_WIDTH = 4.0;
const float FIELD_LINE_HALO = 0.35;
// Their colours (false colour), and the pulses of plasma flowing along them to the poles: pulses
// per loop, and their period (a whole number of them in TIME_WRAP in src/SV/Universe/CompactObject.cpp)
const vec3 FIELD_LINE_COLOUR = vec3(0.55, 0.4, 1.0);
const vec3 FIELD_LINE_CORE_COLOUR = vec3(0.85, 0.8, 1.0);
const float FIELD_LINE_PULSES = 3.0;
const float FIELD_LINE_PULSE_PERIOD = 40.0;

// The companions: their glow just past their limbs (the width in their radii, and its brightness
// relative to their surfaces'), how finely a Roche lobe's surface is marched to (of its radius),
// and their gravity darkening (von Zeipel 1924: temperature goes as surface gravity to this power,
// in stars with radiative and with convective envelopes (Lucy 1967))
const float COMPANION_GLOW_WIDTH = 0.12;
const float COMPANION_GLOW = 0.12;
const int ROCHE_MARCH_STEPS = 48;
const float ROCHE_PRECISION = 2e-4;
const float RADIATIVE_GRAVITY_DARKENING = 0.25;
const float CONVECTIVE_GRAVITY_DARKENING = 0.08;
// Convection cells to a companion's radius (they show in cool stars only: see Granulation)
const float COMPANION_GRANULES = 40.0;
// Over the granules, the boiling of far larger cells (giant cells and supergranules, cells per
// radius), threaded with brighter veins where they meet: the change in temperature they make (of
// the star's), strongest in cool stars with deep convective envelopes, and how fast they churn
// (noise units per unit time)
const float CONVECTION_CELLS = 4.5;
const float CONVECTION_CONTRAST = 0.12;
const float CONVECTION_RATE = 0.003;
// Towards L1 a donor's cells are drawn out by the tide into streaks converging on the nose, where
// its gas spills into the stream: how much they are stretched
const float TIDAL_STRETCH = 4.0;
// Just past a companion's limb: a thin, bright chromosphere (its height in the star's radii and
// brightness relative to the surface), and flames of hotter gas licking up from it (prominences
// and spicules: cells around the limb, how high they reach and how bright they are)
const float CHROMOSPHERE_HEIGHT = 0.012;
const float CHROMOSPHERE = 0.35;
const float FLAME_CELLS = 16.0;
const float FLAME_RISE = 4.0; // Noise units per star radius upwards
const float FLAME_HEIGHT = 0.08;
const float FLAME = 0.5;

// The stream: its glow reaches this many widths from its axis; clumps of gas (this many widths
// long) flow along it at this speed (Schwarzschild radii per unit time), each set remade every
// STREAM_PERIOD (looping as the surface's); the hot spot where it strikes the disc is this many
// of its widths across and this much brighter
const float STREAM_REACH = 2.5;
const float STREAM_CLUMP = 2.5;
const float STREAM_SPEED = 0.15;
const float STREAM_PERIOD = 200.0;
const float HOT_SPOT_SIZE = 0.8;
const float HOT_SPOT_GAIN = 2.5;
// The stream's gas is drawn into fibres along it (this many to its width, each this many widths
// long), twisting round its axis (radians from L1 to the disc), and its edges fray into wisps
const float STREAM_FIBRES = 2.2;
const float STREAM_FIBRE_LENGTH = 6.0;
const float STREAM_TWIST = 5.0;
const float STREAM_FRAY = 0.45;
// The stream's gas, splashed by its impact, trails round the disc's rim downstream of the hot spot:
// how far (radians), how wide (of the radius) and how bright (of the stream's)
const float SPLASH_LENGTH = 1.1;
const float SPLASH_WIDTH = 0.06;
const float SPLASH = 1.2;

// ---- The feeding's details (each switched by its uniform: 0 for none) -------------------------
// The tide's two spiral arms: where they begin (of the outer radius) and how much brighter,
// hotter and denser the gas along them is
const float SPIRAL_INNER = 0.3;
const float SPIRAL_GAIN = 2.0;
const float SPIRAL_HEAT = 0.15;
// The rim: its width across (of its radius), how opaque a crossing of its middle is, and how
// bright its gas glows (of the disc's), lit from inside by the middle's X-rays
const float RIM_WIDTH = 0.05;
const float RIM_DEPTH = 1.5;
const float RIM_GLOW = 0.4;
// Where the stream strikes it: how much the rim swells (of its radius), over how far downstream
// and upstream (radians), how bright the shock is (of the stream's) and how high its spray is
// thrown (in the swollen rim's heights)
const float SHOCK_SWELL = 0.06;
const float SHOCK_DOWNSTREAM = 0.6;
const float SHOCK_UPSTREAM = 0.12;
const float SHOCK_GAIN = 2.0;
const float SPRAY_HEIGHT = 1.6;
// The overflow: how far round it skims (radians) before it reaches its innermost (this fraction of
// the impact's radius), and its width (of the impact's radius)
const float OVERFLOW_LENGTH = 3.2;
const float OVERFLOW_INNER = 0.45;
const float OVERFLOW_WIDTH = 0.035;
// Light from the disc's middle on the gas round it: how brightly it lights the stream's near side (of
// the stream's own glow) and the donor's face, and how much the stream's core shades its far side
const float STREAM_LIT = 0.3;
const float STREAM_SHADE = 1.6;
const float DONOR_LIT = 0.12;
// The stream's dense core: its width (of the stream's), and how much hotter it is than the sheath
const float STREAM_CORE = 0.42;
const float STREAM_CORE_HEAT = 0.35;
// The disc's streaks as relief, lit from its middle: how far towards it the relief is compared (of the
// radius), and how strongly slopes facing it are lit, and those turned away shaded
const float RELIEF_STEP = 0.022;
const float RELIEF = 1.5;
// The lens flare: a streak across the view through the disc's bright middle (its height and reach,
// of the view's height), as an anamorphic lens draws it
const float FLARE_HEIGHT = 0.0035;
const float FLARE_REACH = 0.22;
// The donor's nose: how much hotter its gas is where it funnels into L1
const float NOSE_HEAT = 0.3;
// The wind: its streamers (cells around the star) and how fast they flow out (the star's radii
// per unit time)
const float WIND_STREAMERS = 7.0;
const float WIND_SPEED = 0.004;
// The curtains: their thickness (star radii, at the star; thicker further out), how much of their
// field lines' azimuths are lit (the lines whose loops lie close to the disc's plane), and their
// streaks' flow speed (of the line, per unit time)
const float CURTAIN_WIDTH = 0.2;
const float CURTAIN_SPREAD = 0.45;
const float CURTAIN_FLOW = 0.02;
const vec3 CURTAIN_HOT_COLOUR = vec3(0.75, 0.85, 1.0);
// The corona's colour, and how much flatter than round it is
const vec3 CORONA_COLOUR = vec3(0.6, 0.75, 1.0);
const float CORONA_FLATTENING = 1.8;

// The stars drawn over the sky map: layers of them, each star in a cell of a grid around the sky's
// sphere (cells per radian), the cells this likely to have one where the sky is emptiest and this
// much more where its stars crowd most (in the band, as the map says), and their faintest and
// brightest (as a power of a random number, so most are faint)
const int STAR_LAYERS = 3;
const float STAR_CELLS[STAR_LAYERS] = float[](60.0, 170.0, 300.0);
const float STAR_CHANCE[STAR_LAYERS] = float[](0.1, 0.02, 0.0);
const float STAR_CROWDING[STAR_LAYERS] = float[](0.05, 0.3, 0.8);
const vec3 STAR_BRIGHTNESS[STAR_LAYERS] = vec3[](vec3(0.012, 2.5, 18.0), vec3(0.008, 0.3, 10.0), vec3(0.007, 0.04, 4.0));
// How much a lensed star can brighten, where the lensing stretches the sky across more pixels
const float MAX_MAGNIFICATION = 6.0;
const float TAU = 6.28318531;

vec3 Blackbody(float temperature)
{
    float x = BlackbodyIndex(temperature);
    int i = min(int(x), BLACKBODY_SAMPLES - 2);
    return mix(uObject.blackbody[i].rgb, uObject.blackbody[i + 1].rgb, x - float(i));
}

vec3 StarColour(float temperature)
{
    return Blackbody(temperature);
}

// A colour made more vivid (saturation over 1) or paler (under 1): each channel's ratio to the
// luminance raised to the saturation, keeping the luminance. (A cool star's blackbody is only a
// pale orange, 1.3 : 0.95 : 0.65 at 4500 K, so making it the fiery orange of artists' impressions
// takes a power, not a linear stretch.)
vec3 Saturate(vec3 colour, float saturation)
{
    const vec3 LUMINANCE = vec3(0.2126, 0.7152, 0.0722);
    float luminance = dot(colour, LUMINANCE);
    if (luminance <= 0.0)
        return colour;
    vec3 ratio = pow(max(colour / luminance, vec3(1e-4)), vec3(saturation));
    return luminance * ratio / max(dot(ratio, LUMINANCE), 1e-4);
}

// A companion's (or its stream's) colour, by the companions' colour saturation
vec3 Vivid(vec3 colour)
{
    return Saturate(colour, uObject.discShape.w);
}

// The Doppler factor (observed / emitted frequency) of gas moving at `speed` (fraction of c) in
// direction `motion`, seen by light leaving it in direction `towardsCamera`
float DopplerFactor(float speed, vec3 motion, vec3 towardsCamera)
{
    float gamma = inversesqrt(1.0 - speed * speed);
    return 1.0 / (gamma * (1.0 - speed * dot(motion, towardsCamera)));
}

float Resolved(float frequency, float footprint);

// The disc's gas's colour at an (observed) temperature, by its colour saturation: whitened under 1,
// a blackbody's at 1, more vivid over it
vec3 DiscColour(float temperature)
{
    float saturation = uObject.discShape.z;
    return saturation <= 1.0 ? mix(vec3(1.0), Blackbody(temperature), saturation) : Saturate(Blackbody(temperature), saturation);
}

// How dense the disc's gas is at radius r and angle phi (about 0 to 1): streaks carried round with
// the gas, grained with finer filaments while they are larger than `footprint` (a pixel's size at
// the object)
float DiscStructure(float r, float phi, float footprint)
{
    // Kepler: the angular speed of a circular orbit (GM = 1/2 in these units)
    float angularSpeed = sqrt(0.5 / (r * r * r));
    float streaks = 0.0;
    float filaments = 0.0;
    for (int layer = 0; layer < 2; layer++)
    {
        float t = uObject.centre.w + float(layer) * 0.5 * FLOW_PERIOD;
        float cycle = floor(t / FLOW_PERIOD);
        float age = t - cycle * FLOW_PERIOD;
        float weight = 1.0 - abs(2.0 * age / FLOW_PERIOD - 1.0);
        float angle = phi - angularSpeed * age;
        vec3 seed = fract(cycle * vec3(0.1373, 0.7311, 0.5197)) * 97.0;
        // Around the orbit on a circle (so it joins up), across it in log r
        vec2 around = vec2(cos(angle), sin(angle));
        vec3 q = vec3(around / STREAK_LENGTH, log(r) / STREAK_WIDTH) + seed;
        streaks += weight * Fbm(q);
        vec3 f = vec3(around / FILAMENT_LENGTH, log(r) / FILAMENT_WIDTH) + seed.zxy;
        filaments += weight * (0.65 * Noise(f) + 0.35 * Noise(f * vec3(1.0, 1.0, 2.3) + 31.7));
    }
    filaments = mix(0.5, filaments, Resolved(1.0 / (FILAMENT_WIDTH * r), footprint));
    return smoothstep(0.2, 0.8, streaks) * (0.55 + 0.9 * filaments);
}

// The disc's gas at radius r (in its plane, at angle phi), seen along `direction`: rgb = the light it
// gives off (as seen, with a whole vertical crossing's worth of gas), a = the opacity of a vertical
// crossing (0 outside the disc)
vec4 DiscGas(float r, float phi, vec3 direction, float footprint)
{
    float inner = uObject.disc.x;
    float outer = uObject.disc.y;
    if (r < inner || r > outer)
        return vec4(0.0);

    float structure = DiscStructure(r, phi, footprint);
    float turbulence = uObject.discLook.w;
    // The donor's tide raises two trailing spiral arms of denser, hotter gas in the outer disc,
    // fixed to its orbit (so they turn with it, not with the gas), broken up by the streaks
    // (`between`: how much the gas between them is thinned)
    float arms = 0.0, between = 0.0;
    if (uObject.discDepth.x > 0.0)
    {
        float donorAngle = atan(uObject.rocheFrame.z, uObject.rocheFrame.x);
        float phase = 2.0 * (phi - donorAngle + uObject.discDepth.y * log(r / outer));
        float reach = uObject.discDepth.x * smoothstep(SPIRAL_INNER * outer, 0.75 * outer, r);
        arms = reach * pow(max(0.5 + 0.5 * cos(phase), 0.0), 6.0) * (0.5 + 0.7 * structure);
        between = min(reach, 1.0) * (1.0 - smoothstep(0.0, 0.5, arms));
    }
    // Fading out towards the outer edge, where (as it does) the gas breaks up into the densest
    // streaks, trailing wisps (the arms reaching further out)
    float fade = 1.0 - smoothstep(mix(inner, outer, 0.4), outer, r);
    fade = max(fade, min(0.7 * arms, 1.0) * (1.0 - smoothstep(0.9 * outer, outer, r)));
    float wisps = smoothstep(0.85 - fade, 1.25 - fade, structure) * (1.0 - smoothstep(0.92 * outer, outer, r));
    float edges = smoothstep(inner, inner * 1.12, r) * mix(fade, wisps, turbulence);
    // The streaks vary the gas's brightness more than its opacity, so the disc stays mostly solid
    float alpha = clamp(uObject.disc.z * edges * mix(1.0, 0.4 + 0.6 * structure, turbulence) * (1.0 - 0.3 * between + 0.6 * arms), 0.0, 0.999);
    // The stream's splash, trailing round the rim from where it strikes (the gas turns
    // anticlockwise, the way phi increases), in the streaks
    float splash = 0.0;
    if (uObject.impact.z > 0.0)
    {
        float downstream = mod(phi - uObject.impact.x, TAU);
        float across = (r - uObject.impact.y) / (SPLASH_WIDTH * uObject.impact.y * (1.0 + 0.5 * downstream));
        splash = exp(-downstream / SPLASH_LENGTH - across * across) * smoothstep(0.2, 0.9, structure);
        // Some of the stream's gas skims over the rim and across the disc's face, curving inwards
        // as it goes round, widening and thinning out
        if (uObject.streamImpact.y > 0.0)
        {
            float k = downstream / OVERFLOW_LENGTH;
            float path = uObject.impact.y * mix(1.0, OVERFLOW_INNER, smoothstep(0.0, 1.0, k));
            float off = (r - path) / (OVERFLOW_WIDTH * uObject.impact.y * (1.0 + 2.0 * k));
            splash += uObject.streamImpact.y * exp(-off * off) * (1.0 - smoothstep(0.55, 1.0, k)) * (0.3 + 0.9 * structure);
        }
    }
    float splashAlpha = clamp(uObject.streamLook.z * 2.0 * splash, 0.0, 0.95);
    if (alpha <= 0.0 && splashAlpha <= 0.0)
        return vec4(0.0);

    // The thin disc's temperature: falling outwards, and to nothing at the inner edge (where the gas
    // stops orbiting and falls in)
    float x = r / inner;
    float profile = pow(x, -0.75) * pow(max(1.0 - inversesqrt(x), 0.0), 0.25) / PROFILE_PEAK;
    float temperature = uObject.discLook.z * profile * (1.0 + SPIRAL_HEAT * arms);

    // Seen from the camera: shifted by the gas's orbital motion (anticlockwise seen from +y, at its
    // speed measured by an observer at rest there) and by climbing out of the gravity
    vec3 orbit = vec3(-sin(phi), 0.0, cos(phi));
    float speed = min(sqrt(0.5 / max(r - 1.0, 1e-3)), 0.99);
    float doppler = DopplerFactor(speed, orbit, -direction);
    float gravity = sqrt(1.0 - 1.0 / r);
    float shift = mix(1.0, doppler, uObject.discLook.x) * mix(1.0, gravity, uObject.discLook.y);

    // Its brightness: as the temperature profile to the falloff's power (4, the bolometric T^4,
    // as it would be seen; less for a broader disc), times the shift's fourth power (the beaming).
    // Its colour: a blackbody's at the shifted temperature, whitened by the saturation.
    float observed = temperature * shift;
    float brightness = pow(profile, uObject.discShape.y) * pow(shift, 4.0) * mix(1.0, 0.25 + 1.5 * structure, turbulence) *
                       (1.0 - 0.45 * between + SPIRAL_GAIN * arms);
    // A thin sheet's streaks stand up from it as ridges: the light from the middle falls on their inner
    // slopes, and leaves the outer ones in shade
    if (uObject.discShape.x <= 0.0 && turbulence > 0.0)
    {
        float inwards = DiscStructure(r * (1.0 - RELIEF_STEP), phi, footprint);
        float slope = (structure - inwards) * RELIEF * turbulence * smoothstep(1.5 * inner, 4.0 * inner, r);
        brightness *= clamp(1.0 + slope + 0.5 * arms * RELIEF * turbulence * structure, 0.3, 2.4);
    }
    vec3 gas = uObject.disc.w * brightness * DiscColour(observed);
    if (splashAlpha <= 0.0)
        return vec4(gas, alpha);
    // The splash: the stream's gas, heated where it struck and cooling as it trails away, shifted
    // as the disc's is
    float downstream = mod(phi - uObject.impact.x, TAU);
    float hotSpot = uObject.streamLook.y * mix(0.9, 1.4, exp(-downstream / (0.3 * SPLASH_LENGTH)));
    vec3 splashLight = SPLASH * uObject.streamLook.x * Vivid(Blackbody(hotSpot * shift)) * pow(shift, 4.0) * (0.4 + 1.2 * splash);
    float total = 1.0 - (1.0 - alpha) * (1.0 - splashAlpha);
    return vec4((alpha * gas + splashAlpha * splashLight) / total, total);
}

// A thin disc: adds its light where the ray (heading in `direction`) crosses it at `hit`, and dims
// what is behind it
void AddDiscSheet(vec3 hit, vec3 direction, float footprint, inout vec3 light, inout float transmittance)
{
    vec4 gas = DiscGas(length(hit.xz), atan(hit.z, hit.x), direction, footprint);
    light += transmittance * gas.a * gas.rgb;
    transmittance *= 1.0 - gas.a;
}

// A thick disc: adds the light of its gas along a step of the ray (`segment` long, heading in
// `direction`) sampled at p, and dims what is behind it. Its gas falls off from the midplane as a
// Gaussian, its scale height growing with the radius (the disc flares), and a vertical crossing of
// it is as opaque as the thin disc.
void AddDiscVolume(vec3 p, vec3 direction, float segment, float footprint, inout vec3 light, inout float transmittance)
{
    float r = length(p.xz);
    float height = uObject.discShape.x * r;
    if (abs(p.y) > DISC_REACH * height)
        return;
    vec4 gas = DiscGas(r, atan(p.z, p.x), direction, footprint);
    if (gas.a <= 0.0)
        return;
    // Extinction per unit length: the Gaussian, normalised so its column is the vertical crossing's
    // optical depth
    float y = p.y / height;
    float extinction = -log(1.0 - gas.a) * exp(-0.5 * y * y) / (2.5066283 * height);
    float a = 1.0 - exp(-extinction * segment);
    light += transmittance * a * gas.rgb;
    transmittance *= 1.0 - a;
}

// The jets' width at height h above the disc
float JetWidth(float h)
{
    return JET_BASE_WIDTH + h * uObject.jets.z;
}

// The light the jets give off per unit length at p, seen along `direction`
vec3 JetEmission(vec3 p, vec3 direction)
{
    float h = abs(p.y);
    float jetLength = uObject.jets.w;
    if (h < 1.0 || h > 2.0 * jetLength)
        return vec3(0.0);
    float width = JetWidth(h);
    float core = exp(-2.0 * dot(p.xz, p.xz) / (width * width));
    if (core < 1e-3)
        return vec3(0.0);

    float side = sign(p.y);
    float speed = uObject.jets.y;
    // Brightest at the base, fading along the jet
    float along = smoothstep(1.0, 3.0, h) * exp(-h / jetLength) * (1.0 + 4.0 * exp(-h / (0.1 * jetLength)));
    // Knots of brighter gas, flowing out
    float flow = (h - speed * uObject.centre.w) / JET_KNOT_SIZE;
    float knots = Noise(vec3(p.x / width, flow, p.z / width + side * 17.0));
    knots = 0.15 + 1.7 * knots * knots;
    // Beamed: brighter in the jet coming towards the camera (as D^3, for blobs of gas)
    float doppler = DopplerFactor(speed, vec3(0.0, side, 0.0), -direction);
    // Spread over the jet's width (a jet widening as it goes is fainter across)
    float spread = JET_BASE_WIDTH / width;
    vec3 colour = mix(JET_COLOUR, vec3(1.0), 0.5 * core * core);
    return colour * uObject.jets.x * core * along * knots * spread * doppler * doppler * doppler;
}

// A direction in the neutron star's own frame, turning with it, with y along the magnetic axis
vec3 StarFrame(vec3 v)
{
    vec3 axis = uObject.magnetic.xyz;
    vec3 across = uObject.surface.xyz;
    return vec3(dot(v, across), dot(v, axis), dot(v, cross(axis, across)));
}

// For things animated by noise that doesn't repeat: two copies (0 and 1), half a period apart,
// each remade every period and fading in and out, so they loop when the time wraps. Returns the
// copy's time into its period and its weight (the two's weights add to 1), and which period it's in.
vec2 LoopPhase(float period, int copy, out float cycle)
{
    float t = uObject.centre.w + float(copy) * 0.5 * period;
    cycle = floor(t / period);
    float age = t - cycle * period;
    return vec2(age, 1.0 - abs(2.0 * age / period - 1.0));
}

// An offset into noise for each period of a loop
vec3 LoopSeed(float cycle, int copy)
{
    return fract(cycle * vec3(0.1373, 0.7311, 0.5197) + float(copy) * vec3(0.37, 0.53, 0.29)) * 97.0;
}

// 1 while features of this frequency are resolved, falling to 0 as they shrink under a pixel
// (`footprint`, in the same units)
float Resolved(float frequency, float footprint)
{
    return 1.0 - smoothstep(0.1, 0.4, frequency * footprint);
}

// Cellular noise: the distances to the nearest and second nearest of a jittered grid of points
vec2 Cells(vec3 p)
{
    vec3 base = floor(p);
    vec3 f = p - base;
    vec2 d = vec2(8.0);
    for (int z = -1; z <= 1; z++)
    {
        for (int y = -1; y <= 1; y++)
        {
            for (int x = -1; x <= 1; x++)
            {
                vec3 o = vec3(x, y, z);
                vec3 cell = base + o;
                vec3 point = o + vec3(Hash(cell), Hash(cell + 17.3), Hash(cell + 41.9)) - f;
                float distance2 = dot(point, point);
                if (distance2 < d.x)
                {
                    d.y = d.x;
                    d.x = distance2;
                }
                else if (distance2 < d.y)
                {
                    d.y = distance2;
                }
            }
        }
    }
    return sqrt(d);
}

// 1, rising as one of the beams (along the magnetic axis) points along `direction`
float BeamPulse(vec3 direction, float gain)
{
    float angle = acos(min(abs(dot(uObject.magnetic.xyz, direction)), 1.0)) / uObject.beams.y;
    return 1.0 + gain * sign(uObject.beams.x) * exp(-angle * angle);
}

// The light the neutron star's beams give off per unit length at p: cones along the magnetic
// axis, both ways, fading out
vec3 BeamEmission(vec3 p)
{
    float radius = uObject.star.x;
    float r = length(p);
    if (r < radius)
        return vec3(0.0);
    vec3 b = StarFrame(p) / r;
    float across = acos(min(abs(b.y), 1.0)) / uObject.beams.y;
    if (across > 4.0)
        return vec3(0.0);
    float along = smoothstep(radius, 1.3 * radius, r) * exp(-(r - radius) / uObject.beams.z) * radius / r;

    // Streaks flowing out along them
    float streaks = 0.0;
    for (int copy = 0; copy < 2; copy++)
    {
        float cycle;
        vec2 phase = LoopPhase(BEAM_PERIOD, copy, cycle);
        vec3 q = vec3(1.5 * b.x / uObject.beams.y, (r - BEAM_FLOW_SPEED * phase.x) / (BEAM_STREAK_LENGTH * radius), 1.5 * b.z / uObject.beams.y);
        streaks += phase.y * Noise(q + sign(b.y) * 13.0 + LoopSeed(cycle, copy));
    }
    float glow = exp(-across * across) * (0.55 + 0.9 * streaks);
    float core = exp(-across * across / (BEAM_CORE_WIDTH * BEAM_CORE_WIDTH));
    return uObject.beams.x * along * (glow * BEAM_COLOUR + 2.0 * core * BEAM_CORE_COLOUR);
}

// The width of the neutron star's field lines' cores at distance r
float FieldLineWidth(float r)
{
    return FIELD_LINE_WIDTH * uObject.star.x * (0.5 + 0.5 * r / uObject.star.x);
}

// The light the plasma along the neutron star's field lines gives off per unit length at p, and
// how far p is from the nearest line (roughly: to size the ray's steps)
vec3 FieldLines(vec3 p, out float clearance)
{
    float radius = uObject.star.x;
    float r = length(p);
    vec3 b = StarFrame(p) / r;
    float c = b.y;                              // cos(angle from the magnetic axis)
    float s = sqrt(max(1.0 - c * c, 1e-6));     // and its sine
    float width = FieldLineWidth(r);

    // Where p is in the grid of cells: across the loops (log L) and around the axis (untwisted)
    float logSpacing = log(FIELD_LINE_SPACING);
    float u = log(r / (s * s * radius * FIELD_LINE_INNER)) / logSpacing;
    float v = (atan(b.z, b.x) - FIELD_LINE_TWIST * c) * FIELD_LINES_AROUND / TAU;
    float cellCount = log(FIELD_LINE_OUTER / FIELD_LINE_INNER) / logSpacing;
    // How far one cell is, here, across the loops (along the gradient of L) and around the axis
    float cellU = r * s * logSpacing * inversesqrt(1.0 + 3.0 * c * c);
    float cellV = r * s * TAU / FIELD_LINES_AROUND;
    // Lines in cells further than the 3 x 3 around p's are at least a cell away
    clearance = min(cellU, cellV);

    float pulseTime = uObject.centre.w * TAU / FIELD_LINE_PULSE_PERIOD;
    vec3 light = vec3(0.0);
    for (int i = -1; i <= 1; i++)
    {
        for (int j = -1; j <= 1; j++)
        {
            vec2 cell = floor(vec2(u, v)) + vec2(i, j);
            if (cell.x < 0.0 || cell.x >= cellCount)
                continue;
            vec3 key = vec3(cell.x, mod(cell.y, FIELD_LINES_AROUND), 5.0);
            if (Hash(key) > FIELD_LINE_CHANCE)
                continue;
            vec4 h = vec4(Hash(key + 11.3), Hash(key + 23.9), Hash(key + 37.1), Hash(key + 51.7));
            float lineU = cell.x + 0.5 + FIELD_LINE_JITTER * (2.0 * h.x - 1.0);
            float lineV = cell.y + 0.5 + FIELD_LINE_JITTER * (2.0 * h.y - 1.0) + FIELD_LINE_WOBBLE * sin(4.0 * c + TAU * h.z);
            float du = (u - lineU) * cellU;
            float dv = (v - lineV) * cellV;
            float distance2 = du * du + dv * dv;
            clearance = min(clearance, sqrt(distance2));

            // A thin core in a soft halo, each adding up to about its brightness across the line
            float x2 = distance2 / (width * width);
            float core = exp(-x2);
            float halo = FIELD_LINE_HALO / FIELD_LINE_HALO_WIDTH * exp(-x2 / (FIELD_LINE_HALO_WIDTH * FIELD_LINE_HALO_WIDTH));
            // Some lines brighter than others, with pulses of plasma flowing along them to the poles
            float pulse = 0.65 + 0.35 * sin(FIELD_LINE_PULSES * 3.14159265 * abs(c) - pulseTime + TAU * h.w);
            float brightness = 0.3 + 0.7 * h.w * h.w;
            light += brightness * pulse * (core * FIELD_LINE_CORE_COLOUR + halo * FIELD_LINE_COLOUR);
        }
    }
    float fade = smoothstep(FIELD_LINE_REACH * radius, 0.4 * FIELD_LINE_REACH * radius, r) * radius / r;
    return light * uObject.beams.w * fade / (1.7725 * width);
}

// The neutron star surface's brightness at b (on the unit sphere, in the star's frame) at time t
// into a pattern seeded by `seed`: about 0.5 to 2, brightest along the veins. `footprint` is a
// pixel's size on the unit sphere.
float SurfacePattern(vec3 b, float t, vec3 seed, float footprint)
{
    float s = t * SURFACE_RATE;
    // The plasma flows in broad eddies: warp everything by a slowly changing field
    vec3 w = b * 2.0 + seed;
    vec3 warp = vec3(snoise(vec4(w, s)), snoise(vec4(w + 17.0, s)), snoise(vec4(w + 31.0, s)));
    vec3 q = b + 0.1 * warp + seed;

    // Broad mottling: dimmer basins between brighter swells
    float mottle = 0.5 + 0.5 * noise(vec4(q * 3.0, s * 2.0), 3, 1.0, 0.5);
    // Bright veins along the edges of the cells, and finer ones, curled further by the warp
    vec2 cells = Cells(q * SURFACE_CELLS);
    float veins = 1.0 - smoothstep(0.0, 0.15, cells.y - cells.x);
    vec2 fine = Cells(q * SURFACE_FINE_CELLS + 0.6 * warp);
    float fineVeins = 1.0 - smoothstep(0.0, 0.2, fine.y - fine.x);
    veins = mix(SURFACE_VEIN_MEAN, veins, Resolved(SURFACE_CELLS, footprint));
    fineVeins = mix(SURFACE_VEIN_MEAN, fineVeins, Resolved(SURFACE_FINE_CELLS, footprint));
    // Each cell a little brighter towards its middle
    float centre = mix(0.5, 1.0 - smoothstep(0.0, 0.6, cells.x), Resolved(SURFACE_CELLS, footprint));

    float detail = uObject.surface.w;
    return 0.3 + 0.45 * mottle + detail * (0.15 * centre + 0.9 * veins + 0.5 * fineVeins);
}

float CurtainFootprint(vec3 b);

// The neutron star's surface where the ray (heading in `direction`) lands at normal n: blue-white
// plasma, white-hot along its veins and at its middle, and the hot spots at its magnetic poles
vec3 NeutronStarSurface(vec3 n, vec3 direction)
{
    float radius = uObject.star.x;
    // Climbing out of the star's gravity reddens and dims its light
    float shift = mix(1.0, sqrt(1.0 - 1.0 / radius), uObject.discLook.y);
    float dim = pow(shift, 4.0);
    float mu = max(dot(n, -direction), 0.0);

    // The plasma, in the star's frame so it turns with it
    vec3 b = StarFrame(n);
    float footprint = uObject.sky.z * length(uFrame.cameraPosition.xyz - uObject.centre.xyz) / radius;
    float level = 0.0;
    for (int copy = 0; copy < 2; copy++)
    {
        float cycle;
        vec2 phase = LoopPhase(SURFACE_PERIOD, copy, cycle);
        level += phase.y * SurfacePattern(b, phase.x, LoopSeed(cycle, copy), footprint);
    }

    // Darker towards the limb, where its light leaves through more of its atmosphere, and
    // white-hot in the middle of its face
    float limb = 0.25 + 0.75 * pow(mu, 0.7) + 0.6 * pow(mu, 4.0);
    float heat = level * limb;
    // Coloured from the star's temperature (saturated, so a hot star is a deep blue): deep where
    // it's dim, through the star's own colour, to white where it's hottest
    vec3 tint = Blackbody(uObject.star.z * shift);
    tint /= max(max(tint.r, tint.g), tint.b);
    vec3 colour = mix(0.5 * pow(tint, vec3(5.0)), pow(tint, vec3(3.0)), smoothstep(0.1, 0.7, heat));
    colour = mix(colour, mix(tint, vec3(1.0), 0.75), smoothstep(0.9, 2.0, heat));
    vec3 light = uObject.star.y * dim * heat * colour;

    // Hot spots at the magnetic poles, in a softer glow, flashing as a beam (along the axis) sweeps
    // past the light leaving here towards the camera
    float angle = acos(min(abs(b.y), 1.0));
    float spotRadius = acos(uObject.star.w);
    float spot = smoothstep(spotRadius, 0.4 * spotRadius, angle) + 0.3 * exp(-pow(angle / (2.0 * spotRadius), 2.0));
    light += spot * uObject.magnetic.w * BeamPulse(-direction, PULSE_GAIN) * dim * HOT_SPOT_COLOUR;
    // Where the curtains' gas lands: arcs of a ring round each pole
    if (uObject.engine.x > 0.0)
        light += 1.5 * uObject.engine.x * uObject.magnetic.w * CurtainFootprint(b) * dim * HOT_SPOT_COLOUR;
    return light;
}

// The neutron star's glare, around a ray that came as close as `closest` (star radii) to its centre
vec3 Glare(float closest)
{
    float x = max(closest - 1.0, 0.0) / max(uObject.glare.y, 1e-3);
    float core = exp(-x / GLARE_CORE_WIDTH);
    float halo = GLARE_HALO / (1.0 + (x * x) / (GLARE_HALO_WIDTH * GLARE_HALO_WIDTH));
    // Flaring as a beam sweeps past the camera
    float pulse = BeamPulse(normalize(uFrame.cameraPosition.xyz - uObject.centre.xyz), GLARE_PULSE_GAIN);
    return uObject.glare.x * pulse * (core * GLARE_CORE_COLOUR + halo * GLARE_HALO_COLOUR);
}

// ---- Companion stars ---------------------------------------------------------------------------

// (No spots are drawn on the companions: see Starspots in Photosphere.glsl)
float SpotActivity(vec3 site)
{
    return 0.0;
}

bool IsDonor(int i)
{
    return uObject.companionLook[i].z > 0.5;
}

// A point (from the object) in the donor's orbit's units and frame: x from the centre of mass
// towards the donor, y along the orbit, z out of the orbit's plane
vec3 ToRoche(vec3 p)
{
    vec3 towards = uObject.rocheFrame.xyz;
    vec3 along = vec3(-towards.z, 0.0, towards.x);
    return vec3(dot(p, towards), dot(p, along), p.y) / uObject.rocheFrame.w + vec3(uObject.roche.x - 1.0, 0.0, 0.0);
}

// The potential of the gravity and the orbit's turning (RochePotential in
// src/SV/Universe/CompactObject.cpp), and its gradient
float RochePotential(vec3 q)
{
    float share = uObject.roche.x;
    float ra = max(length(q - vec3(share - 1.0, 0.0, 0.0)), 1e-6);
    float rd = max(length(q - vec3(share, 0.0, 0.0)), 1e-6);
    return -share / ra - (1.0 - share) / rd - 0.5 * dot(q.xy, q.xy);
}

vec3 RocheGradient(vec3 q)
{
    float share = uObject.roche.x;
    vec3 a = q - vec3(share - 1.0, 0.0, 0.0);
    vec3 d = q - vec3(share, 0.0, 0.0);
    float ra = max(length(a), 1e-6), rd = max(length(d), 1e-6);
    return share * a / (ra * ra * ra) + (1.0 - share) * d / (rd * rd * rd) - vec3(q.xy, 0.0);
}

// About how far p (from the object) is outside the donor's surface (Schwarzschild radii): the
// potential's excess over the surface's, over its slope, kept on the donor's side of L1 and
// within its bounding sphere (past which the turning's potential falls under the surface's again)
float DonorDistance(vec3 p)
{
    vec3 q = ToRoche(p);
    float separation = uObject.rocheFrame.w;
    float excess = (RochePotential(q) - uObject.roche.z) / max(length(RocheGradient(q)), 1e-4);
    float distance = max(excess, uObject.roche.y - q.x) * separation;
    return max(distance, length(p - uObject.companion[0].xyz) - uObject.companion[0].w);
}

// A star drawn out by the tide (the first companion, with uObject.starStretch): its radius across the
// axis (narrower, to keep its volume), and a vector with the axis shortened, so that it is a sphere
float StarWidth()
{
    return uObject.companion[0].w / (uObject.starStretch.w * sqrt(uObject.starStretch.w));
}

vec3 Unstretch(vec3 v)
{
    float longest = uObject.starStretch.w * sqrt(uObject.starStretch.w);
    return v - uObject.starStretch.xyz * dot(v, uObject.starStretch.xyz) * (1.0 - 1.0 / longest);
}

// Where along the straight step from p (`direction`, `segment` long) it first meets companion i,
// as a fraction of the step (or -1 if it doesn't)
float HitCompanion(int i, vec3 p, vec3 direction, float segment)
{
    vec3 centre = uObject.companion[i].xyz;
    float radius = uObject.companion[i].w;
    vec3 offset = p - centre;
    float b = dot(offset, direction);
    float c = dot(offset, offset) - radius * radius;
    float h = b * b - c;
    if (h < 0.0)
        return -1.0;
    h = sqrt(h);
    float enter = -b - h, leave = -b + h;
    if (leave < 0.0 || enter > segment)
        return -1.0;
    if (i == 0 && uObject.starStretch.w > 1.0)
    {
        // An ellipsoid, drawn out along an axis: a sphere with the axis shortened (its bounding
        // sphere's radius is its longest)
        vec3 o = Unstretch(offset), d = Unstretch(direction);
        float a = dot(d, d), half1 = dot(o, d), narrow = StarWidth();
        float inside = half1 * half1 - a * (dot(o, o) - narrow * narrow);
        if (inside < 0.0)
            return -1.0;
        float t = (-half1 - sqrt(inside)) / a;
        return t < 0.0 || t > segment ? -1.0 : t / segment;
    }
    if (!IsDonor(i))
        return max(enter, 0.0) / segment;

    // The donor's teardrop, marched to within its bounding sphere
    float t = max(enter, 0.0);
    float end = min(leave, segment);
    for (int k = 0; k < ROCHE_MARCH_STEPS; k++)
    {
        float d = DonorDistance(p + direction * t);
        if (d < ROCHE_PRECISION * radius)
            return t / segment;
        t += max(0.8 * d, 0.5 * ROCHE_PRECISION * radius);
        if (t > end)
            return -1.0;
    }
    return -1.0;
}

// The boiling of a star's large convection cells at p (a unit vector on it, in a frame turning with
// it): its change in temperature, in units of CONVECTION_CONTRAST (about -1 to 1), fading to none
// as the cells' finest detail shrinks under a pixel (`footprint`, of its radius). The cells are
// domain warped noise, so they swirl, with bright veins along the ridges between them.
float Convection(vec3 p, float footprint)
{
    float sum = 0.0;
    for (int copy = 0; copy < 2; copy++)
    {
        float cycle;
        vec2 phase = LoopPhase(SURFACE_PERIOD, copy, cycle);
        vec3 q = p * CONVECTION_CELLS + LoopSeed(cycle, copy) + phase.x * CONVECTION_RATE;
        vec3 warp = vec3(Noise(0.6 * q), Noise(0.6 * q + 19.1), Noise(0.6 * q + 37.7)) - 0.5;
        float cells = Fbm(q + 2.2 * warp);
        float veins = 1.0 - abs(2.0 * Noise(1.7 * q + 3.0 * warp + 51.3) - 1.0);
        sum += phase.y * (2.4 * (cells - 0.5) + 0.9 * (veins * veins * veins - 0.25));
    }
    // (Its finest octave has 8 times the cells' frequency)
    return sum * Resolved(CONVECTION_CELLS, footprint) * mix(0.6, 1.0, Resolved(8.0 * CONVECTION_CELLS, footprint));
}

// How strongly convection shows on a star at this temperature: most in cool stars, whose deep
// convective envelopes reach their surfaces, least in the hottest
float ConvectionStrength(float temperature)
{
    return mix(0.6, 1.0, 1.0 - smoothstep(5000.0, 12000.0, temperature));
}

// The light of companion i's surface at `hit` (from the object), seen along `direction`: a
// photosphere (limb darkened and granulated from its temperature: Photosphere.glsl), a donor's
// cooled where its lobe stretches it thin towards L1 (gravity darkening), and either heated on the
// side facing the object's X-rays
vec3 CompanionSurface(int i, vec3 hit, vec3 direction)
{
    vec3 centre = uObject.companion[i].xyz;
    float temperature = uObject.companionLook[i].x;
    float local = temperature;
    vec3 n;
    vec3 around; // Where on it, for its granules (in its orbit's turning frame for a donor)
    if (IsDonor(i))
    {
        vec3 q = ToRoche(hit);
        vec3 g = RocheGradient(q);
        vec3 towards = uObject.rocheFrame.xyz;
        vec3 along = vec3(-towards.z, 0.0, towards.x);
        n = normalize(g.x * towards + g.y * along + vec3(0.0, g.z, 0.0));
        float darkening = temperature > 7000.0 ? RADIATIVE_GRAVITY_DARKENING : CONVECTIVE_GRAVITY_DARKENING;
        local *= pow(clamp(length(g) / max(uObject.roche.w, 1e-6), 0.05, 2.0), darkening);
        around = normalize(q - vec3(uObject.roche.x, 0.0, 0.0));
    }
    else
    {
        n = i == 0 && uObject.starStretch.w > 1.0 ? normalize(Unstretch(Unstretch(hit - centre))) : normalize(hit - centre);
        around = n;
    }
    // Heated where the object's X-rays (from its disc, close to it) fall on it, as strongly as
    // `irradiation` says at its centre's distance (a donor's: the separation)
    float distance = length(hit);
    float facing = max(dot(n, -hit / distance), 0.0);
    float scale = IsDonor(i) ? uObject.rocheFrame.w : length(centre);
    float heating = 4.0 * uObject.companionLook[i].w * facing * (scale * scale) / (distance * distance);
    // The disc's rim shades a band round its middle (as seen from the object) from the X-rays:
    // there it is unheated, and gives back none of their light, its edges ragged as the rim is
    float lit = 1.0;
    if (i == 0 && uObject.donorLight.x > 0.0)
    {
        float elevation = abs(hit.y) / max(length(hit.xz), 1e-6);
        float edge = uObject.donorLight.y * (1.0 + 0.35 * (Noise(vec3(normalize(hit.xz) * 12.0, 3.1)) - 0.5));
        lit = mix(1.0, smoothstep(0.8 * edge, 1.8 * edge, elevation), uObject.donorLight.x * facing);
        heating *= lit;
    }
    local *= pow(1.0 + heating, 0.25);

    float radius = IsDonor(i) ? 0.75 * uObject.companion[i].w : uObject.companion[i].w;
    float footprint = uObject.sky.z * length(uFrame.cameraPosition.xyz - uObject.centre.xyz - hit) / radius;
    float granules = Granulation(around, COMPANION_GRANULES, uObject.centre.w * 0.01, footprint);
    // A donor's convection is drawn out towards L1 (-x in its frame) by the tide, into streaks
    // converging on the nose
    vec3 cells = around;
    if (IsDonor(i))
    {
        float nose = smoothstep(0.5, 0.98, -around.x);
        cells.x /= 1.0 + TIDAL_STRETCH * nose * nose;
        // Its gas, heated as it is squeezed through the nose into L1, glows
        local *= 1.0 + NOSE_HEAT * uObject.donorLight.z * pow(smoothstep(0.7, 0.99, -around.x), 2.0);
    }
    float convection = Convection(cells, footprint);
    local *= 1.0 + GRANULATION_CONTRAST * GranulationStrength(temperature) * granules +
             CONVECTION_CONTRAST * ConvectionStrength(temperature) * convection;

    float mu = max(dot(n, -direction), 0.0);
    // (Shaded, it gives back less light: the X-rays' reprocessed light is part of its glow)
    float shaded = 1.0 - 0.5 * (1.0 - lit) * min(8.0 * uObject.companionLook[i].w, 1.0);
    vec3 light = shaded * uObject.companionLook[i].y * Vivid(Blackbody(temperature) * PhotosphereLight(temperature, local, mu));
    // Hot stars' light hardly changes with their temperature here, so their surface would be flat:
    // it is mottled, and darkened to the limb, outright
    float hot = smoothstep(9000.0, 20000.0, temperature);
    light *= (1.0 + 0.45 * hot * convection) * mix(1.0, 0.35 + 0.8 * mu, 0.7 * hot);
    // And lit by the disc, in its own colour, across the face turned to it
    if (i == 0 && uObject.disc.y > 0.0)
    {
        float reach = uObject.disc.y / max(distance, 1e-3);
        light += DONOR_LIT * uObject.disc.w * lit * facing * (0.4 + 0.6 * mu) * 4.0 * reach * reach * DiscColour(uObject.discLook.z) *
                 (1.0 + 0.8 * convection);
    }
    return light;
}

// How much of companion i's light is drawn as a point rather than a disc: all of it once it is
// smaller than a pixel, none once it is a pixel or two across
float CompanionPointShare(int i)
{
    float distance = length(uFrame.cameraPosition.xyz - uObject.centre.xyz - uObject.companion[i].xyz);
    float pixels = uObject.companion[i].w / max(distance * uObject.sky.z, 1e-9);
    return 1.0 - smoothstep(0.6, 1.5, pixels);
}

// Companion i's glow, and its point (if it is too small to see as a disc), around a ray that came
// as close as `closest` to its centre, at `point` (from the object). Past its limb: a thin, bright
// chromosphere, flames licking up from it, and a wider, fainter glow. A donor's limb is its
// teardrop's (seen across the ray, through its centre).
vec3 CompanionGlow(int i, float closest, vec3 point)
{
    float radius = uObject.companion[i].w;
    // (A donor's bounding sphere is larger than it: its size is about its middle's width)
    float limb = IsDonor(i) ? 0.75 * radius : radius;
    float temperature = uObject.companionLook[i].x;
    vec3 surface = uObject.companionLook[i].y * Vivid(Blackbody(temperature));
    // (A ray that grazes it without the march finding it passes a little inside its surface: it is
    // taken as on its limb, or it would show as a dark speck there)
    float height = max(IsDonor(i) ? DonorDistance(point) / limb
                       : i == 0 && uObject.starStretch.w > 1.0 ? length(Unstretch(point - uObject.companion[0].xyz)) / StarWidth() - 1.0
                                                               : closest / limb - 1.0, 0.0);
    vec3 glow = vec3(0.0);
    {
        // Around its limb (in its orbit's turning frame for a donor, so the flames turn with it)
        vec3 around = IsDonor(i) ? normalize(ToRoche(point) - vec3(uObject.roche.x, 0.0, 0.0)) : normalize(point - uObject.companion[i].xyz);
        float flames = 0.0;
        for (int copy = 0; copy < 2; copy++)
        {
            float cycle;
            vec2 phase = LoopPhase(SURFACE_PERIOD, copy, cycle);
            // Tall and thin, rising: the noise changes slowly outwards, and moves out
            vec3 q = around * (FLAME_CELLS + FLAME_RISE * height - 0.004 * phase.x) + LoopSeed(cycle, copy);
            float n = Fbm(q + 0.8 * Noise(q * 0.4 + 9.7));
            flames += phase.y * n;
        }
        flames = smoothstep(0.42, 0.85, flames) * exp(-height / FLAME_HEIGHT);
        // Stronger, and reaching higher, at a donor's nose, where its gas spills into L1
        if (IsDonor(i) && uObject.donorLight.z > 0.0)
        {
            float nose = smoothstep(0.75, 0.99, -around.x);
            flames = max(flames, 0.0) * (1.0 + 2.0 * uObject.donorLight.z * nose) +
                     uObject.donorLight.z * nose * nose * exp(-height / (3.0 * FLAME_HEIGHT));
        }
        // Cooler, redder gas than the photosphere's (as the Sun's chromosphere glows in H-alpha)
        vec3 limbColour = uObject.companionLook[i].y * Vivid(Blackbody(0.8 * temperature));
        glow = COMPANION_GLOW * surface * exp(-height / COMPANION_GLOW_WIDTH) +
               (CHROMOSPHERE * exp(-height / CHROMOSPHERE_HEIGHT) + FLAME * flames) * limbColour;
    }

    float share = CompanionPointShare(i);
    if (share <= 0.0)
        return glow;
    float distance = length(uFrame.cameraPosition.xyz - uObject.centre.xyz - uObject.companion[i].xyz);
    float pixel = max(distance * uObject.sky.z, 1e-9);
    float coverage = limb / pixel;
    // A pixel wide, with the disc's light (pi coverage^2 pixels of it)
    float offset = closest / pixel;
    return glow * (1.0 - share) + share * surface * coverage * coverage * exp(-offset * offset);
}

// ---- The stream ----------------------------------------------------------------------------

// How far p is from the stream's axis, how far along it the nearest point is (0 at L1, 1 at the
// disc), the stream's width there, its direction, p's offset from it and its gas there. In two parts,
// each drawn by itself, where a disrupted star's debris has come back round and crosses itself (0: the
// part that has, or all of it; 1: the rest).
float StreamDistance(int part, vec3 p, out float along, out float width, out vec3 tangent, out vec3 offsetOut, out vec3 gas)
{
    int count = int(uObject.streamKind.x);
    int returned = int(uObject.streamKind.z);
    int from = part == 1 ? returned : 0;
    int to = part == 0 && returned > 0 ? returned : count - 1;
    float nearest = 1e18;
    along = 0.0;
    width = uObject.stream[0].w;
    tangent = vec3(1.0, 0.0, 0.0);
    offsetOut = vec3(0.0);
    gas = uObject.streamGas[0].xyz;
    for (int section = 0; section < STREAM_SECTIONS; section++)
    {
        int first = section * STREAM_SECTION;
        if (first >= count - 1)
            break;
        // (Nothing in it can be nearer than its sphere is)
        float outside = max(length(p - uObject.streamSections[section].xyz) - uObject.streamSections[section].w, 0.0);
        if (outside * outside >= nearest)
            continue;
        int last = min(first + STREAM_SECTION, count - 1);
        for (int i = max(first, from); i < min(last, to); i++)
        {
            vec3 a = uObject.stream[i].xyz;
            vec3 ab = uObject.stream[i + 1].xyz - a;
            float t = clamp(dot(p - a, ab) / max(dot(ab, ab), 1e-9), 0.0, 1.0);
            vec3 offset = p - a - ab * t;
            float distance2 = dot(offset, offset);
            if (distance2 < nearest)
            {
                nearest = distance2;
                offsetOut = offset;
                along = (float(i) + t) / float(count - 1);
                width = mix(uObject.stream[i].w, uObject.stream[i + 1].w, t);
                gas = mix(uObject.streamGas[i].xyz, uObject.streamGas[i + 1].xyz, t);
                tangent = ab;
            }
        }
    }
    tangent = normalize(tangent);
    return sqrt(nearest);
}

bool InStreamBounds(vec3 p)
{
    vec3 offset = p - uObject.streamBounds.xyz;
    return dot(offset, offset) < uObject.streamLook.w * uObject.streamLook.w;
}

// Adds the stream's light along a step of the ray (`segment` long) sampled at p, and dims what is
// behind it: hot gas flowing from L1 in fibres twisting round its axis, with frayed edges and
// clumps along it, hotter and brighter as it falls, to the hot spot where it strikes the disc's edge
void AddStream(int part, vec3 p, float segment, inout vec3 light, inout float transmittance)
{
    float along, width;
    vec3 tangent, offset, gas;
    float distance = StreamDistance(part, p, along, width, tangent, offset, gas);
    bool debris = uObject.streamKind.y > 0.5;
    // (A disrupted star's debris has no hot spot at its end)
    vec4 end = uObject.stream[int(uObject.streamKind.x) - 1];
    float spot = debris ? 1e6 : length(p - end.xyz) / (HOT_SPOT_SIZE * end.w);
    if (distance > STREAM_REACH * width && spot > STREAM_REACH)
        return;

    // Across it (in widths), turned by its twist, and along it (in widths, from L1)
    vec3 side = normalize(cross(tangent, vec3(0.0, 1.0, 0.0)));
    vec3 up = cross(side, tangent);
    vec2 uv = vec2(dot(offset, side), dot(offset, up)) / width;
    float twist = STREAM_TWIST * along;
    uv = mat2(cos(twist), sin(twist), -sin(twist), cos(twist)) * uv;
    // (Speeding up as it falls: along the travel time from L1 rather than the distance, so its
    // clumps and fibres move faster and are drawn out further down)
    float acceleration = uObject.streamImpact.z;
    float travelled = acceleration > 1e-3 ? log(1.0 + acceleration * along) / log(1.0 + acceleration) : along;
    float s = travelled * uObject.streamBounds.w / width;
    // Debris carries its texture with it, drawn out as it is, and glows as brightly along its length
    if (debris)
    {
        s = gas.z;
        along = 0.5;
    }

    // Fibres and clumps carried along it (as two sets, looping: see LoopPhase)
    float fibres = 0.0, clumps = 0.0;
    for (int copy = 0; copy < 2; copy++)
    {
        float cycle;
        vec2 phase = LoopPhase(STREAM_PERIOD, copy, cycle);
        vec3 seed = LoopSeed(cycle, copy);
        float flow = s - (debris ? 0.02 * phase.x : STREAM_SPEED * phase.x / width);
        fibres += phase.y * Fbm(vec3(uv * STREAM_FIBRES, flow / STREAM_FIBRE_LENGTH) + seed);
        clumps += phase.y * Noise(vec3(uv, flow) / STREAM_CLUMP + seed.zxy);
    }
    // Frayed: the fibres reach further out than its core
    float x = length(uv) * mix(1.0 + STREAM_FRAY, 1.0 - STREAM_FRAY, fibres);
    float strands = smoothstep(0.25, 0.75, fibres);
    // (Fading out before its glow is cut off, STREAM_REACH widths out: past its end, inside the hot
    // spot's sphere, its frayed gas would otherwise show the cut as a dome)
    // A dense, narrow core in a thin, ragged sheath
    float core = exp(-x * x / (STREAM_CORE * STREAM_CORE));
    float density = (0.9 * core + 0.6 * exp(-x * x) * (0.1 + 1.7 * strands)) * (0.45 + 1.1 * clumps) * smoothstep(0.0, 0.04, along) * gas.x *
                    (1.0 - smoothstep(0.6, 1.0, distance / (STREAM_REACH * width)));
    // (With the rim's shock, which draws the impact, only a little of the round hot spot is left)
    float hot = HOT_SPOT_GAIN * exp(-spot * spot) * (uObject.streamImpact.x > 0.0 ? 0.3 : 1.0);
    // Per unit length: a crossing of its middle adds about its brightness (and its opacity). Its gas
    // absorbs as it glows, so seen down its length (through many widths of it) it is no brighter
    // than its gas (its source function, emission over extinction), not the sum of its whole length.
    float column = 1.0 / (1.7725 * width);
    float temperature = uObject.streamLook.y * gas.y * mix(0.6, 1.0, along) * (1.0 + 0.4 * hot / HOT_SPOT_GAIN) * (0.9 + 0.2 * strands) *
                        (1.0 + STREAM_CORE_HEAT * core * (0.4 + along));
    vec3 colour = uObject.streamLook.x * Vivid(Blackbody(temperature));
    // Lit by the disc's middle on the side towards it, and shaded by its own core on the other
    vec3 towardsDisc = -p / max(length(p), 1e-3);
    vec2 facing = mat2(cos(twist), sin(twist), -sin(twist), cos(twist)) * vec2(dot(towardsDisc, side), dot(towardsDisc, up));
    vec2 ahead = uv + facing * 0.7;
    float shade = exp(-STREAM_SHADE * exp(-dot(ahead, ahead) / (0.6 * 0.6)));
    float near = min(uObject.disc.y / max(length(p), 1e-3), 1.0);
    colour *= mix(1.0, 0.35 + 0.85 * shade, smoothstep(0.05, 0.3, along));
    colour += uObject.streamLook.x * STREAM_LIT * shade * near * near * Vivid(Blackbody(0.7 * uObject.discLook.z));
    float opacity = max(uObject.streamLook.z, 0.05);
    float a = 1.0 - exp(-opacity * density * column * segment);
    // (The hot spot's glow: a crossing of its middle adds HOT_SPOT_GAIN times the stream's brightness)
    float spotColumn = 1.0 / (1.7725 * HOT_SPOT_SIZE * end.w);
    light += transmittance * (colour * (0.5 + along) / opacity * a + colour * hot * spotColumn * segment);
    transmittance *= 1.0 - a;
}

// ---- The rim, the stream's shock, the wind, the curtains and the corona ------------------------

// The angle from where the stream strikes the disc, downstream (the way the gas turns) positive
float FromImpact(float phi)
{
    return mod(phi - uObject.impact.x + 3.14159265, TAU) - 3.14159265;
}

// The rim's half height at angle phi (Schwarzschild radii), swollen where the stream strikes it,
// and how strong the stream's shock is there (1 at the impact, fading downstream and, much
// faster, upstream)
float RimHeight(float phi, out float shock)
{
    shock = 0.0;
    if (uObject.streamImpact.x > 0.0)
    {
        float angle = FromImpact(phi);
        shock = angle > 0.0 ? exp(-angle / SHOCK_DOWNSTREAM) : exp(angle / SHOCK_UPSTREAM);
    }
    return uObject.discDepth.w * (uObject.discDepth.z + SHOCK_SWELL * uObject.streamImpact.x * shock);
}

// The rim's width across at a shock's strength
float RimWidth(float shock)
{
    return RIM_WIDTH * uObject.discDepth.w * (1.0 + 0.5 * uObject.streamImpact.x * shock);
}

// Whether there is rim (or shock) gas at angle phi
bool RimPresent(float shock)
{
    return uObject.discDepth.z > 0.0 || shock > 1e-3;
}

// How far p is (roughly) from the rim's gas, and the size of its finest profile there (for the
// ray's steps)
float RimClearance(vec3 p, out float scale)
{
    float shock;
    float phi = atan(p.z, p.x);
    float height = max(RimHeight(phi, shock), 0.01 * uObject.discDepth.w);
    float width = RimWidth(shock);
    scale = min(width, height);
    if (!RimPresent(shock))
        return 1e9;
    return max(abs(length(p.xz) - uObject.discDepth.w) - 3.0 * width, abs(p.y) - 3.0 * SPRAY_HEIGHT * height);
}

// Adds the light of the disc's rim along a step of the ray (`segment` long, heading in `direction`)
// sampled at p, and dims what is behind it: a puffed up torus of clumpy gas round the disc's edge,
// lit from inside by the X-rays from the middle, swelling where the stream strikes it into a hot,
// flickering shock that throws plumes of spray out of the plane
void AddRim(vec3 p, vec3 direction, float segment, float footprint, inout vec3 light, inout float transmittance)
{
    float radius = uObject.discDepth.w;
    float r = length(p.xz);
    float phi = atan(p.z, p.x);
    float shock;
    float height = max(RimHeight(phi, shock), 0.01 * radius);
    if (!RimPresent(shock))
        return;
    float width = RimWidth(shock);
    float across = (r - radius) / width;
    float up = p.y / height;
    if (abs(across) > 3.0 || abs(up) > 3.0 * SPRAY_HEIGHT)
        return;

    // Its body: as clumpy as the disc's gas (with no rim, only the swelling of the shock)
    float presence = uObject.discDepth.z > 0.0 ? 1.0 : min(shock, 1.0);
    float structure = DiscStructure(r, phi, footprint);
    float body = presence * exp(-across * across - up * up) * (0.1 + 0.9 * structure * structure);

    // The spray: plumes thrown up and down out of the plane around the impact, flickering
    float spray = 0.0, flicker = 1.0;
    if (uObject.streamImpact.x > 0.0 && shock > 0.01)
    {
        float angle = FromImpact(phi);
        float plumes = 0.0;
        flicker = 0.0;
        for (int copy = 0; copy < 2; copy++)
        {
            float cycle;
            vec2 phase = LoopPhase(STREAM_PERIOD, copy, cycle);
            vec3 seed = LoopSeed(cycle, copy);
            plumes += phase.y * Fbm(vec3(angle * 14.0, abs(up) / SPRAY_HEIGHT * 1.5 - 0.04 * phase.x, across * 1.2) + seed);
            flicker += phase.y * Noise(vec3(angle * 5.0, up * 0.7, 0.15 * phase.x) + seed.zxy);
        }
        flicker = 0.6 + 0.8 * flicker;
        spray = uObject.streamImpact.x * shock * smoothstep(0.42, 0.78, plumes) * exp(-(up * up) / (SPRAY_HEIGHT * SPRAY_HEIGHT) - 0.5 * across * across);
    }
    float density = body + 0.4 * spray;
    if (density < 1e-3)
        return;

    // Its glow: the disc's gas at its radius, warmed by the X-rays (brighter on its face turned
    // inwards to them) and shifted as the disc's gas is
    float x = max(radius / uObject.disc.x, 1.01);
    float profile = max(pow(x, -0.75) * pow(1.0 - inversesqrt(x), 0.25) / PROFILE_PEAK, 0.25);
    vec3 orbit = vec3(-sin(phi), 0.0, cos(phi));
    float speed = min(sqrt(0.5 / max(r - 1.0, 1e-3)), 0.99);
    float doppler = DopplerFactor(speed, orbit, -direction);
    float gravity = sqrt(1.0 - 1.0 / max(r, 1.01));
    float shift = mix(1.0, doppler, uObject.discLook.x) * mix(1.0, gravity, uObject.discLook.y);
    float lit = mix(0.3, 1.6, smoothstep(1.0, -1.0, across)) * (0.5 + 0.8 * structure);
    vec3 glow = RIM_GLOW * uObject.disc.w * lit * pow(profile, uObject.discShape.y) * pow(shift, 4.0) *
                DiscColour(1.3 * uObject.discLook.z * profile * shift);
    // The shock's gas, far hotter, as the stream's at its hottest and more
    if (uObject.streamImpact.x > 0.0)
    {
        // (white hot: less vivid than the stream's cooler gas)
        vec3 hot = Saturate(Blackbody(uObject.streamLook.y * mix(1.2, 1.9, shock) * shift), min(uObject.discShape.w, 1.5)) * pow(shift, 4.0);
        glow += SHOCK_GAIN * uObject.streamImpact.x * uObject.streamLook.x * shock * flicker * hot;
    }

    // Its gas absorbs as it glows (so seen through, it is as bright as its gas: emission over
    // extinction), a crossing of its middle about RIM_DEPTH deep
    float extinction = RIM_DEPTH * density / (1.7725 * width);
    float a = 1.0 - exp(-extinction * segment);
    light += transmittance * a * glow;
    transmittance *= 1.0 - a;
}

// The light a hot companion's (the first's) wind gives off per unit length at p, and how far p is
// from it (for the ray's steps): a haze falling off as the square of the distance, focused
// towards the compact object, in streamers flowing outwards
vec3 WindEmission(vec3 p, out float clearance)
{
    vec3 centre = uObject.companion[0].xyz;
    float star = IsDonor(0) ? 0.75 * uObject.companion[0].w : uObject.companion[0].w;
    vec3 offset = p - centre;
    float d = max(length(offset), 1e-6);
    float furthest = 2.0 * uObject.wind.z * star;
    clearance = d - furthest;
    if (d > furthest || d < 0.9 * star)
        return vec3(0.0);
    vec3 outwards = offset / d;
    float focus = exp(uObject.wind.y * (dot(outwards, -normalize(centre)) - 1.0));
    float reach = uObject.wind.z * star * (1.0 + focus);
    float density = (star * star) / (d * d) * mix(0.25, 1.0, focus) * (1.0 - smoothstep(0.4 * reach, reach, d)) *
                    smoothstep(0.9 * star, 1.15 * star, d);
    if (density < 1e-4)
        return vec3(0.0);

    // Radial streamers (the noise depends on the direction only), with clumps flowing out along them
    float radial = log(d / star) * 4.0;
    float streamers = 0.0;
    for (int copy = 0; copy < 2; copy++)
    {
        float cycle;
        vec2 phase = LoopPhase(STREAM_PERIOD, copy, cycle);
        vec3 seed = LoopSeed(cycle, copy);
        vec3 q = outwards * WIND_STREAMERS + seed;
        streamers += phase.y * Fbm(q) * (0.5 + Noise(vec3(q.xy * 0.5, radial - WIND_SPEED * phase.x * 4.0)));
    }
    vec3 colour = uObject.companionLook[0].y * Vivid(Blackbody(uObject.companionLook[0].x));
    return uObject.wind.x * 0.5 * colour * density * (0.15 + 1.7 * smoothstep(0.3, 0.8, streamers)) / star;
}

// The light of the neutron star's accretion curtains per unit length at p, and how far p is from
// them (for the ray's steps): gas lifted from the disc's inner edge along the field lines there
// (the dipole loops reaching it, of L = engine.y star radii), streaming down onto the magnetic
// poles, hotter and brighter as it falls. Only the lines whose loops lie close to the disc's plane
// carry it.
vec3 CurtainEmission(vec3 p, out float clearance)
{
    float radius = uObject.star.x;
    float shell = uObject.engine.y;
    float r = length(p);
    clearance = r - 1.1 * shell * radius;
    if (clearance > 0.0 || r < radius)
        return vec3(0.0);
    vec3 b = StarFrame(p) / r;
    float c = b.y;
    float s2 = max(1.0 - c * c, 1e-6);
    float s = sqrt(s2);
    float width = CURTAIN_WIDTH * radius * sqrt(r / radius);
    // How far p is from the loops of L = shell
    float distance = abs(log(r / (s2 * radius * shell))) * r * s * inversesqrt(1.0 + 3.0 * c * c);
    clearance = max(distance - 3.0 * width, 0.0);
    if (distance > 3.0 * width)
        return vec3(0.0);

    // Which lines carry gas: those whose loops' tops (in the magnetic equator) are near the disc's plane
    vec3 axis = uObject.magnetic.xyz;
    vec3 across = uObject.surface.xyz;
    float apexHeight = (across.y * b.x + cross(axis, across).y * b.z) / s;
    float carried = exp(-(apexHeight * apexHeight) / (CURTAIN_SPREAD * CURTAIN_SPREAD));
    if (carried < 1e-3)
        return vec3(0.0);

    // Streaks of gas flowing down the lines to the poles (|c| rising)
    float streaks = 0.0;
    for (int copy = 0; copy < 2; copy++)
    {
        float cycle;
        vec2 phase = LoopPhase(BEAM_PERIOD, copy, cycle);
        vec3 q = vec3(b.x / s * 6.0, b.z / s * 6.0, 5.0 * (abs(c) - CURTAIN_FLOW * phase.x)) + sign(c) * 7.0;
        streaks += phase.y * Fbm(q + LoopSeed(cycle, copy));
    }
    streaks = 0.25 + 1.5 * smoothstep(0.3, 0.8, streaks);

    // From the disc's edge's colour to blue-white at the star, brighter as it falls and is squeezed
    float fall = clamp((r / radius - 1.0) / max(shell - 1.0, 1e-3), 0.0, 1.0);
    vec3 colour = mix(CURTAIN_HOT_COLOUR, DiscColour(0.6 * uObject.discLook.z), fall);
    float squeeze = pow(radius / r, 1.5) * smoothstep(1.0, 1.08, r / radius);
    float profile = exp(-(distance * distance) / (width * width)) / (1.7725 * width);
    return uObject.engine.x * 1.2 * carried * squeeze * streaks * profile * colour;
}

// How much of the curtains' gas lands at b (on the unit sphere, in the star's frame): a ring round
// each magnetic pole where the curtains' lines meet the surface, lit where they carry gas
float CurtainFootprint(vec3 b)
{
    float foot = asin(inversesqrt(max(uObject.engine.y, 1.0)));
    float angle = acos(min(abs(b.y), 1.0));
    float s = max(sqrt(max(1.0 - b.y * b.y, 0.0)), 1e-3);
    vec3 axis = uObject.magnetic.xyz;
    vec3 across = uObject.surface.xyz;
    float apexHeight = (across.y * b.x + cross(axis, across).y * b.z) / s;
    float carried = exp(-(apexHeight * apexHeight) / (CURTAIN_SPREAD * CURTAIN_SPREAD));
    float ring = (angle - foot) / 0.05;
    return carried * exp(-ring * ring);
}

// The corona's light per unit length at p: hot gas above the disc's middle, a soft, flattened glow
vec3 CoronaEmission(vec3 p)
{
    float size = uObject.engine.w;
    float q = length(vec3(p.x, p.y * CORONA_FLATTENING, p.z));
    if (q > 8.0 * size)
        return vec3(0.0);
    return uObject.engine.z * 0.35 * CORONA_COLOUR * exp(-q / size) / size;
}

// The stars seen in a direction (galactic), where they crowd this much. Each is a Gaussian about a
// pixel across: `footprint` (radians) wide in the sky, the angle the pixel's rays spread over
// there. Where the lensing squeezes the sky into fewer pixels it is wider and fainter (keeping its
// light, which falls into fewer pixels, as the shrunken images of the sky do), and where it
// stretches the sky, narrower and brighter. A layer whose stars would be wider than its cells
// fades to its mean light, which is added as a glow.
vec3 Stars(vec3 direction, float crowding, float footprint)
{
    float pixel = max(uObject.sky.z, 1e-5);
    float width = max(footprint, pixel / sqrt(MAX_MAGNIFICATION));
    float magnification = (pixel * pixel) / (width * width);
    vec3 colour = vec3(0.0);
    for (int layer = 0; layer < STAR_LAYERS; layer++)
    {
        float cellsPerRadian = STAR_CELLS[layer];
        float chance = STAR_CHANCE[layer] + STAR_CROWDING[layer] * crowding * crowding;
        vec3 brightness = STAR_BRIGHTNESS[layer];
        float resolved = 1.0 - smoothstep(0.22, 0.4, width * cellsPerRadian);
        // Its mean light: stars per steradian times each one's (a mean brightness over pi pixel^2)
        float mean = brightness.x + brightness.y / (brightness.z + 1.0);
        colour += (1.0 - resolved) * chance * cellsPerRadian * cellsPerRadian * mean * 3.14159265 * pixel * pixel * StarColour(5500.0);
        if (resolved <= 0.0 || chance <= 0.0)
            continue;

        vec3 p = direction * cellsPerRadian;
        vec3 base = floor(p - 0.5);
        for (int c = 0; c < 8; c++)
        {
            vec3 cell = base + vec3(c & 1, (c >> 1) & 1, c >> 2) + float(layer) * 211.0;
            if (Hash(cell) > chance)
                continue;
            vec3 star = cell - float(layer) * 211.0 + vec3(Hash(cell + 11.3), Hash(cell + 23.9), Hash(cell + 37.1));
            if (abs(length(star) - cellsPerRadian) > 0.5)
                continue;
            float distance = length(direction - normalize(star));
            // Mostly cool yellow and orange stars, some hot blue-white ones
            float t = Hash(cell + 63.3);
            float temperature = t < 0.75 ? mix(3200.0, 6200.0, t / 0.75) : mix(6200.0, 16000.0, (t - 0.75) / 0.25);
            float light = brightness.x + brightness.y * pow(Hash(cell + 51.7), brightness.z);
            colour += resolved * magnification * light * StarColour(temperature) * exp(-(distance * distance) / (width * width));
        }
    }
    return colour;
}

// The sky seen in a direction, over a footprint (radians: see Stars)
vec3 Sky(vec3 direction, float footprint)
{
    if (uObject.skyMap.x <= 0.0)
        return vec3(0.0);
    vec3 g = ToGalactic(direction);
    float level = clamp(log2(max(footprint, 1e-6) / uObject.skyMap.x), 0.0, uObject.skyMap.y);
    vec4 texel = textureLod(uSkyMap, OctahedralEncode(g), level);
    return uObject.sky.y * SKY_MAP_SCALE * texel.rgb * texel.rgb + uObject.sky.x * Stars(g, texel.a, footprint);
}

vec3 Acceleration(vec3 x, float h2)
{
    float r = max(length(x), 0.5);
    float r2 = r * r;
    return -1.5 * h2 * x / (r2 * r2 * r);
}

void main()
{
    // The ray through this pixel, from the camera, around the object
    vec2 ndc = JitteredNdc(vNdc, uObject.jitter);
    vec3 directionView = normalize(vec3(ndc.x / uFrame.projection[0][0], ndc.y / uFrame.projection[1][1], -1.0));
    vec3 position = uFrame.cameraPosition.xyz - uObject.centre.xyz;
    vec3 velocity = transpose(mat3(uFrame.view)) * directionView;
    vec3 angularMomentum = cross(position, velocity);
    float h2 = dot(angularMomentum, angularMomentum);

    bool jets = uObject.jets.x > 0.0;
    bool pulsar = uObject.star.x > 0.0;
    bool magnetosphere = uObject.beams.w > 0.0;
    bool disc = uObject.disc.y > 0.0;
    bool thickDisc = disc && uObject.discShape.x > 0.0;
    // A pixel's size at the object, for the disc's finest detail
    float discFootprint = uObject.sky.z * length(position);
    // A black hole's horizon, or the neutron star's surface
    float surface = max(uObject.star.x, 1.0);
    float dither = TemporalDither(Dither(gl_FragCoord.xy), uObject.jitter);
    float escapeRadius = max(uObject.sky.w, 1.5 * length(position));
    vec3 light = vec3(0.0);
    float transmittance = 1.0;
    bool escaped = false;
    // The nearest the ray comes to the centre, and (if it lands on the neutron star) the cosine of
    // its angle to the surface's normal there, for the glare
    float closest = escapeRadius;
    float landing = -1.0;
    // The companions, the nearest the ray comes to each (for their glows and points), and the stream
    float companionClosest[MAX_COMPANIONS];
    vec3 companionPoint[MAX_COMPANIONS]; // Where (from the object)
    float companionDisc[MAX_COMPANIONS]; // How much of each is drawn as a disc (the rest as a point)
    for (int c = 0; c < MAX_COMPANIONS; c++)
    {
        companionClosest[c] = 1e9;
        companionPoint[c] = vec3(0.0);
        companionDisc[c] = uObject.companion[c].w > 0.0 ? 1.0 - CompanionPointShare(c) : 0.0;
    }
    bool stream = uObject.streamLook.x > 0.0;
    int streamParts = uObject.streamKind.z > 0.5 ? 2 : 1;
    // The feeding's details
    bool rim = disc && (uObject.discDepth.z > 0.0 || uObject.streamImpact.x > 0.0);
    bool wind = uObject.wind.x > 0.0 && uObject.companion[0].w > 0.0;
    bool curtains = pulsar && uObject.engine.x > 0.0;
    bool corona = uObject.engine.z > 0.0;
    for (int i = 0; i < MAX_STEPS; i++)
    {
        float r = length(position);
        closest = min(closest, r);
        if (r < surface)
        {
            if (pulsar)
            {
                vec3 n = normalize(position);
                light += transmittance * NeutronStarSurface(n, normalize(velocity));
                landing = max(dot(n, -normalize(velocity)), 0.0);
            }
            break;
        }
        if (r > escapeRadius && dot(position, velocity) > 0.0)
        {
            escaped = true;
            break;
        }

        // Short enough to follow the bending, and not to step over the jets or field lines
        float stepLength = STEP * r;
        if (jets && abs(position.y) < 2.0 * uObject.jets.w)
        {
            float width = JetWidth(abs(position.y));
            stepLength = min(stepLength, max(0.4 * width, length(position.xz) - 2.5 * width));
        }
        // Short enough in a thick disc to follow its gas's fall from the midplane (and not to step
        // over it)
        float discR = length(position.xz);
        if (thickDisc && discR > 0.8 * uObject.disc.x && discR < 1.3 * uObject.disc.y)
        {
            float height = uObject.discShape.x * discR;
            stepLength = min(stepLength, max(DISC_STEP * height, abs(position.y) - (DISC_REACH - 1.0) * height));
        }
        // The field lines are sampled where each step starts, with steps short enough near them to
        // follow their profile (and not to step over them)
        vec3 lines = vec3(0.0);
        if (magnetosphere && r < FIELD_LINE_REACH * uObject.star.x)
        {
            float clearance;
            lines = FieldLines(position, clearance);
            stepLength = min(stepLength, max(0.5 * FieldLineWidth(r), 0.5 * clearance));
        }
        // Short enough near the stream to follow its profile (and not to step over it)
        if (stream && InStreamBounds(position))
        {
            vec4 end = uObject.stream[int(uObject.streamKind.x) - 1];
            float spot = uObject.streamKind.y > 0.5 ? 1e6 : length(position - end.xyz) - HOT_SPOT_SIZE * STREAM_REACH * end.w;
            for (int part = 0; part < streamParts; part++)
            {
                float along, width;
                vec3 tangent, offset, gas;
                float distance = StreamDistance(part, position, along, width, tangent, offset, gas);
                stepLength = min(stepLength, max(0.25 * width, min(distance - STREAM_REACH * width, spot)));
            }
        }
        // Short enough near the rim, the curtains and the wind to follow their profiles
        if (rim)
        {
            float scale;
            float clearance = RimClearance(position, scale);
            stepLength = min(stepLength, max(0.35 * scale, clearance));
        }
        vec3 curtainLight = vec3(0.0);
        if (curtains)
        {
            float clearance;
            curtainLight = CurtainEmission(position, clearance);
            stepLength = min(stepLength, max(0.4 * CURTAIN_WIDTH * uObject.star.x * sqrt(r / uObject.star.x), clearance));
        }
        if (wind)
        {
            float clearance;
            WindEmission(position, clearance);
            float star = IsDonor(0) ? 0.75 * uObject.companion[0].w : uObject.companion[0].w;
            stepLength = min(stepLength, max(0.15 * star, clearance));
        }
        // Not into the star past its surface
        if (pulsar)
            stepLength = min(stepLength, max(r - surface, 0.02 * surface) + 0.02 * surface);
        float dt = stepLength / length(velocity);

        // RK4
        vec3 k1x = velocity;
        vec3 k1v = Acceleration(position, h2);
        vec3 k2x = velocity + 0.5 * dt * k1v;
        vec3 k2v = Acceleration(position + 0.5 * dt * k1x, h2);
        vec3 k3x = velocity + 0.5 * dt * k2v;
        vec3 k3v = Acceleration(position + 0.5 * dt * k2x, h2);
        vec3 k4x = velocity + dt * k3v;
        vec3 k4v = Acceleration(position + dt * k3x, h2);
        vec3 next = position + dt / 6.0 * (k1x + 2.0 * k2x + 2.0 * k3x + k4x);
        vec3 nextVelocity = velocity + dt / 6.0 * (k1v + 2.0 * k2v + 2.0 * k3v + k4v);

        vec3 midpoint = mix(position, next, dither);
        float segment = length(next - position);

        // The companions: the step (taken as straight) ends at the nearest it meets, and only what
        // is in front of it is added
        vec3 stepDirection = (next - position) / max(segment, 1e-9);
        float hitFraction = 2.0;
        int hitCompanion = -1;
        for (int c = 0; c < MAX_COMPANIONS; c++)
        {
            if (uObject.companion[c].w <= 0.0)
                continue;
            vec3 offset = position - uObject.companion[c].xyz;
            float t = clamp(-dot(offset, stepDirection), 0.0, segment);
            float near = length(offset + stepDirection * t);
            if (near < companionClosest[c])
            {
                companionClosest[c] = near;
                companionPoint[c] = position + stepDirection * t;
            }
            float f = HitCompanion(c, position, stepDirection, segment);
            if (f >= 0.0 && f < hitFraction)
            {
                hitFraction = f;
                hitCompanion = c;
            }
        }
        bool inFront = hitFraction > dither;

        if (stream && inFront && InStreamBounds(midpoint))
        {
            for (int part = 0; part < streamParts; part++)
                AddStream(part, midpoint, segment, light, transmittance);
        }
        if (jets && inFront)
            light += transmittance * JetEmission(midpoint, normalize(velocity)) * segment;
        if (pulsar && inFront)
            light += transmittance * (lines + curtainLight + (uObject.beams.x > 0.0 ? BeamEmission(midpoint) : vec3(0.0))) * segment;
        if (wind && inFront)
        {
            float clearance;
            light += transmittance * WindEmission(midpoint, clearance) * segment;
        }
        if (corona && inFront)
            light += transmittance * CoronaEmission(midpoint) * segment;
        if (rim && inFront)
            AddRim(midpoint, normalize(velocity), segment, discFootprint, light, transmittance);
        if (thickDisc && inFront)
        {
            AddDiscVolume(midpoint, normalize(velocity), segment, discFootprint, light, transmittance);
        }
        else if (disc && position.y * next.y < 0.0)
        {
            float f = position.y / (position.y - next.y);
            if (f < hitFraction)
                AddDiscSheet(mix(position, next, f), normalize(mix(velocity, nextVelocity, f)), discFootprint, light, transmittance);
        }
        if (hitCompanion >= 0)
        {
            vec3 hit = position + stepDirection * hitFraction * segment;
            light += transmittance * companionDisc[hitCompanion] * CompanionSurface(hitCompanion, hit, stepDirection);
            // (Its point, if it is drawn as one, is added below, unhidden)
            transmittance *= 1.0 - companionDisc[hitCompanion];
            if (transmittance < 1e-3)
                break;
        }

        position = next;
        velocity = nextVelocity;
        if (transmittance < 1e-3)
            break;
    }

    // Rays that neither fell in nor escaped circled close to the photon sphere: dark, like the
    // shadow they border. How far apart neighbouring pixels' rays end up (taken here, where every
    // pixel's ray has finished) is how much of the sky each sees, magnified or shrunk by the lensing.
    vec3 skyDirection = normalize(velocity);
    float footprint = max(length(dFdx(skyDirection)), length(dFdy(skyDirection)));
    if (escaped)
        light += transmittance * Sky(skyDirection, footprint);
    // The neutron star's glare, over everything (it's scattered in the lens): all of it around the
    // star, and over its face only a little, rising to all of it at the limb
    if (pulsar)
        light += Glare(closest / uObject.star.x) * (landing < 0.0 ? 1.0 : mix(GLARE_OVER_STAR, 1.0, pow(1.0 - landing, 3.0)));
    // The companions' glows, and those too small to see as discs as points
    for (int c = 0; c < MAX_COMPANIONS; c++)
    {
        if (uObject.companion[c].w > 0.0 && companionClosest[c] < 1e8)
            light += transmittance * CompanionGlow(c, companionClosest[c], companionPoint[c]);
    }
    // The lens flare of the disc's bright middle, unless a companion hides it
    if (uObject.streamImpact.w > 0.0)
    {
        vec3 centreView = mat3(uFrame.view) * (uObject.centre.xyz - uFrame.cameraPosition.xyz);
        if (centreView.z < 0.0)
        {
            vec2 screen = centreView.xy / -centreView.z * vec2(uFrame.projection[0][0], uFrame.projection[1][1]);
            vec2 offset = (ndc - screen) * 0.5 * vec2(uFrame.projection[1][1] / uFrame.projection[0][0], 1.0);
            float hidden = 0.0;
            for (int c = 0; c < MAX_COMPANIONS; c++)
            {
                if (uObject.companion[c].w <= 0.0)
                    continue;
                vec3 toCamera = uFrame.cameraPosition.xyz - uObject.centre.xyz;
                vec3 sight = normalize(toCamera);
                float t = dot(uObject.companion[c].xyz, sight);
                float miss = length(uObject.companion[c].xyz - sight * t);
                if (t > 0.0 && t < length(toCamera))
                    hidden = max(hidden, 1.0 - smoothstep(0.65, 0.95, miss / uObject.companion[c].w));
            }
            // How large the middle looks (of the view's height): the smaller, the more of a point
            float size = uObject.disc.x / -centreView.z * uFrame.projection[1][1];
            float across = abs(offset.y) / FLARE_HEIGHT;
            float along = abs(offset.x) / FLARE_REACH;
            float streak = exp(-across * across) * exp(-3.0 * along) / (1.0 + 3.0 * along);
            light += (1.0 - hidden) * (1.0 - smoothstep(0.02, 0.07, size)) * uObject.streamImpact.w * uObject.disc.w * streak * mix(vec3(0.45, 0.65, 1.0), DiscColour(uObject.discLook.z), exp(-6.0 * along));
        }
    }
    // (A pixel gone wrong must not spread through the bloom over the whole image)
    if (any(isnan(light)) || any(isinf(light)))
        light = vec3(0.0);
    fragColour = vec4(light, 1.0);
}
