#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "CometPushConstants.glsl"

layout(location = 0) in vec2 aPosition; // x = the share of the way along, y = the side (-1 or 1)

layout(location = 0) out vec2 vPosition;

void main()
{
    vPosition = aPosition;
    float t = aPosition.x;
    vec3 position;
    if (int(uComet.nucleus.w + 0.5) == PART_COMA)
    {
        // A square facing the camera around the nucleus
        vec3 right = vec3(uFrame.view[0][0], uFrame.view[1][0], uFrame.view[2][0]);
        vec3 up = vec3(uFrame.view[0][1], uFrame.view[1][1], uFrame.view[2][1]);
        position = uComet.nucleus.xyz + (right * (2.0 * t - 1.0) + up * aPosition.y) * uComet.along.w;
    }
    else
    {
        // Along the tail's curve, as wide as it is there across the line of sight
        vec3 centre = uComet.nucleus.xyz + uComet.along.xyz * t + uComet.curve.xyz * (t * t);
        vec3 tangent = uComet.along.xyz + 2.0 * t * uComet.curve.xyz;
        vec3 toCamera = uFrame.cameraPosition.xyz - centre;
        vec3 across = cross(tangent, toCamera);
        float acrossLength = length(across);
        across = acrossLength > 0.0 ? across / acrossLength : vec3(0.0);
        float width = mix(uComet.along.w, uComet.curve.w, t);
        position = centre + across * (aPosition.y * width);
    }
    gl_Position = uFrame.viewProjection * vec4(position, 1.0);
}
