#ifndef SV_GALAXY_GLSL
#define SV_GALAXY_GLSL

// The density model of the galaxy (see SV::GalaxyParameters in src/SV/Universe/Galaxy.hpp). Galactic
// coordinates are in parsecs, with the centre at the origin and the disc in the XZ plane. The arm
// geometry mirrors ArmGeometry in src/SV/Universe/Galaxy.cpp, which places the stars.

// Mirrors MAX_COMPANIONS in src/SV/Universe/Galaxy.hpp
#define MAX_COMPANIONS 3

// Mirrors GalaxyUniforms in src/SV/Universe/Galaxy.cpp (std140)
layout(std140, set = 1, binding = 0) uniform GalaxyUniforms
{
    vec4 centre;  // xyz = the galactic centre in render coordinates, w = the disc's radius
    vec4 bar;     // x = angle (radians), y = half-length, z = width ratio, w = height ratio
    vec4 arms;    // x = count, y = tan(pitch), z = radius the major arms leave the bar at, w = width
    vec4 disc;    // x = scale length, y = scale height, z = young scale height, w = dust scale height
    vec4 glow;    // x = bulge, y = disc, z = arms, w = nebulae (face-on brightness at their brightest)
    vec4 dust;    // x = face-on optical depth through an arm, y = lane offset, z = bulge radius
    vec4 bulgeColour;  // rgb, luminance 1
    vec4 discColour;
    vec4 youngColour;
    vec4 nebulaColour;
    vec4 view;    // x = pixel angle (radians), y = star brightness, z = nebula (H II region) brightness, w = fixed nebulae's
    vec4 shape;   // x = minor arms' strength, y = the bar's share of the central light, z = companion count, w = peanut
    vec4 ring;    // x = radius, y = width, z = strength
    vec4 hole;    // xyz = centre (galactic coordinates), w = radius: the stars inside it fade out (0 for none)
    vec4 longBar; // x = half-length, y = width ratio, z = height ratio, w = share of the bar's light
    vec4 spur;    // x = angle of its middle (radians), y = radius there, z = tan(pitch), w = strength (0 for none)
    vec4 spurShape; // x = width, y = half its length in ln(radius), z = sin(pitch)
    vec4 warp;    // x = amplitude at the disc's edge, y = start radius, z = angle (radians), w = 1 / flare length (0 for none)
    vec4 noise;   // xyz = where the noise is sampled from (pc)
    vec4 jitter;  // TemporalAccumulator::Begin's (Temporal.glsl)
    // Each companion: xyz = centre (galactic coordinates), w = its halo's standard deviation; xyz =
    // its stretch, w = its luminosity; rgb = colour, a = how bright its core and nucleus are
    vec4 companionCentre[MAX_COMPANIONS];
    vec4 companionStretch[MAX_COMPANIONS];
    vec4 companionColour[MAX_COMPANIONS];
} uGalaxy;

const float TAU = 6.28318531;

// Tileable noise: four independent channels of fBm, each spread evenly over [0, 1]. It has no mip
// levels, so it is sampled with textureLod (also in vertex shaders and branches).
layout(set = 1, binding = 1) uniform sampler3D uGalaxyNoise;
// Finer noise for close views (GetDetailNoiseVolume): r = thin ridges, g = billows, b and a = fBm
layout(set = 1, binding = 2) uniform sampler3D uGalaxyDetail;

// Clumps: the noise repeating every CLUMP_NOISE_PERIOD parsecs, turned off the axes so the repeats
// don't line up with them
const float CLUMP_NOISE_PERIOD = 9000.0;
const mat3 CLUMP_NOISE_ROTATION = mat3(vec3(0.648638, 0.682114, -0.337622),
                                       vec3(-0.574003, 0.729721, 0.371520),
                                       vec3(0.499789, -0.047186, 0.864861));
