#version 410
#extension GL_ARB_shading_language_420pack : require

// The galaxy's glow (at a lower resolution) and its stars (at the target's), both HDR radiance
layout(set = 1, binding = 0) uniform sampler2D uGlow;
layout(set = 1, binding = 1) uniform sampler2D uStars;

#include "ToneMapping.glsl"

// Mirrors CompositePushConstants in src/SV/Universe/Galaxy.cpp
layout(push_constant) uniform CompositePushConstants
{
    vec4 params; // x = exposure, y = 1 to add the radiance (times the exposure) to an HDR target instead,
                 // z = tone map operator (TONE_MAP_*)
} uComposite;

layout(location = 0) out vec4 fragColour;

// The glow is raymarched at half resolution: a Catmull-Rom upsample (nine taps folded into five
// bilinear ones, Jimenez 2016) keeps the dust lanes' edges crisp where bilinear smears them
vec3 SampleGlow(vec2 uv)
{
    vec2 size = vec2(textureSize(uGlow, 0));
    vec2 position = uv * size;
    vec2 centre = floor(position - 0.5) + 0.5;
    vec2 f = position - centre;
    vec2 f2 = f * f;
    vec2 w0 = f * (f * (1.0 - 0.5 * f) - 0.5);
    vec2 w1 = f2 * (1.5 * f - 2.5) + 1.0;
    vec2 w3 = f2 * (0.5 * f - 0.5);
    vec2 w2 = 1.0 - w0 - w1 - w3;
    vec2 w12 = w1 + w2;
    vec2 t0 = (centre - 1.0) / size;
    vec2 t12 = (centre + w2 / w12) / size;
    vec2 t3 = (centre + 2.0) / size;
    vec3 glow = texture(uGlow, vec2(t12.x, t0.y)).rgb * (w12.x * w0.y) +
                texture(uGlow, vec2(t0.x, t12.y)).rgb * (w0.x * w12.y) +
                texture(uGlow, vec2(t12.x, t12.y)).rgb * (w12.x * w12.y) +
                texture(uGlow, vec2(t3.x, t12.y)).rgb * (w3.x * w12.y) +
                texture(uGlow, vec2(t12.x, t3.y)).rgb * (w12.x * w3.y);
    // The four corner taps are dropped: normalise by the weight that is left. The sharpening
    // lobes can undershoot, so clamp.
    float weight = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(glow / weight, vec3(0.0));
}

// Interleaved gradient noise (Jimenez 2014), as in GalaxyGlow.frag
float Dither(vec2 pixel)
{
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

void main()
{
    vec2 uv = gl_FragCoord.xy / vec2(textureSize(uStars, 0));
    vec3 radiance = SampleGlow(uv) + texelFetch(uStars, ivec2(gl_FragCoord.xy), 0).rgb;
    if (uComposite.params.y > 0.5)
    {
        fragColour = vec4(max(radiance, vec3(0.0)) * uComposite.params.x, 0.0);
    }
    else
    {
        vec3 colour = ApplyToneMap(radiance, uComposite.params.x, uComposite.params.z);
        // Dithered by less than one level, so the halo's smooth falloff doesn't band in 8 bits
        fragColour = vec4(colour + vec3((Dither(gl_FragCoord.xy) - 0.5) / 255.0), 1.0);
    }
}
