#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "CometPushConstants.glsl"

layout(location = 0) in vec2 vPosition;

layout(location = 0) out vec4 fragColour;

void main()
{
    int part = int(uComet.nucleus.w + 0.5);
    float t = vPosition.x;
    float side = vPosition.y;
    float glow;
    if (part == PART_COMA)
    {
        // Bright at the nucleus, falling off as its gas thins (about as the inverse distance)
        float r = length(vec2(2.0 * t - 1.0, side));
        glow = r < 1.0 ? (1.0 - r) * (1.0 - r) / (1.0 + 12.0 * r) : 0.0;
    }
    else if (part == PART_ION_TAIL)
    {
        // A narrow core with streamers along it, rippling with the solar wind, fading along its length
        float streamers = 0.65 + 0.35 * sin(side * 17.0 + t * 9.0 - uFrame.times.x * 3.0) * sin(side * 7.0 - t * 4.0);
        glow = pow(1.0 - t, 1.4) * exp(-side * side * 5.0) * streamers;
        // Rising from nothing just behind the nucleus (where the coma is)
        glow *= smoothstep(0.0, 0.04, t);
    }
    else
    {
        // A broad fan, brightest along its leading edge, fading along its length
        float edge = mix(1.0, 0.45, 0.5 + 0.5 * side);
        glow = (1.0 - t) * exp(-side * side * 2.0) * edge * smoothstep(0.0, 0.03, t);
    }
    float light = uComet.colour.a * glow;
    fragColour = vec4(uComet.colour.rgb * (1.0 - exp(-light)), 0.0);
}
