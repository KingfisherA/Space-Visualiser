#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Universe.glsl"

layout(location = 0) in vec2 vUv;
layout(location = 1) flat in vec3 vRadiance;
layout(location = 2) flat in vec4 vShape; // x = shape, y = seed, z = T-type, w = pass
layout(location = 3) flat in vec2 vDisc;  // x = how face-on the disc is, y = its near side along vUv.y (+-1)

// Added to the scene target (HDR)
layout(location = 0) out vec4 fragColour;

// Mirrors UniverseSprites.vert
const float DISC_SCALE = 0.27;
const float SPHEROID_EXTENT = 4.0;
const float TAU = 6.28318531;

// Hydrogen alpha's colour (with nitrogen), in galaxies' H II regions
const vec3 H_ALPHA = vec3(1.0, 0.2, 0.3);
// The blue of young stars in galaxies' arms and irregulars
const vec3 YOUNG_STARS = vec3(0.68, 0.82, 1.0);

float Square(float x)
{
    return x * x;
}

vec4 NoiseAt(vec2 uv, float seed, float scale)
{
    return textureLod(uNoise, vec3(uv * scale + seed * vec2(7.31, 3.17), seed * 5.73), 0.0);
}

// A number in [0, 1) from a sprite's seed and a salt, for its random choices
float Hash(float seed, float salt)
{
    return fract(sin(seed * 127.1 + salt * 311.7) * 43758.5453);
}

// 1 on the noise's middle value, falling to 0 at its extremes: thin filaments across the sprite
float Ridge(float n)
{
    return 1.0 - abs(2.0 * n - 1.0);
}

// Noise in three octaves (at `scales`), each sampled where the coarser ones push it (by `warp`), so
// the patterns drawn from it are folded and drawn out rather than round blobs
struct LayeredNoise
{
    vec4 coarse;
    vec4 mid;
    vec4 fine;
};

LayeredNoise SampleLayered(vec2 uv, float seed, vec3 scales, vec2 warp)
{
    LayeredNoise n;
    n.coarse = NoiseAt(uv, seed, scales.x);
    vec2 warped = uv + warp.x * (n.coarse.xy - 0.5);
    n.mid = NoiseAt(warped, seed + 0.53, scales.y);
    n.fine = NoiseAt(warped + warp.y * (n.mid.zw - 0.5), seed + 0.29, scales.z);
    return n;
}

// The arms' number: two in early types and half of the later ones, otherwise three or four (as the
// close-ups' GenericGalaxyParameters in src/SV/Universe/UniverseRenderer.cpp)
float ArmCount(float seed, float typeCode)
{
    float pick = fract(seed * 7.31);
    return typeCode < 3.0 || pick < 0.5 ? 2.0 : pick < 0.8 ? 3.0 : 4.0;
}

// The overall gain that keeps irregular discs' light as it was (their pattern averages above 1)
const float IRREGULAR_GAIN = 0.79;
// Bars' half length, in radii (the arms start from their ends)
const float BAR_LENGTH = 0.28;
// The warm light of old stars, at the middle of discs
const vec3 OLD_STARS = vec3(1.0, 0.9, 0.78);

// An irregular galaxy: lopsided and drawn out (as the Magellanic Clouds), with complexes of young
// stars scattered through it, some glowing pink with hydrogen, and patches of dust between them
vec3 Irregular(vec2 uv, float seed, LayeredNoise n)
{
    vec2 offset = 0.3 * vec2(Hash(seed, 1.0), Hash(seed, 2.0)) - 0.15;
    float angle = TAU * Hash(seed, 3.0);
    vec2 axis = vec2(cos(angle), sin(angle));
    float stretch = mix(1.0, 1.35, Hash(seed, 4.0));
    vec2 q = uv - offset;
    float r = length(vec2(dot(q, axis) / stretch, dot(q, vec2(-axis.y, axis.x)) * stretch));
    float body = exp(-r / DISC_SCALE);
    float complexes = smoothstep(0.45, 0.85, n.mid.r);
    float clusters = complexes * (0.3 + 1.7 * n.fine.g * n.fine.g);
    float hII = smoothstep(0.7, 0.9, n.fine.r) * smoothstep(0.35, 0.7, n.mid.r);
    float dust = smoothstep(0.6, 0.8, n.coarse.g) * (1.0 - complexes) * (0.5 + n.fine.a);
    float pattern = (0.3 + 0.7 * n.coarse.a + 2.6 * clusters + 1.2 * hII) * (1.0 - 0.45 * min(dust, 1.0));
    vec3 colour = mix(mix(vec3(1.0, 0.95, 0.88), vec3(1.0), smoothstep(0.0, 0.6, r)), YOUNG_STARS, smoothstep(0.0, 0.7, clusters));
    colour = mix(colour, H_ALPHA, 0.6 * hII);
    return IRREGULAR_GAIN * body * pattern * colour * mix(vec3(1.0), vec3(1.0, 0.85, 0.7), min(dust, 1.0));
}

