#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "TrajectoryPushConstants.glsl"

layout(location = 0) in vec4 aPoint; // xyz = from the chunk's origin (world units), w = days since its first

layout(location = 0) out float vAge; // Days since the spacecraft was here (negative: still to come)

void main()
{
    gl_Position = uFrame.viewProjection * vec4(aPoint.xyz + uTrajectory.origin.xyz, 1.0);
    vAge = uTrajectory.origin.w - aPoint.w;
}
