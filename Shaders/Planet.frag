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

float ApproximateLuminance(vec3 colour)
{
    return 0.2126 * colour.r + 0.7152 * colour.g + 0.0722 * colour.b;
}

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

void SpecularPhong(float specReflectivity, vec3 unitNormal, vec3 unitToCameraVector, vec3 unitSunVector,
                   vec3 lightColour, float shineDamper, inout vec3 surfaceMapColour)
{
    if (specReflectivity > 0.0)
    {
        vec3 reflectedLightVector = reflect(-unitSunVector, unitNormal);
        float specularFactor = max(dot(reflectedLightVector, unitToCameraVector), 0.0);
        surfaceMapColour += pow(specularFactor, shineDamper) * specReflectivity * lightColour;
    }
}

// Earth: the original stylised shading, where the surface takes its brightness from the sky.
// Positions are in the atmosphere's sphere space (km). The maps are sampled at uv (the surface
// point's longitude and latitude), with the derivatives uvDx and uvDy.
vec4 ShadeEarthLike(vec3 camera, vec3 viewRay, vec3 skyPoint, vec3 sunDirection, vec3 toCamera, int flags, vec3 eclipse,
                    vec2 uv, vec2 uvDx, vec2 uvDy)
{
    AtmosphereParameters atmosphere = ATMOSPHERE;
    float externalAtmoIntensity = uPlanet.axes[0].w;
    vec3 unitNormal = normalize(vNormal);

    vec3 transmittance;
    vec3 radiance = ToneMap(GetSkyRadianceNew(atmosphere, transmittanceTexture, scatteringTexture, scatteringTexture,
                                              camera, viewRay, skyPoint, sunDirection, transmittance));
    float alpha = exp(ApproximateLuminance(radiance)) - 1.0;
    vec3 nightColour = vec3(0.0);

    float groundDistance;
    if (IntersectSphere(camera, viewRay, atmosphere.bottom_radius, groundDistance))
    {
        vec2 offsetCoords = uv;
        vec3 surfaceMapColour = textureGrad(uDiffuseMap, offsetCoords, uvDx, uvDy).rgb * 0.5;

        if ((flags & PLANET_HAS_SPECULAR) != 0)
        {
            const float damper = 80.0;
            float specReflectivity = textureGrad(uSpecularMap, offsetCoords, uvDx, uvDy).r * 8.0;
            SpecularPhong(specReflectivity, unitNormal, toCamera, sunDirection, vec3(0.1), damper, surfaceMapColour);
        }

        float dotResult = dot(unitNormal, sunDirection);
        vec3 diffuseColour = dotResult * vec3(1.3);
        // What reflects the aurorae's light at night: the ground, or the clouds over it
        vec3 reflectance = surfaceMapColour;

        if ((flags & PLANET_HAS_CLOUDS) != 0)
        {
            // The clouds drift slowly eastwards over the surface
            vec2 cloudTexCoords = uv - vec2(uFrame.times.z, 0.0);

            const float shadowOffset = 0.015;
            const float shadowDarkness = 0.02;
            vec4 cloudsMapColour = textureGrad(uCloudsMap, cloudTexCoords, uvDx, uvDy);
            float cloudShadowOffset = -((1.0 - dotResult) * shadowOffset);

            vec4 cloudsShadowColour = textureGrad(uCloudsMap, cloudTexCoords + vec2(cloudShadowOffset), uvDx, uvDy);
            // Cloud shadows
            surfaceMapColour *= max(1.0 - cloudsShadowColour.r, shadowDarkness);
            // Clouds
            surfaceMapColour *= 1.0 - cloudsMapColour.r;
            surfaceMapColour += cloudsMapColour.rgb * cloudsMapColour.r * diffuseColour;
            reflectance = mix(reflectance, cloudsMapColour.rgb, cloudsMapColour.r);
        }

        float luminance = clamp(abs(ApproximateLuminance(radiance)), 0.0, 1.0);
        surfaceMapColour *= luminance;

        radiance = radiance * externalAtmoIntensity + surfaceMapColour;

        if ((flags & PLANET_HAS_NIGHT) != 0)
        {
            const float spreadFactor = 6.0;
            const float offsetFactor = 0.13;
            float invLuminance = smoothstep(0.0, 1.0, max(1.0 - (dotResult + offsetFactor) * spreadFactor, 0.0));
            nightColour = textureGrad(uNightMap, offsetCoords, uvDx, uvDy).rgb * invLuminance;
        }

        // The aurorae's glow on the night side below them
        vec3 auroraGround = AuroraGroundLight(normalize(camera + viewRay * groundDistance), sunDirection);
        if (any(greaterThan(auroraGround, vec3(0.0))))
            nightColour += ToneMap(auroraGround * reflectance);

        alpha = 1.0;
    }

    // A moon's shadow darkens the sky and the surface, but not the city lights
    return vec4(radiance * eclipse + nightColour, alpha);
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

// Banded cloud tops: fine streaks drawn out along the zonal winds, finer than the diffuse map
// (whose texels are a few hundred km across), as Cassini's close views of Jupiter and Saturn show.
// Returns a factor on the albedo, 1 on average. `uv` is the map coordinate (turning with the
// planet), `texelsPerPixel` the map's magnification, and `time` slowly evolves the streaks.
float CloudStreaks(vec2 uv, float texelsPerPixel, float mapWidth, float time)
{
    const float STRENGTH = 0.07;  // Of the albedo
    const float STRETCH = 7.0;    // Streaks are this many times longer than they are wide
    const int OCTAVES = 4;

    // Only where the map is magnified, so the planet looks as before from further away
    float magnified = 1.0 - smoothstep(0.6, 1.5, texelsPerPixel);
    if (magnified <= 0.0)
        return 1.0;

    // The direction in the map's frame, sheared in longitude by the alternating jets
    float longitude = uv.x * 2.0 * PI - PI;
    float latitude = 0.5 * PI - uv.y * PI;
    longitude += 0.12 * sin(latitude * 13.0) + 0.05 * sin(latitude * 31.0 + 1.3);
    vec3 direction = vec3(cos(latitude) * sin(longitude), sin(latitude), cos(latitude) * cos(longitude));
    vec3 stretched = vec3(direction.x, direction.y * STRETCH, direction.z);

    // A pixel, in radians on the sphere; the first octave's streaks are about two texels across
    float pixelAngle = texelsPerPixel * 2.0 * PI / mapWidth;
    float frequency = mapWidth / (4.0 * PI) / STRETCH;
    float amplitude = 0.5;
    float streaks = 0.0;
    for (int i = 0; i < OCTAVES; i++)
    {
        float resolved = 1.0 - smoothstep(0.3, 0.8, frequency * STRETCH * pixelAngle);
        streaks += snoise(vec4(stretched * frequency, time * 0.02 + float(i) * 5.3)) * amplitude * resolved;
        frequency *= 2.0;
        amplitude *= 0.55;
    }
    return 1.0 + STRENGTH * magnified * streaks;
}

// The fraction of the drawn disc the body covers: below 1 when a body smaller than a pixel is drawn
// inflated (see PlanetRenderer::Render)
float coverage = 1.0;
// The aurorae's light along the view ray, added over the planet (they glow, hiding nothing), and
// whether it is already in the planet's light (added before tone mapping)
vec3 auroraLight = vec3(0.0);
bool auroraInRadiance = false;

void ShadePlanet()
{
    AtmosphereParameters atmosphere = ATMOSPHERE;
    int flags = int(uPlanet.axes[1].w + 0.5);
    float polarRatio = uPlanetUniforms.shape.x;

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

    // Eclipses: the sunlight reaching the point below this one on the surface, past the moons and
    // planets that can cast shadows here
    vec3 surfaceBelow = normalize(ToSphereSpace(skyPoint, polarRatio));
    vec3 eclipse = SunVisibility(centre + GetPlanetRotation() * FromSphereSpace(surfaceBelow, polarRatio) * unitsPerRadius, centre);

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

    if ((flags & PLANET_LIT_SURFACE) == 0)
    {
        vec4 colour = ShadeEarthLike(cameraS, viewRayS, skyPointS, sunDirectionS, normalize(camera - skyPoint), flags, eclipse,
                                     uv, uvDx, uvDy);
        float alpha = clamp(colour.a, 0.0, 1.0);
        pixColour = vec4(colour.rgb * alpha, alpha); // Premultiplied
        return;
    }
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
        radiance += auroraLight;
        skyColour = vec4(ToneMap(ringLight.rgb + (1.0 - ringLight.a) * radiance),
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
        if ((flags & PLANET_HAS_NORMAL) != 0)
        {
            litNormal = ReliefNormal(normal, groundDirection, uv, uvDx, uvDy);
            litNormal = normalize(mix(normal, litNormal, smoothstep(-0.1, 0.05, dot(normal, toSun))));
        }
        vec3 sunlight = atmosphere.solar_irradiance *
                        GetTransmittanceToSun(atmosphere, transmittanceTexture, r, dot(groundS, sunDirectionS) / r) *
                        max(dot(litNormal, toSun), 0.0) * shadow;
        vec3 ringshine = vec3(0.0);
        if ((flags & PLANET_HAS_RINGS) != 0)
        {
            ringshine = atmosphere.solar_irradiance *
                        RingshineIrradiance(ground, normal, toSun, innerRadius, outerRadius, polarRatio, sunAngularRadius);
        }

        // The diffuse map is a display image normalised to its brightest point: scale it to the
        // planet's reflectance
        vec3 albedo = pow(SampleDiffuse(uv, uvDx, uvDy), vec3(2.2)) * uPlanet.axes[0].w;
        if ((flags & PLANET_BANDED_CLOUDS) != 0)
        {
            vec2 mapSize = vec2(textureSize(uDiffuseMap, 0));
            float texelsPerPixel = max(length(uvDx * mapSize), length(uvDy * mapSize));
            albedo *= CloudStreaks(uv, texelsPerPixel, mapSize.x, uFrame.times.x);
        }
        vec3 surface = albedo / PI * (sunlight + ringshine);
        vec3 radiance = surface * viewTransmittance + inScattered * shadow + auroraLight;
        groundColour = vec4(ToneMap(ringLight.rgb + (1.0 - ringLight.a) * radiance), 1.0);
    }

    // (Premultiplied: coverage is mixed in display colour, as the target blends it)
    pixColour = mix(skyColour, groundColour, groundCover);
}

void main()
{
    ShadePlanet();
    // Otherwise the aurorae are screened over the display colour (Earth's stylised shading, or the
    // sky past the atmosphere), brightening it without clipping
    if (!auroraInRadiance && any(greaterThan(auroraLight, vec3(0.0))))
        pixColour.rgb += ToneMap(auroraLight) * max(vec3(1.0) - pixColour.rgb, 0.0);
    pixColour = DitherDisplay(pixColour * coverage); // Premultiplied
}
