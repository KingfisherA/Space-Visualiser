#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "SkyLinesPushConstants.glsl"

layout(location = 0) out vec4 fragColour;

void main()
{
    fragColour = BlendedToScene(uSky.colour);
}
