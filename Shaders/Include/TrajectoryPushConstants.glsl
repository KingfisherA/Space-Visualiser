#ifndef SV_TRAJECTORY_PUSH_CONSTANTS_GLSL
#define SV_TRAJECTORY_PUSH_CONSTANTS_GLSL

// Mirrors TrajectoryPushConstants in src/SV/Universe/Spacecraft.cpp
layout(push_constant) uniform TrajectoryPushConstants
{
    vec4 origin; // xyz = the chunk's origin (render coordinates), w = now (days since its first)
                 // TrajectoryNear: xyz = the spacecraft (render coordinates), w unused
    vec4 colour; // rgb, a = opacity
    vec4 fade;   // x = days the trail fades over, y = the opacity of the path ahead,
                 // zw = ages (days) not drawn (drawn by TrajectoryNear instead)
    vec4 c1;     // TrajectoryNear: the path as a cubic in days from now (render units),
    vec4 c2;     // origin + t (c1 + t (c2 + t c3)), from t = c1.w to t = c2.w
    vec4 c3;
} uTrajectory;

#endif // SV_TRAJECTORY_PUSH_CONSTANTS_GLSL
