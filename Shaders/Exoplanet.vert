#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "ExoplanetPushConstants.glsl"

layout(location = 0) in vec2 aCorner; // The quad's corner, in [-1, 1]

layout(location = 0) out vec3 vPosition; // On the quad (AU)
layout(location = 1) out vec2 vCorner;
layout(location = 2) flat out float vHalfSize; // The quad's half size (AU)

// Drawn at least this many pixels across (as a radius), so the planets can be found
const float MIN_PIXELS = 2.5;

void main()
{
    vec3 centre = uExoplanet.planet.xyz;
    float distance = max(length(uFrame.cameraPosition.xyz - centre), 1e-9);
    float pixel = 2.0 / (uFrame.projection[1][1] * uExoplanet.params.x) * distance;
    // Facing the camera, a little larger than the sphere (so its edge is antialiased)
    float halfSize = max(uExoplanet.planet.w * 1.05, MIN_PIXELS * pixel);
    vec3 right = vec3(uFrame.view[0][0], uFrame.view[1][0], uFrame.view[2][0]);
    vec3 up = vec3(uFrame.view[0][1], uFrame.view[1][1], uFrame.view[2][1]);
    vPosition = centre + (right * aCorner.x + up * aCorner.y) * halfSize;
    vCorner = aCorner;
    vHalfSize = halfSize;
    gl_Position = uFrame.viewProjection * vec4(vPosition, 1.0);
}