// Filaments: the noise in spiral coordinates, so it is drawn out along the arms. Across them, it
// repeats SPIRAL_NOISE_TURNS times a turn (a whole number, so it meets itself around the galaxy);
// along them, every 1 / SPIRAL_NOISE_ALONG in ln(radius); vertically, every SPIRAL_NOISE_HEIGHT.
const float SPIRAL_NOISE_TURNS = 5.0;
const float SPIRAL_NOISE_ALONG = 4.0;
const float SPIRAL_NOISE_HEIGHT = 1500.0;
// Inside the arms, where the spirals would wind ever tighter, the filaments are clouds instead,
// repeating every INNER_NOISE_PERIOD
const float INNER_NOISE_PERIOD = 4000.0;
// Grain within the clouds and streaks, for views close to the disc (not a divisor of the clump
// period, so the two don't visibly line up)
const float DETAIL_NOISE_PERIOD = 2300.0;

// Dust absorbs blue light more than red (relative optical depth by channel)
const vec3 DUST_REDDENING = vec3(0.65, 1.0, 1.45);

float Square(float x)
{
    return x * x;
}

// The outer disc's mid-plane height (the warp) at a point in the plane
float WarpHeight(vec2 xz)
{
    if (uGalaxy.warp.x == 0.0)
        return 0.0;
    float r = length(xz);
    float grow = max(r - uGalaxy.warp.y, 0.0) / max(uGalaxy.centre.w - uGalaxy.warp.y, 1.0);
    // cos(angle - warp angle), without the atan
    vec2 towards = vec2(cos(uGalaxy.warp.z), sin(uGalaxy.warp.z));
    return uGalaxy.warp.x * grow * grow * dot(xz, towards) / max(r, 1.0);
}

// How much the disc's scale heights grow (the flare) at radius r
float Flare(float r)
{
    return exp(max(r - uGalaxy.warp.y, 0.0) * uGalaxy.warp.w);
}

// How far from the plane there is anything to see: the bar's thickness (at its ends, if it is a
// peanut), the thick disc's (flared at the edge, and warped) and the bulge's
float GalaxyHalfThickness()
{
    float bar = 2.5 * uGalaxy.bar.y * uGalaxy.bar.w * (1.0 + uGalaxy.shape.w);
    float disc = 6.0 * 3.0 * uGalaxy.disc.y * Flare(uGalaxy.centre.w) + abs(uGalaxy.warp.x);
    return max(max(bar, disc), 10.0 * uGalaxy.dust.z);
}

float DustHalfThickness()
{
    return 6.0 * uGalaxy.disc.w * Flare(uGalaxy.centre.w) + abs(uGalaxy.warp.x);
}

// Vertical profile, normalised so it integrates to 1 through the plane
float Vertical(float y, float scaleHeight)
{
    return exp(-abs(y) / scaleHeight) / (2.0 * scaleHeight);
}

// Where the galaxy's structure is, at a point in the plane
struct GalaxyPoint
{
    float r;         // Distance from the centre
    // Signed distances across the spiral arms either side: the one inside the point (x, positive)
    // and the one outside it (y, negative, as the point is on its inner, concave edge)
    vec2 offsets;
    vec2 majors;     // 1 for the major arms (the even ones), 0 for the minor ones
    float envelope;  // The arms' strength along their length
    float height;    // Above the disc's (warped) mid-plane
    float flare;     // How much the disc's scale heights have grown
    float spurOffset; // Signed distance across the spur (as offsets.x)
    float spurWeight; // The spur's strength along its length (0 off it)
    vec4 filaments;  // Noise drawn out along the arms (r: dust, g: young stars, b: nebulae)
    float clumps;    // Noise in clumps
    float detail;    // Finer grained noise, breaking the dust and streaks up close
    vec4 fine;       // Finer still, for close views (uGalaxyDetail; its mean where it isn't resolved)
};

// How much of the finest noise shows where the galaxy is being sampled (0 to 1: set by the march; 0 where
// it is smaller than a pixel), how far apart its tiles are (pc), and its channels' means
float fineShown = 0.0;
const float FINE_NOISE_PERIOD = 620.0;
const vec4 FINE_NOISE_MEAN = vec4(0.42, 0.45, 0.5, 0.5);

// How much of it pixels `pixel` parsecs across show
float FineShown(float pixel)
{
    // (Only once well resolved: see DetailShown in Nebula.glsl)
    return 1.0 - smoothstep(0.03, 0.12, pixel * 4.0 / FINE_NOISE_PERIOD);
}

