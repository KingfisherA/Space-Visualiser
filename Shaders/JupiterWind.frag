#version 410
#extension GL_ARB_shading_language_420pack : require

#include "JupiterClouds.glsl"

// Jupiter's winds, and the clouds that form in them, which the step renews the clouds towards. Both
// change slowly, so this is drawn less often than the steps, on a coarser map. The winds are the zonal jets, and the curl of a
// stream function (so they neither gather nor thin the clouds) of eddies, stirred up where the
// belts are turbulent, and of the vortices.

const int MAX_VORTICES = 64; // JupiterVortices::MAX_VORTICES
const int GREAT_RED_SPOT = 0, WHITE_OVAL = 1, BROWN_BARGE = 2; // JupiterVortexKind

struct Vortex
{
    vec4 centre; // xyz = its direction from the planet's centre, w = its latitude
    vec4 shape;  // xy = its radii (east, north), z = its winds' speed (positive anticlockwise), w = its strength
    vec4 cloud;  // x = tint, y = depth, z = the wind it drifts with, w = kind
};

// Mirrors VortexUniforms in src/SV/Universe/JupiterClouds.cpp (std140)
layout(std140, set = 1, binding = 0) uniform JupiterVortices
{
    vec4 count; // x = how many there are
    Vortex vortices[MAX_VORTICES];
} uVortices;

// xyz = the wind (planet space, radians an hour), w = how turbulent it is
layout(location = 0) out vec4 outWind;
// The clouds that form (tracers, as JupiterClouds.glsl)
layout(location = 1) out vec4 outSource;
// x = how much of them is a vortex's
layout(location = 2) out vec4 outCover;

const float EDDY_SPEED = 0.0034; // Of the strongest eddies (about 70 m/s)

// The clouds each latitude makes: carried along by its jet as they form
vec4 Source(vec3 p, float latitude, float turbulence)
{
    float detail = 0.0, undulation = 0.0, storms = 0.0;
    for (int layer = 0; layer < 2; layer++)
    {
        vec3 carried = TurnedEast(p, -LayerTurn(latitude, uStep.layers[2 * layer]));
        float seed = uStep.layers[2 * layer + 1] + 200.0, weight = uStep.weights[layer];
        undulation += weight * SlopedNoise(carried * vec3(7.0, 9.0, 7.0), seed + 90.0).w;
        // (Rising storms, a few hundred to a few thousand km across, and the sinking air between them)
        vec3 squashed = carried * vec3(1.0, 1.8, 1.0);
        float storm = SlopedNoise(squashed * 11.0, seed + 31.0).w + 0.7 * SlopedNoise(squashed * 26.0, seed + 47.0).w;
        storms += weight * (smoothstep(0.02, 0.3, storm) - 0.55 * smoothstep(0.02, 0.35, -storm));
        // Drawn out along the winds
        float frequency = 6.0, amplitude = 0.62;
        for (int octave = 0; octave < 5; octave++)
        {
            detail += weight * amplitude * SlopedNoise(carried * vec3(1.0, 5.0, 1.0) * frequency, seed + 13.0 * float(octave)).w;
            frequency *= 2.15;
            amplitude *= 0.74;
        }
    }

    // The clearings along the equator's jets, blue-grey: a dozen or so hot spots in the north, trailing
    // festoons as the winds draw them out, and finer chevrons in the south
    float longitude = atan(p.x, p.z) - uStep.size.z;
    float degreesNorth = degrees(latitude);
    vec2 around = vec2(cos(longitude), sin(longitude));
    float uneven = SlopedNoise(vec3(around * 2.3, 3.0), 5.0).w;
    float spots = pow(0.5 + 0.5 * cos(12.0 * longitude + 5.0 * uneven), 3.0) * (0.65 + 0.9 * SlopedNoise(vec3(around * 3.1, 9.0), 6.0).w);
    float north = exp(-pow((degreesNorth - 6.6) / 1.5, 2.0)) * spots;
    float chevrons = pow(0.5 + 0.5 * cos(37.0 * longitude + 9.0 * uneven), 2.0);
    float south = exp(-pow((degreesNorth + 6.6) / 0.8, 2.0)) * chevrons;
    float depth = clamp(1.2 * north, 0.0, 0.8) + 0.75 * south;

    // The belts' edges waver (less in the straight jet at 24 degrees north)
    float wavering = radians(0.9) * undulation * (1.0 - 0.8 * exp(-pow((degreesNorth - 24.0) / 3.0, 2.0)));
    return vec4(latitude + wavering, 0.0, depth, 0.5 + detail * (0.7 + 0.4 * turbulence) + 1.1 * storms * smoothstep(0.25, 1.5, turbulence));
}

