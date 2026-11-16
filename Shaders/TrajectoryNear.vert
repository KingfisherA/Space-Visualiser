#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "TrajectoryPushConstants.glsl"

// The stretch of a spacecraft's path around it, from a cubic about its position (no vertices: one
// point per vertex index)

layout(location = 0) out float vAge; // Days since the spacecraft was here (negative: still to come)

const int POINTS = 129; // Mirrors NEAR_POINTS in src/SV/Universe/Spacecraft.cpp

void main()
{
    float t = mix(uTrajectory.c1.w, uTrajectory.c2.w, float(gl_VertexIndex) / float(POINTS - 1));
    vec3 offset = t * (uTrajectory.c1.xyz + t * (uTrajectory.c2.xyz + t * uTrajectory.c3.xyz));
    gl_Position = uFrame.viewProjection * vec4(uTrajectory.origin.xyz + offset, 1.0);
    vAge = -t;
}
