#version 410
#extension GL_ARB_shading_language_420pack : require

#include "JupiterClouds.glsl"

// Jupiter's clouds, coloured: a display image, as its photographed map is, with the clouds' height
// in alpha

layout(set = 1, binding = 0) uniform sampler2D uClouds;

layout(location = 0) out vec4 outColour;

const float DECKS = 0.25; // How strongly the layers of cloud show
const vec3 CREAM = vec3(0.96, 0.95, 0.88);  // The highest clouds
const vec3 POLAR_DARK = vec3(0.25, 0.37, 0.54);
const vec3 POLAR_BRIGHT = vec3(0.43, 0.55, 0.69);
const vec3 POLAR_CREAM = vec3(0.74, 0.80, 0.85);
const vec3 RED = vec3(0.90, 0.53, 0.29);    // The Great Red Spot
const vec3 WHITE = vec3(0.99, 0.965, 0.92); // The ovals
const vec3 BLUE = vec3(0.55, 0.62, 0.66);   // The clearings
const vec3 BROWN = vec3(0.62, 0.46, 0.33);  // The barges

void main()
{
    vec2 uv = gl_FragCoord.xy * uStep.size.xy;
    vec4 clouds = textureLod(uClouds, uv, 0.0);

    int i;
    float f;
    TableIndex(clouds.x, i, f);
    vec3 dark = mix(uTables.dark[i].rgb, uTables.dark[i + 1].rgb, f);
    vec3 bright = mix(uTables.bright[i].rgb, uTables.bright[i + 1].rgb, f);
    // The poles are blue, as Juno sees them (Cassini's map, of a low view through their haze, greyer)
    float polar = smoothstep(radians(47.0), radians(68.0), abs(clouds.x));
    // (Whatever clouds the eddies have mixed in, their haze is over them)
    polar = max(polar, 0.95 * smoothstep(radians(56.0), radians(71.0), abs(0.5 - uv.y) * PI));
    dark = mix(dark, POLAR_DARK, 0.85 * polar);
    bright = mix(bright, POLAR_BRIGHT, 0.8 * polar);
    // The belts' ochre is richer than their averages, which mix in the pale clouds between
    float belts = 1.0 - smoothstep(18.0, 24.0, abs(degrees(clouds.x)));
    dark = max(mix(vec3(dot(dark, vec3(0.3, 0.59, 0.11))), dark, 1.0 + 0.35 * belts), vec3(0.0));
    // The darkest and brightest clouds are past the tables' averages: the belts' deeper and redder,
    // the highest cream
    float brightness = 0.5 + 3.4 * (clouds.w - 0.5);
    // The decks show as fine lines, light and dark, along the folds they are drawn out into
    float decks = sin(2.0 * PI * (0.6 * degrees(clouds.x) + 3.5 * clouds.w)) + 0.4 * sin(2.0 * PI * (1.5 * degrees(clouds.x) - 7.5 * clouds.w));
    brightness += DECKS * decks;
    vec3 colour = mix(dark, bright, clamp(brightness, 0.0, 1.0));
    // (Between the equator's jets, blue-grey instead)
    vec3 deep = mix(dark * dark * vec3(1.0, 0.95, 0.85), vec3(0.66, 0.70, 0.74), exp(-pow(degrees(clouds.x) / 7.5, 4.0)));
    colour = mix(colour, mix(deep, 1.25 * dark * dark, polar), 0.75 * smoothstep(0.2, -1.1, brightness));
    colour = mix(colour, mix(CREAM, POLAR_CREAM, polar), 0.85 * smoothstep(0.8, 2.1, brightness));

    // The streaks show through the tints
    float streak = clamp(1.0 + 0.2 * (brightness - 0.5), 0.75, 1.2);
    colour = mix(colour, RED * streak, 0.92 * smoothstep(0.05, 0.85, clouds.y));
    colour = mix(colour, WHITE * (0.6 + 0.4 * streak), 0.85 * smoothstep(0.03, 0.95, -clouds.y));
    colour = mix(colour, BLUE * streak, 0.8 * smoothstep(0.08, 0.9, clouds.z));
    colour = mix(colour, BROWN * streak, 0.75 * smoothstep(0.08, 0.9, -clouds.z));

    float height = clamp(0.5 + 0.3 * (brightness - 0.5) - 0.3 * abs(clouds.z) + 0.25 * abs(clouds.y), 0.0, 1.0);
    outColour = vec4(clamp(colour, 0.0, 1.0), height);
}
