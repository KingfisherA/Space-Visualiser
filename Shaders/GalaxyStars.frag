#version 410
#extension GL_ARB_shading_language_420pack : require

#include "Galaxy.glsl"

layout(location = 0) in vec2 vCorner;
layout(location = 1) flat in vec3 vRadiance;
layout(location = 2) flat in vec3 vNebula;

// Added to the stars target (HDR)
layout(location = 0) out vec4 fragColour;

// Mirrors EXTENT_SIGMAS in GalaxyStars.vert
const float EXTENT_SIGMAS = 3.0;

void main()
{
    // A Gaussian, lowered to reach 0 at the quad's inscribed circle
    float r2 = dot(vCorner, vCorner) * EXTENT_SIGMAS * EXTENT_SIGMAS;
    float edge = exp(-0.5 * EXTENT_SIGMAS * EXTENT_SIGMAS);
    float profile = max(exp(-0.5 * r2) - edge, 0.0) / (1.0 - edge);
    vec3 light = vRadiance * profile;
    if (vNebula.x > 0.0)
    {
        // An H II region close enough to see: ragged clouds of hydrogen cut by dust, paler round the hot
        // young cluster in its middle
        vec2 at = vCorner * 0.16 + vNebula.yz;
        vec4 broad = textureLod(uGalaxyNoise, vec3(at, vNebula.y * 3.7), 0.0);
        vec4 fine = textureLod(uGalaxyNoise, vec3(at * 2.7 + 0.2 * (broad.xy - 0.5), vNebula.z * 5.1), 0.0);
        float r = length(vCorner);
        float cloud = smoothstep(0.2, 0.75, 0.62 * broad.r + 0.38 * fine.g + 0.32 - 0.75 * r) * (0.35 + 1.3 * fine.r);
        float dust = smoothstep(0.55, 0.75, 0.6 * broad.b + 0.4 * fine.b);
        float middle = exp(-30.0 * r * r);
        float luminance = dot(vRadiance, vec3(0.2126, 0.7152, 0.0722));
        vec3 shaped = vRadiance * cloud * (1.0 - 0.75 * dust) * 0.75 * (1.0 - smoothstep(0.7, 1.0, r));
        // The cluster: points of blue-white light
        vec2 cell = vCorner * 26.0 + vNebula.yz * 91.0;
        vec2 h = fract(sin(vec2(dot(floor(cell), vec2(127.1, 311.7)), dot(floor(cell), vec2(269.5, 183.3)))) * 43758.5453);
        float point = exp(-dot(fract(cell) - 0.2 - 0.6 * h, fract(cell) - 0.2 - 0.6 * h) * 40.0) * step(0.55, h.x);
        shaped += luminance * vec3(0.6, 0.85, 1.4) * (0.5 * middle * cloud + 3.0 * point * exp(-14.0 * r * r));
        light = mix(light, shaped, vNebula.x);
    }
    fragColour = vec4(light, 0.0);
}
