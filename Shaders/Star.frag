#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "StarPushConstants.glsl"
#include "SolarActivity.glsl"
#include "Photosphere.glsl"
#include "StylisedStar.glsl"
#include "HeliumStar.glsl"

layout(location = 0) in vec3 vVertex;
layout(location = 1) in vec3 vCamVector;
layout(location = 2) in vec3 vNormal;

layout(location = 0) out vec4 fragColour;

// The star's surface, seen one of four ways:
//
//  - In visible light (the default), as through a solar filter: the photosphere of Photosphere.glsl,
//    limb darkened and reddened, granulated, with sunspots and faculae in the active regions (those
//    of SolarActivity.glsl, under the corona's loops), and the rare white-light flare.
//  - In extreme ultraviolet, as an artistic take on the Sun as SDO images it near 30 nm, drawn in
//    white rather than the false colour of those images: the tangled chromospheric network, active
//    regions threaded by bright loops, dark coronal holes and filaments, flares, and a limb
//    brightened (not darkened) because the glow is optically thin.
//  - Stylised, as a cinematic take on a star (StylisedStar.glsl): a churning surface in the star's
//    colour, threaded by bright filaments and drifting clouds, with a bright rim.
//  - In the light of ionised helium, as SOHO's EIT images the Sun at 30.4 nm in orange false colour
//    (HeliumStar.glsl): a mottled disc crossed by dark channels, with white-hot active regions.
//
// All are display colours (the disc is far brighter than anything else in the scene, so it has
// its own exposure, as if seen through a filter).

// ---- Visible light ---------------------------------------------------------------------------

// The exposure of the photosphere's light (relative to a blackbody at the effective temperature),
// shown nearly in proportion (as a filtered photograph exposed for the disc) up to a soft clip: the
// centre of the disc is a little short of white, so the granules' contrast isn't flattened there
const float PHOTOSPHERE_EXPOSURE = 0.68;
// Granules evolve at this many lifetimes per unit of uFrame.times.x
const float GRANULE_RATE = 0.5;
// Faculae cover the active regions (as well as ringing the spots), this strongly
const float ACTIVE_REGION_FACULAE = 0.7;
// Faculae are a filigree of bright points and lanes along the magnetic network around supergranules
// (about 30 Mm across, some 23 to a solar radius), not smooth patches
const float FACULA_NETWORK_FREQUENCY = 23.0;
const float FACULA_NETWORK_RATE = 0.3;
// White-light flares: the share of a flare's patch glowing as a blackbody at FLARE_TEMPERATURE (K)
const float WHITE_LIGHT_FLARE = 0.04;
const float FLARE_TEMPERATURE = 9000.0;

// ---- Extreme ultraviolet ---------------------------------------------------------------------

// Spatial frequencies on the unit sphere
const float NETWORK_FREQUENCY = 11.0;
const float LOOP_FREQUENCY = 9.0;
const float FLARE_RIBBON_FREQUENCY = 40.0;

// Time scales, in units of uFrame.times.y
const float NETWORK_RATE = 3.0;
const float FLARE_RIBBON_RATE = 10.0;

const float LIMB_BRIGHTENING = 0.8;
// Brightness at which the surface turns white, as 1 / exposure
const float SURFACE_EXPOSURE = 1.1;
// How much of the star's colour shows through the white (the Sun is white)
const float TINT = 0.25;

// Set in main()
float pixelSize; // Model space units per pixel
float time;      // uFrame.times.y

// 1 while noise of this frequency is well resolved, falling to 0 as it shrinks under a pixel
float Resolved(float frequency)
{
    return 1.0 - smoothstep(0.3, 0.8, frequency * pixelSize);
}

// Ridged noise: 1 along thin, tangled lines
float Ridge(vec4 position)
{
    return 1.0 - abs(snoise(position));
}

// Proportional to x up to about 0.8, then rolling off to 1
vec3 SoftClip(vec3 x)
{
    vec3 x2 = x * x;
    vec3 x4 = x2 * x2;
    return x / pow(vec3(1.0) + x4 * x4, vec3(0.125));
}

// Sunspots form in the cores of the active regions (strongest in the belts either side of the
// equator), and grow and decay as they do
float SpotActivity(vec3 site)
{
    return smoothstep(0.3, 0.7, ActivityNoise(site, time));
}

vec3 VisibleSurface(vec3 p, float mu, float flareActivity)
{
    float temperature = uStar.surface.x;
    float activityNoise = ActivityNoise(p, time);
    float local = temperature;

    // Granulation (its contrast falls towards the limb, where the granules are seen side on)
    float granulation = Granulation(p, uStar.surface.y, uFrame.times.x * GRANULE_RATE, pixelSize);
    local *= 1.0 + GRANULATION_CONTRAST * GranulationStrength(temperature) * granulation * smoothstep(0.0, 0.3, mu);

    // Spots, and faculae around them and over the active regions
    vec2 spots = Starspots(p, temperature, pixelSize, uStar.surface.z);
    float facula = max(spots.y, ActiveRegion(activityNoise) * ACTIVE_REGION_FACULAE * uStar.surface.z);
    if (facula > 0.0)
    {
        // Gathered into the network's lanes (about as bright on average), fading to the smooth
        // patches as the lanes shrink under a pixel
        float lanes = pow(Ridge(vec4(p * FACULA_NETWORK_FREQUENCY, time * FACULA_NETWORK_RATE) + 13.0), 4.0);
        facula *= mix(1.0, 0.25 + 2.5 * lanes, Resolved(FACULA_NETWORK_FREQUENCY * 2.0));
    }
    local *= spots.x * (1.0 + FaculaWarming(facula, mu));

    vec3 light = PhotosphereLight(temperature, local, mu);

    // The rare flare bright enough to see in white light, over an active region
    if (flareActivity > 0.0)
    {
        float flare = Flares(p, time, activityNoise) * flareActivity;
        light += flare * flare * WHITE_LIGHT_FLARE * PlanckRatio(FLARE_TEMPERATURE, temperature);
    }

    // As through a filter, in the star's colour
    return SoftClip(light * uStar.colour.rgb * PHOTOSPHERE_EXPOSURE);
}

