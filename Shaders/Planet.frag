#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Frame.glsl"
#include "PlanetPushConstants.glsl"
#include "PlanetUniforms.glsl"
#include "Dither.glsl"
#include "Maths/NoiseFunction.glsl"

// Set 1: the planet's atmosphere
#define ATMOSPHERE_SET 1
#define ATMOSPHERE_BINDING 0
#include "Atmosphere/Parameters.glsl"
layout(set = 1, binding = 1) uniform sampler2D transmittanceTexture;
layout(set = 1, binding = 2) uniform sampler3D scatteringTexture;

// Set 2: surface maps. Optional maps are flagged in uPlanet (a black texture is bound otherwise).
layout(set = 2, binding = 0) uniform sampler2D uDiffuseMap;
layout(set = 2, binding = 1) uniform sampler2D uSpecularMap;
layout(set = 2, binding = 2) uniform sampler2D uCloudsMap;
layout(set = 2, binding = 3) uniform sampler2D uRingMap;
layout(set = 2, binding = 4) uniform sampler2D uNightMap;
layout(set = 2, binding = 5) uniform sampler2D uNormalMap;
// Simulated clouds: xyz = their wind (planet space, radians an hour), w = how turbulent it is
layout(set = 2, binding = 6) uniform sampler2D uWindMap;

#define RING_MAP uRingMap
#define TRANSMITTANCE_TEXTURE transmittanceTexture
#include "Rings.glsl"
#include "Aurora.glsl"

layout(location = 0) in vec3 vWorldPosition;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vTexCoord;

// Premultiplied: rgb is the light the planet and its atmosphere send to the camera, a is how much
// of what is behind them they hide
layout(location = 0) out vec4 pixColour;

// Distance along the ray to its first intersection with a sphere at the origin, if it hits it in
// front of the origin
bool IntersectSphere(vec3 origin, vec3 direction, float radius, out float distance)
{
    float b = dot(origin, direction);
    float c = dot(origin, origin) - radius * radius;
    float discriminant = b * b - c;
    distance = -b - sqrt(max(discriminant, 0.0));
    return discriminant >= 0.0 && distance > 0.0;
}

// The diffuse map's display colour at uv, filtered over the pixel's footprint (whose sides on the
// map are uvDx and uvDy). Near the limb the footprint is long and thin: up to four taps along its
// long side, each filtered to its share, keep the detail across it that one isotropic tap (sized to
// the long side) would blur away.
vec3 SampleDiffuse(vec2 uv, vec2 uvDx, vec2 uvDy)
{
    vec2 size = vec2(textureSize(uDiffuseMap, 0));
    float lengthX = length(uvDx * size);
    float lengthY = length(uvDy * size);
    bool alongX = lengthX >= lengthY;
    vec2 major = alongX ? uvDx : uvDy;
    float ratio = max(lengthX, lengthY) / max(min(lengthX, lengthY), 1e-6);
    int taps = int(clamp(ceil(ratio), 1.0, 4.0));
    vec2 gradX = alongX ? uvDx / float(taps) : uvDx;
    vec2 gradY = alongX ? uvDy : uvDy / float(taps);

    vec3 total = vec3(0.0);
    for (int i = 0; i < 4; i++)
    {
        if (i >= taps)
            break;
        float offset = (float(i) + 0.5) / float(taps) - 0.5;
        total += textureGrad(uDiffuseMap, uv + major * offset, gradX, gradY).rgb;
    }
    return total / float(taps);
}

// The surface normal tilted by the relief map at uv: the map holds it in the local frame of east,
// north and up (the spheroid's normal, `normal`), at the longitude and latitude of `direction` (the
// point's direction from the centre, in planet space)
vec3 ReliefNormal(vec3 normal, vec3 direction, vec2 uv, vec2 uvDx, vec2 uvDy)
{
    vec3 local = textureGrad(uNormalMap, uv, uvDx, uvDy).xyz * 2.0 - 1.0;
    // East is where longitude (atan(x, z)) grows; north, latitude
    vec3 east = vec3(direction.z, 0.0, -direction.x);
    float eastLength = length(east);
    if (eastLength < 1e-5)
        return normal; // At a pole
    east /= eastLength;
    vec3 north = normalize(cross(normal, east));
    return normalize(local.x * east + local.y * north + local.z * normal);
}

