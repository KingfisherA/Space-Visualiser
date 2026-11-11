#ifndef SV_AURORA_GLSL
#define SV_AURORA_GLSL

// Aurorae: curtains of light in a shell of the upper atmosphere, in an oval around each magnetic
// pole, where particles from the solar wind are steered down the field lines. Needs Frame.glsl,
// PlanetUniforms.glsl, Dither.glsl, snoise (Maths/Noise4D.glsl), PI and ToSphereSpace.
//
// Each oval is a few thin, bright arcs (sheets of light standing along the field lines, folding
// and curling as they drift) over a fainter, wider diffuse glow on their equatorward side. The
// arcs are raised into rays, which drift along them. Their light is the sum of the emission lines
// at their heights: on Earth, oxygen's green from a sharp lower edge upwards, its weaker red higher
// up (where the tallest rays reach), and the purple of nitrogen along the very bottom of the
// brightest arcs. The solar wind holds the ovals fixed with respect to the Sun as the planet turns
// beneath them: pushed to the night side, widest and brightest around midnight, where substorms
// now and then flare up and surge westwards along them.

// The light of a column through the curtains one shell thickness long, at strength 1 (before the
// global brightness). Far brighter than real aurorae seen from space, so they show at a planet's
// exposure.
const float AURORA_RADIANCE = 0.035;
// Steps along the view ray through the shell: this many per shell thickness of path, within limits
const float AURORA_STEPS_PER_THICKNESS = 10.0;
const int AURORA_MIN_STEPS = 16;
const int AURORA_MAX_STEPS = 48;

// The arcs, across the oval (in oval widths, positive equatorward): where they lie, how far the
// curl moves each, and how often each shows (more the higher its bias)
const int AURORA_ARCS = 3;
const vec3 ARC_CENTRES = vec3(-0.65, 0.05, 0.6);
const vec3 ARC_CURL = vec3(1.0, -0.6, 0.8);
const vec3 ARC_BIAS = vec3(0.1, 0.5, 0.0);
// Each arc's width (in oval widths; drawn wider, keeping its light, when finer than a pixel or a
// step), and its light across the oval (its width times its peak brightness)
const float ARC_WIDTH = 0.04;
const float ARC_LIGHT = 0.18;
// The peak brightness of the diffuse glow
const float DIFFUSE_LIGHT = 0.3;

// How much smaller, narrower and fainter the ovals are at noon than at midnight (times the planet's
// day-night asymmetry)
const float OVAL_NOON_SHRINK = 0.3;
const float OVAL_NOON_NARROW = 0.45;
const float OVAL_NOON_FADE = 0.75;

// Frequencies of noise around the ovals (of the unit direction around them)
const float FOLD_FREQUENCY = 2.5;
const float CURL_FREQUENCY = 7.0;
const float RAY_FREQUENCY = 45.0;
// Rates, per unit of uFrame.times.x
const float FOLD_RATE = 0.06;
const float CURL_RATE = 0.12;
const float RAY_DRIFT = 0.08; // Radians around the oval
const float RAY_RATE = 0.1;
// Substorms: cycles per unit of time, the chance of one in each cycle, and how far (radians of local
// time) one surges westwards from midnight
const float SURGE_RATE = 0.015;
const float SURGE_CHANCE = 0.6;
const float SURGE_REACH = 2.0;

// Nitrogen's purple: N2+ at 427.8 nm with the red bands of N2
const vec3 FRINGE_COLOUR = vec3(0.75, 0.2, 1.0);
// The light the aurorae shed on the ground below, relative to the light of a column through them
const float AURORA_GROUND_LIGHT = 0.15;

// The magnetic frame (sphere space), turning with the surface, and the Sun's place in it
struct AuroraOval
{
    vec3 pole;   // The north magnetic pole
    vec3 across; // Two directions square to the pole
    vec3 along;
    vec3 sun;    // Towards the Sun
    vec3 noon;   // Towards the Sun, in the magnetic equatorial plane
    vec3 dusk;   // Towards dusk, in the magnetic equatorial plane
    float time;
};

