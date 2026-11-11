#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "StarPushConstants.glsl"

layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;

layout(location = 0) out vec3 vVertex;
layout(location = 1) out vec3 vCamVector;
layout(location = 2) out vec3 vNormal;

// The quadsphere's faces are chords inside the true sphere (by up to about 0.08% of its radius at
// 20 subdivisions): it is drawn a little larger, so Star.frag can find and antialias the true limb
const float MESH_INFLATION = 1.002;

void main()
{
    vec3 position = aPosition * MESH_INFLATION;
    vec4 positionWorld = uStar.transform * vec4(position, 1.0);
    vVertex = position;
    // Stars are uniformly scaled, so the model matrix keeps normal directions
    vNormal = mat3(uStar.transform) * aNormal;
    vCamVector = uFrame.cameraPosition.xyz - positionWorld.xyz;
    gl_Position = uFrame.viewProjection * positionWorld;
}