// The arms: fading in from the bar's ends, and out at the disc's edge. Mirrors ArmGeometry::Envelope.
float ArmEnvelope(float r)
{
    return smoothstep(0.6 * uGalaxy.arms.z, uGalaxy.arms.z, r) * smoothstep(uGalaxy.centre.w, 0.8 * uGalaxy.centre.w, r) *
           exp(-(r - uGalaxy.arms.z) / (1.6 * uGalaxy.disc.x));
}

// Young stars: mostly past the bar's ends, where the arms are bluest (mirrors ArmGeometry::YoungEnvelope)
float YoungEnvelope(float r, float envelope)
{
    return envelope * smoothstep(0.7 * uGalaxy.arms.z, 1.6 * uGalaxy.arms.z, r);
}

GalaxyPoint LocateInGalaxy(vec3 p)
{
    GalaxyPoint g;
    g.r = length(p.xz);
    float tanPitch = uGalaxy.arms.y;
    float spacing = TAU / uGalaxy.arms.x;
    // psi is constant along an arm: the arms trail, so their angle falls as the radius grows
    float lnr = log(max(g.r, 1.0) / uGalaxy.arms.z);
    float psi = atan(p.z, p.x) + lnr / tanPitch;
    float x = (psi - uGalaxy.bar.x) / spacing;
    float inside = floor(x);
    g.majors = vec2(mod(inside, 2.0) < 0.5 ? 1.0 : 0.0, mod(inside + 1.0, 2.0) < 0.5 ? 1.0 : 0.0);
    // Across an arm: the arc between it and the point, times the sine of the pitch
    float sinPitch = tanPitch * inversesqrt(1.0 + tanPitch * tanPitch);
    g.offsets = vec2(x - inside, x - inside - 1.0) * (spacing * g.r * sinPitch);
    g.envelope = ArmEnvelope(g.r);
    g.height = p.y - WarpHeight(p.xz);
    g.flare = Flare(g.r);

    // The spur: its own spiral, faded out past its ends (mirrors ArmGeometry::Spur)
    g.spurOffset = 0.0;
    g.spurWeight = 0.0;
    if (uGalaxy.spur.w > 0.0)
    {
        float along = log(max(g.r, 1.0) / uGalaxy.spur.y);
        g.spurWeight = uGalaxy.spur.w * (1.0 - smoothstep(0.6, 1.0, abs(along) / uGalaxy.spurShape.y));
        float angle = atan(p.z, p.x) - (uGalaxy.spur.x - along / uGalaxy.spur.z);
        angle = mod(angle + 3.14159265, TAU) - 3.14159265;
        g.spurOffset = angle * g.r * uGalaxy.spurShape.z;
    }

    vec3 n = p + uGalaxy.noise.xyz;
    g.clumps = textureLod(uGalaxyNoise, CLUMP_NOISE_ROTATION * n / CLUMP_NOISE_PERIOD, 0.0).a;
    g.detail = textureLod(uGalaxyNoise, CLUMP_NOISE_ROTATION * n / DETAIL_NOISE_PERIOD, 0.0).g;
    g.fine = FINE_NOISE_MEAN;
    if (fineShown > 0.0)
        g.fine = mix(FINE_NOISE_MEAN, textureLod(uGalaxyDetail, CLUMP_NOISE_ROTATION * n / FINE_NOISE_PERIOD, 0.0), fineShown);
    // Bent a little by the clumps, so they aren't all parallel
    vec3 spiral = vec3(psi * (SPIRAL_NOISE_TURNS / TAU), lnr * SPIRAL_NOISE_ALONG, p.y / SPIRAL_NOISE_HEIGHT) + uGalaxy.noise.xyz / CLUMP_NOISE_PERIOD;
    spiral.x += 0.35 * (g.clumps - 0.5) + 0.06 * (g.fine.b - 0.5);
    g.filaments = textureLod(uGalaxyNoise, spiral, 0.0);
    float spiralWeight = smoothstep(0.4 * uGalaxy.arms.z, 0.8 * uGalaxy.arms.z, g.r);
    if (spiralWeight < 1.0)
    {
        vec4 clouds = textureLod(uGalaxyNoise, CLUMP_NOISE_ROTATION * (n.zyx + vec3(1700.0, 0.0, 900.0)) / INNER_NOISE_PERIOD, 0.0);
        g.filaments = mix(clouds, g.filaments, spiralWeight);
    }
    return g;
}

