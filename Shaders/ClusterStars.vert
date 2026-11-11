#version 410
#extension GL_ARB_shading_language_420pack : require

#define UNIVERSE_CUSTOM_PUSH_CONSTANTS
#include "Universe.glsl"

// Mirrors ClusterStarPushConstants in src/SV/Universe/UniverseRenderer.cpp
layout(push_constant) uniform ClusterStarPushConstants
{
    vec4 high;   // xyz = the cluster's centre (high part), w = its half-light radius (pc)
    vec4 low;    // xyz = the low part, w = the light of its stars (solar luminosities)
    vec4 colour; // rgb = their colour, w = how far the close-up has faded in
} uCluster;

layout(location = 0) in vec2 aCorner; // The quad's corner, in [-1, 1]
layout(location = 1) in vec4 aStar;   // xyz = position (half-light radii from the centre), w = share of the light

// As UniversePoints.vert's outputs (drawn by UniversePoints.frag)
layout(location = 0) out vec2 vCorner;
layout(location = 1) flat out vec3 vRadiance;
layout(location = 2) flat out int vKind;

const float MIN_LIGHT = 2e-4;
// Its red giants: the brightest stars, in shares of the cluster's light
const float GIANT_START = 2e-4;
const float GIANT_END = 2e-3;
const vec3 GIANT_COLOUR = vec3(1.0, 0.7, 0.45);

void main()
{
    vCorner = aCorner;
    vKind = 0;
    vec3 relative = FromCamera(uCluster.high.xyz, uCluster.low.xyz) + aStar.xyz * uCluster.high.w;
    float distance = max(length(relative), 1e-7);
    float light = uCluster.low.w * aStar.w / (distance * distance) / REFERENCE_FLUX * uUniverse.stars.x * uCluster.colour.w;
    vec4 clip = uUniverse.viewProjection * vec4(relative, 1.0);
    if (light * uUniverse.markers.w < MIN_LIGHT || clip.w <= 0.0)
    {
        gl_Position = CULLED;
        vRadiance = vec3(0.0);
        return;
    }
    vec3 colour = mix(uCluster.colour.rgb, GIANT_COLOUR, 0.8 * smoothstep(GIANT_START, GIANT_END, aStar.w));
    vec2 shape = PointShape(light);
    vRadiance = colour * shape.x;
    gl_Position = ClipAt(relative, aCorner * shape.y);
}
