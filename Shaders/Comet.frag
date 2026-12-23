#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "CometPushConstants.glsl"
#include "CometNucleus.glsl"
#include "Dither.glsl"

layout(location = 0) in vec3 vWorldPosition;

// Added to the scene (alpha 0 leaves the target's alpha alone)
layout(location = 0) out vec4 fragColour;

// A comet's gas and dust, each a volume the view ray is marched through (so they look right from
// inside as well as from afar):
//  - The coma: gas and dust streaming off the nucleus at a steady speed, so thinning as the inverse
//    square of the distance from it, pushed back on the sunward side by sunlight and the solar wind;
//    and within it the jets, narrow fountains from the patches of the nucleus the Sun is warming.
//  - The ion tail: gas ionised by sunlight and swept straight away from the Sun by the solar wind,
//    in fine rays that fan out from the head and kink as the wind gusts. It glows blue (CO+).
//  - The dust tail: grains pushed gently outwards by sunlight, falling behind the comet along its
//    orbit into a broad, curved fan in the orbit's plane, banded with striae. It reflects sunlight
//    (yellowish), most strongly forwards, so it brightens when the Sun is behind it.
// These are display colours, not radiance: real comae and tails are far too faint to see beside a
// sunlit surface, so their brightness is set by how they look rather than by the exposure.

const float PI = 3.14159265358979;

// Brightness of the coma, its jets and the tails
const float COMA_STRENGTH = 0.07;
const float JET_STRENGTH = 0.15;
const float ION_STRENGTH = 1.6;
const float DUST_STRENGTH = 1.3;
// The jets reach this far (nucleus radii), and the nucleus is traced only from within this
const float JET_REACH = 40.0;
const float NUCLEUS_TRACE_REACH = 600.0;
// The tails from within the coma: this much of their brightness is left beside the nucleus (a view
// down the whole length of a tail from its root would otherwise fill the sky)
const float TAIL_NEAR_BRIGHTNESS = 0.1;
// The dust tail's fan is this thick, of its width
const float DUST_THICKNESS = 0.45;

const int COMA_STEPS = 20;
const int TAIL_STEPS = 32;

const vec3 COMA_DUST_COLOUR = vec3(1.0, 0.95, 0.84);
const vec3 COMA_GAS_COLOUR = vec3(0.45, 1.0, 0.72);

// How far along the ray (world units) the nucleus is met, or `limit` if it isn't
float NucleusLimit(vec3 origin, vec3 direction, float limit)
{
    float radius = uComet.lag.w;
    if (length(origin) > NUCLEUS_TRACE_REACH * radius)
        return limit;
    mat3 toBody = transpose(NucleusRotation());
    float t;
    if (TraceNucleus(toBody * origin / radius, toBody * direction, t))
        return min(limit, t * radius);
    return limit;
}

// How strongly the jets blow in a direction from the nucleus (in its frame), `r` radii from it
float Jets(vec3 direction, float r, vec3 toSun)
{
    float seed = uComet.body.z;
    float total = 0.0;
    for (int i = 0; i < 5; i++)
    {
        vec3 cell = vec3(float(i) * 7.3 + seed * 13.1, seed * 5.7, float(i) * 3.1);
        vec3 jet = normalize(vec3(CometHash(cell), CometHash(cell + 19.1), CometHash(cell + 37.7)) - 0.5);
        // Only the patches in sunlight are active
        float lit = smoothstep(-0.05, 0.55, dot(jet, toSun));
        float width = mix(0.012, 0.05, CometHash(cell + 51.3));
        total += lit * exp(-(1.0 - dot(direction, jet)) / width);
    }
    // Wisps drawn out along the jets
    float wisps = CometNoise(direction * 9.0 + vec3(0.0, 0.0, 0.15 * r - 0.3 * uFrame.times.x));
    return total * (0.5 + wisps) * (1.0 - smoothstep(0.5 * JET_REACH, JET_REACH, r));
}

