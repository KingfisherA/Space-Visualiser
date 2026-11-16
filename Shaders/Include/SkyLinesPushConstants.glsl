#ifndef SV_SKY_LINES_PUSH_CONSTANTS_GLSL
#define SV_SKY_LINES_PUSH_CONSTANTS_GLSL

// Mirrors SkyLinesPushConstants in src/SV/Universe/SkyLines.cpp
layout(push_constant) uniform SkyLinesPushConstants
{
    mat4 transform; // The lines' directions to clip space (the camera's rotation and projection)
    vec4 colour;    // rgb, a = opacity
    vec4 motion;    // x = Julian years since J2000.0
} uSky;

#endif // SV_SKY_LINES_PUSH_CONSTANTS_GLSL
