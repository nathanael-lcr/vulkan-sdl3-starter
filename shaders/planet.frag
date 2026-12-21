#version 450
#extension GL_GOOGLE_include_directive : require
layout(push_constant) uniform Parameters {
    mat4 viewProjection;
    vec4 terrain;
    vec4 fractal;
    vec4 light; // direction and ambient
    vec4 options; // wireframe and LOD colors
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
    vec4 water; // wavelength, normal strength, time, speed
    vec4 waterDetail; // distance, specular intensity, roughness, waves enabled
    vec4 climate; // temperature, moisture, altitude cooling, frequency
    vec4 biomes; // enabled, snow temperature, rock cosine, beach width
} shape;
#include "environment.glsl"
#include "atmosphere.glsl"
#include "clouds.glsl"
layout(set = 0, binding = 1) uniform sampler2DShadow shadowMap;
layout(set = 0, binding = 3) uniform sampler2D waterNormalMap;
layout(set = 0, binding = 6) uniform samplerCube orbitalNormalMap;
layout(set = 0, binding = 8) uniform sampler2D volumeRadianceMap;
layout(set = 0, binding = 9) uniform sampler2D volumeTransmittanceMap;
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in float heightValue;
layout(location = 2) flat in float patchLevel;
layout(location = 3) in vec3 surfaceNormal;
layout(location = 4) in float drainageValue;
layout(location = 5) flat in float provinceValue;
layout(location = 0) out vec4 outColor;
#include "surface.glsl"

vec3 lodColor(int level) {
    const vec3 colors[8] = vec3[](
        vec3(.35, .75, 1), vec3(.25, 1, .45), vec3(1, .85, .2), vec3(1, .45, .15),
        vec3(1, .25, .4), vec3(.85, .35, 1), vec3(.4, .5, 1), vec3(.25, 1, .9));
    return colors[level % 8];
}

float shadowVisibility(vec3 normal, vec3 light, vec3 position, vec2 depthGradient) {
    if (shape.cameraShadow.w <= 0.0) return 1.0;
    vec2 uv = position.xy;
    if (position.z <= 0.0 || position.z >= 1.0 ||
        any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return 1.0;
    float bias = shape.shadowSettings.x *
                 max(1.0, 2.0 * (1.0 - max(dot(normal, light), 0.0)));
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
    // Hardware comparison filtering also samples half a texel around each PCF tap.
    bias += 0.5 * dot(abs(depthGradient), texel);
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 offset = vec2(x, y) * texel;
            visibility += texture(shadowMap, vec3(uv + offset,
                position.z + dot(depthGradient, offset) - bias));
        }
    visibility /= 9.0;
    float edge = min(min(uv.x, uv.y), min(1.0 - uv.x, 1.0 - uv.y));
    return mix(1.0, visibility, shape.cameraShadow.w * smoothstep(0.0, 0.025, edge));
}

bool cachedVolume(float surfaceDistance, out vec3 radiance, out vec3 transmittance, out float shadow) {
    radiance = vec3(0);
    transmittance = vec3(0);
    shadow = 0;
    if (shape.shadowSettings.y <= 0) return false;
    ivec2 size = textureSize(volumeRadianceMap, 0);
    vec2 p = gl_FragCoord.xy / shape.shadowSettings.zw * vec2(size) - .5;
    ivec2 cell = ivec2(floor(p));
    vec2 f = fract(p);
    float total = 0;
    for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x) {
        ivec2 texel = clamp(cell + ivec2(x, y), ivec2(0), size - 1);
        vec4 r = texelFetch(volumeRadianceMap, texel, 0);
        vec4 t = texelFetch(volumeTransmittanceMap, texel, 0);
        float weight = (x == 0 ? 1 - f.x : f.x) * (y == 0 ? 1 - f.y : f.y) * step(1.5, r.a);
        weight /= 1 + abs(t.a - surfaceDistance) / max(.005, .02 * surfaceDistance);
        radiance += r.rgb * weight;
        transmittance += t.rgb * weight;
        shadow += clamp(r.a - 2, 0.0, 1.0) * weight;
        total += weight;
    }
    if (total <= 1e-6) return false;
    radiance /= total;
    transmittance /= total;
    shadow /= total;
    return true;
}

