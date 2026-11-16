#version 410
#extension GL_ARB_shading_language_420pack : require

#include "SkyLinesPushConstants.glsl"

layout(location = 0) in vec3 aPosition; // A direction on the sky (at J2000.0)
layout(location = 1) in vec3 aMotion;   // Its change per year (its star's proper motion)

void main()
{
    // A point at infinity in that direction, put just inside the far plane (in every API's clip
    // volume) so everything else drawn hides it
    vec3 direction = normalize(aPosition + aMotion * uSky.motion.x);
    gl_Position = uSky.transform * vec4(direction, 0.0);
    gl_Position.z = 0.999999 * gl_Position.w;
}
