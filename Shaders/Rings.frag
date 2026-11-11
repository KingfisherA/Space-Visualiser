#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "RingsPushConstants.glsl"
#include "Dither.glsl"

// Set 1: the ring map, the dust map and the planet's diffuse map (see src/SV/Universe/Rings.hpp)
layout(set = 1, binding = 0) uniform sampler2D uRingMap;
layout(set = 1, binding = 1) uniform sampler2D uDustMap;
layout(set = 1, binding = 2) uniform sampler2D uGlobeMap;

// Set 2: the planet's atmosphere, for the planet's shadow (sunlight grazing the planet is filtered
// by its atmosphere)
#define ATMOSPHERE_SET 2
#define ATMOSPHERE_BINDING 0
#include "Atmosphere/Parameters.glsl"
layout(set = 2, binding = 1) uniform sampler2D transmittanceTexture;

#define RING_MAP uRingMap
#define TRANSMITTANCE_TEXTURE transmittanceTexture
#include "Rings.glsl"

layout(location = 0) in vec3 vWorldPosition;

// Premultiplied: rgb is the light the rings send to the camera, a is how much of what is behind
// them they hide
layout(location = 0) out vec4 pixColour;


void main()
{
    float innerRadius = uRings.rings.x;
    float outerRadius = uRings.rings.y;
    float dustOuterRadius = uRings.rings.z;
    float dustGain = uRings.rings.w;
    float unitsPerRadius = uRings.axes[0].w;
    float polarRatio = uRings.axes[1].w;
    float albedoScale = uRings.axes[2].w;

    // Planet space: centred on the planet, y along its axis (the ring plane is y = 0), in
    // equatorial radii
    mat3 toPlanet = transpose(GetRingsPlanetRotation());
    vec3 centre = uRings.transform[3].xyz;
    vec3 position = toPlanet * (vWorldPosition - centre) / unitsPerRadius;
    vec3 camera = toPlanet * (uFrame.cameraPosition.xyz - centre) / unitsPerRadius;
    vec3 toViewer = normalize(camera - position);
    vec3 sunOffset = uFrame.sun.xyz - centre;
    vec3 toSun = normalize(toPlanet * sunOffset);
    float sunAngularRadius = asin(min(uFrame.sun.w / length(sunOffset), 1.0));

    // Filter the maps by the pixel's radial footprint (before any branch, for the derivatives)
    float radius = length(position.xz);
    float radiusWidth = fwidth(radius);

    // In the pixels where any of the planet's ground is behind the rings, a lit surface draws the
    // main rings itself, over its ground and the sky beyond its limb (so they are combined in
    // linear light); they are left out here. For that the planet must be drawn in the pixel: within
    // its sky mesh (the top of its atmosphere, less the sag of the mesh's facets), which must be
    // over a pixel in radius (a smaller planet is drawn inflated, without rings). Where the two
    // might disagree (a sliver of ground in the pixel, or the mesh's edge), both draw the rings,
    // which shows less than neither doing so.
    const float HANDOVER = 0.02;  // The share of ground in a pixel by which the planet has taken over
    const float MESH_SAG = 4e-4;
    float sGround, closest;
    GlobeRay(camera, position, polarRatio, sGround, closest);
    float closestWidth = fwidth(closest);
    float topRatio = ATMOSPHERE.top_radius / ATMOSPHERE.bottom_radius;
    bool planetDraws = albedoScale > 0.0 && sGround > 1.0 && closestWidth < topRatio && closest < topRatio * (1.0 - MESH_SAG);
    float overGlobe = planetDraws ? clamp(GroundCoverage(sGround, closest, closestWidth) / HANDOVER, 0.0, 1.0) : 0.0;

    RingSample ring = RingSample(vec3(0.0), 0.0, 0.0);
    if (outerRadius > innerRadius && overGlobe < 1.0)
    {
        float texelWidth = (outerRadius - innerRadius) / float(textureSize(uRingMap, 0).x);
        float lod = log2(max(radiusWidth / texelWidth, 1.0));
        ring = SampleRings(radius, innerRadius, outerRadius, lod);
        ring.opticalDepth *= RingFineStructure(radius, texelWidth, radiusWidth);
    }

    // The faint dusty rings
    vec3 dustDepth = vec3(0.0);
    if (dustOuterRadius > 0.0)
    {
        float lod = log2(max(radiusWidth / dustOuterRadius * float(textureSize(uDustMap, 0).x), 1.0));
        dustDepth = DustOpticalDepth(textureLod(uDustMap, vec2(radius / dustOuterRadius, 0.5), lod).rgb, dustGain);
    }

    bool hasRing = ring.opticalDepth > 1e-4;
    if (!hasRing && max(dustDepth.r, max(dustDepth.g, dustDepth.b)) <= 1e-6)
        discard;

    // Sunlight scattered towards the camera (reflected from the lit face, or transmitted through
    // to the unlit face) by the ring particles and dust, and planetshine on the particles
    vec3 sunlight = PlanetShadow(position, toSun, polarRatio, sunAngularRadius);
    vec3 dust = DustReflectance(dustDepth, toSun, toViewer, sunAngularRadius) * sunlight * ATMOSPHERE.solar_irradiance / PI;
    vec4 light = vec4(0.0);
    if (hasRing)
        light = RingLight(ring, position, toSun, toViewer, sunAngularRadius, sunlight, GlobeAlbedo(uGlobeMap, albedoScale));

    // (Coverage is mixed in display colour, as the target blends it)
    float ringShare = 1.0 - overGlobe;
    vec3 colour = ringShare * ToneMap(light.rgb + dust) + overGlobe * ToneMap(dust);
    pixColour = DitherDisplay(vec4(colour, ringShare * light.a));
}
