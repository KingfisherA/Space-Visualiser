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

// Towards its star, in its turning frame (set by main)
vec3 lightLocal = vec3(0.0);

float OceanClouds(vec3 n, float s)
{
    vec3 p = n * vec3(2.0, 4.0, 2.0) + vec3(0.0, 0.0, uExoplanet.params.y * 0.01);
    float broad = Fbm(p, s + 11.0);
    // Broken into finer clouds at their edges
    return smoothstep(0.05, 0.5, broad + 0.35 * Fbm(p * 5.0 + 0.8 * broad, s + 17.0));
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
        // Seas of it glowing through a dark, broken crust, hottest facing its star
        float cracks = 1.0 - abs(Fbm(n * 3.0, s));
        float finer = 1.0 - abs(Fbm(n * 9.0, s + 5.0));
        float seas = smoothstep(0.05, 0.5, Fbm(n * 1.4, s + 21.0) + 0.5 * dot(n, lightLocal));
        float heat = pow(cracks, 12.0) + 0.5 * pow(finer, 14.0) + 0.8 * seas * (0.6 + 0.4 * finer);
        emission = mix(vec3(1.0, 0.16, 0.02), vec3(1.0, 0.62, 0.22), clamp(heat, 0.0, 1.0)) * heat * 1.8;
        return vec3(0.1, 0.085, 0.08);
    }
    if (kind == KIND_ROCKY)
    {
        // Plains and highlands, pitted finely
        float broad = Fbm(n * 2.5, s);
        float fine = Fbm(n * 14.0 + broad, s + 3.0);
        return mix(vec3(0.33, 0.28, 0.25), vec3(0.6, 0.48, 0.36), clamp(0.5 + 0.5 * broad + 0.25 * fine, 0.0, 1.0)) * (1.0 + 0.25 * fine);
    }
    if (kind == KIND_OCEAN)
    {
        float land = Fbm(n * 1.8, s);
        vec3 ground = land > 0.12 ? mix(vec3(0.25, 0.32, 0.15), vec3(0.45, 0.38, 0.25), clamp(land * 2.0, 0.0, 1.0)) : vec3(0.03, 0.09, 0.25);
        ground = mix(ground, vec3(0.9), smoothstep(0.8, 0.9, abs(latitude)));
        float clouds = OceanClouds(n, s);
        // Their shadows fall away from the star
        ground *= 1.0 - 0.6 * OceanClouds(normalize(n + 0.03 * lightLocal), s);
        return mix(ground, vec3(0.95), clouds * 0.85);
    }
    if (kind == KIND_ICE)
        return mix(vec3(0.7, 0.8, 0.9), vec3(0.95, 0.97, 1.0), 0.5 + 0.5 * Fbm(n * 3.0, s));
    // Giants and sub-Neptunes: bands along their latitudes, ruffled
    float ruffle = Fbm(n * vec3(1.0, 3.0, 1.0), s);
    float bands = sin(latitude * (kind == KIND_SUB_NEPTUNE ? 6.0 : 14.0) + 2.0 * ruffle) +
                  0.45 * Fbm(n * vec3(3.0, 16.0, 3.0) + 0.7 * ruffle, s + 9.0);
    bands = clamp(bands, -1.0, 1.0);
    if (kind == KIND_SUB_NEPTUNE)
        return mix(vec3(0.45, 0.65, 0.75), vec3(0.6, 0.8, 0.85), 0.5 + 0.25 * bands);
    if (kind == KIND_HOT_GIANT)
    {
        // Dark (hot Jupiters reflect almost nothing), glowing red on the night side
        emission = vec3(1.0, 0.25, 0.08) * smoothstep(900.0, 2500.0, temperature) * 0.4 * (0.75 + 0.45 * bands) * (0.8 + 0.4 * ruffle);
        return mix(vec3(0.12, 0.07, 0.05), vec3(0.22, 0.13, 0.08), 0.5 + 0.5 * bands);
    }
    if (kind == KIND_WARM_GIANT)
        return mix(vec3(0.6, 0.48, 0.36), vec3(0.85, 0.78, 0.65), 0.5 + 0.5 * bands);
    return mix(vec3(0.35, 0.5, 0.8), vec3(0.55, 0.7, 0.9), 0.5 + 0.5 * bands);
}

