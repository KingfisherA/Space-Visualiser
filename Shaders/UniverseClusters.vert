#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Universe.glsl"

layout(location = 0) in vec2 aCorner;  // The quad's corner, in [-1, 1]
layout(location = 1) in vec4 aHigh;    // xyz = position (high part), w = half-light radius (pc)
layout(location = 2) in vec4 aLow;     // xyz = position (low part), w = 1 for a globular cluster, 0 for an open one
layout(location = 3) in vec4 aColour;  // rgb = colour (luminance 1), w = luminosity (solar)
layout(location = 4) in vec4 aExtra;   // x = seed, y = core radius (pc), z = tidal radius (pc)

layout(location = 0) out vec2 vUv;            // Half-light radii from the centre (sprites)
layout(location = 1) flat out vec3 vRadiance; // Colour times the light per pixel at the profile's unit
// x = 1 for a globular, y = its core radius (half-light radii), z = pixels per half-light radius, w = seed
layout(location = 2) flat out vec4 vParams;
layout(location = 3) flat out vec2 vStars;    // x = how much of its resolved stars is drawn, y = its extent (half-light radii)

// Sprites fade in from points as their half-light radius grows from this many pixels to the next
const float RESOLVE_START = 1.5;
const float RESOLVE_END = 4.0;
// Sprites reach this far (half-light radii) at most: globulars to their tidal radius, open clusters
// to about theirs
const float GLOBULAR_EXTENT = 6.0;
const float OPEN_EXTENT = 3.0;
const float MIN_LIGHT = 2e-4;

void main()
{
    bool globular = aLow.w > 0.5;
    int pass = int(uPass.pass.x + 0.5);
    vec3 relative = FromCamera(aHigh.xyz, aLow.xyz);
    float distance = max(length(relative), 1e-9);
    vec3 viewDirection = relative / distance;
    float radius = aHigh.w;
    float pixel = uUniverse.viewport.x;
    float radiusPixels = radius / distance / pixel;
    float resolved = smoothstep(RESOLVE_START, RESOLVE_END, radiusPixels);
    float luminosity = aColour.w;
    gl_Position = CULLED;
    vRadiance = vec3(0.0);
    vUv = vec2(0.0);
    vParams = vec4(globular ? 1.0 : 0.0, max(aExtra.y / radius, 0.08), radiusPixels, aExtra.x);
    vStars = vec2(globular ? Shown(aHigh.xyz, uUniverse.hiddenCluster) : 1.0, 1.0);

    if (pass == PASS_CLUSTER_POINTS)
    {
        // Too small to see as a sprite: its light as a point
        if (resolved >= 1.0)
            return;
        float light = luminosity / (distance * distance) / REFERENCE_FLUX * uUniverse.clusters.y * (1.0 - resolved);
        vec4 clip = uUniverse.viewProjection * vec4(relative, 1.0);
        if (light * uUniverse.markers.w < MIN_LIGHT || clip.w <= 0.0)
            return;
        vec2 point = PointShape(light);
        vUv = aCorner * POINT_EXTENT;
        vRadiance = aColour.rgb * point.x;
        gl_Position = ClipAt(relative, aCorner * point.y);
        return;
    }
    if (resolved <= 0.0 || pass != PASS_CLUSTER_SPRITES)
        return;

    // Facing the camera
    vec3 right = vec3(uUniverse.view[0][0], uUniverse.view[1][0], uUniverse.view[2][0]);
    vec3 across = right - dot(right, viewDirection) * viewDirection;
    across = dot(across, across) > 1e-8 ? normalize(across) : vec3(1.0, 0.0, 0.0);
    vec3 up = cross(viewDirection, across);
    float extent = globular ? clamp(aExtra.z / radius, 2.0, GLOBULAR_EXTENT) : clamp(aExtra.z / radius, 1.5, OPEN_EXTENT);
    vStars.y = extent;
    // Its light spread over its profile (which holds all of it, in half-light radii)
    vRadiance = aColour.rgb * uUniverse.clusters.x * luminosity / (radius * radius) / REFERENCE_FLUX * pixel * pixel * resolved;
    vUv = aCorner * extent;
    vec3 corner = relative + (across * aCorner.x + up * aCorner.y) * extent * radius;
    gl_Position = uUniverse.viewProjection * vec4(corner, 1.0);
    gl_Position.z = 0.5 * gl_Position.w;
}
