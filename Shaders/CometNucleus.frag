#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "CometPushConstants.glsl"
#include "CometNucleus.glsl"
#include "Dither.glsl"

layout(location = 0) in vec3 vWorldPosition;

// Premultiplied, as Planet.frag's
layout(location = 0) out vec4 fragColour;

// A comet's nucleus: the view ray is marched to the surface of its shape (CometNucleus.glsl), which
// is lit by the Sun and shadowed by its own hills and lobes. A nucleus is a loose, very dark pile
// of ice and dust (among the darkest things in the solar system), with no air to soften its shadows.

const int SHADOW_STEPS = 28;

vec3 NucleusNormal(vec3 p, float epsilon)
{
    const vec2 k = vec2(1.0, -1.0);
    return normalize(k.xyy * NucleusFine(p + k.xyy * epsilon) + k.yyx * NucleusFine(p + k.yyx * epsilon) +
                     k.yxy * NucleusFine(p + k.yxy * epsilon) + k.xxx * NucleusFine(p + k.xxx * epsilon));
}

// How much of the Sun a point sees past the rest of the nucleus (1 for all of it)
float SelfShadow(vec3 p, vec3 toSun)
{
    float light = 1.0;
    float t = 0.03;
    for (int i = 0; i < SHADOW_STEPS; i++)
    {
        float h = NucleusCoarse(p + toSun * t);
        if (h < 0.001)
            return 0.0;
        // A narrow penumbra (the Sun is small in the sky)
        light = min(light, 24.0 * h / t);
        t += clamp(h, 0.02, 0.3);
        if (t > 2.0 * NUCLEUS_BOUND)
            break;
    }
    return clamp(light, 0.0, 1.0);
}

void main()
{
    vec3 centre = uComet.nucleus.xyz;
    float radius = uComet.lag.w;
    mat3 toWorld = NucleusRotation();
    mat3 toBody = transpose(toWorld);
    vec3 origin = toBody * (uFrame.cameraPosition.xyz - centre) / radius;
    vec3 direction = toBody * normalize(vWorldPosition - uFrame.cameraPosition.xyz);
    // The angle a pixel spans (before any branch)
    float pixelAngle = length(fwidth(direction));

    float t;
    if (!TraceNucleus(origin, direction, t))
        discard;
    vec3 point = origin + direction * t;
    vec3 normal = NucleusNormal(point, max(0.004, 0.75 * t * pixelAngle));
    vec3 toSun = toBody * normalize(uFrame.sun.xyz - centre);

    float sunCosine = max(dot(normal, toSun), 0.0);
    float viewCosine = max(dot(normal, -direction), 0.0);
    float shadow = sunCosine > 0.0 ? SelfShadow(point + normal * 0.01, toSun) : 0.0;
    // Dark, dusty surfaces barely darken towards the limb (Lommel-Seeliger), unlike Lambert's
    float reflectance = mix(sunCosine, 2.0 * sunCosine / (sunCosine + viewCosine + 1e-3), 0.6);

    // Patches of slightly different dust, and brighter where fresh ice is exposed on steep ground
    vec3 q = point + uComet.body.z * vec3(3.1, 1.7, 2.3);
    float albedo = 0.7 + 0.6 * CometFbm(q * 3.7 + 5.0);
    float steep = 1.0 - max(dot(normal, normalize(point)), 0.0);
    albedo *= 1.0 + 0.5 * smoothstep(0.45, 0.9, steep) * CometNoise(q * 11.0);
    vec3 tint = mix(uComet.colour.rgb, vec3(1.0), 0.25 * CometNoise(q * 6.1 + 3.0));

    vec3 sunlight = SunVisibility(centre + toWorld * point * radius, centre) * shadow * reflectance;
    // The glow of its own coma on the night side
    float comaShine = 0.03 * uComet.body.w * (0.4 + 0.6 * viewCosine);
    vec3 radiance = tint * albedo * uComet.colour.a * (sunlight + comaShine);
    float opacity = uComet.axis.w; // (The solar system's presence)
    fragColour = DitherDisplay(vec4(ToneMap(radiance) * opacity, opacity));
}
