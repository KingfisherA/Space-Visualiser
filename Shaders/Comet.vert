#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "CometPushConstants.glsl"
#include "CometNucleus.glsl"

// A cube's corner (each coordinate -1 or 1): shaped here into the hull around a part of the comet,
// whose back faces are drawn (so the camera may be inside it) and whose inside the fragment shader
// marches through
layout(location = 0) in vec3 aPosition;

layout(location = 0) out vec3 vWorldPosition;

void main()
{
    int part = int(uComet.nucleus.w + 0.5);
    vec3 position;
    if (part == PART_COMA)
    {
        position = uComet.nucleus.xyz + aPosition * uComet.axis.w;
    }
    else if (part == PART_NUCLEUS)
    {
        position = uComet.nucleus.xyz + aPosition * (uComet.lag.w * NUCLEUS_BOUND);
    }
    else
    {
        // A tail: a frustum about the line from the nucleus to its end, wide enough to take in its
        // curve (which strays from that line by at most a quarter of the bend)
        vec3 end = uComet.axis.xyz * uComet.axis.w + uComet.lag.xyz;
        float len = length(end);
        vec3 z = end / len;
        vec3 x = normalize(abs(z.y) < 0.9 ? cross(z, vec3(0.0, 1.0, 0.0)) : cross(z, vec3(1.0, 0.0, 0.0)));
        vec3 y = cross(z, x);
        float pad = 0.25 * length(uComet.lag.xyz);
        float t = 0.5 * (aPosition.z + 1.0);
        float halfWidth = mix(uComet.shape.x, uComet.shape.y, t) * HULL_PAD + pad;
        float along = mix(-halfWidth, len + halfWidth, t);
        position = uComet.nucleus.xyz + z * along + (x * aPosition.x + y * aPosition.y) * halfWidth;
    }
    vWorldPosition = position;
    gl_Position = uFrame.viewProjection * vec4(position, 1.0);
}
