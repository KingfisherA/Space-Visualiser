#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "FlarePushConstants.glsl"
#include "Dither.glsl"

layout(location = 0) in vec2 vPosition;

// Added to the scene (alpha 0 leaves the target's alpha alone)
layout(location = 0) out vec4 fragColour;

// The glare of a star too small on screen to show its corona, as a camera sees the Sun: its
// light spread by the optics into a bright core and bloom, diffraction spikes from the aperture's
// six blades, fine starburst rays, a faint coloured halo, and ghosts (reflections between the
// lens's elements, each an image of the hexagonal aperture) along the line from the star through
// the centre of the view.
//
// Diffraction spreads light in proportion to its wavelength, so the spikes and rays are evaluated
// per channel, longest in red: their tips break into colour while the core stays white.
//
// Brightnesses are in "glare" units: ToneMap(glare * FLARE_RADIANCE) is about 0.8 at the default
// exposure (10) for a glare of 1. Distances are in view units (half the viewport's height), times
// the size scale for the glare, which shrinks as the star dims with distance.

const float FLARE_RADIANCE = 0.1;
const float PI = 3.14159265358979;

// How far diffraction spreads each channel, relative to green (about 610, 550 and 465 nm)
const vec3 DIFFRACTION_SCALE = vec3(1.1, 1.0, 0.85);
// The angle of the first spike; the aperture's edges are square to the spikes
const float APERTURE_ANGLE = 0.3;
// How much the aperture's blades round its corners (0 for a hexagon, 1 for a circle)
const float APERTURE_ROUNDING = 0.15;
// The spacing (times the size scale) and depth of the beads along the spikes
const float SPIKE_RIPPLE_PERIOD = 0.022;
const float SPIKE_RIPPLE_DEPTH = 0.3;
// Dispersion across a ghost's edge (red outermost)
const vec3 GHOST_DISPERSION = vec3(1.025, 1.0, 0.975);
// The rim of another element, which clips each ghost into a cat's eye off axis: its radius, and how
// far it shifts per view unit the star is off axis (both in ghost radii)
const float GHOST_CLIP_RADIUS = 1.35;
const float GHOST_CLIP_SHIFT = 0.7;

float Hash(float n)
{
    return fract(sin(n * 12.9898) * 43758.5453);
}

// Smooth noise around a circle (turn in [0, 1)), in `cells` cells
float AngularNoise(float turn, float cells, float seed)
{
    float x = turn * cells;
    float i = floor(x);
    float f = x - i;
    float a = Hash(mod(i, cells) + seed);
    float b = Hash(mod(i + 1.0, cells) + seed);
    return mix(a, b, f * f * (3.0 - 2.0 * f));
}

vec2 Rotate(vec2 p, float angle)
{
    float c = cos(angle);
    float s = sin(angle);
    return vec2(c * p.x - s * p.y, s * p.x + c * p.y);
}

// A streak along the line through the star in direction `direction`, widened to at least about a
// pixel (keeping its total light) so it doesn't shimmer
float Spike(vec2 p, vec2 direction, float width, float length, float pixel)
{
    float along = abs(dot(p, direction));
    float across = abs(dot(p, vec2(-direction.y, direction.x)));
    float physical = width + along * 0.003;
    float drawn = max(physical, 0.6 * pixel);
    // A power law near the star, cut off further out (display gamma makes faint tails long)
    return physical / drawn * exp(-across / drawn) * pow(1.0 + along / length, -2.0) * exp(-along / (3.0 * length));
}

// The diffraction spikes: three lines (six points), each beaded by the aperture's finite edges
// (the side lobes of its diffraction pattern), the beads spaced by wavelength so they separate into
// colours along the spike. The beads fade out where they'd be closer together than a few pixels.
vec3 Spikes(vec2 p, float scale, float pixel)
{
    float period = SPIKE_RIPPLE_PERIOD * scale;
    float depth = SPIKE_RIPPLE_DEPTH * smoothstep(3.0, 6.0, period / pixel);
    vec3 spikes = vec3(0.0);
    for (int i = 0; i < 3; i++)
    {
        float angle = APERTURE_ANGLE + float(i) * PI / 3.0;
        vec2 direction = vec2(cos(angle), sin(angle));
        float along = abs(dot(p, direction));
        float near = smoothstep(0.5 * period, 2.0 * period, along);
        for (int c = 0; c < 3; c++)
        {
            float k = DIFFRACTION_SCALE[c];
            float beads = 1.0 - depth * near * (0.5 + 0.5 * cos(2.0 * PI * along / (period * k)));
            spikes[c] += Spike(p, direction, 0.0015 * scale * k, 0.08 * scale * k, pixel) * beads;
        }
    }
    return spikes * 0.8;
}

