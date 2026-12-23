#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "OrbitPushConstants.glsl"

layout(location = 0) in float vAlong;

layout(location = 0) out vec4 fragColour;

// How much of the line is left at its far end (all the way around the orbit behind the body)
const float TRAIL_END = 0.15;

void main()
{
    float trail = mix(1.0, TRAIL_END, vAlong);
    fragColour = BlendedToScene(vec4(uOrbit.colour.rgb, uOrbit.majorAxis.w * trail));
}
