#ifndef SV_COMET_PUSH_CONSTANTS_GLSL
#define SV_COMET_PUSH_CONSTANTS_GLSL

// Mirrors CometPushConstants in src/SV/Universe/Comet.cpp
layout(push_constant) uniform CometPushConstants
{
    vec4 nucleus; // xyz = the nucleus (render coordinates), w = part (PART_*)
    vec4 axis;    // xyz = the direction away from the Sun (unit), w = the tail's length (the coma: its radius)
    vec4 lag;     // xyz = how far the tail's end bends aside (across the axis), w = the nucleus' mean radius
    vec4 shape;   // x = the tail's radius at the nucleus, y = at its end, z = the coma's radius
    vec4 body;    // x = the nucleus' elongation, y = how far it is two lobes (0 to 1), z = seed, w = how active it is (0 to 1)
    vec4 colour;  // rgb, a = brightness (the nucleus: the radiance of a face turned to the Sun)
} uComet;

const int PART_COMA = 0;
const int PART_ION_TAIL = 1;
const int PART_DUST_TAIL = 2;
const int PART_NUCLEUS = 3;

// The tails' hulls are this many times as wide as the tails
const float HULL_PAD = 1.05;

#endif // SV_COMET_PUSH_CONSTANTS_GLSL