vec3 UltravioletSurface(vec3 p, float mu, float flareActivity, int octaves)
{
    vec3 photosphere = uStar.colour.rgb;
    vec3 tint = mix(vec3(1.0), photosphere / max(max(photosphere.r, photosphere.g), photosphere.b), TINT);

    // Large scale: broad swells in brightness, active regions, and coronal holes nearer the poles
    float broad = noise(vec4(p * 3.0, time * ACTIVITY_RATE + 60.0), 2, 1.0, 0.5);
    float activityNoise = ActivityNoise(p, time);
    float activeRegion = ActiveRegion(activityNoise);
    float holeNoise = snoise(vec4(p * 1.4 + 7.0, time * ACTIVITY_RATE * 0.5)) + 0.25 * broad + 0.7 * (abs(p.y) - 0.55);
    float hole = smoothstep(0.35, 0.6, holeNoise) * (1.0 - activeRegion);

    // The chromospheric network: bright, tangled lanes around supergranules, at several scales.
    // Each octave fades to its mean as it shrinks under a pixel.
    vec4 position = vec4(p + 0.06 * broad, time * NETWORK_RATE);
    float network = 0.0;
    float frequency = NETWORK_FREQUENCY;
    float amplitude = 0.5;
    for (int i = 0; i < octaves; i++)
    {
        float ridge = Ridge(position * frequency + float(i) * 3.7);
        network += mix(0.45, ridge * ridge, Resolved(frequency)) * amplitude;
        frequency *= 2.2;
        amplitude *= 0.6;
    }

    float brightness = 0.35 + 0.25 * broad + network;
    brightness *= mix(1.0, 0.35, hole);

    // Active regions: plage threaded by bright loops, with intense cores
    float loops = pow(Ridge(vec4(p * LOOP_FREQUENCY, time * ACTIVITY_RATE * 4.0) + 5.0), 6.0) * 0.6 +
                  pow(Ridge(vec4(p * LOOP_FREQUENCY * 2.3, time * ACTIVITY_RATE * 6.0) + 9.0), 8.0) * 0.4 *
                  Resolved(LOOP_FREQUENCY * 2.3);
    brightness += activeRegion * (0.7 + 2.5 * loops) + 2.0 * smoothstep(0.45, 0.85, activityNoise);

    // Filaments: long dark ribbons of cooler gas held above the surface
    brightness *= 1.0 - 0.55 * Filaments(p, time, 0.0) * Resolved(FILAMENT_FREQUENCY * 8.0);

    // Flares: a white glow over the active region, threaded by bright ribbons at the footpoints of
    // the flaring loops
    if (flareActivity > 0.0)
    {
        float flare = Flares(p, time, activityNoise) * flareActivity;
        float ribbons = 0.4 + 0.6 * pow(Ridge(vec4(p * FLARE_RIBBON_FREQUENCY, time * FLARE_RIBBON_RATE) + 3.0), 4.0);
        brightness += flare * (2.0 + 10.0 * flare * ribbons);
    }

    // The limb, seen through more of the optically thin glow, is brighter
    brightness *= 1.0 + LIMB_BRIGHTENING * pow(1.0 - mu, 3.0);

    // Bright regions roll off smoothly to white
    return tint * (1.0 - exp(-max(brightness, 0.0) * SURFACE_EXPOSURE));
}

void main()
{
    pixelSize = length(fwidth(vVertex)); // Before any branch
    time = uFrame.times.y;

    // The ray's closest approach to the star's centre (its impact parameter), in stellar radii. It
    // gives the exact limb (the mesh is a little larger than the star) and mu, the cosine of the
    // angle the surface is seen at, without the mesh's facets.
    vec3 centre = uStar.transform[3].xyz;
    float radius = length(uStar.transform[0].xyz);
    vec3 direction = -normalize(vCamVector);
    float impact = length(cross(centre - uFrame.cameraPosition.xyz, direction)) / radius;
    // Faded over the pixel inside the limb
    float cover = clamp((1.0 - impact) / max(fwidth(impact), 1e-7), 0.0, 1.0);
    if (cover <= 0.0)
        discard;

    int octaves = int(ceil(uStar.properties.x));
    float flareActivity = uStar.properties.y;
    vec3 colour;
    if (octaves == 0)
    {
        // A plain disc
        colour = SoftClip(uStar.colour.rgb * PHOTOSPHERE_EXPOSURE);
    }
    else
    {
        vec3 p = normalize(vVertex);
        float mu = sqrt(max(1.0 - impact * impact, 0.0));
        if (uStar.surface.w > 2.5)
            colour = HeliumSurface(p, mu, uStar.colour.rgb, time, flareActivity, pixelSize);
        else if (uStar.surface.w > 1.5)
            colour = StylisedSurface(p, mu, normalize(transpose(mat3(uStar.transform)) * -direction), uStar.colour.rgb, GetStarStyle(uStar.surface.x, uStar.surface.y), time, pixelSize);
        else if (uStar.surface.w > 0.5)
            colour = UltravioletSurface(p, mu, flareActivity, octaves);
        else
            colour = VisibleSurface(p, mu, flareActivity);
    }
    // (Close-ups of the catalogue's stars fade in from black over their points.) Premultiplied.
    fragColour = DisplayToScene(vec4(colour * uStar.properties.z * cover, cover));
}