// A spiral (or lenticular) disc: trailing logarithmic arms wound tighter in earlier types, leaving a
// bar's ends in barred spirals. Each arm is sharp on its inner side, where the gas is shocked and its
// dust lane lies, and more diffuse outside, brightening and fading along its length, with knots of
// young stars and H II regions, and spurs feathering off its outer side. Later types' arms break up
// into flocculent fragments.
vec3 Spiral(vec2 uv, float r, bool barred, float seed, float typeCode, vec2 disc, LayeredNoise n)
{
    float angle = atan(uv.y, uv.x) - seed * TAU;
    float arms = smoothstep(0.5, 2.5, typeCode) * (1.0 - smoothstep(7.5, 9.5, typeCode));
    float pitch = radians(mix(11.0, 26.0, clamp((typeCode - 1.0) / 6.0, 0.0, 1.0)) + 4.0 * (fract(seed * 13.7) - 0.5));
    float start = barred ? BAR_LENGTH : 0.12;
    float count = ArmCount(seed, typeCode);
    float logR = log(max(r, 0.03) / start);
    // (Wobbled by the noise, so they aren't perfect spirals)
    float phase = count * (angle - logR / tan(pitch)) + 1.5 * (n.coarse.a - 0.5);
    // Where across its arm a point is, in turns: 0 on the arm, +-0.5 midway to the next, positive
    // towards the centre
    float turns = phase / TAU;
    float across = fract(turns + 0.5) - 0.5;
    float index = mod(floor(turns + 0.5), count);
    // In four-armed spirals, every other arm is a minor arm (as the close-ups')
    float strength = (count > 3.5 && mod(index, 2.0) > 0.5 ? 0.5 : 1.0) * (0.45 + 1.1 * n.mid.r);
    float width = (across > 0.0 ? 0.045 : 0.085) * (1.0 + 0.05 * max(typeCode, 0.0));
    float arm = exp(-Square(across / width)) * strength;
    float mask = smoothstep(0.7 * start, 1.4 * start, r) * arms;
    // Spurs: more steeply pitched, just outside the arms
    float spurPhase = 4.0 * count * (angle - logR / tan(min(2.4 * pitch, radians(60.0)))) + 4.0 * (n.mid.b - 0.5);
    float spurs = pow(0.5 + 0.5 * cos(spurPhase), 8.0) * exp(-Square((across + 0.17) / 0.09)) * strength * (0.4 + n.fine.b);
    float knots = 0.35 + 1.6 * n.fine.r * n.fine.r;
    float hII = smoothstep(0.7, 0.9, n.fine.r) * min(arm + spurs, 1.0) * mask;
    float late = smoothstep(3.0, 7.0, typeCode);
    float flocculent = late * pow(0.5 + 0.5 * cos(2.0 * count * (angle - logR / tan(1.5 * pitch)) + 6.0 * (n.mid.g - 0.5)), 4.0) * smoothstep(0.4, 0.75, n.mid.a);
    // Later types' light is less in grand arms, more in the fragments
    float young = mix(1.0, 0.6, late) * (arm * knots + 0.7 * spurs) + 0.9 * flocculent * (0.5 + n.fine.g);
    float pattern = mix(1.0, 0.5 + 3.2 * young, mask);
    // Dust: clumpy lanes along the arms' inner edges, and between the spurs, the more striking on
    // an inclined disc's near side (in front of most of its light)
    float dust = exp(-Square((across - 0.07) / 0.03)) * strength * smoothstep(0.25, 0.7, n.mid.g);
    dust += 0.5 * pow(0.5 + 0.5 * cos(spurPhase + 1.3), 6.0) * exp(-Square((across + 0.15) / 0.1)) * n.fine.a;
    dust = min(dust * mask * (1.0 + 0.6 * (1.0 - disc.x) * smoothstep(0.0, 0.5, uv.y * disc.y)), 1.0);
    // Old stars warm in the middle, young ones bluer outside and in the arms
    vec3 colour = mix(OLD_STARS, vec3(1.0), smoothstep(0.05, 0.5, r));
    colour = mix(colour, YOUNG_STARS, clamp((arm + spurs + flocculent) * mask * 1.2, 0.0, 0.8));
    colour = mix(colour, H_ALPHA, 0.5 * hII);
    float profile = exp(-r / DISC_SCALE);
    vec3 light = colour * profile * pattern * (1.0 - 0.65 * dust) * mix(vec3(1.0), vec3(1.0, 0.82, 0.65), dust);
    if (barred)
    {
        // Old stars, a little warmer than the disc, crossed by dust lanes along its leading edges
        // (offset to either side), with a faint ring around it (in some) and an outer ring (in fewer)
        vec2 b = vec2(cos(seed * TAU) * uv.x + sin(seed * TAU) * uv.y, -sin(seed * TAU) * uv.x + cos(seed * TAU) * uv.y);
        light += OLD_STARS * 0.8 * exp(-(b.x * b.x) / (BAR_LENGTH * BAR_LENGTH) - (b.y * b.y) / (0.06 * 0.06));
        float barDust = exp(-Square((b.y + 0.035 * sign(b.x)) / 0.012)) * smoothstep(0.03, 0.1, abs(b.x)) * (1.0 - smoothstep(0.8, 1.15, abs(b.x) / BAR_LENGTH));
        light *= 1.0 - 0.55 * barDust * (0.6 + 0.6 * n.mid.g);
        float ring = step(0.5, fract(seed * 3.7)) * exp(-Square((r - 1.05 * BAR_LENGTH) / 0.03));
        float outerRing = step(0.7, fract(seed * 5.13)) * exp(-Square((r - 2.2 * BAR_LENGTH) / 0.05)) * smoothstep(0.3, 0.7, n.mid.a);
        light += mix(YOUNG_STARS, H_ALPHA, 0.3 * n.fine.r) * (0.35 * ring + 0.12 * outerRing) * (0.5 + n.fine.g);
    }
    return light;
}