// Map coordinates of a direction from the planet's centre
vec2 MapCoordinates(vec3 direction)
{
    return vec2((atan(direction.x, direction.z) + PI) / (2.0 * PI), acos(clamp(direction.y, -1.0, 1.0)) / PI);
}

// The point of a map's coordinates, its longitude sheared by `shear`
vec3 MapDirection(vec2 uv, float shear)
{
    float longitude = uv.x * 2.0 * PI - PI + shear;
    float latitude = 0.5 * PI - uv.y * PI;
    return vec3(cos(latitude) * sin(longitude), sin(latitude), cos(latitude) * cos(longitude));
}

// Banded cloud tops: fine streaks drawn out along the zonal winds and rolled up into eddies where the
// winds shear, finer than the diffuse map (whose texels are a hundred km or more across), as Juno's and
// Cassini's close views of Jupiter and Saturn show. Returns a factor on the albedo, 1 on average. `uv`
// is the map coordinate (turning with the planet), `texelsPerPixel` the map's magnification, and
// `time` slowly evolves the streaks.
float CloudStreaks(vec2 uv, float texelsPerPixel, float mapWidth, float time)
{
    const float STRENGTH = 0.11;  // Of the albedo
    const float STRETCH = 4.5;    // Streaks are this many times longer than they are wide
    const float CURL = 1.1;       // How far the eddies fold them (of their own size)
    const int OCTAVES = 4;

    // Only where the map is magnified, so the planet looks as before from further away
    float magnified = 1.0 - smoothstep(0.6, 1.5, texelsPerPixel);
    if (magnified <= 0.0)
        return 1.0;

    // The direction in the map's frame, sheared in longitude by the alternating jets
    float latitude = 0.5 * PI - uv.y * PI;
    vec3 direction = MapDirection(uv, 0.12 * sin(latitude * 13.0) + 0.05 * sin(latitude * 31.0 + 1.3));

    // A pixel, in radians on the sphere; the first octave's streaks are about two texels across
    float pixelAngle = texelsPerPixel * 2.0 * PI / mapWidth;
    float frequency = mapWidth / (4.0 * PI) / STRETCH;
    // Eddies: strongest between the jets, where the winds shear
    float shear = 0.35 + 0.65 * abs(cos(latitude * 13.0));
    vec3 eddy = vec3(snoise(vec4(direction * frequency * 0.6, time * 0.01)), snoise(vec4(direction * frequency * 0.6 + 19.0, time * 0.01)),
                     snoise(vec4(direction * frequency * 0.6 + 43.0, time * 0.01)));
    vec3 folded = direction + eddy * (CURL * shear / frequency);
    vec3 stretched = vec3(folded.x, folded.y * STRETCH, folded.z);
    float amplitude = 0.5;
    float streaks = 0.0;
    for (int i = 0; i < OCTAVES; i++)
    {
        float resolved = 1.0 - smoothstep(0.3, 0.8, frequency * STRETCH * pixelAngle);
        // (Each folded by the one before, so they curl over one another)
        float n = snoise(vec4(stretched * frequency, time * 0.02 + float(i) * 5.3));
        streaks += n * amplitude * resolved;
        stretched += eddy.zxy * (0.4 * n / frequency);
        frequency *= 2.0;
        amplitude *= 0.55;
    }
    return 1.0 + STRENGTH * magnified * streaks;
}

// Detail of the simulated clouds finer than their map, where it is magnified (as CloudStreaks), carried
// by their winds: two layers take turns to start again, before the winds draw them out of shape.
// Returns a factor on the albedo, 1 on average.
float SimulatedStreaks(vec3 direction, vec4 wind, float texelsPerPixel, float mapWidth, float hours)
{
    const float STRENGTH = 0.15;
    const float STRETCH = 2.6;
    const float PERIOD = 24.0; // Hours (JupiterClouds::CLOCK_PERIOD is a multiple)

    float magnified = 1.0 - smoothstep(0.45, 1.3, texelsPerPixel);
    if (magnified <= 0.0)
        return 1.0;
    float pixelAngle = texelsPerPixel * 2.0 * PI / mapWidth;
    float streaks = 0.0;
    for (int layer = 0; layer < 2; layer++)
    {
        float turn = hours / PERIOD + 0.5 * float(layer);
        float seed = 7.31 * mod(floor(turn), 512.0) + 3.7 * float(layer);
        vec3 p = direction - wind.xyz * ((fract(turn) - 0.5) * PERIOD);
        float frequency = mapWidth / (4.0 * PI) / STRETCH;
        vec3 q = p * frequency * 0.7;
        vec3 fold = vec3(snoise(vec4(q, seed)), snoise(vec4(q + 19.0, seed)), snoise(vec4(q + 43.0, seed)));
        p += fold * (0.8 * clamp(wind.w, 0.3, 1.2) / frequency);
        p.y *= STRETCH;
        float amplitude = 0.5, sum = 0.0;
        for (int i = 0; i < 4; i++)
        {
            float resolved = 1.0 - smoothstep(0.3, 0.8, frequency * STRETCH * pixelAngle);
            float n = snoise(vec4(p * frequency, seed + 5.3 * float(i)));
            sum += n * amplitude * resolved;
            p += fold.zxy * (0.35 * n / frequency);
            frequency *= 2.1;
            amplitude *= 0.62;
        }
        streaks += sum * sin(PI * fract(turn));
    }
    return 1.0 + STRENGTH * magnified * streaks;
}

