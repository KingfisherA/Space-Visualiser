#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"

layout(location = 0) in vec2 vCorner;
layout(location = 1) flat in vec3 vColour;

layout(location = 0) out vec4 fragColour;

// Mirrors POINT_EXTENT in SmallBodies.vert
const float POINT_EXTENT = 3.0;

void main()
{
    // A Gaussian of the point's sigma (the corner spans POINT_EXTENT of them)
    float r = length(vCorner) * POINT_EXTENT;
    float falloff = exp(-0.5 * r * r);
    fragColour = DisplayToScene(vec4(vColour * falloff, 0.0));
}