// Galaxy discs (uv in radii, in the disc's plane), seen `disc.x` face-on with their near side along
// `disc.y` in uv.y. Later types' outskirts are frayed.
vec3 Disc(vec2 uv, int shape, float seed, float typeCode, vec2 disc)
{
    float r = length(uv);
    LayeredNoise n = SampleLayered(uv, seed, vec3(1.1, 2.9, 7.3), vec2(0.12, 0.04));
    vec3 light = shape == SHAPE_IRREGULAR ? Irregular(uv, seed, n) : Spiral(uv, r, shape == SHAPE_BARRED_SPIRAL, seed, typeCode, disc, n);
    float fray = (shape == SHAPE_IRREGULAR ? 0.35 : 0.25 * smoothstep(1.0, 6.0, typeCode)) * (n.coarse.b - 0.5);
    float edge = (1.0 - smoothstep(0.85, 1.2, r + fray)) * (1.0 - smoothstep(1.1, 1.25, r));

    // Seen edge-on: a dust lane along the mid-plane, just on the near side, reddening what it dims;
    // clumpy and thicker in places, with wisps rising off it
    float edgeOn = 1.0 - smoothstep(0.08, 0.45, disc.x);
    // (uv.y on screen: the minor axis foreshortened, plus the disc's thickness, as UniverseSprites.vert draws it)
    float onScreen = uv.y * (disc.x + 0.06 * sqrt(max(1.0 - disc.x * disc.x, 0.0)));
    float laneWidth = 0.025 * (0.75 + 0.6 * n.coarse.r);
    float height = (onScreen - 0.012 * disc.y) / laneWidth;
    float lane = exp(-Square(height)) * (0.45 + 0.8 * n.mid.g);
    lane += 0.35 * exp(-Square(height / 3.0)) * pow(Ridge(n.fine.b), 6.0);
    lane *= edgeOn * (1.0 - smoothstep(0.55, 1.1, abs(uv.x) + 0.2 * (n.coarse.g - 0.5)));
    vec3 laneDim = 1.0 - min(lane, 0.9) * vec3(0.8, 0.88, 0.95);
    return light * edge * laneDim;
}

