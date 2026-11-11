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

// The arms' number: two in early types and half of the later ones, otherwise three or four (as the
// close-ups' GenericGalaxyParameters in src/SV/Universe/UniverseRenderer.cpp)
float ArmCount(float seed, float typeCode)
{
    float pick = fract(seed * 7.31);
    return typeCode < 3.0 || pick < 0.5 ? 2.0 : pick < 0.8 ? 3.0 : 4.0;
}

// Galaxy discs (uv in radii, in the disc's plane), seen `facing` face-on with their near side along
// `near` in uv.y
vec3 Disc(vec2 uv, int shape, float seed, float typeCode, vec2 disc)
{
    float r = length(uv);
    float profile = exp(-r / DISC_SCALE) * (1.0 - smoothstep(0.9, 1.25, r));
    vec4 n = NoiseAt(uv, seed, 1.3);
    vec4 fine = NoiseAt(uv, seed + 0.37, 3.7);
    // Old stars warm in the middle, young ones bluer outside
    vec3 base = mix(vec3(1.0, 0.9, 0.78), vec3(1.0), smoothstep(0.05, 0.5, r));
    // Seen edge-on: a dust lane along the mid-plane, just on the near side, reddening what it dims
    float edgeOn = 1.0 - smoothstep(0.08, 0.45, disc.x);
    // (uv.y on screen: the minor axis foreshortened, plus the disc's thickness, as UniverseSprites.vert draws it)
    float onScreen = uv.y * (disc.x + 0.06 * sqrt(max(1.0 - disc.x * disc.x, 0.0)));
    float lane = edgeOn * exp(-Square((onScreen - 0.012 * disc.y) / 0.025)) * (1.0 - smoothstep(0.6, 1.1, abs(uv.x))) * (0.6 + 0.5 * n.g);
    vec3 laneDim = 1.0 - min(lane, 0.9) * vec3(0.8, 0.88, 0.95);
    if (shape == SHAPE_IRREGULAR)
    {
        // Clumps of young stars, scattered off centre, some of them glowing pink with hydrogen
        float clumps = 0.25 + 2.4 * n.r * n.r * (0.5 + fine.g);
        vec3 colour = mix(mix(vec3(1.0), YOUNG_STARS, 0.5), H_ALPHA, 0.35 * smoothstep(0.6, 0.9, fine.r));
        return colour * profile * clumps * laneDim;
    }

    // Trailing logarithmic arms (wound tighter in earlier types), leaving a bar's ends in barred spirals
    bool barred = shape == SHAPE_BARRED_SPIRAL;
    const float BAR_LENGTH = 0.28;
    float angle = atan(uv.y, uv.x) - seed * TAU;
    float arms = smoothstep(0.5, 2.5, typeCode) * (1.0 - smoothstep(7.5, 9.5, typeCode));
    float pitch = radians(mix(11.0, 26.0, clamp((typeCode - 1.0) / 6.0, 0.0, 1.0)) + 4.0 * (fract(seed * 13.7) - 0.5));
    float start = barred ? BAR_LENGTH : 0.12;
    // (Wobbled by the noise, so they aren't perfect spirals)
    float phase = ArmCount(seed, typeCode) * (angle - log(max(r, 0.03) / start) / tan(pitch)) + 1.5 * (n.a - 0.5);
    float arm = pow(0.5 + 0.5 * cos(phase), 6.0);
    float mask = smoothstep(0.7 * start, 1.4 * start, r) * arms;
    // Knots of young stars along the arms, some of them H II regions, and (in later types)
    // flocculent fragments between them
    float knots = 0.35 + 1.3 * fine.r * fine.r;
    float hII = smoothstep(0.55, 0.85, fine.r) * arm * mask;
    float flocculent = smoothstep(3.0, 7.0, typeCode) * 0.6 * fine.g * fine.b;
    float pattern = mix(1.0, 0.45 + 3.2 * arm * knots + flocculent, mask);
    // Dust along the arms' inner edges
    float dust = pow(0.5 + 0.5 * cos(phase + 0.7), 6.0) * mask * smoothstep(0.35, 0.7, n.g);
    pattern *= 1.0 - 0.55 * dust;
    vec3 colour = mix(base, YOUNG_STARS, clamp(arm * mask * 1.2, 0.0, 0.8));
    colour = mix(colour, H_ALPHA, 0.45 * hII);
    vec3 light = colour * profile * pattern * mix(vec3(1.0), vec3(1.0, 0.85, 0.7), dust);
    if (barred)
    {
        // Old stars: a little warmer than the disc, with a faint ring around them (in some)
        vec2 b = vec2(cos(seed * TAU) * uv.x + sin(seed * TAU) * uv.y, -sin(seed * TAU) * uv.x + cos(seed * TAU) * uv.y);
        light += vec3(1.0, 0.9, 0.78) * 0.8 * exp(-(b.x * b.x) / (BAR_LENGTH * BAR_LENGTH) - (b.y * b.y) / (0.06 * 0.06));
        float ring = step(0.5, fract(seed * 3.7)) * exp(-Square((r - 1.05 * BAR_LENGTH) / 0.03));
        light += mix(YOUNG_STARS, H_ALPHA, 0.3 * fine.r) * 0.35 * ring * (0.5 + fine.g);
    }
    return light * laneDim;
}