// The coma's light along the ray from `origin` (relative to the nucleus) as far as `limit`
vec3 Coma(vec3 origin, vec3 direction, float limit, float jitter)
{
    float comaRadius = uComet.axis.w;
    float nucleusRadius = uComet.lag.w;
    float distance = length(origin);
    // The ray's closest approach to the nucleus: how far along, and how far off
    float along = -dot(origin, direction);
    float offset = length(cross(origin, direction));

    // Pushed back on the sunward side into a blunt, parabolic head
    vec3 nearest = origin + direction * max(along, 0.0);
    float away = dot(nearest, uComet.axis.xyz) / max(length(nearest), 1e-12);
    float edge = comaRadius * mix(0.5, 1.0, smoothstep(-1.0, 0.6, away));
    float window = clamp(1.0 - offset / edge, 0.0, 1.0);
    window *= window;

    // The density falls as 1 / (r^2 + softening^2), which has the column density
    // (atan(t1 / s) - atan(t0 / s)) / s between t0 and t1 from the closest approach, where
    // s^2 = offset^2 + softening^2. Softened over the nucleus, or over a few pixels from afar.
    float softening = max(2.0 * nucleusRadius, 0.004 * distance);
    float s = sqrt(offset * offset + softening * softening);
    float angle0 = atan(-along / s);
    float angle1 = atan((limit - along) / s);
    // Scaled with the camera's distance, so that the coma is as bright at an angle from the nucleus
    // from wherever it is seen within it (as an exposure set for it would show it), up to the scale
    // of the coma itself
    float gain = clamp(distance, 4.0 * nucleusRadius, 0.3 * comaRadius) / (PI * s);

    vec3 light = vec3(0.0);
    float column = COMA_STRENGTH * window * (angle1 - angle0);
    float jets = 0.0;
    if (uComet.body.w > 0.0 && offset < JET_REACH * nucleusRadius && distance < 100.0 * JET_REACH * nucleusRadius)
    {
        // Steps even in the angle from the closest approach sample the density by its weight
        mat3 toBody = transpose(NucleusRotation());
        vec3 toSun = toBody * -uComet.axis.xyz;
        float step = (angle1 - angle0) / float(COMA_STEPS);
        for (int i = 0; i < COMA_STEPS; i++)
        {
            float t = along + s * tan(angle0 + (float(i) + jitter) * step);
            vec3 point = toBody * (origin + direction * t) / nucleusRadius;
            float r = length(point);
            jets += Jets(point / r, r, toSun);
        }
        jets *= JET_STRENGTH * step;
    }
    float strength = uComet.colour.a * gain;
    // Dust near the nucleus (and in the jets), the wider glow of the gas around it
    vec3 colour = mix(COMA_DUST_COLOUR, COMA_GAS_COLOUR, smoothstep(0.0, 0.35, offset / comaRadius));
    light += colour * (1.0 - exp(-strength * column));
    light += COMA_DUST_COLOUR * (1.0 - exp(-strength * jets));
    return light * uComet.colour.rgb;
}

// The ion tail's density at a point of its cross-section (uv, in its radii there), s of the way along
float IonDensity(vec2 uv, float s, float thinning)
{
    float seed = uComet.body.z;
    float time = 0.02 * uFrame.times.x;
    // Kinks carried down the tail by the solar wind
    uv += s * 0.6 * (vec2(CometNoise(vec3(s * 6.0 - time, seed, 0.5)), CometNoise(vec3(s * 6.0 - time, seed + 9.0, 3.5))) - 0.5);
    float r2 = dot(uv, uv);
    if (r2 >= 1.0)
        return 0.0;
    float window = (1.0 - r2) * (1.0 - r2);
    // Rays fanning out from the head: fine across the tail, long along it
    float rays = CometFbm(vec3(uv * 5.0, s * 3.0 - 2.0 * time + seed));
    rays = 0.25 + 2.2 * rays * rays;
    return (0.25 * window + exp(-7.0 * r2)) * rays * pow(1.0 - s, 1.5) * thinning;
}

// The dust tail's, u across its fan (towards its trailing edge) and v through it
float DustDensity(vec2 uv, float s, float thinning)
{
    float seed = uComet.body.z;
    float r2 = dot(uv, uv);
    if (r2 >= 1.0)
        return 0.0;
    float window = (1.0 - r2) * (1.0 - r2);
    // Striae: bands slanting across the fan
    float bands = CometFbm(vec3(uv.x * 3.0 - s * 5.0, s * 9.0 + uv.x * 2.0, uv.y * 2.0 + seed));
    // Brightest along its leading edge
    float edge = mix(1.35, 0.7, 0.5 + 0.5 * uv.x);
    return window * (0.5 + bands) * edge * pow(1.0 - s, 1.2) * pow(thinning, 0.7);
}