// Spheroids and bulges (uv in core radii): a cored profile with a little cusp of extra light at
// the centre, warmer inwards (its older, more metal-rich stars), and ellipticals' isophotes a little
// discy or boxy. A bulge's near half is behind its disc, dimmed by the disc's dust the more the
// disc is inclined.
const float CUSP_SHARE = 0.12;
const float CUSP_CORE = 0.35;
const vec3 SPHEROID_CORE = vec3(1.036, 0.989, 0.952);
const vec3 SPHEROID_HALO = vec3(0.937, 1.019, 1.085);

vec3 Spheroid(vec2 uv, int shape, float seed, vec2 disc)
{
    float r2 = dot(uv, uv);
    if (shape == SHAPE_ELLIPTICAL)
    {
        // (r^2 cos 4 theta, by the components)
        float cos4 = (uv.x * uv.x * uv.x * uv.x - 6.0 * uv.x * uv.x * uv.y * uv.y + uv.y * uv.y * uv.y * uv.y) / max(r2, 1e-8);
        r2 += 0.12 * (Hash(seed, 7.0) - 0.5) * cos4;
    }
    float cusp = r2 / (CUSP_CORE * CUSP_CORE);
    float profile = (1.0 - CUSP_SHARE) / Square(1.0 + r2) + CUSP_SHARE / (Square(1.0 + cusp) * CUSP_CORE * CUSP_CORE);
    float r = sqrt(r2);
    vec3 colour = mix(SPHEROID_CORE, SPHEROID_HALO, smoothstep(0.0, 2.5, r));
    float behindDisc = abs(disc.y) * (1.0 - disc.x) * smoothstep(-0.2, 0.6, uv.y * disc.y);
    return colour * profile * (1.0 - 0.6 * behindDisc) * (1.0 - smoothstep(0.7, 1.0, r / SPHEROID_EXTENT));
}

// Nebulae's emission lines, as the nebula model's (NebulaRenderer's colours in
// src/SV/Universe/Nebula.cpp, scaled to these sprites' brightness), so a nebula's colour holds as
// its close-up fades in: hydrogen (H-alpha with H-beta), doubly ionised oxygen ([O III]), ionised
// nitrogen and sulphur ([N II], [S II]), and synchrotron light. And the blue of starlight
// scattered by dust.
const vec3 NEBULA_HYDROGEN = vec3(1.08, 0.16, 0.25);
const vec3 NEBULA_OXYGEN = vec3(0.07, 0.52, 0.43);
const vec3 NEBULA_SULPHUR = vec3(1.17, 0.22, 0.05);
const vec3 NEBULA_SYNCHROTRON = vec3(0.25, 0.4, 0.85);
const vec3 NEBULA_REFLECTION = vec3(0.3, 0.45, 0.95);

// The overall gains that keep each kind's light (averaged inside its radius) as it was
const float PLANETARY_GAIN = 2.7;
const float HII_GAIN = 2.25;
const float FILLED_GAIN = 3.9;
const float SHELL_GAIN = 9.25;

// The light through a thin, uniformly glowing shell between radii inner and outer, seen at r from
// its centre: brightest just inside its outer edge, where the line of sight grazes it (1 face-on)
float ProjectedShell(float r, float inner, float outer)
{
    float through = sqrt(max(outer * outer - r * r, 0.0)) - sqrt(max(inner * inner - r * r, 0.0));
    return through / (outer - inner);
}

// A ragged edge: the nebula fading out irregularly towards its radius, gone by the quad's
// inscribed circle
float NebulaEdge(float r, float wobble)
{
    return (1.0 - smoothstep(0.7, 1.1, r + 0.3 * (wobble - 0.5))) * (1.0 - smoothstep(1.0, 1.15, r));
}

