#version 410
#extension GL_ARB_shading_language_420pack : require

// A scene (HDR radiance, at up to the target's resolution) plus its bloom (wider at each level),
// tone mapped
layout(set = 0, binding = 0) uniform sampler2D uScene;
layout(set = 0, binding = 1) uniform sampler2D uBloom0;
layout(set = 0, binding = 2) uniform sampler2D uBloom1;
layout(set = 0, binding = 3) uniform sampler2D uBloom2;
// The scene's metered log-average luminance (red), for auto exposure
layout(set = 0, binding = 4) uniform sampler2D uAdapted;

#include "ToneMapping.glsl"

// Mirrors CompositePushConstants in src/SV/Graphics/BloomCompositor.cpp
layout(push_constant) uniform CompositePushConstants
{
    vec4 params; // x = exposure, y = bloom, zw = 1 / the target's size
    vec4 blend;  // x = alpha (to blend over the target), y = colour scale (to add to it), z = tone map
                 // operator (TONE_MAP_*), w = 1 to adapt the exposure to the scene
    vec4 levels; // xyz = each bloom level's weight (narrowest first)
    vec4 tint;   // rgb = the bloom's colour
} uComposite;

layout(location = 0) out vec4 fragColour;

void main()
{
    vec2 uv = gl_FragCoord.xy * uComposite.params.zw;
    vec3 bloom = uComposite.tint.rgb * (uComposite.levels.x * texture(uBloom0, uv).rgb + uComposite.levels.y * texture(uBloom1, uv).rgb +
                                        uComposite.levels.z * texture(uBloom2, uv).rgb);
    vec3 radiance = texture(uScene, uv).rgb + uComposite.params.y * bloom;
    float exposure = uComposite.params.x;
    if (uComposite.blend.w > 0.5)
    {
        // Brighten or darken the view (within limits) towards a mid grey on average
        const float TARGET = 0.18;
        float average = exp(texture(uAdapted, vec2(0.5)).r);
        exposure *= clamp(TARGET / max(exposure * average, 1e-9), 1.0 / 16.0, 2.0);
    }
    vec3 colour = ApplyToneMap(radiance, exposure, uComposite.blend.z);
    fragColour = vec4(colour * uComposite.blend.y, uComposite.blend.x);
}