void main() {
    if (params.options.x > 0.5) {
        outColor = vec4(lodColor(int(patchLevel)), 1.0);
        return;
    }
    vec3 normal = normalize(surfaceNormal);
    vec4 projected = shape.lightViewProjection * vec4(worldPosition, 1.0);
    vec3 shadowPosition = projected.xyz / projected.w;
    shadowPosition.xy = shadowPosition.xy * .5 + .5;
    vec3 shadowDx = dFdx(shadowPosition), shadowDy = dFdy(shadowPosition);
    float determinant = shadowDx.x * shadowDy.y - shadowDx.y * shadowDy.x;
    vec2 shadowGradient = abs(determinant) > 1e-16 ?
        vec2(shadowDx.z * shadowDy.y - shadowDy.z * shadowDx.y,
             shadowDx.x * shadowDy.z - shadowDy.x * shadowDx.z) / determinant : vec2(0);
    vec3 radial = normalize(worldPosition);
    vec3 radialDx = dFdx(radial), radialDy = dFdy(radial);
    float seaRadius = env.physical.x * env.physical.y;
    vec3 camera = shape.cameraShadow.xyz / seaRadius;
    vec3 toSurface = worldPosition / seaRadius - camera;
    float distanceToSurface = length(toSurface);
    vec3 viewRay = toSurface / max(distanceToSurface, 1e-8);
    vec3 rayDx = dFdx(viewRay), rayDy = dFdy(viewRay);
    float cloudFootprintKm = max(length(dFdx(worldPosition)), length(dFdy(worldPosition))) / env.physical.y;
    vec3 volumeRadiance, volumeTransmittance;
    float volumeShadow;
    bool volumeCached = cachedVolume(distanceToSurface, volumeRadiance, volumeTransmittance, volumeShadow);
    vec3 waterCoordinates = worldPosition / shape.water.x;
    vec3 waterDx = dFdx(waterCoordinates), waterDy = dFdy(waterCoordinates);
    float groundHeight = heightValue;
    vec3 terrainNormal = normal;
    if (env.orbital.x > .5) {
        vec4 orbitalSample = textureGrad(orbitalNormalMap, radial, radialDx, radialDy);
        vec3 orbitalNormal = normalize(radial + orbitalSample.xyz * env.orbital.y);
        float distanceKm = distance(shape.cameraShadow.xyz, worldPosition) / env.physical.y;
        float blend = smoothstep(env.orbital.z, env.orbital.w, distanceKm);
        terrainNormal = normalize(mix(normal, orbitalNormal, blend));
        groundHeight = mix(groundHeight, orbitalSample.w, blend);
    }
    normal = terrainNormal;
    bool isWater = shape.ocean.y > .5 && groundHeight < shape.ocean.x;
    if (isWater) {
        float waves = shape.waterDetail.w * (1.0 - smoothstep(
            shape.waterDetail.x * 0.5, shape.waterDetail.x, distance(shape.cameraShadow.xyz, worldPosition)));
        normal = radial;
        if (waves * shape.water.y > 0.0001)
            normal = scrollingWaterNormal(radial, waterCoordinates, waterDx, waterDy, waves);
    }
    float elevation = groundHeight - shape.ocean.x;
    vec3 water = mix(vec3(.015, .18, .24), vec3(.005, .035, .12),
                     clamp(-elevation / max(shape.continents.z, 0.05), 0.0, 1.0));
    vec3 color = mix(vec3(.50, .43, .23), vec3(.10, .29, .10), smoothstep(0.0, 0.09, elevation));
    color = mix(color, vec3(.32, .29, .23), smoothstep(0.18, 0.42, elevation));
    color = mix(color, vec3(.88, .89, .85), smoothstep(0.45, 0.72, elevation));
    if (shape.biomes.x > 0.5)
        color = biomeColor(radial, normal, elevation);
    if (groundHeight < shape.ocean.x) {
        color = shape.ocean.y > 0.5 ? water : mix(vec3(.08, .10, .07), vec3(.28, .25, .16),
                                                  smoothstep(-0.45, 0.0, elevation));
    }
    if (params.options.w > 0.5 && shape.geomorphology.x > 0.5) {
        const vec3 provinces[9] = vec3[9](
            vec3(.02, .12, .32), vec3(.18, .62, .18), vec3(.55, .55, .57),
            vec3(.85, .72, .18), vec3(.9, .42, .12), vec3(.48, .75, .32),
            vec3(.58, .24, .72), vec3(.85, .12, .08), vec3(.48, .24, .09));
        color = provinces[clamp(int(provinceValue + 0.5), 0, 8)];
    }
    if (params.options.y > 0.5) color = lodColor(int(patchLevel));
    if (params.options.z > 0.5 && shape.geomorphology.x > 0.5)
        color = mix(color, vec3(0.05, 0.48, 1.0), 0.85 * smoothstep(1.5, 4.0, drainageValue));
    vec3 light = normalize(params.light.xyz);
    if (env.debug.x > 4.5) {
        outColor = vec4(normal * .5 + .5, 1.0);
        return;
    }
    float day = smoothstep(-0.02, 0.06, dot(radial, light));
    float diffuse = max(dot(normal, light), 0.0) * day;
    float visibility = diffuse > 0.0 ? shadowVisibility(normal, light, shadowPosition, shadowGradient) : 1.0;
    vec3 sunTransmittance = vec3(1.0);
    if (diffuse > 0.0) {
        float cloudShadow = volumeCached && shape.shadowSettings.y >= 1 ? volumeShadow :
            cloudSurfaceShadow(worldPosition / seaRadius, light, cloudFootprintKm);
        if (volumeCached && shape.shadowSettings.y < 1)
            cloudShadow = mix(cloudShadow, volumeShadow, shape.shadowSettings.y);
        visibility *= cloudShadow;
    }
    if (diffuse > 0.0)
        sunTransmittance = environmentSurfaceSunTransmittance(worldPosition / seaRadius, light);
    float sky = 0.55 + 0.45 * max(dot(normal, normalize(worldPosition)), 0.0);
    vec3 ambient = params.light.w * sky * mix(0.02, 1.0, day) * vec3(0.70, 0.80, 1.0);
    vec3 direct = (1.0 - params.light.w) * diffuse * visibility * vec3(1.0, 0.96, 0.87) * sunTransmittance;
    vec3 result = color * (ambient + direct);
    if (isWater && diffuse > 0.0) {
        vec3 viewDirection = normalize(shape.cameraShadow.xyz - worldPosition);
        vec3 halfSum = light + viewDirection;
        vec3 halfVector = halfSum / max(length(halfSum), 0.00001);
        float specular = waterHighlight(normal, light, viewDirection, halfVector, shape.waterDetail.z);
        result += vec3(1.0, 0.95, 0.83) * specular * visibility * day *
                  (1.0 - params.light.w) * shape.waterDetail.y * sunTransmittance;
    }
    if (distanceToSurface > 0.000001) {
        vec3 cachedResult = result * volumeTransmittance + volumeRadiance;
        if (volumeCached && shape.shadowSettings.y >= 1) result = cachedResult;
        else {
            result = mix(compositeEnvironment(result, camera, viewRay, distanceToSurface, rayDx, rayDy),
                         cachedResult, volumeCached ? shape.shadowSettings.y : 0);
        }
    }
    outColor = vec4(environmentToneMap(result), 1.0);
}
