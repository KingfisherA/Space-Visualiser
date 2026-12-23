#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "Galaxy.glsl"
#include "GalaxyGlowMarch.glsl"
#include "Temporal.glsl"

layout(location = 0) in vec2 vNdc;

// Radiance (HDR)
layout(location = 0) out vec4 fragColour;

void main()
{
    // The ray through this pixel, in galactic coordinates
    vec2 ndc = JitteredNdc(vNdc, uGalaxy.jitter);
    vec3 directionView = normalize(vec3(ndc.x / uFrame.projection[0][0], ndc.y / uFrame.projection[1][1], -1.0));
    vec3 direction = transpose(mat3(uFrame.view)) * directionView;
    vec3 from = uFrame.cameraPosition.xyz - uGalaxy.centre.xyz;
    fragColour = vec4(GlowAlong(from, direction, gl_FragCoord.xy, GLOW_PIXEL * uGalaxy.view.x), 1.0);
}
