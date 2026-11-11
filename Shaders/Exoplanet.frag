#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "ExoplanetPushConstants.glsl"
#include "Maths/NoiseFunction.glsl"

layout(location = 0) in vec3 vPosition;
layout(location = 1) in vec2 vCorner;
layout(location = 2) flat in float vHalfSize;

layout(location = 0) out vec4 fragColour;

// Mirrors ExoplanetKind in src/SV/Universe/Exoplanets.cpp
const int KIND_LAVA = 0;
const int KIND_ROCKY = 1;
const int KIND_OCEAN = 2;
const int KIND_ICE = 3;
const int KIND_SUB_NEPTUNE = 4;
const int KIND_HOT_GIANT = 5;
const int KIND_WARM_GIANT = 6;
const int KIND_COLD_GIANT = 7;

float Fbm(vec3 p, float seed)
{
    return 0.55 * snoise(vec4(p, seed)) + 0.3 * snoise(vec4(p * 2.1, seed + 3.1)) + 0.15 * snoise(vec4(p * 4.3, seed + 7.7));
}

// Its surface's albedo (linear) and the light it gives out itself, at a point of the unit sphere
// in its own turning frame
vec3 Surface(int kind, vec3 n, float seed, float temperature, out vec3 emission)
{
    emission = vec3(0.0);
    float latitude = n.y;
    float s = seed * 37.0;
    if (kind == KIND_LAVA)
    {
        float cracks = 1.0 - abs(Fbm(n * 3.0, s));
        emission = vec3(1.0, 0.32, 0.05) * pow(cracks, 12.0) * 2.0;
        return vec3(0.1, 0.085, 0.08);
    }
    if (kind == KIND_ROCKY)
        return mix(vec3(0.33, 0.28, 0.25), vec3(0.6, 0.48, 0.36), 0.5 + 0.5 * Fbm(n * 2.5, s));
    if (kind == KIND_OCEAN)
    {
        float land = Fbm(n * 1.8, s);
        vec3 ground = land > 0.12 ? mix(vec3(0.25, 0.32, 0.15), vec3(0.45, 0.38, 0.25), clamp(land * 2.0, 0.0, 1.0)) : vec3(0.03, 0.09, 0.25);
        ground = mix(ground, vec3(0.9), smoothstep(0.8, 0.9, abs(latitude)));
        float clouds = smoothstep(0.1, 0.5, Fbm(n * vec3(2.0, 4.0, 2.0) + vec3(0.0, 0.0, uExoplanet.params.y * 0.01), s + 11.0));
        return mix(ground, vec3(0.95), clouds * 0.8);
    }
    if (kind == KIND_ICE)
        return mix(vec3(0.7, 0.8, 0.9), vec3(0.95, 0.97, 1.0), 0.5 + 0.5 * Fbm(n * 3.0, s));
    // Giants and sub-Neptunes: bands along their latitudes, ruffled
    float bands = sin(latitude * (kind == KIND_SUB_NEPTUNE ? 6.0 : 14.0) + 2.0 * Fbm(n * vec3(1.0, 3.0, 1.0), s));
    if (kind == KIND_SUB_NEPTUNE)
        return mix(vec3(0.45, 0.65, 0.75), vec3(0.6, 0.8, 0.85), 0.5 + 0.25 * bands);
    if (kind == KIND_HOT_GIANT)
    {
        // Dark (hot Jupiters reflect almost nothing), glowing red on the night side
        emission = vec3(1.0, 0.25, 0.08) * smoothstep(900.0, 2500.0, temperature) * 0.35;
        return mix(vec3(0.12, 0.07, 0.05), vec3(0.22, 0.13, 0.08), 0.5 + 0.5 * bands);
    }
    if (kind == KIND_WARM_GIANT)
        return mix(vec3(0.6, 0.48, 0.36), vec3(0.85, 0.78, 0.65), 0.5 + 0.5 * bands);
    return mix(vec3(0.35, 0.5, 0.8), vec3(0.55, 0.7, 0.9), 0.5 + 0.5 * bands);
}

void main()
{
    vec3 centre = uExoplanet.planet.xyz;
    float radius = uExoplanet.planet.w;
    vec3 camera = uFrame.cameraPosition.xyz;
    vec3 ray = normalize(vPosition - camera);

    // Hidden by its star, if behind it
    float starRadius = uExoplanet.star.w;
    float alongStar = dot(-camera, ray);
    vec3 nearestStar = camera + ray * alongStar;
    if (alongStar > 0.0 && length(nearestStar) < starRadius && alongStar < length(centre - camera))
        discard;

    int kind = int(uExoplanet.surface.x + 0.5);
    float seed = uExoplanet.surface.y;
    vec3 toStar = normalize(-centre);
    vec3 light = uExoplanet.star.rgb;

    // The sphere along the ray
    vec3 offset = camera - centre;
    float b = dot(offset, ray);
    float c = dot(offset, offset) - radius * radius;
    float discriminant = b * b - c;
    float edge = radius / vHalfSize; // The sphere's radius on the quad
    vec4 colour;
    if (discriminant > 0.0 && edge > 0.5)
    {
        vec3 hit = camera + ray * (-b - sqrt(discriminant));
        vec3 normal = normalize(hit - centre);
        // Turning slowly about its own tilted axis
        float spin = uExoplanet.params.y * 0.02 + seed * 6.28;
        vec3 tilted = normalize(vec3(sin(seed * 9.0) * 0.3, 1.0, cos(seed * 5.0) * 0.3));
        vec3 east = normalize(cross(tilted, vec3(0.0, 0.0, 1.0)));
        vec3 north = cross(east, tilted);
        vec3 local = vec3(dot(normal, east), dot(normal, tilted), dot(normal, north));
        local = vec3(cos(spin) * local.x - sin(spin) * local.z, local.y, sin(spin) * local.x + cos(spin) * local.z);
        vec3 emission;
        vec3 albedo = Surface(kind, local, seed, uExoplanet.surface.z, emission);
        float lit = max(dot(normal, toStar), 0.0);
        vec3 radiance = albedo * light * lit + emission * (1.0 - 0.7 * lit);
        // Antialiased at its edge
        float pixels = length(vCorner) * vHalfSize;
        float alpha = clamp((radius - pixels) / max(fwidth(pixels), 1e-12) + 0.5, 0.0, 1.0);
        colour = vec4(pow(min(radiance, vec3(1.0)), vec3(1.0 / 2.2)), alpha);
    }
    else
    {
        // Too small to see: a dot of its average colour (lit by its phase as seen from here)
        vec3 emission;
        vec3 albedo = Surface(kind, vec3(0.0, 0.0, 1.0), seed, uExoplanet.surface.z, emission);
        float phase = 0.5 + 0.5 * dot(normalize(camera - centre), toStar);
        float r = length(vCorner);
        float glow = exp(-r * r * 6.0);
        vec3 spot = max(albedo * light * (0.25 + 0.75 * phase) * 1.6, vec3(0.08)) + emission;
        colour = vec4(pow(min(spot, vec3(1.0)), vec3(1.0 / 2.2)), glow);
    }
    colour.a *= uExoplanet.surface.w;
    fragColour = colour;
}
