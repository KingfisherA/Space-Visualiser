#ifndef SV_COMET_PUSH_CONSTANTS_GLSL
#define SV_COMET_PUSH_CONSTANTS_GLSL

// Mirrors CometPushConstants in src/SV/Universe/Comet.cpp
layout(push_constant) uniform CometPushConstants
{
    vec4 nucleus; // xyz = the nucleus (render coordinates), w = part (PART_*)
    vec4 along;   // xyz = the tail's straight run, w = its width at the nucleus (the coma's radius)
    vec4 curve;   // xyz = how far its end curves aside, w = its width at the end
    vec4 colour;  // rgb, a = brightness
} uComet;

const int PART_COMA = 0;
const int PART_ION_TAIL = 1;
const int PART_DUST_TAIL = 2;

#endif // SV_COMET_PUSH_CONSTANTS_GLSL