// A planetary nebula: a limb-brightened shell, [O III] inside and hydrogen and [N II] at its rim,
// in most with lobes blown out along an axis and knots at their tips, and a faint halo
vec3 PlanetaryNebula(vec2 uv, float r, float seed, LayeredNoise n)
{
    bool bipolar = Hash(seed, 2.0) < 0.6;
    float shellRadius = mix(0.5, 0.7, Hash(seed, 1.0)) * (bipolar ? 0.7 : 1.0);
    // (Its wall rippled, and its brightness patchy)
    float rs = r + 0.06 * shellRadius * (n.mid.r - 0.5) * 2.0;
    float wall = 0.12 * shellRadius;
    float shell = ProjectedShell(rs, shellRadius - wall, shellRadius + wall) * (0.55 + 0.9 * n.fine.r);
    float fill = 0.35 * exp(-2.0 * rs * rs / (shellRadius * shellRadius));
    float rim = smoothstep(0.6 * shellRadius, 1.05 * shellRadius, rs);
    vec3 light = (shell + fill) * mix(NEBULA_OXYGEN, mix(NEBULA_HYDROGEN, NEBULA_SULPHUR, 0.35), rim);
    if (bipolar)
    {
        float angle = PI * Hash(seed, 3.0);
        vec2 axis = vec2(cos(angle), sin(angle));
        float along = abs(dot(uv, axis));
        float across = dot(uv, vec2(-axis.y, axis.x));
        float width = mix(0.25, 0.4, Hash(seed, 4.0));
        // Each lobe a thin walled bubble, glowing in hydrogen, with a knot of [N II] at its tip
        float q = length(vec2((along - 0.55) / 0.42, across / width));
        float lobe = (exp(-Square((q - 0.85) / 0.22)) + 0.25 * exp(-q * q)) * smoothstep(0.0, 0.2, along - 0.6 * shellRadius);
        float knot = exp(-(Square(along - 0.95) + across * across) / 0.004) * step(0.35, Hash(seed, 5.0));
        light += lobe * (0.5 + 0.8 * n.fine.g) * mix(NEBULA_HYDROGEN, NEBULA_OXYGEN, 0.25 * (1.0 - smoothstep(0.3, 0.8, along)));
        light += 2.5 * knot * NEBULA_SULPHUR;
    }
    // The halo, thrown off before the shell
    light += 0.1 * exp(-1.3 * r * r) * (0.4 + n.mid.g) * NEBULA_HYDROGEN;
    return light * PLANETARY_GAIN;
}

// An H II region: hydrogen glowing in folded clouds around an off-centre core of hot stars (where
// [O III] glows), cut by dark lanes of dust with bright rims where they meet the gas, deeper red in
// [S II] and [N II] at its outskirts, and in some the blue of starlight scattered by dust
vec3 HIIRegion(vec2 uv, float r, float seed, LayeredNoise n)
{
    vec2 core = 0.5 * (vec2(Hash(seed, 3.0), Hash(seed, 4.0)) - 0.5);
    float rc = length(uv - core);
    float body = exp(-1.8 * r * r);
    float gas = 0.5 * n.coarse.r + 0.3 * n.mid.r + 0.2 * n.fine.r;
    float cloud = body * pow(smoothstep(0.2, 0.85, gas + 0.25 * (1.0 - r)), 1.5) * (0.5 + 1.2 * n.fine.g);
    float dustField = 0.6 * n.mid.b + 0.4 * n.fine.b;
    float dust = smoothstep(0.55, 0.63, dustField);
    float rim = exp(-Square((dustField - 0.56) / 0.025)) * body * (0.4 + n.fine.a);
    float ionised = exp(-6.0 * rc * rc);
    vec3 colour = mix(NEBULA_HYDROGEN, NEBULA_SULPHUR, 0.35 * smoothstep(0.3, 0.9, r));
    colour = mix(colour, NEBULA_OXYGEN, 0.5 * ionised * (0.5 + n.fine.a));
    vec3 light = colour * cloud * (1.0 + 1.5 * ionised) * (1.0 - 0.85 * dust) + 1.2 * rim * (1.0 - 0.5 * dust) * NEBULA_HYDROGEN;
    float reflection = step(0.6, Hash(seed, 5.0)) * 0.3 * exp(-10.0 * rc * rc) * (0.5 + n.mid.a);
    light += reflection * NEBULA_REFLECTION * (1.0 - 0.6 * dust);
    return light * HII_GAIN;
}