// The arms either side of a point: a Gaussian across each, `width` wide (one standard deviation),
// moved `shift` towards their inner edges, with the minor arms weighted by `minorWeight`. Adding
// both (rather than taking the nearest) keeps it smooth between them. Mirrors ArmGeometry::Arms.
float Arms(GalaxyPoint g, float shift, float width, float minorWeight)
{
    vec2 across = (g.offsets + shift) / width;
    return dot(exp(-0.5 * across * across), mix(vec2(minorWeight), vec2(1.0), g.majors));
}

// The spur as Arms: a Gaussian `widthScale` times its width, moved `shift` towards its inner edge
float SpurArm(GalaxyPoint g, float shift, float widthScale)
{
    if (g.spurWeight <= 0.0)
        return 0.0;
    float across = (g.spurOffset + shift) / (widthScale * uGalaxy.spurShape.x);
    return g.spurWeight * exp(-0.5 * across * across);
}

// The ring (if any): its strength at radius r
float Ring(float r)
{
    return uGalaxy.ring.z * exp(-0.5 * Square((r - uGalaxy.ring.x) / max(uGalaxy.ring.y, 1.0)));
}

// The feathers: how many there are around the galaxy, and how dense (of the lanes')
const float FEATHERS = 26.0;
// How much deeper all the dust is drawn than it is, for the lanes to stand out
const float DUST_STRENGTH = 1.35;
const float FEATHER_DUST = 1.5;

// Dust density at `p` (galactic coordinates, located at `g`): optical depth per parsec divided by
// the face-on depth through an arm
float DustDensityAt(vec3 p, GalaxyPoint g)
{
    float vertical = Vertical(g.height, uGalaxy.disc.w * g.flare);

    // Lanes along the inner edges of the arms (and the spur), reaching in around the bar's ends
    float r0 = uGalaxy.arms.z;
    float laneEnvelope = smoothstep(0.35 * r0, 0.7 * r0, g.r) * smoothstep(uGalaxy.centre.w, 0.8 * uGalaxy.centre.w, g.r) *
                         exp(-(g.r - r0) / (1.6 * uGalaxy.disc.x));
    float lane = (Arms(g, uGalaxy.dust.y, 0.45 * uGalaxy.arms.w, 1.0) + SpurArm(g, uGalaxy.dust.y, 0.45)) * laneEnvelope;
    // Feathers: dark spurs branching off the lanes across the arms' outer sides, where the gas leaving
    // them is sheared out, more steeply pitched than the arms
    float outside = g.offsets.x / uGalaxy.arms.w;
    float feather = 0.0;
    if (outside < 2.6)
    {
        float branch = FEATHERS * (atan(p.z, p.x) + 0.35 * log(max(g.r, 1.0) / r0) / uGalaxy.arms.y) + 5.0 * (g.clumps - 0.5) + 3.0 * (g.filaments.a - 0.5);
        feather = pow(0.5 + 0.5 * cos(branch), 7.0) * smoothstep(-0.3, 0.4, outside) * exp(-0.7 * max(outside, 0.0)) * mix(0.5, 1.0, g.majors.x);
        lane += FEATHER_DUST * feather * laneEnvelope;
    }
    // Thinner dust through the disc, reaching further out than its stars (so edge-on, the disc's
    // rim is dark against the bulge), thickest around the bar
    float disc = 0.6 * exp(-(g.r - r0) / (2.0 * uGalaxy.disc.x)) *
                 smoothstep(0.35 * r0, 0.7 * r0, g.r) * smoothstep(uGalaxy.centre.w, 0.9 * uGalaxy.centre.w, g.r);
    // A dense ring around the centre
    float bulgeRadius = uGalaxy.dust.z;
    float centralRing = 0.8 * exp(-0.5 * Square((g.r - 0.6 * bulgeRadius) / (0.3 * bulgeRadius)));

    // Broken into filaments along the arms, and clouds, with finer grain within them (the grain
    // averages 1, so the face-on depth keeps its calibration)
    float filaments = smoothstep(0.35, 0.9, g.filaments.r);
    float clouds = 0.35 + 1.3 * smoothstep(0.25, 0.75, g.clumps);
    float grain = (0.7 + 0.6 * g.detail) * (0.45 + 1.31 * g.fine.r);
    return (((lane + Ring(g.r)) * (0.35 + filaments) + disc * 2.2 * filaments) * clouds + centralRing) * grain * vertical * DUST_STRENGTH;
}

