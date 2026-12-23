#version 410
#extension GL_ARB_shading_language_420pack : require

// Adds a frame of a ray-marched scene, drawn at a lower resolution with jittered rays, to the image
// built up from the frames before it (see TemporalAccumulator in src/SV/Graphics/TemporalAccumulator.hpp)
layout(location = 0) in vec2 vNdc;
layout(location = 0) out vec4 fragColour;

// Mirrors TemporalUniforms in src/SV/Graphics/TemporalAccumulator.cpp (std140)
layout(std140, set = 0, binding = 0) uniform TemporalUniforms
{
    mat4 view;
    mat4 previousView;
    vec4 position;         // xyz = the camera (from the scene's origin), w = the scene's radius
    vec4 previousPosition;
    vec4 projection;       // xy = the projection's scales, zw = the last frame's
    vec4 sizes;            // xy = the scene's size in pixels, zw = the image's
    vec4 blend;            // xy = the jitter (scene pixels), z = this frame's share, w = reprojection
} uTemporal;

layout(set = 0, binding = 1) uniform sampler2D uScene;
layout(set = 0, binding = 2) uniform sampler2D uHistory;

// Mirrors SV::Reprojection
const int REPROJECT_STILL = 0;
const int REPROJECT_VOLUME = 1;
const int REPROJECT_DISC = 2;

// The history is kept within this many standard deviations of the new frame's nearby pixels
const float CLAMP_WIDTH = 1.6;

// Colours are compared and averaged compressed, so that a few very bright samples don't flicker
vec4 Compress(vec4 c)
{
    return vec4(c.rgb / (1.0 + max(c.r, max(c.g, c.b))), c.a);
}

vec4 Expand(vec4 c)
{
    return vec4(c.rgb / max(1.0 - max(c.r, max(c.g, c.b)), 1e-3), c.a);
}

// Where what this pixel shows was in the last frame (normalised device coordinates)
vec2 PreviousNdc()
{
    int mode = int(uTemporal.blend.w + 0.5);
    if (mode == REPROJECT_STILL)
        return vNdc;
    vec3 direction = transpose(mat3(uTemporal.view)) * normalize(vec3(vNdc / uTemporal.projection.xy, -1.0));
    vec3 from = uTemporal.position.xyz;
    float radius = uTemporal.position.w;
    float t = max(-dot(from, direction), 0.02 * radius);
    if (mode == REPROJECT_DISC && abs(direction.y) > 1e-4)
    {
        float crossing = -from.y / direction.y;
        if (crossing > 0.0 && length(from.xz + direction.xz * crossing) < radius)
            t = crossing;
    }
    vec3 toPoint = mat3(uTemporal.previousView) * (from + direction * t - uTemporal.previousPosition.xyz);
    if (toPoint.z >= 0.0)
        return vec2(2.0);
    return toPoint.xy / -toPoint.z * uTemporal.projection.zw;
}

// The history at uv: a Catmull-Rom filter (nine taps folded into five, Jimenez 2016), so it stays
// sharp as it is resampled each frame while the camera moves
vec4 SampleHistory(vec2 uv)
{
    vec2 size = uTemporal.sizes.zw;
    vec2 position = uv * size;
    vec2 centre = floor(position - 0.5) + 0.5;
    vec2 f = position - centre;
    vec2 w0 = f * (f * (1.0 - 0.5 * f) - 0.5);
    vec2 w1 = f * f * (1.5 * f - 2.5) + 1.0;
    vec2 w3 = f * f * (0.5 * f - 0.5);
    vec2 w2 = 1.0 - w0 - w1 - w3;
    vec2 w12 = w1 + w2;
    vec2 t0 = (centre - 1.0) / size;
    vec2 t12 = (centre + w2 / w12) / size;
    vec2 t3 = (centre + 2.0) / size;
    vec4 sum = textureLod(uHistory, vec2(t12.x, t0.y), 0.0) * (w12.x * w0.y) + textureLod(uHistory, vec2(t0.x, t12.y), 0.0) * (w0.x * w12.y) +
               textureLod(uHistory, t12, 0.0) * (w12.x * w12.y) + textureLod(uHistory, vec2(t3.x, t12.y), 0.0) * (w3.x * w12.y) +
               textureLod(uHistory, vec2(t12.x, t3.y), 0.0) * (w12.x * w3.y);
    float weight = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(sum / weight, vec4(0.0));
}

