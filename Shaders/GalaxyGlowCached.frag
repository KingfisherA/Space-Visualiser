#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"

// The glow along each pixel's ray, looked up in the map of the sky GalaxyGlowSky.frag drew
layout(set = 1, binding = 0) uniform sampler2D uSky;

layout(location = 0) in vec2 vNdc;
layout(location = 0) out vec4 fragColour;

vec2 SignNotZero(vec2 v)
{
    return vec2(v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0);
}

// As GalaxyGlowMarch.glsl's
vec2 OctahedralCoordinates(vec3 direction)
{
    vec3 v = vec3(direction.y, direction.z, direction.x);
    v /= abs(v.x) + abs(v.y) + abs(v.z);
    return v.z >= 0.0 ? v.xy : (1.0 - abs(v.yx)) * SignNotZero(v.xy);
}

void main()
{
    vec3 directionView = normalize(vec3(vNdc.x / uFrame.projection[0][0], vNdc.y / uFrame.projection[1][1], -1.0));
    vec3 direction = transpose(mat3(uFrame.view)) * directionView;
    fragColour = vec4(texture(uSky, OctahedralCoordinates(direction) * 0.5 + 0.5).rgb, 1.0);
}
