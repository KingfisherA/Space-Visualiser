#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "Galaxy.glsl"

// Each of the galaxy's stars' light through the dust to the camera: a texel per star, from a texture
// of their positions (galactic coordinates) laid out the same way. Drawn when the camera has moved,
// and read by GalaxyStars.vert, rather than each of a star's corners marching through the dust each
// frame.
layout(set = 2, binding = 0) uniform sampler2D uStarPositions;

layout(location = 0) out vec4 fragColour;

// Samples of the dust between a star and the camera
const int EXTINCTION_STEPS = 16;

// The fraction of a star's light (by channel) that gets through the dust to the camera
vec3 Extinction(vec3 star, vec3 camera)
{
    vec3 segment = camera - star;
    float len = length(segment);
    if (len < 1e-3)
        return vec3(1.0);
    vec3 direction = segment / len;
    float tNear = 0.0, tFar = len;
    if (!ClipToGalaxy(star, direction, DustHalfThickness(), tNear, tFar))
        return vec3(1.0);

    float dt = (tFar - tNear) / float(EXTINCTION_STEPS);
    float density = 0.0;
    for (int i = 0; i < EXTINCTION_STEPS; i++)
        density += DustDensity(star + direction * (tNear + (float(i) + 0.5) * dt));
    return exp(-uGalaxy.dust.x * density * dt * DUST_REDDENING);
}

void main()
{
    vec3 star = texelFetch(uStarPositions, ivec2(gl_FragCoord.xy), 0).xyz;
    fragColour = vec4(Extinction(star, uFrame.cameraPosition.xyz - uGalaxy.centre.xyz), 1.0);
}
