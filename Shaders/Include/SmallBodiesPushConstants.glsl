#ifndef SV_SMALL_BODIES_PUSH_CONSTANTS_GLSL
#define SV_SMALL_BODIES_PUSH_CONSTANTS_GLSL

// Mirrors SmallBodiesPushConstants in src/SV/Universe/SmallBodies.cpp
layout(push_constant) uniform SmallBodiesPushConstants
{
    vec4 sun;      // xyz = the Sun (render coordinates), w = days since the elements' epoch
    vec4 params;   // x = world units per AU, y = brightness, z = the camera's zoom (AU), w = opacity
    vec4 viewport; // xy = size (pixels)
} uSmallBodies;

#endif // SV_SMALL_BODIES_PUSH_CONSTANTS_GLSL
