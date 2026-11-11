#version 410
#extension GL_ARB_shading_language_420pack : require

// The scene's widest bloom level (its radiance blurred over a quarter of the view)
layout(set = 0, binding = 0) uniform sampler2D uSource;

// Mirrors BloomPushConstants in src/SV/Graphics/BloomCompositor.cpp
layout(push_constant) uniform BloomPushConstants
{
    vec4 params; // x = how far to move towards this frame's luminance (blend alpha)
} uMeter;

layout(location = 0) out vec4 fragColour;

// Taps across the view, each side
const int TAPS = 6;

void main()
{
    // The log-average luminance (so a few bright stars don't decide it), weighted to the centre
    float sum = 0.0, weights = 0.0;
    for (int y = 0; y < TAPS; y++)
    {
        for (int x = 0; x < TAPS; x++)
        {
            vec2 uv = (vec2(x, y) + 0.5) / float(TAPS);
            vec3 radiance = texture(uSource, uv).rgb;
            float luminance = dot(radiance, vec3(0.2126, 0.7152, 0.0722));
            float weight = 1.0 - 0.6 * length(uv - 0.5) / 0.7071;
            sum += weight * log(max(luminance, 1e-6));
            weights += weight;
        }
    }
    fragColour = vec4(sum / weights, 0.0, 0.0, uMeter.params.x);
}
