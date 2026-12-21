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
layout(set = 0, binding = 6) uniform samplerCube orbitalNormalMap;
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 volumeRadiance;
layout(location = 1) out vec4 volumeTransmittance;

void main() {
    vec3 ray = normalize((shape.atmosphereRays * vec4(ndc, 1, 0)).xyz);
    vec3 rayDx = dFdx(ray), rayDy = dFdy(ray);
    float seaRadius = env.physical.x * env.physical.y;
    vec3 camera = shape.cameraShadow.xyz / seaRadius;
    vec2 ground = atmosphereSphere(camera, ray, 1.0);
    float end = max(ground.x, 0.0);
    for (int i = 0; i < 4; ++i) {
        vec3 radial = normalize(camera + ray * end);
        float height = textureLod(orbitalNormalMap, radial, 0).w;
        float radius = (params.terrain.x + params.terrain.y * max(height, shape.ocean.x)) / seaRadius;
        ground = atmosphereSphere(camera, ray, radius);
        end = max(ground.x, 0.0);
    }
    vec3 position = camera + ray * end;
    float footprintKm = max(length(dFdx(position)), length(dFdy(position))) * env.physical.x;
    volumeRadiance = vec4(0);
    volumeTransmittance = vec4(1, 1, 1, 0);
    if (ground.x <= 0 || ground.y <= 0) return;
    AtmosphereSample sampleValue = sampleEnvironment(camera, ray, end, rayDx, rayDy);
    float shadow = cloudSurfaceShadow(position, normalize(params.light.xyz), footprintKm);
    volumeRadiance = vec4(sampleValue.radiance, 2.0 + shadow);
    volumeTransmittance = vec4(sampleValue.transmittance, end);
}
