#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "Procedural.glsl"
#include "Temporal.glsl"

layout(location = 0) in vec2 vNdc;

// Radiance (HDR)
layout(location = 0) out vec4 fragColour;

// A nebula: the pixel's ray is marched through its gas (within a bounding sphere), adding the
// light the gas gives off and dimming what is behind by its dust (more in blue, so the dust
// reddens as well as dims). Then its stars, each dimmed by the dust between it and the camera, and
// the sky behind, dimmed by all of it. Lengths are in parsecs, about the nebula's centre.

#define NEBULA_LIGHT_MAP
#include "Nebula.glsl"

// The most steps along a ray (with those near the camera, more than MAX_STEPS in
// src/SV/Universe/Nebula.cpp), and a step's length near the camera (of the distance)
const int MAX_STEPS = 400;
const float NEAR_STEP = 0.03;

// Where a ray enters and leaves the bounding sphere (false if it misses)
bool ClipToBounds(vec3 from, vec3 direction, out float tNear, out float tFar)
{
    float radius = uNebula.bounds.x;
    float b = dot(from, direction);
    float c = dot(from, from) - radius * radius;
    float discriminant = b * b - c;
    if (discriminant <= 0.0)
        return false;
    float root = sqrt(discriminant);
    tNear = max(-b - root, 0.0);
    tFar = -b + root;
    return tFar > tNear;
}

// The dust's transmittance between `from` and `to` (for the stars)
vec3 DustTransmittance(vec3 from, vec3 to, float dither)
{
    float depth = 0.0;
    float segment = distance(from, to);
    for (int i = 0; i < STAR_DUST_SAMPLES; i++)
    {
        vec3 emission;
        float dust;
        NebulaAt(mix(from, to, (float(i) + dither) / float(STAR_DUST_SAMPLES)), emission, dust);
        depth += dust;
    }
    return exp(-depth * segment / float(STAR_DUST_SAMPLES) * DUST_REDDENING);
}

void main()
{
    vec2 ndc = JitteredNdc(vNdc, uNebula.jitter);
    vec3 directionView = normalize(vec3(ndc.x / uFrame.projection[0][0], ndc.y / uFrame.projection[1][1], -1.0));
    vec3 direction = transpose(mat3(uFrame.view)) * directionView;
    vec3 from = uFrame.cameraPosition.xyz - uNebula.centre.xyz;
    float dither = TemporalDither(Dither(gl_FragCoord.xy), uNebula.jitter);
    viewDirection = ToNebula(direction);

    // The gas
    vec3 light = vec3(0.0);
    vec3 transmittance = vec3(1.0);
    float tNear, tFar;
    if (ClipToBounds(from, direction, tNear, tFar))
    {
        // Even steps across the bounds, shorter near the camera (inside the nebula), so what is close
        // is as finely sampled as it is seen
        float evenStep = (tFar - tNear) / uNebula.bounds.z;
        float t = tNear;
        for (int i = 0; i < MAX_STEPS; i++)
        {
            if (t >= tFar)
                break;
            float dt = min(uNebula.jitter.w > 0.0 ? clamp(NEAR_STEP * t, 0.25 * evenStep, evenStep) : evenStep, tFar - t);
            float at = t + dither * dt;
            detailStrength = uNebula.jitter.w * DetailShown(at * uNebula.look.w);
            vec3 emission;
            float dust;
            NebulaAt(from + direction * at, emission, dust);
            vec3 depth = dust * dt * DUST_REDDENING;
            vec3 stepTransmittance = exp(-depth);
            // The light given off along the step, dimmed by the dust in front of it within the step
            vec3 selfShadow = mix(vec3(1.0), (1.0 - stepTransmittance) / max(depth, vec3(1e-6)), step(vec3(1e-4), depth));
            light += transmittance * emission * dt * selfShadow;
            transmittance *= stepTransmittance;
            if (max(transmittance.r, max(transmittance.g, transmittance.b)) < 1e-3)
                break;
            t += dt;
        }
    }
    detailStrength = 0.0;

    // The stars, as points about a pixel across
    float width = max(uNebula.look.w, 1e-6);
    int count = int(uNebula.bounds.y);
    for (int i = 0; i < MAX_STARS; i++)
    {
        if (i >= count)
            break;
        vec3 toStar = uNebula.stars[i].xyz - from;
        float along = dot(toStar, direction);
        if (along <= 0.0)
            continue;
        float angle = sqrt(max(dot(toStar, toStar) - along * along, 0.0)) / along;
        float profile = exp(-(angle * angle) / (width * width));
        if (profile < 1e-3)
            continue;
        vec3 star = uNebula.stars[i].w * Blackbody(uNebula.starInfo[i].x) * profile;
        light += star * DustTransmittance(from, uNebula.stars[i].xyz, dither);
    }

    // The sky behind
    light += transmittance * uNebula.look.z * StarField(direction, width);
    // (Its alpha: how much of what is behind it its dust hides, for composing it over the universe)
    fragColour = vec4(light, 1.0 - dot(transmittance, vec3(1.0 / 3.0)));
}
