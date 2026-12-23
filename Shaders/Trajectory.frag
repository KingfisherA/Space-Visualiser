#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "TrajectoryPushConstants.glsl"

layout(location = 0) in float vAge;

layout(location = 0) out vec4 fragColour;

// How much of the trail is left once it has faded (where the spacecraft was long ago)
const float TRAIL_END = 0.2;

void main()
{
    // (Drawn by TrajectoryNear)
    if (vAge > uTrajectory.fade.z && vAge < uTrajectory.fade.w)
        discard;
    float opacity = vAge < 0.0 ? uTrajectory.fade.y : mix(1.0, TRAIL_END, clamp(vAge / uTrajectory.fade.x, 0.0, 1.0));
    fragColour = BlendedToScene(vec4(uTrajectory.colour.rgb, uTrajectory.colour.a * opacity));
}
