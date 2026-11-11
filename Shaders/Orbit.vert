#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "OrbitPushConstants.glsl"

layout(location = 0) in vec2 aPosition; // x = the share of the orbit swept back from the body

layout(location = 0) out float vAlong;

// Half the eccentric anomaly at half a true anomaly x (tan(E / 2) = k tan(v / 2)), which rises by
// pi as x does (modulo 2 pi)
float HalfEccentricAnomaly(float x, float k)
{
    return atan(k * sin(x), cos(x));
}

void main()
{
    // The point a share u of the way around back from the body in true anomaly, as an offset from
    // the body. With E0 and E the body's and the point's eccentric anomalies and d = (E0 - E) / 2,
    // cos E - cos E0 = 2 sin(d) sin(E0 - d) and sin E - sin E0 = -2 sin(d) cos(E0 - d), which
    // (unlike the differences) stay precise near the body, however large the orbit.
    float u = aPosition.x;
    float k = uOrbit.colour.a;
    float halfBody = HalfEccentricAnomaly(0.5 * uOrbit.body.w, k);
    float halfPoint = HalfEccentricAnomaly(0.5 * uOrbit.body.w - 3.14159265 * u, k);
    float d = mod(halfBody - halfPoint, 6.28318531);
    float mid = 2.0 * halfBody - d;
    vec3 offset = 2.0 * sin(d) * (uOrbit.majorAxis.xyz * sin(mid) - uOrbit.minorAxis.xyz * cos(mid));

    vAlong = u;
    gl_Position = uFrame.viewProjection * vec4(uOrbit.body.xyz + offset, 1.0);
}