// A tail's optical depth along the ray from `origin` (relative to the nucleus) as far as `limit`
float Tail(vec3 origin, vec3 direction, float limit, float jitter, bool dust)
{
    vec3 axis = uComet.axis.xyz;
    float tailLength = uComet.axis.w;
    vec3 lag = uComet.lag.xyz;
    float baseRadius = uComet.shape.x;
    float endRadius = uComet.shape.y;

    // The stretch of the ray inside the tail's hull: the cone about the line from the nucleus to
    // the tail's end (see Comet.vert), between its ends
    vec3 end = axis * tailLength + lag;
    float len = length(end);
    vec3 z = end / len;
    float pad = 0.25 * length(lag);
    float radius0 = baseRadius + pad;
    float radius1 = endRadius + pad;
    float oz = dot(origin, z), dz = dot(direction, z);
    vec3 across = origin - z * oz;
    vec3 acrossStep = direction - z * dz;
    float t0 = 0.0, t1 = limit;
    if (abs(dz) > 1e-7)
    {
        float ta = -oz / dz, tb = (len - oz) / dz;
        t0 = max(t0, min(ta, tb));
        t1 = min(t1, max(ta, tb));
    }
    else if (oz < 0.0 || oz > len)
        return 0.0;
    float slope = (radius1 - radius0) / len;
    float e0 = radius0 + slope * oz, e1 = slope * dz;
    float a = dot(acrossStep, acrossStep) - e1 * e1;
    float b = dot(across, acrossStep) - e0 * e1;
    float c = dot(across, across) - e0 * e0;
    if (a > 1e-6)
    {
        float discriminant = b * b - a * c;
        if (discriminant <= 0.0)
            return 0.0;
        float root = sqrt(discriminant);
        t0 = max(t0, (-b - root) / a);
        t1 = min(t1, (-b + root) / a);
    }
    else
    {
        // Looking down the tail, within its cone's angle: bounded by the cylinder around it
        float a2 = dot(acrossStep, acrossStep);
        float b2 = dot(across, acrossStep);
        float c2 = dot(across, across) - radius1 * radius1;
        if (a2 > 1e-9)
        {
            float discriminant = b2 * b2 - a2 * c2;
            if (discriminant <= 0.0)
                return 0.0;
            float root = sqrt(discriminant);
            t0 = max(t0, (-b2 - root) / a2);
            t1 = min(t1, (-b2 + root) / a2);
        }
        else if (c2 > 0.0)
            return 0.0;
    }
    if (t1 <= t0)
        return 0.0;

    // Axes across the tail: x towards the way it bends (in the orbit's plane), y out of that plane
    vec3 x = dot(lag, lag) > 0.0 ? normalize(lag)
                                 : normalize(abs(axis.y) < 0.9 ? cross(axis, vec3(0.0, 1.0, 0.0)) : cross(axis, vec3(1.0, 0.0, 0.0)));
    vec3 y = cross(axis, x);

    float step = (t1 - t0) / float(TAIL_STEPS);
    float total = 0.0;
    for (int i = 0; i < TAIL_STEPS; i++)
    {
        vec3 point = origin + direction * (t0 + (float(i) + jitter) * step);
        float s = dot(point, axis) / tailLength;
        if (s <= 0.0 || s >= 1.0)
            continue;
        // From the tail's centre line, which bends aside as the square of the way along
        vec3 offset = point - axis * (s * tailLength) - lag * (s * s);
        float radius = mix(baseRadius, endRadius, s);
        vec2 uv = vec2(dot(offset, x), dot(offset, y)) / radius;
        // Denser where it is narrower, rising from nothing at the nucleus (where the coma is)
        float thinning = endRadius / radius * smoothstep(0.0, 0.05, s);
        total += dust ? DustDensity(vec2(uv.x, uv.y / DUST_THICKNESS), s, thinning) : IonDensity(uv, s, thinning);
    }
    float depth = total * step / endRadius;

    // Dimmer from within the coma
    depth *= mix(TAIL_NEAR_BRIGHTNESS, 1.0, smoothstep(0.0, 1.5 * uComet.shape.z, length(origin)));
    // Dust scatters sunlight forwards
    if (dust)
        depth *= 1.0 + 2.0 * pow(max(dot(direction, -axis), 0.0), 6.0);
    return depth * (dust ? DUST_STRENGTH : ION_STRENGTH);
}

void main()
{
    int part = int(uComet.nucleus.w + 0.5);
    vec3 origin = uFrame.cameraPosition.xyz - uComet.nucleus.xyz;
    vec3 toBack = vWorldPosition - uFrame.cameraPosition.xyz;
    float limit = length(toBack);
    vec3 direction = toBack / limit;
    // The nucleus hides what is behind it
    limit = NucleusLimit(origin, direction, limit);
    float jitter = InterleavedGradientNoise(gl_FragCoord.xy);

    vec3 light;
    if (part == PART_COMA)
        light = Coma(origin, direction, limit, jitter);
    else
        light = uComet.colour.rgb * (1.0 - exp(-uComet.colour.a * Tail(origin, direction, limit, jitter, part == PART_DUST_TAIL)));
    fragColour = DisplayToScene(vec4(light, 0.0));
}