// Where the sky behind it was (at infinity: only the camera's turning moves it)
vec2 PreviousSkyNdc()
{
    vec3 direction = transpose(mat3(uTemporal.view)) * normalize(vec3(vNdc / uTemporal.projection.xy, -1.0));
    vec3 before = mat3(uTemporal.previousView) * direction;
    return before.z >= 0.0 ? vec2(2.0) : before.xy / -before.z * uTemporal.projection.zw;
}

void main()
{
    // The new frame around this pixel. Its samples are at its pixels' centres, moved by the jitter.
    vec2 at = gl_FragCoord.xy / uTemporal.sizes.zw * uTemporal.sizes.xy - uTemporal.blend.xy;
    vec2 nearest = floor(at);
    ivec2 last = ivec2(uTemporal.sizes.xy) - 1;
    // How many of the image's pixels a sample is across
    float ratio = clamp(uTemporal.sizes.w / uTemporal.sizes.y, 1.0, 4.0);
    vec4 sum = vec4(0.0), mean = vec4(0.0), square = vec4(0.0);
    float weights = 0.0;
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            vec2 texel = nearest + vec2(x, y);
            vec4 c = Compress(max(texelFetch(uScene, clamp(ivec2(texel), ivec2(0), last), 0), vec4(0.0)));
            vec2 offset = texel + 0.5 - at;
            float weight = exp(-2.2 * dot(offset, offset));
            sum += weight * c;
            weights += weight;
            mean += c;
            square += c * c;
        }
    }
    vec4 current = sum / weights;
    float share = uTemporal.blend.z;

    vec2 previous = PreviousNdc();
    if (share >= 1.0 || max(abs(previous.x), abs(previous.y)) > 1.0)
    {
        fragColour = Expand(current);
        return;
    }
    mean /= 9.0;
    vec4 deviation = sqrt(max(square / 9.0 - mean * mean, vec4(0.0)));
    // (From this pixel's own place, moved as its position has)
    vec2 up = vec2(1.0, dFdy(vNdc.y) >= 0.0 ? 1.0 : -1.0);
    vec2 uv = gl_FragCoord.xy / uTemporal.sizes.zw + (previous - vNdc) * 0.5 * up;
    vec4 history = Compress(SampleHistory(uv));
    if (int(uTemporal.blend.w + 0.5) == REPROJECT_VOLUME)
    {
        // Through a cloud the stars behind it show: the history is taken from wherever is more like the new frame
        vec2 sky = PreviousSkyNdc();
        if (max(abs(sky.x), abs(sky.y)) <= 1.0)
        {
            vec4 behind = Compress(SampleHistory(gl_FragCoord.xy / uTemporal.sizes.zw + (sky - vNdc) * 0.5 * up));
            if (distance(behind.rgb, current.rgb) < 0.85 * distance(history.rgb, current.rgb))
                history = behind;
        }
    }
    vec4 low = min(mean - CLAMP_WIDTH * deviation, current), high = max(mean + CLAMP_WIDTH * deviation, current);
    history = clamp(history, low, high);

    // The nearer this frame's sample is to the pixel, the more it says about it
    vec2 offset = nearest + 0.5 - at;
    float confidence = max(exp(-1.2 * ratio * ratio * dot(offset, offset)), 0.05);
    float weight = share * confidence;
    fragColour = Expand(mix(history, current, weight / (weight + 1.0 - share)));
}