// Spheroids and bulges (uv in core radii). A bulge's near half is behind its disc, dimmed by the
// disc's dust the more the disc is inclined.
float Spheroid(vec2 uv, vec2 disc)
{
    float r2 = dot(uv, uv);
    float profile = 1.0 / ((1.0 + r2) * (1.0 + r2));
    float behindDisc = abs(disc.y) * (1.0 - disc.x) * smoothstep(-0.2, 0.6, uv.y * disc.y);
    return profile * (1.0 - 0.6 * behindDisc) * (1.0 - smoothstep(0.7, 1.0, sqrt(r2) / SPHEROID_EXTENT));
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
const float FILLED_GAIN = 2.0;
const float SHELL_GAIN = 3.0;

// A number in [0, 1) from a nebula's seed and a salt, for its random choices
float Hash(float seed, float salt)
{
    return fract(sin(seed * 127.1 + salt * 311.7) * 43758.5453);
}

// 1 on the noise's middle value, falling to 0 at its extremes: thin filaments across the sprite
float Ridge(float n)
{
    return 1.0 - abs(2.0 * n - 1.0);
}

// The light through a thin, uniformly glowing shell between radii inner and outer, seen at r from
// its centre: brightest just inside its outer edge, where the line of sight grazes it (1 face-on)
float ProjectedShell(float r, float inner, float outer)
{
    float through = sqrt(max(outer * outer - r * r, 0.0)) - sqrt(max(inner * inner - r * r, 0.0));
    return through / (outer - inner);
}

// The noise a nebula is drawn from: three octaves, each sampled where the coarser ones push it, so
// its structure is folded and drawn out rather than round blobs
struct NebulaNoise
{
    vec4 coarse;
    vec4 mid;
    vec4 fine;
};

NebulaNoise SampleNebula(vec2 uv, float seed)
{
    NebulaNoise n;
    n.coarse = NoiseAt(uv, seed, 0.7);
    vec2 warped = uv + 0.35 * (n.coarse.xy - 0.5);
    n.mid = NoiseAt(warped, seed + 0.53, 1.9);
    n.fine = NoiseAt(warped + 0.12 * (n.mid.zw - 0.5), seed + 0.29, 4.7);
    return n;
}

// A ragged edge: the nebula fading out irregularly towards its radius, gone by the quad's
// inscribed circle
float NebulaEdge(float r, float wobble)
{
    return (1.0 - smoothstep(0.7, 1.1, r + 0.3 * (wobble - 0.5))) * (1.0 - smoothstep(1.0, 1.15, r));
}

// A planetary nebula: a limb-brightened shell, [O III] inside and hydrogen and [N II] at its rim,
// in most with lobes blown out along an axis and knots at their tips, and a faint halo
vec3 PlanetaryNebula(vec2 uv, float r, float seed, NebulaNoise n)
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
vec3 HIIRegion(vec2 uv, float r, float seed, NebulaNoise n)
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

// A pulsar wind nebula: its synchrotron glow, in a cage of [N II], [S II] and hydrogen filaments
vec3 FilledRemnant(float r, NebulaNoise n)
{
    float glow = exp(-3.0 * r * r) * (0.6 + 0.6 * n.mid.r);
    float filaments = pow(Ridge(n.fine.r), 5.0) * (0.5 + n.coarse.b);
    float cage = filaments * smoothstep(0.25, 0.85, r) * (1.0 - smoothstep(0.85, 1.05, r));
    vec3 colour = mix(NEBULA_SULPHUR, NEBULA_HYDROGEN, n.mid.g);
    colour = mix(colour, NEBULA_OXYGEN, 0.3 * smoothstep(0.6, 0.9, n.coarse.a));
    return (NEBULA_SYNCHROTRON * glow * 1.5 + colour * cage * 6.0) * FILLED_GAIN;
}

// A supernova remnant's shell: limb-brightened, broken into arcs where it has met denser gas,
// braided with filaments, [O III] just outside the hydrogen at its front, and empty inside
vec3 ShellRemnant(vec2 uv, float r, float seed, NebulaNoise n)
{
    // Its brightness around it, from the noise at its direction (so it varies around it, not across it)
    vec4 around = NoiseAt(uv / max(r, 1e-3) * 0.8, seed + 0.71, 1.0);
    float radius = 0.85 + 0.12 * (n.coarse.g - 0.5);
    float rs = r + 0.05 * (n.mid.r - 0.5);
    float arcs = smoothstep(0.3, 0.7, around.r) * (0.6 + 0.8 * around.g);
    float filaments = pow(Ridge(n.fine.r), 6.0) + 0.5 * pow(Ridge(n.mid.g), 8.0);
    float shell = ProjectedShell(rs, radius - 0.06, radius + 0.06) * arcs * (0.2 + 2.5 * filaments);
    float front = smoothstep(radius - 0.04, radius + 0.05, rs);
    vec3 colour = mix(mix(NEBULA_HYDROGEN, NEBULA_SULPHUR, 0.3 * n.mid.a), NEBULA_OXYGEN, front * mix(0.5, 1.0, around.b));
    return (colour * shell + 0.04 * exp(-2.0 * r * r) * NEBULA_HYDROGEN) * SHELL_GAIN;
}

// Nebulae (uv in radii): each averages about as much light inside its radius as the others of its kind
vec3 Nebula(vec2 uv, int shape, float seed)
{
    float r = length(uv);
    NebulaNoise n = SampleNebula(uv, seed);
    float edge = NebulaEdge(r, n.coarse.b);
    vec3 light;
    if (shape == SHAPE_PLANETARY_NEBULA)
        light = PlanetaryNebula(uv, r, seed, n);
    else if (shape == SHAPE_HII_REGION)
        light = HIIRegion(uv, r, seed, n);
    else if (shape == SHAPE_FILLED_REMNANT)
        light = FilledRemnant(r, n);
    else
        light = ShellRemnant(uv, r, seed, n);
    return light * edge;
}

void main()
{
    int pass = int(vShape.w + 0.5);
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
        light = vRadiance * Spheroid(vUv, vDisc);
    }
    else
    {
        light = vRadiance * Nebula(vUv, shape, vShape.y);
    }
    fragColour = vec4(max(light, vec3(0.0)), 0.0);
}
