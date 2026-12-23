#ifndef SV_FRAME_GLSL
#define SV_FRAME_GLSL

#include "ToneMapping.glsl"

// Bodies that can cast shadows (eclipses), at most this many
const int MAX_OCCLUDERS = 16;

// Per-frame scene values shared by every scene shader (set 0). Mirrors SV::FrameUniforms (std140).
layout(std140, set = 0, binding = 0) uniform FrameUniforms
{
    mat4 viewProjection;
    mat4 view;
    mat4 projection;
    vec4 cameraPosition; // xyz = camera position in world space
    vec4 cameraCentre;   // xyz = the point the camera orbits
    vec4 sun;            // xyz = the Sun's position in world space, w = the Sun's radius
    vec4 times;          // x = planet animation time, y = star animation time, z = Earth's clouds' drift over its surface (turns)
    vec4 display;        // x = exposure, z = aurorae's brightness, w = tone map operator (TONE_MAP_*)
    vec4 occluderCount;  // x = the number of occluders
    // xyz = centre in world space, w = radius (negative for a body whose atmosphere bends reddened
    // sunlight into its shadow, like Earth's in a lunar eclipse)
    vec4 occluders[MAX_OCCLUDERS];
} uFrame;

// The scene is drawn in light (HDR), times its exposure, and tone mapped once it is whole (Application's
// final BloomCompositor). Scene radiance, as it is drawn:
vec3 Exposed(vec3 radiance)
{
    return max(radiance, vec3(0.0)) * uFrame.display.x;
}

// A display colour, as it is drawn: the light that is shown as it. Premultiplied and added colours are
// converted whole, so over black they show exactly as they would drawn straight to the display.
vec4 DisplayToScene(vec4 colour)
{
    return vec4(FromDisplay(colour.rgb, uFrame.display.w), colour.a);
}

// The same for a colour blended by its alpha (not premultiplied)
vec4 BlendedToScene(vec4 colour)
{
    if (colour.a <= 0.0)
        return vec4(0.0);
    return vec4(FromDisplay(colour.rgb * colour.a, uFrame.display.w) / colour.a, colour.a);
}

// Light dimmed so that its colour on the display is this much darker
vec3 DimmedOnDisplay(vec3 exposed, float factor)
{
    return factor >= 1.0 ? exposed : FromDisplay(ApplyToneMap(exposed, 1.0, uFrame.display.w) * factor, uFrame.display.w);
}

// Sunlight reaching `point` past the bodies between it and the Sun: 1 in full sunlight, falling
// through the penumbra to 0 in an umbra (or a dim red in Earth's). `self` is the centre of the body
// the point is on, which doesn't shadow itself this way.
vec3 SunVisibility(vec3 point, vec3 self)
{
    vec3 toSun = uFrame.sun.xyz - point;
    float sunDistance = length(toSun);
    vec3 sunDirection = toSun / sunDistance;
    float sunRadius = uFrame.sun.w / sunDistance; // Angular radius (small angles)

    vec3 light = vec3(1.0);
    int count = int(uFrame.occluderCount.x + 0.5);
    for (int i = 0; i < MAX_OCCLUDERS; i++)
    {
        if (i >= count)
            break;
        vec4 occluder = uFrame.occluders[i];
        float radius = abs(occluder.w);
        if (distance(occluder.xyz, self) < 1e-3 * radius)
            continue;
        vec3 toOccluder = occluder.xyz - point;
        float along = dot(toOccluder, sunDirection);
        if (along <= 0.0 || along >= sunDistance)
            continue;
        float occluderDistance = length(toOccluder);
        if (occluderDistance <= radius)
            continue;

        // The discs' angular radii and separation, in the Sun's angular radii. The separation is
        // taken from the cross product, which (unlike acos) is precise for the tiny angles involved.
        float occluderRadius = asin(radius / occluderDistance) / sunRadius;
        float separation = atan(length(cross(toOccluder, sunDirection)), along) / sunRadius;
        if (separation >= occluderRadius + 1.0)
            continue;

        // Fraction of the Sun's disc covered: all of it in an umbra, (r / R)^2 in a transit or an
        // annular eclipse, eased across the penumbra
        float covered;
        if (occluderRadius >= 1.0)
            covered = 1.0 - smoothstep(occluderRadius - 1.0, occluderRadius + 1.0, separation);
        else
            covered = occluderRadius * occluderRadius * (1.0 - smoothstep(1.0 - occluderRadius, 1.0 + occluderRadius, separation));

        // Earth's atmosphere refracts sunlight into its umbra, reddened by its long path through the air
        vec3 umbra = occluder.w < 0.0 ? vec3(0.012, 0.0035, 0.001) : vec3(0.0);
        light *= mix(vec3(1.0), umbra, covered);
    }
    return light;
}

#endif // SV_FRAME_GLSL