// The aperture's shape: a hexagon (its corners a little rounded) with its edges square to the
// spikes, `radius` from its centre to the middle of an edge. A signed distance in units of radius:
// -1 at the centre, 0 on the edge.
float Aperture(vec2 p, float radius)
{
    // (Inigo Quilez's hexagon, whose edges face 30, 90 and 150 degrees, turned to face the spikes)
    const vec3 k = vec3(-0.866025404, 0.5, 0.577350269);
    vec2 q = Rotate(p, PI / 6.0 - APERTURE_ANGLE) / radius;
    float circle = length(q) - 1.0;
    q = abs(q);
    q -= 2.0 * min(dot(k.xy, q), 0.0) * k.xy;
    q -= vec2(clamp(q.x, -k.z, k.z), 1.0);
    float hexagon = length(q) * sign(q.y);
    return mix(hexagon, circle, APERTURE_ROUNDING);
}

// A ghost: an image of the aperture centred at `centre`, `fill` across it and `rim` along its
// brighter edge, dispersed so red is outermost, and clipped into a cat's eye by the rim of another
// element as the star moves off axis
vec3 Ghost(vec2 position, vec2 centre, float radius, float fill, float rim)
{
    vec2 p = position - centre;
    vec3 ghost;
    for (int c = 0; c < 3; c++)
    {
        float t = 1.0 + Aperture(p, radius * GHOST_DISPERSION[c]);
        float edge = (t - 0.92) / 0.06;
        ghost[c] = fill * smoothstep(1.0, 0.9, t) * (0.6 + 0.4 * t * t) + rim * exp(-edge * edge);
    }
    float clip = length(p - uFlare.star.xy * GHOST_CLIP_SHIFT * radius) / (GHOST_CLIP_RADIUS * radius);
    return ghost * smoothstep(1.0, 0.92, clip);
}

void main()
{
    float strength = uFlare.params.x;
    float scale = uFlare.params.y;
    float pixel = uFlare.params.z;
    float ghostStrength = uFlare.params.w;
    vec3 colour = uFlare.colour.rgb;

    vec2 p = vPosition - uFlare.star.xy;
    float r = length(p);
    float discRadius = max(uFlare.star.z, 1.5 * pixel);

    // The star itself, saturated, and the light scattered around it (a little wider in red)
    float core = 30.0 * exp(-(r * r) / (discRadius * discRadius));
    vec3 bloom = pow(1.0 + r / (0.015 * scale * sqrt(DIFFRACTION_SCALE)), vec3(-2.0));
    float haze = 0.04 * exp(-r / (0.3 * scale));

    vec3 spikes = Spikes(p, scale, pixel);

    // Starburst rays of varied length, faded out near the centre where they'd be finer than a pixel
    float turn = atan(p.y, p.x) / (2.0 * PI) + 0.5;
    float rayNoise = 0.6 * AngularNoise(turn, 61.0, 0.0) + 0.4 * AngularNoise(turn, 157.0, 17.0);
    float rayLength = 0.05 * scale * mix(0.45, 1.6, AngularNoise(turn, 37.0, 53.0));
    vec3 rays = 0.35 * pow(rayNoise, 3.0) * pow(1.0 + r / (rayLength * DIFFRACTION_SCALE), vec3(-1.6)) *
                smoothstep(4.0 * pixel, 16.0 * pixel, r);

    vec3 glare = colour * (core + bloom + haze + spikes + rays);

    // A faint halo, dispersed so red is outermost
    vec3 haloRadius = 0.42 * scale * vec3(1.03, 1.0, 0.97);
    vec3 haloOffset = (vec3(r) - haloRadius) / (0.012 * scale);
    glare += colour * 0.012 * exp(-haloOffset * haloOffset);

    // Ghosts, mirrored through the centre of the view (where the lens's axis is), tinted by the
    // coatings of the surfaces that reflect them
    vec3 ghosts = vec3(0.0);
    if (ghostStrength > 0.0)
    {
        vec2 star = uFlare.star.xy;
        ghosts += vec3(1.0, 0.75, 0.45) * 0.025 * Ghost(vPosition, star * -0.25, 0.035, 1.0, 0.5);
        ghosts += vec3(0.45, 0.7, 1.0) * 0.010 * Ghost(vPosition, star * -0.55, 0.09, 1.0, 0.5);
        ghosts += vec3(0.6, 1.0, 0.6) * 0.030 * Ghost(vPosition, star * -0.9, 0.025, 1.0, 0.5);
        ghosts += vec3(0.7, 0.55, 1.0) * 0.006 * Ghost(vPosition, star * -1.3, 0.16, 1.0, 0.5);
        ghosts += vec3(1.0, 0.9, 0.7) * 0.025 * Ghost(vPosition, star * 0.45, 0.02, 1.0, 0.5);
        // A small, sharp, bright one close to the star, and a wide, faint ring
        ghosts += vec3(1.0, 0.95, 0.85) * 0.05 * Ghost(vPosition, star * -0.12, 0.01, 1.0, 0.3);
        ghosts += vec3(0.55, 0.85, 1.0) * 0.006 * Ghost(vPosition, star * -0.7, 0.32, 0.0, 1.0);
        ghosts *= colour;
    }

    vec3 radiance = (glare * strength + ghosts * ghostStrength) * FLARE_RADIANCE;
    fragColour = DitherDisplay(vec4(ToneMap(max(radiance, 0.0)), 0.0));
}
