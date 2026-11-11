#ifndef SV_EXOPLANET_PUSH_CONSTANTS_GLSL
#define SV_EXOPLANET_PUSH_CONSTANTS_GLSL

// Mirrors ExoplanetPushConstants in src/SV/Universe/Exoplanets.cpp. Lengths in AU, about the star.
layout(push_constant) uniform ExoplanetPushConstants
{
    vec4 planet;  // xyz = centre, w = radius
    vec4 surface; // x = kind (KIND_*), y = seed, z = equilibrium temperature (K), w = presence
    vec4 star;    // rgb = its light's colour, w = its radius
    vec4 params;  // x = the viewport's height (pixels), y = time (s)
} uExoplanet;

#endif // SV_EXOPLANET_PUSH_CONSTANTS_GLSL
