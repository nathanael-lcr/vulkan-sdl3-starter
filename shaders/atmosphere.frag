#version 450
#extension GL_GOOGLE_include_directive : require
layout(push_constant) uniform Parameters {
    mat4 viewProjection;
    vec4 terrain;
    vec4 fractal;
    vec4 light;
    vec4 options;
} params;
layout(std140, set = 0, binding = 0) uniform ShapeParameters {
    vec4 continents;
    vec4 mountains;
    vec4 ocean;
    vec4 fine;
    vec4 layerFractal;
    vec4 coast;
    mat4 lightViewProjection;
    vec4 cameraShadow;
    vec4 shadowSettings;
    vec4 geomorphology;
    mat4 atmosphereRays;
    vec4 atmosphere;
    vec4 atmosphereDetail;
    vec4 geologicalFine;
    vec4 geologicalFineExtra;
    vec4 water;
    vec4 waterDetail;
    vec4 climate;
    vec4 biomes;
} shape;
#include "environment.glsl"
#include "atmosphere.glsl"
#include "clouds.glsl"
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 ray = normalize((shape.atmosphereRays * vec4(ndc, 1.0, 0.0)).xyz);
    vec3 rayDx = dFdx(ray), rayDy = dFdy(ray);
    vec3 light = normalize(params.light.xyz);
    float angle = length(cross(ray, light));
    float edge = max(fwidth(angle), 0.00001);
    float radiusWorld = max(env.physical.x * env.physical.y, 0.0001);
    vec3 camera = shape.cameraShadow.xyz / radiusWorld;
    vec2 ground = atmosphereSphere(camera, ray, 1.0);
    if (ground.x > 0.000001) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    float disk = dot(ray, light) > 0.0
        ? 1.0 - smoothstep(0.00465 - edge, 0.00465 + edge, angle) : 0.0;
    vec3 color = disk * vec3(1.0, 0.97, 0.90) * max(shape.atmosphereDetail.z, 0.0);
    color = compositeEnvironment(color, camera, ray, 1e20, rayDx, rayDy);
    outColor = vec4(environmentToneMap(color), 1.0);
}
