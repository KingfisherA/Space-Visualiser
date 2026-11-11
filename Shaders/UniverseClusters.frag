#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Universe.glsl"

layout(location = 0) in vec2 vUv;
layout(location = 1) flat in vec3 vRadiance;
layout(location = 2) flat in vec4 vParams;
layout(location = 3) flat in vec2 vStars;

// Added to the scene target (HDR)
layout(location = 0) out vec4 fragColour;

// Resolved stars: one in STAR_CHANCE of the cells of a grid about CELL_PIXELS across holds one (the
// grid no finer than MIN_CELL half-light radii, so zooming in spreads a cluster's stars apart rather
// than adding more), each a Gaussian of STAR_SIGMA pixels
const float CELL_PIXELS = 3.0;
const float MIN_GLOBULAR_CELL = 0.004;
const float MIN_OPEN_CELL = 0.03;
const float STAR_CHANCE = 0.3;
const float STAR_SIGMA = 0.7;
// The share of a cluster's light in its resolved stars (open clusters are mostly their stars)
const float GLOBULAR_STAR_SHARE = 0.5;
const float OPEN_STAR_SHARE = 0.8;

// A projected Plummer sphere of radius a, holding a total of 1
float Plummer(vec2 uv, float a)
{
    float r2 = dot(uv, uv) / (a * a);
    return 1.0 / (PI * a * a * (1.0 + r2) * (1.0 + r2));
}

float Profile(vec2 uv)
{
    // Globulars: a dense core within the wider sphere
    return vParams.x > 0.5 ? 0.35 * Plummer(uv, vParams.y) + 0.65 * Plummer(uv, 1.0) : Plummer(uv, 1.0);
}

vec3 Hash3(vec2 p)
{
    vec3 q = vec3(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)), dot(p, vec2(419.2, 371.9)));
    return fract(sin(q) * 43758.5453);
}

void main()
{
    if (int(uPass.pass.x + 0.5) == PASS_CLUSTER_POINTS)
    {
        // A Gaussian point (as UniversePoints.frag's)
        float r2 = dot(vUv, vUv);
        float edge = exp(-0.5 * POINT_EXTENT * POINT_EXTENT);
        fragColour = vec4(vRadiance * max(exp(-0.5 * r2) - edge, 0.0) / (1.0 - edge), 0.0);
        return;
    }

    bool globular = vParams.x > 0.5;
    float pixelsPerRadius = vParams.z;
    float profile = Profile(vUv);
    // Fading out towards its edge
    profile *= 1.0 - smoothstep(0.7 * vStars.y, vStars.y, length(vUv));
    float starShare = (globular ? GLOBULAR_STAR_SHARE : OPEN_STAR_SHARE) * vStars.x;
    float light = (1.0 - (globular ? GLOBULAR_STAR_SHARE : OPEN_STAR_SHARE)) * profile;

    // Its resolved stars, each holding the light of its cell's share of the profile
    float cell = max(CELL_PIXELS / pixelsPerRadius, globular ? MIN_GLOBULAR_CELL : MIN_OPEN_CELL);
    vec2 grid = vUv / cell;
    vec2 index = floor(grid);
    vec3 hash = Hash3(index + vParams.w * 137.0);
    if (hash.x < STAR_CHANCE && starShare > 0.0)
    {
        vec2 offset = 0.2 + 0.6 * hash.yz;
        float cellPixels = cell * pixelsPerRadius;
        float pixels = length(grid - index - offset) * cellPixels;
        float brightness = -log(max(fract(hash.x * 7919.0 + hash.y), 1e-4)); // Mean 1
        float atStar = Profile((index + offset) * cell) * (1.0 - smoothstep(0.7 * vStars.y, vStars.y, length((index + offset) * cell)));
        light += starShare * atStar * cellPixels * cellPixels / (STAR_CHANCE * 2.0 * PI * STAR_SIGMA * STAR_SIGMA) * brightness *
                 exp(-0.5 * pixels * pixels / (STAR_SIGMA * STAR_SIGMA));
    }
    fragColour = vec4(vRadiance * light, 0.0);
}
