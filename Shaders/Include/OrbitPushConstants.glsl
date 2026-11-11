#ifndef SV_ORBIT_PUSH_CONSTANTS_GLSL
#define SV_ORBIT_PUSH_CONSTANTS_GLSL

// Mirrors OrbitPushConstants in src/SV/Universe/OrbitLines.cpp
layout(push_constant) uniform OrbitPushConstants
{
    vec4 body;      // xyz = the body (render coordinates), w = its true anomaly (radians)
    vec4 majorAxis; // xyz = the semi-major axis, towards periapsis; w = opacity
    vec4 minorAxis; // xyz = the semi-minor axis, along the motion at periapsis
    vec4 colour;    // rgb, a = sqrt((1 - e) / (1 + e)), for the eccentric anomaly from the true
} uOrbit;

#endif // SV_ORBIT_PUSH_CONSTANTS_GLSL