// The normal of the simulated clouds' tops, tilted by the slope of their height (their map's alpha)
vec3 CloudTopNormal(vec3 normal, vec3 direction, vec2 uvDx, vec2 uvDy)
{
    const float RELIEF = 0.1;
    vec2 size = vec2(textureSize(uDiffuseMap, 0));
    float reach = 1.5 * max(2.0 * PI / size.x, PI * max(length(uvDx * size), length(uvDy * size)) / size.y);
    vec3 east = normalize(vec3(direction.z, 0.0, -direction.x) + vec3(1e-6, 0.0, 0.0));
    vec3 north = cross(direction, east);
    float slopeEast = textureGrad(uDiffuseMap, MapCoordinates(normalize(direction + east * reach)), uvDx, uvDy).a -
                      textureGrad(uDiffuseMap, MapCoordinates(normalize(direction - east * reach)), uvDx, uvDy).a;
    float slopeNorth = textureGrad(uDiffuseMap, MapCoordinates(normalize(direction + north * reach)), uvDx, uvDy).a -
                       textureGrad(uDiffuseMap, MapCoordinates(normalize(direction - north * reach)), uvDx, uvDy).a;
    return normalize(normal - RELIEF * (slopeEast * east + slopeNorth * north));
}

// The faint bands and bright, high clouds of planets whose maps show little (Venus, Uranus and
// Neptune): a factor on the albedo, about 1 on average
float SoftBands(vec2 uv, float bands, float wisps, float pixelAngle, float time)
{
    float latitude = 0.5 * PI - uv.y * PI;
    vec3 direction = MapDirection(uv, 0.25 * sin(latitude * 5.0));
    float warp = snoise(vec4(direction * vec3(1.5, 3.0, 1.5), time * 0.004));
    float wave = 0.5 * sin(latitude * 9.0 + 0.9 * warp) + 0.3 * sin(latitude * 21.0 + 1.7 * warp + 2.0);
    float streaks = 0.6 * snoise(vec4(direction * vec3(3.0, 22.0, 3.0) + 0.4 * warp, 7.0)) +
                    0.4 * snoise(vec4(direction * vec3(8.0, 60.0, 8.0) + 0.8 * warp, 11.0)) * (1.0 - smoothstep(0.2, 0.6, 60.0 * pixelAngle));
    float result = 1.0 + bands * (wave + 0.7 * streaks);
    if (wisps > 0.0)
    {
        // Drawn out along the winds, in a few belts
        float belts = exp(-pow((abs(latitude) - 0.55) / 0.16, 2.0)) + 0.4 * exp(-pow((latitude + 1.1) / 0.1, 2.0));
        float cloud = snoise(vec4(direction * vec3(2.5, 14.0, 2.5) + 0.5 * warp, 23.0 + time * 0.003)) +
                      0.4 * snoise(vec4(direction * vec3(9.0, 50.0, 9.0) + warp, 31.0));
        result += wisps * belts * smoothstep(0.35, 1.05, cloud);
    }
    return result;
}

// Rocky ground finer than its maps: how high it is (about -1 to 1) at a direction from the centre
float FineGround(vec3 direction, float frequency, float pixelAngle)
{
    float height = 0.0, amplitude = 0.6;
    for (int i = 0; i < 3; i++)
    {
        float resolved = 1.0 - smoothstep(0.2, 0.6, frequency * pixelAngle);
        float n = snoise(vec4(direction * frequency, 3.7 * float(i)));
        height += amplitude * resolved * (i == 0 ? n : 1.0 - 2.0 * abs(n));
        frequency *= 2.3;
        amplitude *= 0.5;
    }
    return height;
}

