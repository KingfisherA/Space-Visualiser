// The galaxy's glow along a ray: the march shared by GalaxyGlow.frag (each pixel's ray) and
// GalaxyGlowSky.frag (each direction of a map of the sky, for a camera that stays put)
// Needs Frame.glsl and Galaxy.glsl first.

// The glow of the galaxy's unresolved stars and gas along the pixel's ray, dimmed by the dust in
// front of it. Steps are sized to the structure: short near the plane (where the disc, arms and dust
// are), longer away from it, and short near the camera.
const int MAX_STEPS = 256;
// A step changes the height by at most this fraction of the height (plus the young disc's scale height)
const float VERTICAL_STEP = 0.25;
// A step is at most this fraction of the distance from the camera, plus NEAR_STEP
const float DISTANCE_STEP = 0.1;
const float NEAR_STEP = 20.0;
const float MIN_STEP = 2.0;
// Steps are at most this fraction of the disc's radius
const float MAX_STEP_FRACTION = 1.0 / 60.0;
// The glow is drawn at half resolution: the companions are widened to its pixels
const float GLOW_PIXEL = 2.0;

// Interleaved gradient noise (Jimenez 2014): offsets each pixel's samples, trading banding for fine noise
float Dither(vec2 pixel)
{
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

// Octahedral maps of directions (Cigolle et al. 2014): the unit square [-1, 1]^2 to the sphere and
// back, with the galaxy's x axis (in its plane) as the pole, so the map's folds cross the bright disc
// only twice
vec2 SignNotZero(vec2 v)
{
    return vec2(v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0);
}

vec3 OctahedralDirection(vec2 e)
{
    vec3 v = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (v.z < 0.0)
        v.xy = (1.0 - abs(v.yx)) * SignNotZero(v.xy);
    v = normalize(v);
    return vec3(v.z, v.x, v.y);
}

vec2 OctahedralCoordinates(vec3 direction)
{
    vec3 v = vec3(direction.y, direction.z, direction.x);
    v /= abs(v.x) + abs(v.y) + abs(v.z);
    return v.z >= 0.0 ? v.xy : (1.0 - abs(v.yx)) * SignNotZero(v.xy);
}

// The light along a ray from `from` (relative to the galactic centre) in `direction`, its samples
// offset by `pixel`'s dither; `pixelAngle` widens the companions to the pixels drawn
vec3 GlowAlong(vec3 from, vec3 direction, vec2 pixel, float pixelAngle)
{
    vec3 companionsInFront, companionsBehind;
    CompanionLight(from, direction, pixelAngle, companionsInFront, companionsBehind);

    float tNear = 0.0, tFar = 1e30;
    if (!ClipToGalaxy(from, direction, GalaxyHalfThickness(), tNear, tFar))
        return companionsInFront + companionsBehind;

    float dither = fract(Dither(pixel) + uGalaxy.jitter.z * 0.61803399);
    vec3 light = vec3(0.0);
    vec3 transmittance = vec3(1.0);
    float t = tNear;
    for (int i = 0; i < MAX_STEPS; i++)
    {
        if (t >= tFar)
            break;
        vec3 at = from + direction * t;
        float y = at.y - WarpHeight(at.xz);
        float dt = VERTICAL_STEP * (abs(y) + uGalaxy.disc.z) / max(abs(direction.y), 1e-4);
        dt = clamp(min(dt, DISTANCE_STEP * t + NEAR_STEP), MIN_STEP, MAX_STEP_FRACTION * uGalaxy.centre.w);
        dt = min(dt, tFar - t);

        vec3 p = from + direction * (t + dither * dt);
        fineShown = FineShown((t + dither * dt) * pixelAngle);
        GalaxyPoint g = LocateInGalaxy(p);
        vec3 emission = GlowEmissionAt(p, g);
        float dust = abs(g.height) < DustHalfThickness() ? DustDensityAt(p, g) : 0.0;
        if (dust > 0.0)
            emission += DustScatteredLight(p, g, dust);
        vec3 depth = uGalaxy.dust.x * dust * dt * DUST_REDDENING;
        vec3 stepTransmittance = exp(-depth);
        // The light given off along the step, dimmed by the dust in front of it within the step:
        // (1 - e^-depth) / depth, which tends to 1 as the depth does
        vec3 selfShadow = mix(vec3(1.0), (1.0 - stepTransmittance) / max(depth, vec3(1e-6)), step(vec3(1e-4), depth));
        light += transmittance * emission * dt * selfShadow;
        transmittance *= stepTransmittance;
        if (max(transmittance.r, max(transmittance.g, transmittance.b)) < 1e-3)
            break;
        t += dt;
    }
    return light + companionsInFront + companionsBehind * transmittance;
}