float DustDensity(vec3 p)
{
    if (abs(p.y - WarpHeight(p.xz)) > DustHalfThickness())
        return 0.0;
    return DustDensityAt(p, LocateInGalaxy(p));
}

// Dust scatters starlight as well as absorbing it (per channel, its albedo times its optical
// depth), and it scatters blue light the most: the lanes shine faintly blue-grey instead of going
// dead black against the bright inner disc
const vec3 DUST_ALBEDO = vec3(0.5, 0.55, 0.6);
// The ambient light is roughly the smooth light within this many parsecs
const float SCATTER_LENGTH = 80.0;

// Light scattered towards the camera per parsec, by dust of density `dustDensity` at `p` (located
// at `g`): single scattering of an ambient field approximated by the smooth bulge and disc. The
// disc's light reaches above its stars (it comes from the whole disc), so the vertical scale is
// doubled.
vec3 DustScatteredLight(vec3 p, GalaxyPoint g, float dustDensity)
{
    float bulge = uGalaxy.glow.x * exp(-length(p) / uGalaxy.dust.z) / (2.0 * uGalaxy.dust.z);
    float disc = uGalaxy.glow.y * exp(-g.r / uGalaxy.disc.x) * smoothstep(uGalaxy.centre.w, 0.85 * uGalaxy.centre.w, g.r) *
                 Vertical(g.height, 2.0 * uGalaxy.disc.y * g.flare);
    // The lanes are lit from inside, by the bright middle: what lies towards it shades them, so they
    // have a bright side and a dark one
    float inwards = Arms(g, uGalaxy.dust.y - 0.5 * uGalaxy.arms.w, 0.45 * uGalaxy.arms.w, 1.0);
    float shade = mix(1.2, 0.2, clamp(inwards, 0.0, 1.0));
    // And by the young stars of the arms beside them
    float arms = uGalaxy.glow.z * Arms(g, 0.0, 1.6 * uGalaxy.arms.w, uGalaxy.shape.x) * YoungEnvelope(g.r, g.envelope) *
                 Vertical(g.height, 2.0 * uGalaxy.disc.z * g.flare);
    vec3 ambient = (uGalaxy.bulgeColour.rgb * bulge + uGalaxy.discColour.rgb * disc) * shade + 0.15 * uGalaxy.youngColour.rgb * arms;
    return DUST_ALBEDO * DUST_REDDENING * (SCATTER_LENGTH * uGalaxy.dust.x * dustDensity) * ambient;
}

// A bar's density at a point in its frame (`inBar`: along and across it, in the plane), with a boxy
// (rather than elliptical) outline, `a` its half-length. Flat topped, so the bar is bright along its
// length rather than only at its centre: it falls to 1/e at BAR_SCALE of its half-length (mirrors
// src/SV/Universe/Galaxy.cpp, which places the bar's stars). It thickens towards its ends by
// 1 + peanut (along / a)^2. Normalised, like the bulge, so it integrates to 1 face-on through the centre.
const float BAR_SCALE = 0.45;
float Bar(vec2 inBar, float y, float a, float widthRatio, float heightRatio, float peanut)
{
    float along = inBar.x / a;
    float height = a * heightRatio * (1.0 + peanut * along * along);
    vec3 q = abs(vec3(along, y / height, inBar.y / (a * widthRatio)));
    float m = pow(pow(q.x, 3.0) + pow(q.y, 3.0) + pow(q.z, 3.0), 1.0 / 3.0);
    return exp(-Square(m / BAR_SCALE)) / (1.77245385 * BAR_SCALE * height);
}