// Earth's clouds
const float CLOUD_HEIGHT = 0.0032;     // Equatorial radii (higher than they are, so their shadows show)
const float CLOUD_SHADOW = 0.75;       // The share of sunlight the thickest take
const float CLOUD_ALBEDO = 0.85;
const float CLOUD_RELIEF = 2.2;        // How strongly their sides are lit and shaded
// The sea: how rough the wind makes it (the glint's width), and its reflectance looking straight down
const float SEA_ROUGHNESS = 0.24;
const float SEA_REFLECTANCE = 0.02;
// City lights: their colour, and how bright they show (on the display, whatever the exposure)
const vec3 CITY_LIGHTS = vec3(1.0, 0.66, 0.32);
const float CITY_BRIGHTNESS = 1.2;

// How thick the clouds are over a point (0 to 1), with finer structure than their map's where it is
// magnified (`magnified`, 0 to 1)
float CloudCover(vec3 direction, vec2 uvDx, vec2 uvDy, float magnified, float pixelAngle)
{
    // They drift slowly eastwards over the surface
    vec2 uv = MapCoordinates(direction) - vec2(uFrame.times.z, 0.0);
    float cover = textureGrad(uCloudsMap, uv, uvDx, uvDy).r;
    if (magnified > 0.0 && cover > 0.01)
    {
        vec3 inMap = MapDirection(uv, 0.0);
        float detail = 0.0, amplitude = 0.55, frequency = 170.0;
        for (int i = 0; i < 3; i++)
        {
            detail += amplitude * snoise(vec4(inMap * frequency + 3.0 * detail, float(i) * 9.0)) * (1.0 - smoothstep(0.2, 0.6, frequency * pixelAngle));
            frequency *= 2.4;
            amplitude *= 0.55;
        }
        // (Most at their edges)
        cover = clamp(cover + magnified * detail * 1.1 * cover * (1.15 - cover), 0.0, 1.0);
    }
    return cover;
}

// The share of the air's own light drawn in front of the ground: thinner than it is, so that the
// ground's colours show through
const float AIR_CLARITY = 0.36;

// How steep the ground finer than the relief map is drawn
const float FINE_RELIEF = 0.5;

// The fraction of the drawn disc the body covers: below 1 when a body smaller than a pixel is drawn
// inflated (see PlanetRenderer::Render)
float coverage = 1.0;
// The aurorae's light along the view ray, added over the planet (they glow, hiding nothing), and
// whether it is already in the planet's light (added before its exposure)
vec3 auroraLight = vec3(0.0);
bool auroraInRadiance = false;