// A pulsar wind nebula (as the Crab): an oval of synchrotron glow, blue-white and brightest around
// its pulsar, with wisps rippling out from it, inside a tangled cage of filaments glowing in
// [N II], [S II] and hydrogen (yellow-green with [O I] and [O III] in places), crowded towards its
// limb, where the line of sight runs along its shell of them
vec3 FilledRemnant(vec2 uv, float seed, LayeredNoise n)
{
    float angle = PI * Hash(seed, 1.0);
    vec2 axis = vec2(cos(angle), sin(angle));
    float stretch = mix(1.1, 1.45, Hash(seed, 2.0));
    vec2 q = vec2(dot(uv, axis), dot(uv, vec2(-axis.y, axis.x)) * stretch);
    float re = length(q) + 0.08 * (n.coarse.r - 0.5);
    // The synchrotron glow, a torus and jet around the pulsar, and the wisps
    float glow = exp(-2.6 * re * re) * (0.65 + 0.55 * n.mid.r) * (1.0 - smoothstep(0.7, 0.95, re));
    float torus = exp(-(Square(q.x / 0.16) + Square(q.y / 0.07)) ) + 0.5 * exp(-(Square(q.x / 0.03) + Square(q.y / 0.25)));
    float wisps = pow(Ridge(n.mid.b), 6.0) * exp(-5.0 * re * re);
    vec3 synchrotron = NEBULA_SYNCHROTRON * (glow + 0.8 * torus + 0.6 * wisps) + 0.25 * torus * vec3(1.0);
    // The filaments: a network where two sets of ridges cross, braided with finer ones
    float network = (max(pow(Ridge(n.fine.r), 8.0), 0.8 * pow(Ridge(n.fine.b), 9.0)) + 0.45 * pow(Ridge(n.mid.g), 10.0)) *
                    (0.25 + 1.5 * smoothstep(0.3, 0.8, n.mid.a));
    float limb = 0.35 + 0.65 * smoothstep(0.3, 0.85, re);
    float cage = network * limb * (0.5 + n.coarse.b) * (1.0 - smoothstep(0.82, 1.0, re));
    vec3 colour = mix(NEBULA_SULPHUR, NEBULA_HYDROGEN, n.fine.a);
    colour = mix(colour, 0.5 * (NEBULA_OXYGEN + NEBULA_SULPHUR) + 0.2 * NEBULA_OXYGEN, 0.6 * smoothstep(0.55, 0.85, n.coarse.a));
    return (1.4 * synchrotron + 5.5 * colour * cage) * FILLED_GAIN;
}

// How well a nebula's finest structure is resolved (set by main)
float fineResolved = 1.0;