// Light given off per parsec at `p` (galactic coordinates, located at `g`), from the unresolved
// stars and gas
vec3 GlowEmissionAt(vec3 p, GalaxyPoint g)
{
    float r0 = uGalaxy.arms.z;

    // The bar, in its own frame, and the long bar if there is one
    float c = cos(uGalaxy.bar.x), s = sin(uGalaxy.bar.x);
    vec2 inBar = vec2(c * p.x + s * p.z, -s * p.x + c * p.z);
    float bar = Bar(inBar, p.y, uGalaxy.bar.y, uGalaxy.bar.z, uGalaxy.bar.w, uGalaxy.shape.w);
    if (uGalaxy.longBar.w > 0.0)
        bar = mix(bar, Bar(inBar, p.y, uGalaxy.longBar.x, uGalaxy.longBar.y, uGalaxy.longBar.z, 0.0), uGalaxy.longBar.w);
    float bulgeRadius = uGalaxy.dust.z;
    float bulge = exp(-length(p) / bulgeRadius) / (2.0 * bulgeRadius);
    // (Fading out before the march's bounds, which would otherwise cut its halo off square)
    float bounds = GalaxyHalfThickness();
    float halo = (1.0 - smoothstep(0.5, 0.98, g.r / uGalaxy.centre.w)) * (1.0 - smoothstep(0.35, 0.98, abs(p.y) / bounds));
    vec3 light = uGalaxy.bulgeColour.rgb * uGalaxy.glow.x * mix(bulge, bar, uGalaxy.shape.y) * halo;

    // The arms' cores, and the young stars spread further either side of them, the major arms
    // the brighter
    float arm = Arms(g, 0.0, uGalaxy.arms.w, uGalaxy.shape.x) + SpurArm(g, 0.0, 1.0);
    float armWide = Arms(g, 0.0, 1.6 * uGalaxy.arms.w, uGalaxy.shape.x) + SpurArm(g, 0.0, 1.6);

    // The old disc, slightly denser along the arms (most of all the major arms), and bluer outside
    // the bar, where stars are still forming. A faint, thicker disc reaches further out.
    float edge = smoothstep(uGalaxy.centre.w, 0.85 * uGalaxy.centre.w, g.r);
    float discProfile = exp(-g.r / uGalaxy.disc.x) * mix(0.6, 1.0, smoothstep(0.3 * r0, r0, g.r)) * edge;
    float disc = discProfile * (1.0 + armWide * g.envelope) * Vertical(g.height, uGalaxy.disc.y * g.flare) +
                 0.12 * exp(-g.r / (2.0 * uGalaxy.disc.x)) * smoothstep(uGalaxy.centre.w, 0.7 * uGalaxy.centre.w, g.r) * Vertical(g.height, 3.0 * uGalaxy.disc.y * g.flare) * (1.0 - smoothstep(0.35, 0.98, abs(p.y) / bounds));
    vec3 discColour = mix(uGalaxy.discColour.rgb, uGalaxy.youngColour.rgb, 0.5 * smoothstep(r0, 2.5 * r0, g.r));
    light += discColour * uGalaxy.glow.y * disc;

    // Young stars and nebulae, close to the plane along the arms, drawn out into streaks
    float ring = Ring(g.r);
    float youngVertical = Vertical(g.height, uGalaxy.disc.z * g.flare);
    float young = ((0.85 * arm + 0.15 * armWide) * YoungEnvelope(g.r, g.envelope) + ring) * youngVertical;
    if (young > 1e-8)
    {
        // Streaks along the arms, and stretches of them brighter than others, with finer grain
        // within them (each factor averages 1)
        float streaks = (0.4 + 1.2 * g.filaments.g) * (0.4 + 1.2 * g.clumps) * (0.7 + 0.6 * g.detail) * (0.55 + g.fine.g);
        light += uGalaxy.youngColour.rgb * uGalaxy.glow.z * young * streaks;
        // A faint glow of ionised gas along the inner edges, where the H II regions are
        float innerEdge = Arms(g, 0.5 * uGalaxy.dust.y, 0.6 * uGalaxy.arms.w, 1.0) + SpurArm(g, 0.5 * uGalaxy.dust.y, 0.6);
        float nebula = (innerEdge + ring) * smoothstep(0.45, 0.85, g.filaments.b) * smoothstep(0.3, 0.7, g.clumps);
        light += uGalaxy.nebulaColour.rgb * (0.4 * uGalaxy.glow.w) * youngVertical * g.envelope * nebula;
    }
    return light;
}