void main()
{
    vec3 p = MapToDirection(gl_FragCoord.xy * uStep.size.xy);
    float latitude = asin(clamp(p.y, -1.0, 1.0));
    vec3 east = normalize(vec3(p.z, 0.0, -p.x) + vec3(1e-7, 0.0, 0.0));
    vec2 jet = JetAt(latitude);
    vec3 wind = jet.x * east;

    float turbulence = EddiesAt(latitude);
    float wakes = 0.0; // As strong everywhere along them
    float calm = 1.0; // Of the eddies, inside the vortices
    vec3 clouds = vec3(0.0); // The vortices': x = tint, y = depth, z = how much they cover

    int count = int(uVortices.count.x + 0.5);
    for (int i = 0; i < MAX_VORTICES; i++)
    {
        if (i >= count)
            break;
        Vortex vortex = uVortices.vortices[i];
        vec3 centre = vortex.centre.xyz;
        int kind = int(vortex.cloud.w + 0.5);
        vec3 offset = p - centre;
        float reach = kind == GREAT_RED_SPOT ? 1.2 : 4.0 * vortex.shape.x;
        if (dot(offset, offset) > reach * reach)
            continue;

        // On the plane it touches at its centre
        vec3 vortexEast = normalize(vec3(centre.z, 0.0, -centre.x) + vec3(1e-7, 0.0, 0.0));
        vec3 vortexNorth = cross(centre, vortexEast);
        vec2 at = vec2(dot(offset, vortexEast), dot(offset, vortexNorth));
        vec2 radii = vortex.shape.xy;
        vec2 scaled = at / radii;
        float s2 = dot(scaled, scaled), s = sqrt(s2);
        float strength = vortex.shape.w;

        // Its winds: fastest in a collar at a radius out, still in its middle
        float turning = vortex.shape.z * radii.y * 2.117 * s2 * exp(-0.75 * s2 * s2) * strength;
        vec2 flow = turning * vec2(-scaled.y / radii.y, scaled.x / radii.x);

        // The jets part around it rather than blow through it: inside, the clouds drift with it. The
        // jets' stream function (against its drift, from its centre) is faded out towards its middle.
        float inside = exp(-pow(s2 / 1.7, 2.0)) * strength;
        float relative = jet.y - JetAt(vortex.centre.w).y + vortex.cloud.z * (latitude - vortex.centre.w);
        vec2 slope = -inside * 4.0 * s2 / (1.7 * 1.7) * at / (radii * radii);
        flow += vec2(slope.y * relative - inside * (jet.x - vortex.cloud.z), -slope.x * relative);
        wind += flow.x * vortexEast + flow.y * vortexNorth;
        calm *= 1.0 - 0.9 * inside;

        // Its clouds, and the ring around it
        float body = (1.0 - smoothstep(0.45, 1.1, s)) * strength;
        float ring = smoothstep(0.8, 1.05, s) * (1.0 - smoothstep(1.2, 1.6, s)) * strength;
        float tint = vortex.cloud.x, depth = vortex.cloud.y;
        if (kind == GREAT_RED_SPOT)
        {
            // Deepest red in its middle, in a pale hollow
            body = 1.0 - smoothstep(0.85, 1.12, s);
            tint *= mix(0.95, 0.52, smoothstep(0.1, 0.95, s));
            ring = smoothstep(0.95, 1.15, s) * (1.0 - smoothstep(1.25, 1.6, s));
            clouds.x -= 0.75 * ring;
            clouds.z = max(clouds.z, 0.9 * ring);
            // The wake to its west, where the jet to its north breaks up
            vec2 wake = vec2(at.x / 0.75, (at.y - 0.115) / 0.055);
            wakes += 1.9 * smoothstep(0.02, -0.12, at.x) * smoothstep(-1.0, -0.35, wake.x) * exp(-wake.y * wake.y);
        }
        else if (kind != BROWN_BARGE)
            // A darker rim
            clouds.y -= 0.35 * ring;
        clouds.xy = mix(clouds.xy, vec2(tint, depth), body);
        clouds.z = max(clouds.z, body);
    }

    // The eddies: more in some places than others (the folded filamentary regions)
    float stirred = 0.0;
    for (int layer = 0; layer < 2; layer++)
    {
        float turn = LayerTurn(latitude, uStep.layers[2 * layer]);
        float seed = uStep.layers[2 * layer + 1];
        vec3 carried = TurnedEast(p, -turn);
        float patches = 0.3 + 2.0 * smoothstep(-0.2, 0.4, SlopedNoise(carried * vec3(5.0, 9.0, 5.0), seed + 77.0).w);
        stirred += patches * uStep.weights[layer] * uStep.weights[layer];
        vec3 slope = vec3(0.0);
        float frequency = 8.0, amplitude = 0.8;
        for (int octave = 0; octave < 4; octave++)
        {
            const vec3 SQUASHED = vec3(1.0, 2.0, 1.0);
            slope += amplitude * SQUASHED * SlopedNoise(carried * SQUASHED * frequency, seed + 13.0 * float(octave)).xyz;
            frequency *= 2.1;
            amplitude *= 0.68;
        }
        vec3 eddy = cross(p, TurnedEast(slope, turn));
        wind += eddy * (EDDY_SPEED * calm * (turbulence * patches + wakes) * uStep.weights[layer]);
    }

    float stirring = calm * (turbulence * stirred + wakes);
    float cover = clamp(clouds.z, 0.0, 1.0);
    outWind = vec4(wind, stirring);
    outSource = Source(p, latitude, min(stirring, 2.5));
    outSource.yz = mix(outSource.yz, clouds.xy, cover);
    outCover = vec4(cover);
}