// `sun` is the direction of the Sun (sphere space)
AuroraOval GetAuroraOval(vec3 sun)
{
    AuroraOval oval;
    // The magnetic pole turns with the surface (whose map scrolls by the rotation speed)
    oval.time = uFrame.times.x;
    float tilt = uPlanetUniforms.auroraPole.x;
    float longitude = uPlanetUniforms.auroraPole.y - 2.0 * PI * oval.time * uPlanetUniforms.shape.w;
    oval.pole = vec3(sin(tilt) * sin(longitude), cos(tilt), sin(tilt) * cos(longitude));
    oval.across = normalize(cross(oval.pole, abs(oval.pole.z) < 0.9 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0)));
    oval.along = cross(oval.pole, oval.across);
    oval.sun = sun;
    vec3 noon = sun - oval.pole * dot(sun, oval.pole);
    oval.noon = dot(noon, noon) > 1e-6 ? normalize(noon) : oval.across;
    oval.dusk = cross(oval.pole, oval.noon);
    return oval;
}

float AuroraHash(float n)
{
    return fract(sin(n * 12.9898) * 43758.5453);
}

// Where `normal` (a unit vector, sphere space) lies on the ovals. Returns its offset across the
// nearer oval (in the oval's width there, positive equatorward, folded by noise), or a large value
// well away from both, and sets `around` (its direction around the oval), `hemisphere` (a noise
// seed), `width` (the oval's width there, radians) and `sector` (the brightness of its local time)
float OvalOffset(AuroraOval oval, vec3 normal, out vec2 around, out float hemisphere, out float width, out float sector)
{
    float alignment = dot(normal, oval.pole);
    float colatitude = acos(clamp(abs(alignment), 0.0, 1.0));
    around = normalize(vec2(dot(normal, oval.across), dot(normal, oval.along) * sign(alignment)));
    hemisphere = alignment < 0.0 ? 17.0 : 0.0;

    // Local time: towards noon the oval shrinks towards the pole, narrows and fades
    vec3 equatorial = normal - oval.pole * alignment;
    float equatorialLength = max(length(equatorial), 1e-6);
    float noonward = dot(equatorial, oval.noon) / equatorialLength; // 1 at noon, -1 at midnight
    float asymmetry = uPlanetUniforms.auroraShell.w;
    float towardsNoon = asymmetry * (0.5 + 0.5 * noonward);
    float centre = uPlanetUniforms.auroraPole.z * (1.0 - OVAL_NOON_SHRINK * towardsNoon);
    width = uPlanetUniforms.auroraPole.w * (1.0 - OVAL_NOON_NARROW * towardsNoon);
    sector = 1.0 - OVAL_NOON_FADE * towardsNoon;

    float offset = (colatitude - centre) / width;
    if (abs(offset) > 5.0)
        return 1e3;

    // Substorms: a bulge of brightening that opens at midnight and surges westwards (towards dusk),
    // fading as it goes
    if (asymmetry > 0.0)
    {
        float cycle = oval.time * SURGE_RATE;
        float u = fract(cycle);
        if (AuroraHash(floor(cycle)) < SURGE_CHANCE)
        {
            float duskward = atan(dot(equatorial, oval.dusk) / equatorialLength, -noonward); // 0 at midnight
            float head = u * SURGE_REACH;
            float bulge = smoothstep(-0.6, -0.1, duskward) * (1.0 - smoothstep(head - 0.05, head + 0.3, duskward));
            float front = exp(-pow((duskward - head) / 0.25, 2.0));
            float life = smoothstep(0.0, 0.04, u) * (1.0 - u) * (1.0 - u);
            sector *= 1.0 + asymmetry * life * (1.5 * bulge + 2.5 * front);
        }
    }

    // The oval folds and drifts
    float fold = snoise(vec4(around * FOLD_FREQUENCY, hemisphere, oval.time * FOLD_RATE));
    return offset + 1.2 * fold;
}

