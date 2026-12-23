#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Procedural.glsl"
#include "Nebula.glsl"

// How much of the light of a nebula's four strongest stars reaches each point of it past its dust: a
// texel of the light map's atlas (see LightReaching in Nebula.glsl). Drawn once for a nebula, a few
// rows at a time, as neither its stars nor its dust move.
layout(location = 0) out vec4 fragColour;

const int LIGHT_STEPS = 28;

void main()
{
    vec2 texel = floor(gl_FragCoord.xy);
    vec2 tile = floor(texel / LIGHT_MAP_SIZE);
    vec3 cell = vec3(mod(texel, LIGHT_MAP_SIZE), tile.y * LIGHT_MAP_TILES + tile.x) + 0.5;
    float bounds = uNebula.bounds.x;
    vec3 p = (cell / LIGHT_MAP_SIZE * 2.0 - 1.0) * bounds; // (In the nebula's frame)
    // Back from the nebula's frame (NebulaAt takes points out of it)
    float c = cos(uNebula.form.x), s = sin(uNebula.form.x);
    mat3 fromNebula = mat3(c, s, 0.0, -s, c, 0.0, 0.0, 0.0, 1.0);
    float voxel = 2.0 * bounds / LIGHT_MAP_SIZE;

    vec4 reaching = vec4(1.0);
    bool pillars = int(uNebula.shape.w + 0.5) == KIND_PILLARS;
    int count = pillars ? 1 : int(uNebula.bounds.y);
    for (int i = 0; i < MAX_STARS; i++)
    {
        if (i >= count)
            break;
        int channel = pillars ? 0 : int(uNebula.starInfo[i].w);
        if (channel < 0)
            continue;
        vec3 toStar = pillars ? normalize(uNebula.light.xyz) * 1.5 * bounds : uNebula.starsLocal[i].xyz - p;
        float reach = length(toStar);
        // From a voxel off the point (so a cloud's lit face doesn't shade itself), in steps growing
        // with the distance: the dust nearby casts the sharpest shadows
        float start = min(0.75 * voxel, 0.5 * reach);
        float depth = 0.0;
        float previous = start;
        for (int k = 1; k <= LIGHT_STEPS; k++)
        {
            float x = float(k) / float(LIGHT_STEPS);
            float t = mix(start, reach, x * x);
            vec3 emission;
            float dust;
            vec3 at = p + toStar * (0.5 * (previous + t) / max(reach, 1e-6));
            if (dot(at, at) < bounds * bounds)
            {
                NebulaAt(fromNebula * at, emission, dust);
                depth += dust * (t - previous);
            }
            previous = t;
        }
        reaching[channel] = exp(-depth);
    }
    fragColour = reaching;
}
