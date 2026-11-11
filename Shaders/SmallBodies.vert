#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "SmallBodiesPushConstants.glsl"

layout(location = 0) in vec2 aCorner; // The quad's corner, in [-1, 1]
layout(location = 1) in vec4 aMajor;  // xyz = to perihelion, the semi-major axis long (AU), w = eccentricity
layout(location = 2) in vec4 aMinor;  // xyz = the semi-minor axis (AU), w = mean anomaly at the epoch
layout(location = 3) in vec4 aExtra;  // x = mean motion (radians per day), y = absolute magnitude, z = kind

layout(location = 0) out vec2 vCorner;
layout(location = 1) flat out vec3 vColour;

// Mirrors SV::SmallBodyKind
const int KIND_MAIN_BELT = 0;
const int KIND_NEAR_EARTH = 1;
const int KIND_TROJAN = 2;
const int KIND_CENTAUR = 3;
const int KIND_TRANS_NEPTUNIAN = 4;

const float TWO_PI = 6.28318531;
// A body of this absolute magnitude, this far from the Sun (AU) and at the zoom's distance from
// the camera, has a light of 1 times the brightness
const float REFERENCE_MAGNITUDE = 11.0;
const float REFERENCE_DISTANCE = 2.7;
// Bodies nearer the camera than its zoom brighten as their distance's inverse square, by at most this
// much; those further dim, to at least this much
const float MAX_NEAR_GAIN = 25.0;
const float MIN_FAR_GAIN = 0.02;
// Points this faint aren't drawn
const float MIN_LIGHT = 5e-4;
// The point's Gaussian (pixels): wider for brighter bodies, up to the maximum
const float POINT_SIGMA = 0.55;
const float MAX_POINT_SIGMA = 1.2;
const float POINT_EXTENT = 3.0; // Standard deviations drawn

// Kepler's equation, M = E - e sin E (Newton's method from a start that converges at any e < 1)
float EccentricAnomaly(float M, float e)
{
    float E = M + 0.85 * e * (sin(M) < 0.0 ? -1.0 : 1.0);
    for (int i = 0; i < 6; i++)
        E -= (E - e * sin(E) - M) / (1.0 - e * cos(E));
    return E;
}

// Each population tinted, so the belts can be told apart
vec3 KindColour(int kind)
{
    if (kind == KIND_MAIN_BELT)
        return vec3(1.0, 0.88, 0.74);
    if (kind == KIND_NEAR_EARTH)
        return vec3(1.0, 0.62, 0.42);
    if (kind == KIND_TROJAN)
        return vec3(0.95, 0.72, 1.0);
    if (kind == KIND_CENTAUR)
        return vec3(0.72, 1.0, 0.72);
    if (kind == KIND_TRANS_NEPTUNIAN)
        return vec3(0.62, 0.8, 1.0);
    return vec3(0.92, 0.92, 0.92);
}

void main()
{
    vCorner = aCorner;
    float e = aMajor.w;
    float M = mod(aMinor.w + aExtra.x * uSmallBodies.sun.w, TWO_PI);
    float E = EccentricAnomaly(M, e);
    vec3 fromSun = aMajor.xyz * (cos(E) - e) + aMinor.xyz * sin(E); // AU
    vec3 position = uSmallBodies.sun.xyz + fromSun * uSmallBodies.params.x;

    float sunDistance = max(length(fromSun), 0.05);
    float cameraDistance = max(distance(position, uFrame.cameraPosition.xyz) / uSmallBodies.params.x, 1e-6);
    float zoom = uSmallBodies.params.z;
    float gain = clamp(zoom * zoom / (cameraDistance * cameraDistance), MIN_FAR_GAIN, MAX_NEAR_GAIN);
    float light = pow(10.0, -0.4 * (aExtra.y - REFERENCE_MAGNITUDE)) * (REFERENCE_DISTANCE * REFERENCE_DISTANCE) /
                  (sunDistance * sunDistance) * gain * uSmallBodies.params.y * uSmallBodies.params.w;

    vec4 clip = uFrame.viewProjection * vec4(position, 1.0);
    if (light < MIN_LIGHT || clip.w <= 0.0)
    {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        vColour = vec3(0.0);
        return;
    }
    float sigma = min(POINT_SIGMA * (1.0 + 0.5 * log(1.0 + light)), MAX_POINT_SIGMA);
    // The point's peak, as a tone map would leave it
    vColour = KindColour(int(aExtra.z + 0.5)) * (1.0 - exp(-light));
    clip.xy += aCorner * POINT_EXTENT * sigma * 2.0 / uSmallBodies.viewport.xy * clip.w;
    gl_Position = clip;
}
