#ifndef SV_PLANET_PUSH_CONSTANTS_GLSL
#define SV_PLANET_PUSH_CONSTANTS_GLSL

// Mirrors SV::PlanetPushConstants (128 bytes): what of a planet changes each frame. What doesn't (its
// shape, rings and aurorae) is in its uniforms, PlanetUniforms.glsl.
layout(push_constant) uniform PlanetPushConstants
{
    mat4 transform; // Sky mesh (top of the atmosphere) to world. The translation is the planet's centre.
    // Columns of the planet's rotation (planet space to world). w components:
    //   [0].w = the diffuse map's albedo scale. [1].w = flags (PLANET_*),
    //   [2].w = world units per equatorial radius
    vec4 axes[3];
    // Simulated clouds (PLANET_PROCEDURAL_CLOUDS): x = their time (hours, wrapped), y = how long since
    // their map was last moved on (hours)
    vec4 clouds;
} uPlanet;

const int PLANET_HAS_SPECULAR = 1;
const int PLANET_HAS_CLOUDS = 2;
const int PLANET_HAS_RINGS = 4;
const int PLANET_HAS_NIGHT = 8;
// The surface is lit by the sunlight its atmosphere lets through (as every body's now is)
const int PLANET_LIT_SURFACE = 16;
// Lit surfaces: cloud tops banded by zonal winds (Jupiter, Saturn), streaked with fine detail where
// the diffuse map is magnified
const int PLANET_BANDED_CLOUDS = 32;
// Lit surfaces: a relief map (the surface normal in the local east, north, up frame)
const int PLANET_HAS_NORMAL = 64;
// Jupiter's simulated clouds in place of its photographed map (JupiterClouds.glsl), their height in alpha
const int PLANET_PROCEDURAL_CLOUDS = 128;

mat3 GetPlanetRotation()
{
    return mat3(uPlanet.axes[0].xyz, uPlanet.axes[1].xyz, uPlanet.axes[2].xyz);
}

#endif // SV_PLANET_PUSH_CONSTANTS_GLSL