void ShadePlanet()
{
    AtmosphereParameters atmosphere = ATMOSPHERE;
    int flags = int(uPlanet.axes[1].w + 0.5);
    float polarRatio = uPlanetUniforms.shape.x;
    float brightnessFilter = uPlanetUniforms.mesh.z;

    // Planet space: centred on the planet, y along its axis, in equatorial radii
    mat3 toPlanet = transpose(GetPlanetRotation());
    vec3 centre = uPlanet.transform[3].xyz;
    float unitsPerRadius = uPlanet.axes[2].w;
    vec3 camera = toPlanet * (uFrame.cameraPosition.xyz - centre) / unitsPerRadius;
    vec3 skyPoint = toPlanet * (vWorldPosition - centre) / unitsPerRadius;
    // The angle a pixel spans, for the aurorae's detail (before any branch)
    float pixelAngle = length(fwidth(normalize(skyPoint - camera)));

    // A body drawn inflated is shaded as its true disc, scaled up to the drawn one (the mesh may
    // reach past the atmosphere's top, to take in the aurorae)
    float meshScale = uPlanetUniforms.mesh.x;
    float inflation = length(uPlanet.transform[0].xyz) / (unitsPerRadius * atmosphere.top_radius / atmosphere.bottom_radius * meshScale);
    if (inflation > 1.001)
    {
        skyPoint /= inflation;
        coverage = 1.0 / (inflation * inflation);
    }
    vec3 sunOffset = uFrame.sun.xyz - centre;
    vec3 toSun = normalize(toPlanet * sunOffset);
    float sunAngularRadius = asin(min(uFrame.sun.w / length(sunOffset), 1.0));

    if (meshScale > 1.0001)
    {
        if (inflation <= 1.001)
            auroraLight = AuroraRadiance(camera, skyPoint, polarRatio, toSun, pixelAngle);
        // The rest is shaded as before: from where the view ray enters the atmosphere (or for a
        // camera inside it, where the ray leaves it, as the atmosphere's mesh would be met), or not
        // at all if it misses it
        float top = atmosphere.top_radius / atmosphere.bottom_radius;
        vec3 origin = ToSphereSpace(camera, polarRatio);
        vec3 direction = normalize(ToSphereSpace(skyPoint, polarRatio) - origin);
        float b = dot(origin, direction);
        float c = dot(origin, origin) - top * top;
        float discriminant = b * b - c;
        if (discriminant < 0.0 || (c > 0.0 && b > 0.0))
        {
            // Past the atmosphere: only the aurorae, if any (or nothing, not even depth, so what
            // is behind isn't hidden)
            if (!any(greaterThan(auroraLight, vec3(1e-6))))
                discard;
            pixColour = vec4(0.0);
            return;
        }
        float distance = c > 0.0 ? -b - sqrt(discriminant) : -b + sqrt(discriminant);
        skyPoint = FromSphereSpace(origin + direction * distance, polarRatio);
    }

    // The spherical atmosphere is evaluated in sphere space (the spheroid squashed back to a
    // sphere), in the atmosphere's length unit
    vec3 cameraS = ToSphereSpace(camera, polarRatio) * atmosphere.bottom_radius;
    vec3 skyPointS = ToSphereSpace(skyPoint, polarRatio) * atmosphere.bottom_radius;
    vec3 viewRayS = normalize(skyPointS - cameraS);
    vec3 sunDirectionS = normalize(ToSphereSpace(toSun, polarRatio));

    // The surface point the view ray reaches (or, for rays that miss, the nearest point to it)
    float groundDistance;
    bool hitsGround = IntersectSphere(cameraS, viewRayS, atmosphere.bottom_radius, groundDistance);
    vec3 groundS = hitsGround ? cameraS + viewRayS * groundDistance
                              : normalize(cameraS - viewRayS * dot(cameraS, viewRayS)) * atmosphere.bottom_radius;
    vec3 ground = FromSphereSpace(groundS / atmosphere.bottom_radius, polarRatio);

    // Map coordinates of the surface point, worked out for each pixel. The sky mesh's own are offset
    // by parallax near the limb, and are interpolated across the triangles that straddle the map's
    // date line from near 1 back to near 0, squeezing the whole map into a seam there. Derivatives are
    // taken here, outside any branch, with the longitude wrap removed (so the seam's pixels don't
    // sample the smallest mip level).
    vec3 groundDirection = normalize(ground);
    vec2 uv = vec2((atan(groundDirection.x, groundDirection.z) + PI) / (2.0 * PI),
                   acos(clamp(groundDirection.y, -1.0, 1.0)) / PI);
    vec2 uvDx = dFdx(uv);
    vec2 uvDy = dFdy(uv);
    uvDx.x -= round(uvDx.x);
    uvDy.x -= round(uvDy.x);

    // How much of the pixel is the ground (the rest is the sky beyond the limb), antialiased over a
    // pixel. Worked out as Rings.frag does, so that the two agree on where the rings cross the limb.
    float sGround, closest;
    GlobeRay(camera, skyPoint, polarRatio, sGround, closest);
    float groundCover = GroundCoverage(sGround, closest, fwidth(closest));

    // Where the view ray crosses the ring plane, s along it (as GlobeRay's s)
    float rayRise = skyPoint.y - camera.y;
    float sRing = -camera.y / (abs(rayRise) > 1e-9 ? rayRise : 1e-9);
    vec3 ringPoint = camera + sRing * (skyPoint - camera);
    float ringRadius = length(ringPoint.xz);
    float ringRadiusWidth = fwidth(ringRadius);

    // From here the aurorae's light is added to the planet's before tone mapping
    auroraInRadiance = true;

    // The rings' shadow, and other bodies'. It falls on the air above the surface as well as on the
    // surface, so it also dims the light the atmosphere scatters (the shadow is taken at the surface
    // point below).
    vec3 shadow = vec3(1.0);
    if ((flags & PLANET_HAS_RINGS) != 0)
        shadow = RingShadow(ground, toSun, uPlanetUniforms.shape.y, uPlanetUniforms.shape.z, sunAngularRadius);
    // Shadows of other bodies (taken at the surface point, like the rings')
    shadow *= SunVisibility(centre + GetPlanetRotation() * ground * unitsPerRadius, centre);

    // The main rings in front of the planet: rgb = their light, a = their opacity. In the pixels
    // with any ground in them they are drawn here, over the ground and over the sky beyond the limb,
    // in linear light (Rings.frag leaves them out of these pixels, and draws only the faint dust).
    // A planet drawn inflated leaves them to Rings.frag.
    float innerRadius = uPlanetUniforms.shape.y;
    float outerRadius = uPlanetUniforms.shape.z;
    vec4 ringLight = vec4(0.0);
    if ((flags & PLANET_HAS_RINGS) != 0 && groundCover > 0.0 && inflation <= 1.001 && sRing > 0.0 && sRing < sGround &&
        ringRadius >= innerRadius && ringRadius <= outerRadius)
    {
        float texelWidth = (outerRadius - innerRadius) / float(textureSize(uRingMap, 0).x);
        float lod = log2(max(ringRadiusWidth / texelWidth, 1.0));
        RingSample ring = SampleRings(ringRadius, innerRadius, outerRadius, lod);
        ring.opticalDepth *= RingFineStructure(ringRadius, texelWidth, ringRadiusWidth);
        if (ring.opticalDepth > 1e-4)
        {
            vec3 ringSunlight = PlanetShadow(ringPoint, toSun, polarRatio, sunAngularRadius);
            ringLight = RingLight(ring, ringPoint, toSun, normalize(camera - ringPoint), sunAngularRadius, ringSunlight,
                                  GlobeAlbedo(uDiffuseMap, uPlanet.axes[0].w));
        }
    }

    vec4 skyColour = vec4(0.0);
    if (groundCover < 1.0)
    {
        // Sky: the limb of the atmosphere, which glows when lit from behind (forward scattering)
        vec3 transmittance;
        vec3 radiance = shadow * GetSkyRadiance(atmosphere, transmittanceTexture, scatteringTexture, scatteringTexture,
                                                cameraS, viewRayS, 0.0, sunDirectionS, transmittance);
        // The air adds its light and hides what is behind it by its opacity along the ray (faint
        // glows stay visible, unlike with an opacity derived from their brightness)
        float opacity = 1.0 - dot(transmittance, vec3(1.0 / 3.0));
        radiance = radiance * brightnessFilter + auroraLight;
        skyColour = vec4(Exposed(ringLight.rgb + (1.0 - ringLight.a) * radiance),
                         1.0 - (1.0 - ringLight.a) * (1.0 - opacity));
    }

    vec4 groundColour = vec4(0.0);
    if (groundCover > 0.0)
    {
        // Light scattered into the view between the camera and the surface, and the surface's
        // transmittance to the camera (for a ray just past the limb, to the limb's nearest point)
        vec3 viewTransmittance;
        vec3 inScattered = GetSkyRadianceToPoint(atmosphere, transmittanceTexture, scatteringTexture, scatteringTexture,
                                                 cameraS, groundS, 0.0, sunDirectionS, viewTransmittance);

        // Sunlight reaching the surface through the atmosphere (past the rings and other bodies)
        vec3 normal = normalize(vec3(ground.x, ground.y / (polarRatio * polarRatio), ground.z));
        float r = length(groundS);
        // The relief tilts the surface towards or away from the Sun. Slopes facing it stay lit a
        // little past the terminator (peaks catching the last light), fading out as the Sun sets
        // for the spheroid as a whole.
        vec3 litNormal = normal;
        float fineAlbedo = 1.0;
        // How far away the point is (equatorial radii), for how fine a detail a pixel shows on it
        float viewDistance = length(camera - ground);
        if ((flags & PLANET_HAS_NORMAL) != 0)
        {
            litNormal = ReliefNormal(normal, groundDirection, uv, uvDx, uvDy);
            // Finer ground than the map's, where it is magnified (not Earth's, most of it sea)
            vec2 reliefSize = vec2(textureSize(uNormalMap, 0));
            float reliefMagnified = 1.0 - smoothstep(0.35, 0.9, max(length(uvDx * reliefSize), length(uvDy * reliefSize)));
            if (reliefMagnified > 0.0 && (flags & PLANET_HAS_CLOUDS) == 0)
            {
                float frequency = reliefSize.x / 9.0;
                float step = 0.35 / frequency;
                vec3 east = normalize(cross(vec3(0.0, 1.0, 0.0), groundDirection) + vec3(1e-6, 0.0, 0.0));
                vec3 north = cross(groundDirection, east);
                float here = FineGround(groundDirection, frequency, pixelAngle * viewDistance);
                float slopeEast = FineGround(normalize(groundDirection + east * step), frequency, pixelAngle * viewDistance) - here;
                float slopeNorth = FineGround(normalize(groundDirection + north * step), frequency, pixelAngle * viewDistance) - here;
                litNormal = normalize(litNormal - FINE_RELIEF * reliefMagnified * (slopeEast * east + slopeNorth * north));
                fineAlbedo = 1.0 + 0.1 * reliefMagnified * here;
            }
            litNormal = normalize(mix(normal, litNormal, smoothstep(-0.1, 0.05, dot(normal, toSun))));
        }
        // Simulated clouds: where on their map those here now were when it was last moved on
        bool simulated = (flags & PLANET_PROCEDURAL_CLOUDS) != 0;
        vec2 cloudsUv = uv;
        vec4 wind = vec4(0.0);
        if (simulated)
        {
            wind = textureLod(uWindMap, uv, 0.0);
            vec3 carried = normalize(groundDirection - wind.xyz * uPlanet.clouds.y);
            cloudsUv = MapCoordinates(carried);
            litNormal = normalize(mix(normal, CloudTopNormal(normal, carried, uvDx, uvDy), smoothstep(-0.1, 0.05, dot(normal, toSun))));
        }
        vec3 beam = atmosphere.solar_irradiance *
                    GetTransmittanceToSun(atmosphere, transmittanceTexture, r, dot(groundS, sunDirectionS) / r) * shadow;
        vec3 sunlight = beam * max(dot(litNormal, toSun), 0.0);
        vec3 ringshine = vec3(0.0);
        if ((flags & PLANET_HAS_RINGS) != 0)
        {
            ringshine = atmosphere.solar_irradiance *
                        RingshineIrradiance(ground, normal, toSun, innerRadius, outerRadius, polarRatio, sunAngularRadius);
        }

        // The diffuse map is a display image normalised to its brightest point: scale it to the
        // planet's reflectance
        vec3 albedo = pow(SampleDiffuse(cloudsUv, uvDx, uvDy), vec3(2.2)) * uPlanet.axes[0].w * fineAlbedo;
        if ((flags & PLANET_BANDED_CLOUDS) != 0)
        {
            vec2 mapSize = vec2(textureSize(uDiffuseMap, 0));
            float texelsPerPixel = max(length(uvDx * mapSize), length(uvDy * mapSize));
            albedo *= simulated ? SimulatedStreaks(groundDirection, wind, texelsPerPixel, mapSize.x, uPlanet.clouds.x)
                                : CloudStreaks(uv, texelsPerPixel, mapSize.x, uFrame.times.x);
        }
        if (uPlanetUniforms.shape.w > 0.0 || uPlanetUniforms.mesh.y > 0.0)
            albedo *= SoftBands(uv, uPlanetUniforms.shape.w, uPlanetUniforms.mesh.y, pixelAngle * viewDistance, uFrame.times.x);
        vec3 surface = albedo / PI * (sunlight + ringshine);
        vec3 cityLights = vec3(0.0);
        if ((flags & PLANET_HAS_CLOUDS) != 0)
        {
            // Earth: its sea, its clouds and their shadows, and its city lights
            float mu = dot(normal, toSun);
            vec2 cloudSize = vec2(textureSize(uCloudsMap, 0));
            float magnified = 1.0 - smoothstep(0.4, 1.0, max(length(uvDx * cloudSize), length(uvDy * cloudSize)));
            float fine = pixelAngle * viewDistance;
            float cover = CloudCover(groundDirection, uvDx, uvDy, magnified, fine);
            // Across the ground towards the Sun: where the clouds shading this point are, and which way
            // the clouds' lit sides face
            vec3 across = toSun - normal * mu;
            float acrossLength = length(across);
            across /= max(acrossLength, 1e-4);
            float reach = CLOUD_HEIGHT * acrossLength / max(mu, 0.12);
            float shading = CloudCover(normalize(groundDirection + across * reach), uvDx, uvDy, 0.0, fine);
            float daylight = smoothstep(-0.02, 0.1, mu);
            vec3 underClouds = vec3(1.0 - CLOUD_SHADOW * shading * daylight);
            // Skylight: the blue of the sky, on the ground and the clouds alike
            vec3 skylight = atmosphere.solar_irradiance * shadow * vec3(0.045, 0.07, 0.11) * smoothstep(-0.12, 0.35, mu);
            surface = albedo / PI * (sunlight * underClouds + skylight);
            if ((flags & PLANET_HAS_SPECULAR) != 0)
            {
                // The Sun's glint on the waves (GGX), the wider the rougher they are, and stronger at
                // a glancing angle (Schlick)
                float water = textureGrad(uSpecularMap, uv, uvDx, uvDy).r;
                vec3 toCamera = normalize(camera - ground);
                vec3 halfway = normalize(toCamera + toSun);
                float nh = max(dot(normal, halfway), 0.0), nv = max(dot(normal, toCamera), 0.05);
                float a2 = SEA_ROUGHNESS * SEA_ROUGHNESS * SEA_ROUGHNESS * SEA_ROUGHNESS;
                a2 = max(a2, 0.004);
                float d = nh * nh * (a2 - 1.0) + 1.0;
                float fresnel = SEA_REFLECTANCE + (1.0 - SEA_REFLECTANCE) * pow(1.0 - max(dot(halfway, toCamera), 0.0), 5.0);
                float glint = a2 / (PI * d * d) * fresnel / (4.0 * max(nv, 0.2));
                surface += water * underClouds * beam * smoothstep(0.0, 0.15, mu) * min(glint, 1.2);
            }
            // The clouds, their sides towards the Sun bright and the others shaded, the more so the lower it is
            float towards = CloudCover(normalize(groundDirection + across * max(1.2 * CLOUD_HEIGHT, 1.5 * fine)), uvDx, uvDy, 0.0, fine);
            // (Compared on their map: their finer structure is shaded by how thick it is)
            float mapped = magnified > 0.0 ? CloudCover(groundDirection, uvDx, uvDy, 0.0, fine) : cover;
            float relief = clamp(1.0 + CLOUD_RELIEF * (mapped - towards) * smoothstep(0.0, 0.6, acrossLength) + 0.5 * (cover - mapped), 0.35, 1.5);
            // (High up, they catch the last light a little after the ground has lost it)
            vec3 onClouds = beam * smoothstep(-0.06, 0.25, mu + 0.03) * max(mu, 0.06) * relief;
            vec3 clouds = CLOUD_ALBEDO / PI * (onClouds + skylight);
            float opacity = smoothstep(0.02, 0.95, cover);
            surface = mix(surface, clouds, opacity);
            if ((flags & PLANET_HAS_NIGHT) != 0)
            {
                // City lights, seen through thin cloud, and glowing in what is over them
                float night = 1.0 - smoothstep(-0.16, 0.02, mu);
                float lights = textureGrad(uNightMap, uv, uvDx, uvDy).r;
                float glow = textureGrad(uNightMap, uv, uvDx * 3.0 + vec2(0.0008, 0.0), uvDy * 3.0 + vec2(0.0, 0.0008)).r;
                float seen = lights * (1.0 - 0.85 * opacity) + glow * (0.07 + 0.5 * opacity);
                cityLights = night * CITY_BRIGHTNESS / uFrame.display.x * seen * mix(CITY_LIGHTS, vec3(1.0, 0.9, 0.75), lights * lights);
            }
            // The aurorae's glow on what is below them
            vec3 reflectance = mix(albedo, vec3(CLOUD_ALBEDO), opacity);
            surface += AuroraGroundLight(groundDirection, toSun) * reflectance;
        }
        // (As through a filter for planets too bright for the exposure the rest are seen at; what
        // glows by itself is not dimmed)
        vec3 radiance = (surface * viewTransmittance + AIR_CLARITY * inScattered * shadow) * brightnessFilter + cityLights * viewTransmittance + auroraLight;
        groundColour = vec4(Exposed(ringLight.rgb + (1.0 - ringLight.a) * radiance), 1.0);
    }

    // (Premultiplied)
    pixColour = mix(skyColour, groundColour, groundCover);
}

void main()
{
    ShadePlanet();
    // Otherwise (past the atmosphere) there are only the aurorae
    if (!auroraInRadiance && any(greaterThan(auroraLight, vec3(0.0))))
        pixColour.rgb += Exposed(auroraLight);
    // Premultiplied (and as dim on the display as the share of the disc it covers)
    pixColour = vec4(DimmedOnDisplay(pixColour.rgb, coverage), pixColour.a * coverage);
}
