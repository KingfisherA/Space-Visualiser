#ifndef SV_TONE_MAPPING_GLSL
#define SV_TONE_MAPPING_GLSL

// Mirrors SV::ToneMapOperator in src/SV/Graphics/DisplaySettings.hpp
const int TONE_MAP_EXPONENTIAL = 0;
const int TONE_MAP_REINHARD = 1;
const int TONE_MAP_ACES = 2;
const int TONE_MAP_AGX = 3;

// AgX (Troy Sobotka), after the minimal fit by Benjamin Wrensch: into the AgX space, a log encoding
// from -12.47 to +4.03 stops, and a sigmoid fitted to its default contrast (display encoded)
vec3 AgXContrast(vec3 x)
{
    vec3 x2 = x * x;
    vec3 x4 = x2 * x2;
    return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}

vec3 AgX(vec3 radiance)
{
    const mat3 inset = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051, 0.0784335999999992, 0.878468636469772,
                            0.0784336, 0.0792237451477643, 0.0791661274605434, 0.879142973793104);
    const mat3 outset = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438, -0.0980208811401368, 1.15190312990417,
                             -0.0980434501171241, -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
    const float minEv = -12.47393;
    const float maxEv = 4.026069;
    vec3 v = clamp(log2(max(inset * radiance, vec3(1e-10))), minEv, maxEv);
    v = AgXContrast((v - minEv) / (maxEv - minEv));
    return clamp(outset * v, 0.0, 1.0);
}

// Maps scene radiance (times the exposure) to display colour (gamma encoded)
vec3 ApplyToneMap(vec3 radiance, float exposure, float toneMap)
{
    vec3 x = max(radiance, vec3(0.0)) * exposure;
    int op = int(toneMap + 0.5);
    vec3 linear;
    if (op == TONE_MAP_REINHARD)
        linear = x / (1.0 + x);
    else if (op == TONE_MAP_ACES)
        linear = clamp(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
    else if (op == TONE_MAP_AGX)
        return AgX(x);
    else
        linear = vec3(1.0) - exp(-x);
    return pow(linear, vec3(1.0 / 2.2));
}

#endif // SV_TONE_MAPPING_GLSL