vec2 RotateAround(vec2 v, float angle)
{
    float c = cos(angle);
    float s = sin(angle);
    return vec2(c * v.x - s * v.y, s * v.x + c * v.y);
}

// The light of the aurorae along the view ray from `camera` through `skyPoint` (planet space, in
// equatorial radii), to the ground. `toSun` is the direction of the Sun (planet space), and
// `pixelAngle` the angle a pixel spans (radians), for the detail too fine to draw.
vec3 AuroraRadiance(vec3 camera, vec3 skyPoint, float polarRatio, vec3 toSun, float pixelAngle)
{
    float strength = uPlanetUniforms.auroraShell.z * uFrame.display.z;
    if (strength <= 0.0)
        return vec3(0.0);
    float base = 1.0 + uPlanetUniforms.auroraShell.x;
    float thickness = uPlanetUniforms.auroraShell.y;
    float top = base + thickness;

    // The ray through the shell, in sphere space (the spheroid squashed back to a sphere)
    vec3 origin = ToSphereSpace(camera, polarRatio);
    vec3 direction = normalize(ToSphereSpace(skyPoint, polarRatio) - origin);
    float b = dot(origin, direction);
    float originSquared = dot(origin, origin);
    float discriminant = b * b - (originSquared - top * top);
    if (discriminant <= 0.0)
        return vec3(0.0);
    float root = sqrt(discriminant);
    float enter = max(-b - root, 0.0);
    float leave = -b + root;
    // Not past the ground
    float groundDiscriminant = b * b - (originSquared - 1.0);
    if (groundDiscriminant > 0.0 && -b - sqrt(groundDiscriminant) > 0.0)
        leave = min(leave, -b - sqrt(groundDiscriminant));
    if (leave <= enter)
        return vec3(0.0);

    // Only through the shell: the part before the ray dips under its base, and any after it rises
    // out again
    float firstEnd = leave;
    float secondStart = leave;
    float baseDiscriminant = b * b - (originSquared - base * base);
    if (baseDiscriminant > 0.0)
    {
        float baseRoot = sqrt(baseDiscriminant);
        firstEnd = clamp(-b - baseRoot, enter, leave);
        secondStart = clamp(-b + baseRoot, enter, leave);
    }
    float firstLength = firstEnd - enter;
    float total = firstLength + (leave - secondStart);
    if (total <= 0.0)
        return vec3(0.0);

    // Even steps over both parts, jittered per pixel so their slices break into fine noise
    int steps = int(clamp(ceil(total / thickness * AURORA_STEPS_PER_THICKNESS), float(AURORA_MIN_STEPS), float(AURORA_MAX_STEPS)));
    float step = total / float(steps);
    float jitter = InterleavedGradientNoise(gl_FragCoord.xy);

    AuroraOval oval = GetAuroraOval(normalize(ToSphereSpace(toSun, polarRatio)));
    float fringeStrength = uPlanetUniforms.auroraLow.w;
    // The rays' frequency along the oval, per radian on the sphere
    float rayFrequency = RAY_FREQUENCY / max(sin(uPlanetUniforms.auroraPole.z), 0.05);

    vec3 light = vec3(0.0);
    for (int i = 0; i < AURORA_MAX_STEPS; i++)
    {
        if (i >= steps)
            break;
        float s = (float(i) + jitter) * step;
        float t = s < firstLength ? enter + s : secondStart + (s - firstLength);
        vec3 p = origin + direction * t;
        float r = length(p);
        float height = clamp((r - base) / thickness, 0.0, 1.0);
        vec3 normal = p / r;

        vec2 around;
        float hemisphere, width, sector;
        float offset = OvalOffset(oval, normal, around, hemisphere, width, sector);
        if (abs(offset) > 3.5)
            continue;

        // How much of the surface this sample stands for (radians): a pixel's footprint, or the
        // ground a step covers, whichever is larger
        float footprint = max(pixelAngle * t, 0.5 * step * length(cross(direction, normal)));
        float blur = footprint / width;

        // The arcs: thin sheets that curl, part and merge, widened to the footprint
        float curl = snoise(vec4(around * CURL_FREQUENCY, hemisphere + 3.0, oval.time * CURL_RATE));
        float drawn = max(ARC_WIDTH, blur);
        float arcs = 0.0;
        for (int a = 0; a < AURORA_ARCS; a++)
        {
            float across = (offset - ARC_CENTRES[a] - 0.3 * ARC_CURL[a] * curl) / drawn;
            float presence = smoothstep(-0.5, 0.3, ARC_CURL[a] * curl + ARC_BIAS[a]);
            arcs += presence * exp(-across * across);
        }
        arcs *= ARC_LIGHT / drawn;
        float diffuse = DIFFUSE_LIGHT * exp(-pow((offset - 0.5) / 1.2, 2.0));
        if (arcs + diffuse < 0.01)
            continue;

        // Rays along the field lines, drifting along the arcs (their mean once finer than a pixel)
        vec2 drifted = RotateAround(around, oval.time * RAY_DRIFT);
        float rayNoise = snoise(vec4(drifted * RAY_FREQUENCY, height * 1.2 + hemisphere, oval.time * RAY_RATE));
        float resolved = 1.0 - smoothstep(0.25, 0.6, rayFrequency * footprint);
        float rays = mix(0.5, 0.45 + 0.55 * max(rayNoise, -0.3), resolved);

        // The emission lines with height (the brightest rays reaching highest): a sharp lower edge,
        // the low colour above it, the high colour higher up, and the fringe below
        float h = height / mix(0.75, 1.35, rays);
        float low = smoothstep(0.04, 0.1, h) * exp(-max(h - 0.1, 0.0) / 0.2);
        float high = 0.3 * exp(-pow((h - 0.55) / 0.25, 2.0));
        float fringe = fringeStrength * exp(-pow((height - 0.04) / 0.045, 2.0));

        // Lost in daylight
        float daylight = smoothstep(-0.15, 0.2, dot(normal, oval.sun));
        float brightness = sector * mix(1.0, 0.3, daylight) * step / thickness;
        vec3 colour = uPlanetUniforms.auroraLow.rgb * low + uPlanetUniforms.auroraHigh.rgb * high;
        light += (colour * (arcs * rays + diffuse * mix(1.0, rays, 0.3)) + FRINGE_COLOUR * fringe * arcs * rays) * brightness;
    }
    return light * strength * AURORA_RADIANCE;
}

// The faint light the aurorae shed on the ground (or the cloud tops) at `normal` (a unit vector,
// sphere space) at night, for its reflectance to scale. `sun` is the direction of the Sun (sphere
// space).
vec3 AuroraGroundLight(vec3 normal, vec3 sun)
{
    float strength = uPlanetUniforms.auroraShell.z * uFrame.display.z;
    if (strength <= 0.0)
        return vec3(0.0);
    float night = 1.0 - smoothstep(-0.2, 0.05, dot(normal, sun));
    if (night <= 0.0)
        return vec3(0.0);
    vec2 around;
    float hemisphere, width, sector;
    float offset = OvalOffset(GetAuroraOval(sun), normal, around, hemisphere, width, sector);
    // The oval overhead, softened (the ground sees it over a wide spread of the sky)
    float overhead = exp(-pow((offset - 0.2) / 1.6, 2.0));
    return uPlanetUniforms.auroraLow.rgb * (overhead * sector * night * strength * AURORA_RADIANCE * AURORA_GROUND_LIGHT);
}

#endif // SV_AURORA_GLSL