// The light of the companions along a ray, split into what is in front of the disc's plane and
// what is behind it (to be dimmed by the disc's dust). Each is three nested Gaussians, integrated
// along the ray exactly, and widened to at least `footprint` (radians) so none fall between pixels.
void CompanionLight(vec3 from, vec3 direction, float footprint, out vec3 front, out vec3 behind)
{
    front = vec3(0.0);
    behind = vec3(0.0);
    // Where the ray crosses the plane (behind the camera, or never, counts as in front of it)
    float tPlane = abs(direction.y) > 1e-6 ? -from.y / direction.y : -1.0;
    const vec3 SCALES = vec3(1.0, 0.3, 0.08);  // Of the halo, core and nucleus
    const vec3 SHARES = vec3(0.6, 0.3, 0.1);   // Of the light
    int count = int(uGalaxy.shape.z);
    for (int i = 0; i < MAX_COMPANIONS; i++)
    {
        if (i >= count)
            break;
        vec3 offset = from - uGalaxy.companionCentre[i].xyz;
        float t = -dot(offset, direction);
        if (t <= 0.0)
            continue;
        float blur = Square(footprint * t);
        float light = 0.0;
        for (int k = 0; k < 3; k++)
        {
            // Covariance sigma^2 I + u u^T: its inverse is (I - u u^T / (sigma^2 + u.u)) / sigma^2
            float sigma2 = Square(uGalaxy.companionCentre[i].w * SCALES[k]) + blur;
            vec3 u = uGalaxy.companionStretch[i].xyz * SCALES[k];
            float stretched = sigma2 + dot(u, u);
            vec3 inverseDirection = (direction - u * (dot(u, direction) / stretched)) / sigma2;
            vec3 inverseOffset = (offset - u * (dot(u, offset) / stretched)) / sigma2;
            float a = dot(direction, inverseDirection);
            float b = dot(direction, inverseOffset);
            float c = dot(offset, inverseOffset);
            // The line integral of the normalised Gaussian
            light += SHARES[k] * (k == 0 ? 1.0 : uGalaxy.companionColour[i].a) * exp(-0.5 * max(c - b * b / a, 0.0)) / (TAU * sigma2 * sqrt(a * stretched));
        }
        vec3 radiance = uGalaxy.companionColour[i].rgb * uGalaxy.companionStretch[i].w * light;
        if (tPlane > 0.0 && t > tPlane)
            behind += radiance;
        else
            front += radiance;
    }
}

// Clips the segment from + t * direction, t in [tNear, tFar], to the galaxy's bounds: a cylinder of
// the disc's radius, `halfThickness` either side of the plane. Returns false if nothing is left.
bool ClipToGalaxy(vec3 from, vec3 direction, float halfThickness, inout float tNear, inout float tFar)
{
    if (abs(direction.y) > 1e-7)
    {
        float t1 = (-halfThickness - from.y) / direction.y;
        float t2 = (halfThickness - from.y) / direction.y;
        tNear = max(tNear, min(t1, t2));
        tFar = min(tFar, max(t1, t2));
    }
    else if (abs(from.y) > halfThickness)
    {
        return false;
    }

    float a = dot(direction.xz, direction.xz);
    float c = dot(from.xz, from.xz) - uGalaxy.centre.w * uGalaxy.centre.w;
    if (a > 1e-12)
    {
        float b = dot(from.xz, direction.xz);
        float discriminant = b * b - a * c;
        if (discriminant < 0.0)
            return false;
        float root = sqrt(discriminant);
        tNear = max(tNear, (-b - root) / a);
        tFar = min(tFar, (-b + root) / a);
    }
    else if (c > 0.0)
    {
        return false;
    }
    return tFar > tNear;
}

#endif // SV_GALAXY_GLSL
