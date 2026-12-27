#ifndef SV_JUPITER_CLOUDS_GLSL
#define SV_JUPITER_CLOUDS_GLSL

// Jupiter's simulated cloud tops (src/SV/Universe/JupiterClouds.cpp runs the passes). Every image is
// a map of the planet as its photographed one is: longitude 0 in the middle, north at the top. A
// parcel of cloud is four tracers, carried by the winds and slowly renewed towards a source:
//   x = the latitude its clouds are from (radians): it has the colours of that latitude, so where
//       eddies fold a belt into a zone, their colours fold together
//   y = its tint, from 1 (red, as the Great Red Spot) to -1 (white, as the ovals)
//   z = its depth, from 1 (blue, clearings) to -1 (brown, the barges)
//   w = how bright it is among the clouds of its latitude (0 to 1)
// Lengths are in the planet's radii (so angles on it, radians), and times in hours.

const float PI = 3.14159265;
const int LATITUDES = 181; // A degree apart, from the north pole

// Mirrors JupiterTables in src/SV/Universe/JupiterClouds.cpp (std140)
layout(std140, set = 0, binding = 0) uniform JupiterTables
{
    vec4 dark[LATITUDES];   // rgb = the darker clouds' display colour, a = the wind (eastwards)
    vec4 bright[LATITUDES]; // rgb = the brighter clouds', a = the wind's stream function
    vec4 eddies[LATITUDES]; // x = how strong they are
} uTables;

// Mirrors JupiterStep in src/SV/Universe/JupiterClouds.cpp
layout(push_constant) uniform JupiterStep
{
    vec4 layers;  // The noise's two layers: xy = the first's age (hours, from its middle) and seed, zw = the second's
    vec4 weights; // xy = the layers' weights (whose squares add up to 1), z = the step (hours), w = 1 to start from the source
    vec4 size;    // xy = 1 / the target's size, z = the festoons' turn (radians), w = the time (hours)
} uStep;

// The direction from the planet's centre of a point on the map, and back
vec3 MapToDirection(vec2 uv)
{
    float longitude = (uv.x * 2.0 - 1.0) * PI;
    float latitude = (0.5 - uv.y) * PI;
    return vec3(cos(latitude) * sin(longitude), sin(latitude), cos(latitude) * cos(longitude));
}

vec2 DirectionToMap(vec3 direction)
{
    return vec2(atan(direction.x, direction.z) / (2.0 * PI) + 0.5, acos(clamp(direction.y, -1.0, 1.0)) / PI);
}

// Where a latitude is in the tables: the entry before it, and the fraction to the next
void TableIndex(float latitude, out int index, out float fraction)
{
    float position = clamp(90.0 - degrees(latitude), 0.0, float(LATITUDES - 1) - 1e-3);
    index = int(position);
    fraction = position - float(index);
}

// x = the wind at a latitude, y = its stream function (the wind is minus its slope northwards)
vec2 JetAt(float latitude)
{
    int i;
    float f;
    TableIndex(latitude, i, f);
    return mix(vec2(uTables.dark[i].a, uTables.bright[i].a), vec2(uTables.dark[i + 1].a, uTables.bright[i + 1].a), f);
}

float EddiesAt(float latitude)
{
    int i;
    float f;
    TableIndex(latitude, i, f);
    return mix(uTables.eddies[i].x, uTables.eddies[i + 1].x, f);
}

// Turned eastwards about the axis
vec3 TurnedEast(vec3 v, float angle)
{
    float c = cos(angle), s = sin(angle);
    return vec3(c * v.x + s * v.z, v.y, c * v.z - s * v.x);
}

// How far the jets have carried a layer of the noise at a latitude, for its age
float LayerTurn(float latitude, float age)
{
    return JetAt(latitude).x / max(cos(latitude), 0.05) * age;
}

// A random direction (not of unit length) for a point of the noise's lattice (Jarzynski and Olano's pcg3d)
vec3 LatticeGradient(ivec3 cell, uint seed)
{
    uvec3 v = uvec3(cell + 32768) * 1664525u + 1013904223u + seed * 747796405u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return vec3(v) * (2.0 / 4294967295.0) - 1.0;
}

// Gradient noise: w = its value (about -1 to 1), xyz = its slope, exactly (after Inigo Quilez)
vec4 SlopedNoise(vec3 p, float seed)
{
    ivec3 i = ivec3(floor(p));
    vec3 f = fract(p);
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec3 du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
    uint s = uint(seed);

    vec3 ga = LatticeGradient(i, s), gb = LatticeGradient(i + ivec3(1, 0, 0), s);
    vec3 gc = LatticeGradient(i + ivec3(0, 1, 0), s), gd = LatticeGradient(i + ivec3(1, 1, 0), s);
    vec3 ge = LatticeGradient(i + ivec3(0, 0, 1), s), gf = LatticeGradient(i + ivec3(1, 0, 1), s);
    vec3 gg = LatticeGradient(i + ivec3(0, 1, 1), s), gh = LatticeGradient(i + ivec3(1, 1, 1), s);
    float a = dot(ga, f), b = dot(gb, f - vec3(1, 0, 0)), c = dot(gc, f - vec3(0, 1, 0)), d = dot(gd, f - vec3(1, 1, 0));
    float e = dot(ge, f - vec3(0, 0, 1)), g = dot(gf, f - vec3(1, 0, 1)), h = dot(gg, f - vec3(0, 1, 1)), k = dot(gh, f - vec3(1, 1, 1));

    vec3 slope = mix(mix(mix(ga, gb, u.x), mix(gc, gd, u.x), u.y), mix(mix(ge, gf, u.x), mix(gg, gh, u.x), u.y), u.z);
    vec3 along = vec3(mix(mix(b - a, d - c, u.y), mix(g - e, k - h, u.y), u.z),
                      mix(mix(c - a, d - b, u.x), mix(h - e, k - g, u.x), u.z),
                      mix(mix(e - a, g - b, u.x), mix(h - c, k - d, u.x), u.y));
    float value = mix(mix(mix(a, b, u.x), mix(c, d, u.x), u.y), mix(mix(e, g, u.x), mix(h, k, u.x), u.y), u.z);
    return vec4(slope + du * along, value);
}

#endif // SV_JUPITER_CLOUDS_GLSL
