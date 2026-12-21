#ifndef ENVIRONMENT_GLSL
#define ENVIRONMENT_GLSL
layout(std140, set = 0, binding = 4) uniform EnvironmentParameters {
    vec4 physical;
    vec4 scattering;
    vec4 clouds;
    vec4 cloudQuality;
    vec4 orbital;
    vec4 debug;
    vec4 cloudLayers[8];
    vec4 cloudMotion[8];
} env;
layout(set = 0, binding = 5) uniform sampler3D cloudNoiseMap;

float environmentRadiusKm() { return max(env.physical.x, 0.001); }
vec3 environmentToneMap(vec3 color) {
    vec3 mapped = vec3(1.0) - exp(-max(color, vec3(0.0)) * max(env.physical.w, 0.0));
    float luminance = dot(mapped, vec3(.2126, .7152, .0722));
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715)))) - .5;
    float srgbSlope = luminance <= .0031308 ? 1.0 / 12.92 : 2.27488 * pow(luminance, 7.0 / 12.0);
    return max(mapped + noise * (srgbSlope / 255.0) * smoothstep(0.0, .002, luminance), vec3(0.0));
}
#endif
