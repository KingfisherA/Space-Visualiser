#version 410
#extension GL_ARB_shading_language_420pack : require

// A mip level of Jupiter's clouds' map: the average of the finer level's four texels under each of
// its own (in linear light), or a copy

layout(set = 0, binding = 0) uniform sampler2D uSource;

// Mirrors JupiterLevel in src/SV/Universe/JupiterClouds.cpp
layout(push_constant) uniform JupiterLevel
{
    vec4 params; // xy = the target's size, z = 1 to average, 0 to copy
} uLevel;

layout(location = 0) out vec4 outColour;

void main()
{
    ivec2 texel = ivec2(gl_FragCoord.xy);
    if (uLevel.params.z < 0.5)
    {
        outColour = texelFetch(uSource, texel, 0);
        return;
    }
    ivec2 last = textureSize(uSource, 0) - 1;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 4; i++)
    {
        vec4 finer = texelFetch(uSource, min(texel * 2 + ivec2(i & 1, i >> 1), last), 0);
        sum += vec4(pow(finer.rgb, vec3(2.2)), finer.a);
    }
    outColour = vec4(pow(0.25 * sum.rgb, vec3(1.0 / 2.2)), 0.25 * sum.a);
}
