#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "Galaxy.glsl"
#include "GalaxyGlowMarch.glsl"

// The glow in every direction from the camera, as an octahedral map (drawn a strip at a time by
// GalaxyRenderer while the camera stays put, then looked up by GalaxyGlowCached.frag)
layout(location = 0) out vec4 fragColour;

layout(push_constant) uniform SkyPushConstants
{
    // x: the map's size in texels, y: the angle a texel spans (radians)
    vec4 map;
} uSky;

void main()
{
    vec2 e = gl_FragCoord.xy / uSky.map.x * 2.0 - 1.0;
    vec3 from = uFrame.cameraPosition.xyz - uGalaxy.centre.xyz;
    fragColour = vec4(GlowAlong(from, OctahedralDirection(e), gl_FragCoord.xy, uSky.map.y), 1.0);
}
