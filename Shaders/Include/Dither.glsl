#ifndef SV_DITHER_GLSL
#define SV_DITHER_GLSL

// Dithering for display colours written to an 8 bit target (fragment shaders only).

// Interleaved gradient noise (Jimenez 2014) in [0, 1): a fine pattern with no visible structure
float InterleavedGradientNoise(vec2 pixel)
{
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

// Adds up to half a step of an 8 bit channel either way, so smooth gradients (a limb, a terminator,
// a planet's bands, a faint ring's glow) don't break into bands. The noise is the same whatever the
// alpha, so light that is only added (alpha 0) is dithered too; a black channel stays black, as under
// half a step rounds to none.
vec4 DitherDisplay(vec4 colour)
{
    float noise = InterleavedGradientNoise(gl_FragCoord.xy) - 0.5;
    return vec4(max(colour.rgb + noise / 255.0, vec3(0.0)), colour.a);
}

#endif // SV_DITHER_GLSL
