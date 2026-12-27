#version 410
#extension GL_ARB_shading_language_420pack : require

#include "JupiterClouds.glsl"

// A step of Jupiter's clouds: each point's are those the winds bring to it, slowly renewed towards
// the source (the latitude's own clouds, the vortices' and new detail), so that they neither mix
// away nor fold for ever.

layout(set = 1, binding = 0) uniform sampler2D uClouds;
layout(set = 1, binding = 1) uniform sampler2D uWind;
layout(set = 1, binding = 2) uniform sampler2D uSource;
layout(set = 1, binding = 3) uniform sampler2D uVortexCover;

layout(location = 0) out vec4 outClouds;

// How long the source takes to renew the clouds (hours): their latitude, tint and depth, and their detail
const float LATITUDE_RENEWAL = 110.0;
const float TINT_RENEWAL = 45.0;
const float DETAIL_RENEWAL = 55.0;
const float VORTEX_RENEWAL = 26.0;

// The clouds at a point of the map, by a Catmull-Rom filter (sharper than a bilinear one, which would
// blur the filaments away over many steps): its 4x4 texels in five bilinear taps, without the corners
// Kept within the range of the nearest four, or the filter's overshoot would grow step by step.
vec4 SampleClouds(vec2 uv)
{
    vec2 size = vec2(textureSize(uClouds, 0));
    vec2 position = uv * size;
    vec2 middle = floor(position - 0.5) + 0.5;
    vec2 f = position - middle;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 t0 = (middle - 1.0) / size, t3 = (middle + 2.0) / size, t12 = (middle + w2 / w12) / size;
    vec4 sum = textureLod(uClouds, vec2(t12.x, t0.y), 0.0) * (w12.x * w0.y) + textureLod(uClouds, vec2(t0.x, t12.y), 0.0) * (w0.x * w12.y) +
               textureLod(uClouds, t12, 0.0) * (w12.x * w12.y) + textureLod(uClouds, vec2(t3.x, t12.y), 0.0) * (w3.x * w12.y) +
               textureLod(uClouds, vec2(t12.x, t3.y), 0.0) * (w12.x * w3.y);
    vec4 a = textureLod(uClouds, middle / size, 0.0), b = textureLod(uClouds, (middle + vec2(1.0, 0.0)) / size, 0.0);
    vec4 c = textureLod(uClouds, (middle + vec2(0.0, 1.0)) / size, 0.0), d = textureLod(uClouds, (middle + 1.0) / size, 0.0);
    sum /= (w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y);
    sum = clamp(sum, min(min(a, b), min(c, d)), max(max(a, b), max(c, d)));
    // (A little of the bilinear filter, or where the winds are still, this steepens into steps)
    return mix(sum, mix(mix(a, b, f.x), mix(c, d, f.x), f.y), 0.12);
}

void main()
{
    vec2 uv = gl_FragCoord.xy * uStep.size.xy;
    vec4 source = textureLod(uSource, uv, 0.0);
    if (uStep.weights.w > 0.5)
    {
        outClouds = source;
        return;
    }

    // Back along the wind (through its middle, as it turns)
    float hours = uStep.weights.z;
    vec3 p = MapToDirection(uv);
    vec3 halfway = normalize(p - 0.5 * hours * textureLod(uWind, uv, 0.0).xyz);
    vec3 from = normalize(p - hours * textureLod(uWind, DirectionToMap(halfway), 0.0).xyz);
    vec4 clouds = SampleClouds(DirectionToMap(from));

    // (Faster near the poles, whose winds would otherwise mix them with all around them)
    vec4 renewal = vec4(mix(LATITUDE_RENEWAL, 50.0, smoothstep(0.8, 0.95, abs(p.y))), TINT_RENEWAL, TINT_RENEWAL, DETAIL_RENEWAL);
    renewal.yzw = mix(renewal.yzw, vec3(VORTEX_RENEWAL), textureLod(uVortexCover, uv, 0.0).r);
    clouds += (source - clouds) * (1.0 - exp(-hours / renewal));
    // A step's renewal is finer than half floats are, and rounded away where the winds are still, would
    // leave steps there: rounded up or down at random instead
    vec3 random = LatticeGradient(ivec3(gl_FragCoord.xy, int(mod(uStep.size.w * 64.0, 30000.0))), 9u);
    vec4 spacing = exp2(floor(log2(max(abs(clouds), vec4(1e-4)))) - 10.0);
    clouds += 0.5 * random.xyzx * spacing;
    outClouds = clamp(clouds, vec4(-0.5 * PI, -1.0, -1.0, -0.5), vec4(0.5 * PI, 1.0, 1.0, 1.5));
}
