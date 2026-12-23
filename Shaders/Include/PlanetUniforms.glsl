#ifndef SV_PLANET_UNIFORMS_GLSL
#define SV_PLANET_UNIFORMS_GLSL

// What of a planet doesn't change from frame to frame (set 3; its push constants hold what does).
// Mirrors PlanetUniforms in src/SV/Universe/Planet.cpp (std140).
layout(std140, set = 3, binding = 0) uniform PlanetUniforms
{
    // x = polar radius / equatorial radius, y = ring inner radius, z = ring outer radius (both in
    // equatorial radii), w = the strength of faint bands of cloud its map doesn't show (0 for none)
    vec4 shape;
    // Aurorae (see Aurora.glsl): x = the magnetic pole's tilt from the axis, y = its longitude on the
    // surface map, z = the ovals' colatitude from the magnetic poles, w = their width (radians)
    vec4 auroraPole;
    // x = the curtains' base height, y = their thickness (equatorial radii), z = strength (0 for none),
    // w = how much the solar wind pushes the ovals to the night side (0 to 1)
    vec4 auroraShell;
    vec4 auroraLow;   // rgb = emission at the curtains' base, w = strength of the purple fringe along their lower edge
    vec4 auroraHigh;  // rgb = emission at their tops
    vec4 mesh;        // x = the sky mesh's radius over the atmosphere's top (above 1 to take in the aurorae), y = how
                      // bright the high, white clouds it has are (0 for none), z = how much its light is dimmed for the display (1 not to)
} uPlanetUniforms;

#endif // SV_PLANET_UNIFORMS_GLSL
