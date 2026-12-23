#version 410
#extension GL_ARB_shading_language_420pack : require

// A scene (HDR radiance, at up to the target's resolution) plus its bloom (wider at each level),
// tone mapped, or left as light for the scene it is part of
layout(set = 0, binding = 0) uniform sampler2D uScene;
layout(set = 0, binding = 1) uniform sampler2D uBloom0;
layout(set = 0, binding = 2) uniform sampler2D uBloom1;
layout(set = 0, binding = 3) uniform sampler2D uBloom2;
// The scene's metered log-average luminance (red), for auto exposure
layout(set = 0, binding = 4) uniform sampler2D uAdapted;

#include "ToneMapping.glsl"
#include "Dither.glsl"

// Mirrors CompositePushConstants in src/SV/Graphics/BloomCompositor.cpp
layout(push_constant) uniform CompositePushConstants
{
    vec4 params; // x = exposure, y = bloom, zw = 1 / the target's size
    vec4 blend;  // x = alpha (to blend over the target), y = colour scale (to add to it), z = tone map
                 // operator (TONE_MAP_*; negative for none: the target is a scene to be tone mapped later), w = 1 to adapt the exposure to the scene
    vec4 levels; // xyz = each bloom level's weight (narrowest first), w = 1 to hide what is behind by the scene's alpha
    vec4 tint;   // rgb = the bloom's colour
} uComposite;

layout(location = 0) out vec4 fragColour;

void main()
{
    vec2 uv = gl_FragCoord.xy * uComposite.params.zw;
    vec3 radiance = texture(uScene, uv).rgb;
    // (With no bloom, its levels haven't been drawn: they hold anything, even not-a-numbers)
    if (uComposite.params.y > 0.0)
    {
        vec3 bloom = uComposite.levels.x * texture(uBloom0, uv).rgb + uComposite.levels.y * texture(uBloom1, uv).rgb +
                     uComposite.levels.z * texture(uBloom2, uv).rgb;
        radiance += uComposite.params.y * uComposite.tint.rgb * bloom;
    }
    float exposure = uComposite.params.x;
    if (uComposite.blend.w > 0.5)
    {
        // Brighten or darken the view (within limits) towards a mid grey on average
        const float TARGET = 0.18;
        float average = exp(texture(uAdapted, vec2(0.5)).r);
        exposure *= clamp(TARGET / max(exposure * average, 1e-9), 1.0 / 16.0, 2.0);
    }
    // Into another scene, still in light; or onto the display (dithered by less than one of its levels, so
    // that smooth gradients don't break into bands)
    vec3 colour = max(radiance, vec3(0.0)) * exposure;
    if (uComposite.blend.z >= 0.0)
        colour = ApplyToneMap(radiance, exposure, uComposite.blend.z) + (InterleavedGradientNoise(gl_FragCoord.xy) - 0.5) / 255.0;
    float alpha = uComposite.levels.w > 0.5 ? clamp(texture(uScene, uv).a, 0.0, 1.0) : 1.0;
    fragColour = vec4(colour * uComposite.blend.y, uComposite.blend.x * alpha);
}
