#ifndef SV_TEMPORAL_GLSL
#define SV_TEMPORAL_GLSL

// For ray-marched scenes added up over frames (TemporalAccumulator in
// src/SV/Graphics/TemporalAccumulator.hpp): `jitter` is what its Begin returns

// The pixel's position moved by the frame's jitter (from its own derivatives, so it is right
// whichever way up the target is)
vec2 JitteredNdc(vec2 ndc, vec4 jitter)
{
    return ndc + jitter.x * dFdx(ndc) + jitter.y * dFdy(ndc);
}

// A dither (in [0, 1)) that is different each frame, evenly spread over them
float TemporalDither(float dither, vec4 jitter)
{
    return fract(dither + jitter.z * 0.61803399);
}

#endif // SV_TEMPORAL_GLSL