// A supernova remnant's shell (as the Veil, or the Cygnus Loop): its front a few sheets of
// filaments seen edge on, braided and limb-brightened, broken into arcs where it has met denser
// gas and pushed in there, [O III] in thin sheets just outside the hydrogen and [S II] behind it,
// faint inside. In some it has burst out on one side into thinner gas, faint there; in others the
// galaxy's field leaves it brightest at two opposite limbs (as SN 1006)
vec3 ShellRemnant(vec2 uv, float r, float seed, LayeredNoise n)
{
    // How it varies around it, from the noise at its direction (so it varies around it, not across it)
    vec2 dir = uv / max(r, 1e-3);
    vec4 around = NoiseAt(dir * 0.8, seed + 0.71, 1.0);
    vec4 aroundFine = NoiseAt(dir * 2.6, seed + 0.37, 1.0);
    float limbAngle = PI * Hash(seed, 6.0);
    float bilateral = step(0.7, Hash(seed, 7.0));
    float limbs = mix(1.0, 0.2 + 1.6 * Square(dot(dir, vec2(cos(limbAngle), sin(limbAngle)))), bilateral);
    float blowAngle = TAU * Hash(seed, 8.0);
    float blowout = step(0.5, Hash(seed, 9.0)) * smoothstep(0.4, 0.95, dot(dir, vec2(cos(blowAngle), sin(blowAngle))));
    // Its front: pushed in where the arcs are bright (the denser gas), out in the blowout
    float arcs = smoothstep(0.3, 0.7, around.r) * (0.6 + 0.8 * around.g) * (0.4 + 0.9 * aroundFine.r);
    float radius = 0.84 + 0.08 * (n.coarse.g - 0.5) - 0.05 * smoothstep(0.3, 0.7, around.r) + 0.09 * blowout;
    float rs = r + 0.04 * (n.mid.r - 0.5);
    // Three sheets, each wavering on its own, the outermost the [O III] one
    float oxygen = ProjectedShell(rs + 0.025 * (n.fine.g - 0.5), radius - 0.02, radius + 0.015);
    float hydrogen = ProjectedShell(rs + 0.03 * (n.fine.b - 0.5), radius - 0.06, radius - 0.025);
    float sulphur = ProjectedShell(rs + 0.04 * (n.mid.b - 0.5), radius - 0.13, radius - 0.07);
    // (Evened out as they shrink under a pixel, or they would show as speckles)
    float filaments = mix(0.9, 0.25 + 2.2 * (pow(Ridge(n.fine.r), 5.0) + 0.5 * pow(Ridge(n.mid.g), 8.0)), fineResolved);
    // (Face on, the sheets are broken and faint: most of their light is where they are seen edge on)
    // (and evened out, as the sheets in front and behind belong to different arcs)
    float edgeOn = smoothstep(0.72, 0.95, r / radius);
    float strength = mix(0.07 * (0.5 + n.coarse.a), arcs * limbs * (1.0 - 0.75 * blowout), edgeOn) * filaments;
    vec3 light = strength * (oxygen * mix(0.5, 1.2, around.b) * NEBULA_OXYGEN + hydrogen * NEBULA_HYDROGEN +
                             0.6 * sulphur * mix(NEBULA_HYDROGEN, NEBULA_SULPHUR, 0.6) * (0.4 + aroundFine.g));
    // Faint wisps inside, and the hot gas filling it
    light += 0.25 * mix(0.15, pow(Ridge(n.mid.a), 10.0), fineResolved) * (1.0 - smoothstep(0.4, radius, r)) * NEBULA_OXYGEN;
    light += 0.04 * exp(-2.0 * r * r) * NEBULA_HYDROGEN;
    return light * SHELL_GAIN;
}

// Nebulae (uv in radii): each averages about as much light inside its radius as the others of its kind
vec3 Nebula(vec2 uv, int shape, float seed)
{
    float r = length(uv);
    LayeredNoise n = SampleLayered(uv, seed, vec3(0.7, 1.9, 4.7), vec2(0.35, 0.12));
    float edge = NebulaEdge(r, n.coarse.b);
    vec3 light;
    if (shape == SHAPE_PLANETARY_NEBULA)
        light = PlanetaryNebula(uv, r, seed, n);
    else if (shape == SHAPE_HII_REGION)
        light = HIIRegion(uv, r, seed, n);
    else if (shape == SHAPE_FILLED_REMNANT)
        light = FilledRemnant(uv, seed, n);
    else
        light = ShellRemnant(uv, r, seed, n);
    return light * edge;
}

void main()
{
    int pass = int(vShape.w + 0.5);
    fineResolved = 1.0 - smoothstep(0.004, 0.02, length(fwidth(vUv)));
    int shape = int(vShape.x + 0.5);
    vec3 light;
    if (pass == PASS_GALAXY_POINTS || pass == PASS_NEBULA_POINTS)
    {
        // A Gaussian (as the stars'), lowered to reach 0 at the quad's inscribed circle
        float r2 = dot(vUv, vUv);
        float edge = exp(-0.5 * POINT_EXTENT * POINT_EXTENT);
        light = vRadiance * max(exp(-0.5 * r2) - edge, 0.0) / (1.0 - edge);
    }
    else if (pass == PASS_GALAXY_DISCS)
    {
        light = vRadiance * Disc(vUv, shape, vShape.y, vShape.z, vDisc);
    }
    else if (pass == PASS_GALAXY_SPHEROIDS)
    {
        light = vRadiance * Spheroid(vUv, shape, vShape.y, vDisc);
    }
    else
    {
        light = vRadiance * Nebula(vUv, shape, vShape.y);
    }
    fragColour = vec4(max(light, vec3(0.0)), 0.0);
}
