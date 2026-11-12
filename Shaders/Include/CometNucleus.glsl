#ifndef SV_COMET_NUCLEUS_GLSL
#define SV_COMET_NUCLEUS_GLSL

// A comet's nucleus as a signed distance field: one or two lumpy lobes, pitted and rough, as the
// nuclei spacecraft have visited are (Halley's peanut, 67P's duck, Wild 2's flat-floored pits).
// Lengths are in the nucleus' mean radii, in its own frame (its long axis along x), which turns
// about its short axis. Needs Frame.glsl and CometPushConstants.glsl.

// Nothing of a nucleus is further from its centre than this
const float NUCLEUS_BOUND = 1.8;

float CometHash(vec3 p)
{
    p = fract(p * 0.3183099 + 0.1);
    p *= 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

// Value noise in [0, 1]
float CometNoise(vec3 x)
{
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(CometHash(i), CometHash(i + vec3(1, 0, 0)), f.x),
                   mix(CometHash(i + vec3(0, 1, 0)), CometHash(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(CometHash(i + vec3(0, 0, 1)), CometHash(i + vec3(1, 0, 1)), f.x),
                   mix(CometHash(i + vec3(0, 1, 1)), CometHash(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}

// Three octaves of value noise, in [0, 1]
float CometFbm(vec3 p)
{
    float sum = 0.5 * CometNoise(p);
    sum += 0.25 * CometNoise(p * 2.03 + vec3(7.1, 3.7, 1.3));
    sum += 0.125 * CometNoise(p * 4.11 + vec3(2.9, 8.3, 5.1));
    return sum / 0.875;
}

// The nucleus' frame to world axes: a slow tumble about an axis near its shortest
mat3 NucleusRotation()
{
    float seed = uComet.body.z;
    vec3 k = normalize(vec3(0.35 * sin(seed * 1.7), 1.0, 0.35 * cos(seed * 2.3)));
    float angle = uFrame.times.x * 0.04 + seed * 2.1;
    float c = cos(angle), s = sin(angle);
    return mat3(c + k.x * k.x * (1.0 - c), k.y * k.x * (1.0 - c) + k.z * s, k.z * k.x * (1.0 - c) - k.y * s,
                k.x * k.y * (1.0 - c) - k.z * s, c + k.y * k.y * (1.0 - c), k.z * k.y * (1.0 - c) + k.x * s,
                k.x * k.z * (1.0 - c) + k.y * s, k.y * k.z * (1.0 - c) - k.x * s, c + k.z * k.z * (1.0 - c));
}

float NucleusEllipsoid(vec3 p, vec3 radii)
{
    float k0 = length(p / radii);
    float k1 = length(p / (radii * radii));
    return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

float NucleusSmoothMin(float a, float b, float k)
{
    float h = max(k - abs(a - b), 0.0) / k;
    return min(a, b) - h * h * k * 0.25;
}

// How deep the pits are here: round, flat-floored hollows scattered over the surface
float NucleusPits(vec3 q)
{
    vec3 x = q * 2.0;
    vec3 base = floor(x - 0.5);
    float depth = 0.0;
    for (int c = 0; c < 8; c++)
    {
        vec3 cell = base + vec3(c & 1, (c >> 1) & 1, c >> 2);
        vec3 jitter = vec3(CometHash(cell), CometHash(cell + 17.3), CometHash(cell + 41.7));
        float size = CometHash(cell + 63.1);
        float radius = mix(0.14, 0.42, size * size);
        float rim = length(x - (cell + 0.5 + 0.5 * (jitter - 0.5))) / radius;
        // A floor, a steep wall and a slightly raised rim
        depth += radius * (0.2 * smoothstep(1.0, 0.7, rim) - 0.035 * exp(-18.0 * (rim - 1.05) * (rim - 1.05)));
    }
    return depth;
}

// The shape without its finest relief (what rays are marched against)
float NucleusCoarse(vec3 p)
{
    float elongation = uComet.body.x;
    float lobes = uComet.body.y;
    float across = inversesqrt(elongation);
    vec3 radii = vec3(elongation * (1.0 - 0.35 * lobes), across, 0.92 * across);
    float offset = 0.5 * lobes * elongation;
    float body = NucleusEllipsoid(p + vec3(offset, 0.0, 0.0), radii);
    float head = NucleusEllipsoid(p - vec3(offset, 0.12 * lobes, 0.0), radii * (1.0 - 0.3 * lobes));
    float d = NucleusSmoothMin(body, head, 0.2);

    vec3 q = p + uComet.body.z * vec3(3.1, 1.7, 2.3);
    d -= 0.24 * (CometNoise(q * 1.3) - 0.5);
    d -= 0.11 * (CometNoise(q * 3.1) - 0.5);
    d += NucleusPits(q);
    return d;
}

// With its boulders and rubble
float NucleusFine(vec3 p)
{
    vec3 q = p + uComet.body.z * vec3(3.1, 1.7, 2.3);
    // Smooth plains (dust that has fallen back) lie between the rough terrain
    float rough = smoothstep(0.35, 0.6, CometNoise(q * 2.3 + 11.0));
    return NucleusCoarse(p) - rough * (0.05 * (CometFbm(q * 8.0) - 0.5) + 0.012 * (CometNoise(q * 37.0) - 0.5));
}

// Where a ray (in the nucleus' frame) first meets the nucleus, if it does
bool TraceNucleus(vec3 origin, vec3 direction, out float t)
{
    float b = dot(origin, direction);
    float c = dot(origin, origin) - NUCLEUS_BOUND * NUCLEUS_BOUND;
    float discriminant = b * b - c;
    t = 0.0;
    if (discriminant < 0.0)
        return false;
    float root = sqrt(discriminant);
    float last = -b + root;
    if (last <= 0.0)
        return false;
    t = max(-b - root, 0.0);
    float h = 1.0;
    for (int i = 0; i < 72; i++)
    {
        h = NucleusCoarse(origin + direction * t);
        if (h < 0.0015 + 0.0006 * t)
            return true;
        t += 0.7 * h;
        if (t > last)
            return false;
    }
    // Out of steps skimming the surface
    return h < 0.03;
}

#endif // SV_COMET_NUCLEUS_GLSL