// The air around a planet of a kind: rgb = the colour it scatters, a = how thick it is (0 for none)
vec4 Air(int kind)
{
    if (kind == KIND_LAVA)
        return vec4(1.0, 0.45, 0.2, 0.25);
    if (kind == KIND_ROCKY)
        return vec4(0.85, 0.65, 0.5, 0.15);
    if (kind == KIND_OCEAN)
        return vec4(0.35, 0.6, 1.0, 0.8);
    if (kind == KIND_ICE)
        return vec4(0.6, 0.8, 1.0, 0.35);
    if (kind == KIND_SUB_NEPTUNE)
        return vec4(0.45, 0.8, 0.95, 1.0);
    if (kind == KIND_HOT_GIANT)
        return vec4(0.95, 0.5, 0.35, 0.9);
    if (kind == KIND_WARM_GIANT)
        return vec4(0.95, 0.85, 0.7, 0.7);
    return vec4(0.45, 0.65, 1.0, 0.9);
}

// How high the air reaches (of the planet's radius), as it is drawn
const float AIR_HEIGHT = 0.035;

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
    // How close the ray comes to its centre, and how much that changes in a pixel (before any branch)
    float impact = length(offset - ray * b);
    float impactWidth = fwidth(impact);
    float edge = radius / vHalfSize; // The sphere's radius on the quad
    vec4 colour;
    vec4 air = Air(kind);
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
        lightLocal = vec3(dot(toStar, east), dot(toStar, tilted), dot(toStar, north));
        lightLocal = vec3(cos(spin) * lightLocal.x - sin(spin) * lightLocal.z, lightLocal.y, sin(spin) * lightLocal.x + cos(spin) * lightLocal.z);
        vec3 emission;
        vec3 albedo = Surface(kind, local, seed, uExoplanet.surface.z, emission);
        // Its air spreads the light a little past the terminator, reddened there by its long way through it
        float facing = dot(normal, toStar);
        float lit = mix(max(facing, 0.0), smoothstep(-0.18, 1.0, facing), air.a * 0.7);
        vec3 dusk = mix(vec3(1.0), vec3(1.0, 0.55, 0.3), air.a * exp(-pow((facing - 0.02) / 0.14, 2.0)));
        vec3 radiance = albedo * light * lit * dusk + emission * (1.0 - 0.7 * lit);
        // And glows towards its limb, where it is seen through the most air
        float mu = max(dot(normal, -ray), 0.0);
        radiance = mix(radiance, air.rgb * light * smoothstep(-0.2, 0.7, facing), air.a * 0.75 * pow(1.0 - mu, 3.0));
        // Antialiased at its limb, over its air
        float alpha = clamp((radius - impact) / max(impactWidth, 1e-12), 0.0, 1.0);
        alpha = mix(air.a * smoothstep(-0.35, 0.6, dot(normal, toStar)), 1.0, alpha);
        colour = vec4(pow(min(radiance, vec3(1.0)), vec3(1.0 / 2.2)), alpha);
    }
    else if (edge > 0.5)
    {
        // Past its limb: its air, thinning upwards, lit from its star's side
        vec3 nearest = offset - ray * b;
        float height = length(nearest) / radius - 1.0;
        float facing = dot(normalize(nearest), toStar);
        // (Seen against its star, it scatters the light forwards)
        float forward = pow(max(dot(ray, normalize(-camera)), 0.0), 8.0);
        float glow = air.a * exp(-height / (0.35 * AIR_HEIGHT)) * smoothstep(-0.35, 0.6, facing + 0.5 * forward);
        colour = vec4(pow(min(air.rgb * light, vec3(1.0)), vec3(1.0 / 2.2)), clamp(glow, 0.0, 1.0));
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
    fragColour = BlendedToScene(colour);
}
