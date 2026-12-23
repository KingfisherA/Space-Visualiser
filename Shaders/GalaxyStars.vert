#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "Galaxy.glsl"

layout(location = 0) in vec2 aCorner;  // The quad's corner, in [-1, 1]
layout(location = 1) in vec4 aStar;    // xyz = position (galactic coordinates), w = luminosity
layout(location = 2) in vec4 aColour;  // rgb = colour (linear, luminance 1), w = radius (0 for stars; negative for fixed nebulae)

layout(location = 0) out vec2 vCorner;
layout(location = 1) flat out vec3 vRadiance;
layout(location = 2) flat out vec3 vNebula; // A nebula's: x = how much of its shape shows (0 for a star or a small one), yz = its place in the noise

// Each star is a point: a Gaussian this many pixels wide (one standard deviation), drawn out to
// EXTENT_SIGMAS. Its peak is set so the light it adds up to is its flux, luminosity / distance^2,
// so stars keep the same brightness however finely they are drawn. Nebulae (H II regions) are drawn
// the same way, but at least their radius wide.
const float STAR_SIGMA_PIXELS = 0.7;
const float EXTENT_SIGMAS = 3.0;
// Closer stars are drawn as if this far away, and no star is brighter than MAX_RADIANCE
const float MIN_DISTANCE = 1.0;
const float MAX_RADIANCE = 2000.0;
// Each star's light through the dust to the camera (GalaxyStarsExtinction.frag), a texel per star
layout(set = 2, binding = 0) uniform sampler2D uExtinction;
// Mirrors STAR_TEXTURE_WIDTH in src/SV/Universe/Galaxy.cpp
const int STAR_TEXTURE_WIDTH = 1024;

void main()
{
    vec3 position = aStar.xyz + uGalaxy.centre.xyz;
    vec3 camera = uFrame.cameraPosition.xyz;
    float distance = max(length(camera - position), MIN_DISTANCE);

    float radius = abs(aColour.w);
    float sigma = max(STAR_SIGMA_PIXELS * uGalaxy.view.x, radius / distance); // Radians
    float brightness = radius > 0.0 ? uGalaxy.view.z : uGalaxy.view.y;
    // Fixed nebulae (where real ones are) fade where they are drawn some other way
    if (aColour.w < 0.0)
        brightness *= uGalaxy.view.w;
    float peak = aStar.w * brightness / (distance * distance * 6.28318531 * sigma * sigma);
    vRadiance = min(aColour.rgb * peak, vec3(MAX_RADIANCE)) * texelFetch(uExtinction, ivec2(gl_InstanceIndex % STAR_TEXTURE_WIDTH, gl_InstanceIndex / STAR_TEXTURE_WIDTH), 0).rgb;
    // Not inside the hole (where real stars are drawn instead)
    if (uGalaxy.hole.w > 0.0)
        vRadiance *= smoothstep(0.6 * uGalaxy.hole.w, uGalaxy.hole.w, length(aStar.xyz - uGalaxy.hole.xyz));
    vCorner = aCorner;
    vNebula = vec3(radius > 0.0 ? smoothstep(2.0, 7.0, radius / (distance * uGalaxy.view.x)) : 0.0, fract(aStar.xz * 0.0137));

    // Facing the camera, spanning its right and up axes
    mat4 view = uFrame.view;
    vec3 cameraRight = vec3(view[0][0], view[1][0], view[2][0]);
    vec3 cameraUp = vec3(view[0][1], view[1][1], view[2][1]);
    float halfSize = EXTENT_SIGMAS * sigma * distance;
    gl_Position = uFrame.viewProjection * vec4(position + (cameraRight * aCorner.x + cameraUp * aCorner.y) * halfSize, 1.0);
}
