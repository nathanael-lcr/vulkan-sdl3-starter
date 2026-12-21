#version 450
layout(push_constant) uniform Parameters {
    mat4 viewProjection;
    vec4 terrain;  // radius, amplitude, frequency, seed
    vec4 fractal;  // octaves, lacunarity, persistence, skirt depth
    vec4 light;
    vec4 options;
} params;
layout(std140, set = 0, binding = 0) uniform ShapeParameters {
    vec4 continents; // frequency, offset, ocean depth, detail strength
    vec4 mountains;  // frequency, strength, mask frequency, abundance
    vec4 ocean;      // sea level, enabled, erosion strength, continent strength
    vec4 fine;       // frequency, strength, persistence, octaves
    vec4 layerFractal; // fine lacunarity, mountain octaves, lacunarity, persistence
    vec4 coast;      // frequency, strength, octaves, mountain falloff
    mat4 lightViewProjection;
    vec4 cameraShadow;
    vec4 shadowSettings;
    vec4 geomorphology; // enabled, stage, width, height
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
struct GeomorphCell { vec4 first; vec4 second; };
layout(std430, set = 0, binding = 2) readonly buffer Geomorphology {
    GeomorphCell cells[];
} geology;

layout(location = 0) in vec3 grid; // patch UV and skirt flag
layout(location = 1) in vec4 patchData; // face, u, v, width
layout(location = 2) in float level;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out float heightValue;
layout(location = 2) flat out float patchLevel;
layout(location = 3) out vec3 surfaceNormal;
layout(location = 4) out float drainageValue;
layout(location = 5) flat out float provinceValue;

const mat3 noiseRotation = mat3(0.36, 0.8, -0.48,
                                -0.48, 0.6, 0.64,
                                0.8, 0.0, 0.6);

float hash3(vec3 p) {
    uvec3 n = uvec3(ivec3(p));
    uint h = n.x * 0x8da6b343u ^ n.y * 0xd8163841u ^ n.z * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return float(h >> 8) * (1.0 / 16777215.0);
}

vec4 noise3(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    vec3 s = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec3 ds = 30.0 * f * f * (f - 1.0) * (f - 1.0);
    float n000 = hash3(i);
    float n100 = hash3(i + vec3(1, 0, 0));
    float n010 = hash3(i + vec3(0, 1, 0));
    float n110 = hash3(i + vec3(1, 1, 0));
    float n001 = hash3(i + vec3(0, 0, 1));
    float n101 = hash3(i + vec3(1, 0, 1));
    float n011 = hash3(i + vec3(0, 1, 1));
    float n111 = hash3(i + vec3(1, 1, 1));
    float a = mix(n000, n100, s.x);
    float b = mix(n010, n110, s.x);
    float c = mix(n001, n101, s.x);
    float d = mix(n011, n111, s.x);
    float value = mix(mix(a, b, s.y), mix(c, d, s.y), s.z);
    vec3 gradient = vec3(
        mix(mix(n100 - n000, n110 - n010, s.y),
            mix(n101 - n001, n111 - n011, s.y), s.z) * ds.x,
        mix(b - a, d - c, s.z) * ds.y,
        (mix(c, d, s.y) - mix(a, b, s.y)) * ds.z);
    return vec4(value * 2.0 - 1.0, gradient * 2.0);
}

struct NoiseDerivatives {
    float value;
    vec3 gradient;
    mat3 hessian;
};

NoiseDerivatives noiseDerivatives(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    vec3 s = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec3 ds = 30.0 * f * f * (f - 1.0) * (f - 1.0);
    vec3 dds = 60.0 * f * (2.0 * f * f - 3.0 * f + 1.0);
    float n000 = hash3(i), n100 = hash3(i + vec3(1, 0, 0));
    float n010 = hash3(i + vec3(0, 1, 0)), n110 = hash3(i + vec3(1, 1, 0));
    float n001 = hash3(i + vec3(0, 0, 1)), n101 = hash3(i + vec3(1, 0, 1));
    float n011 = hash3(i + vec3(0, 1, 1)), n111 = hash3(i + vec3(1, 1, 1));
    float a = mix(n000, n100, s.x), b = mix(n010, n110, s.x);
    float c = mix(n001, n101, s.x), d = mix(n011, n111, s.x);
    float lower = mix(a, b, s.y), upper = mix(c, d, s.y);
    float dx0 = mix(n100 - n000, n110 - n010, s.y);
    float dx1 = mix(n101 - n001, n111 - n011, s.y);
    float dx = mix(dx0, dx1, s.z), dy = mix(b - a, d - c, s.z), dz = upper - lower;
    float xy = mix(n110 - n010 - n100 + n000,
                   n111 - n011 - n101 + n001, s.z) * ds.x * ds.y;
    float xz = (dx1 - dx0) * ds.x * ds.z;
    float yz = (d - c - b + a) * ds.y * ds.z;
    return NoiseDerivatives(2.0 * mix(lower, upper, s.z) - 1.0,
        2.0 * vec3(dx * ds.x, dy * ds.y, dz * ds.z),
        2.0 * mat3(dx * dds.x, xy, xz, xy, dy * dds.y, yz, xz, yz, dz * dds.z));
}

vec3 cubeDirection(int face, vec2 uv) {
    if (face == 0) return normalize(vec3(1, uv));
    if (face == 1) return normalize(vec3(-1, uv));
    if (face == 2) return normalize(vec3(uv.x, 1, uv.y));
    if (face == 3) return normalize(vec3(uv.x, -1, uv.y));
    if (face == 4) return normalize(vec3(uv, 1));
    return normalize(vec3(uv, -1));
}

vec4 fractalNoise(vec3 direction, float baseFrequency, vec3 offset, int octaves,
                  float lacunarity, float persistence, bool ridged) {
    vec3 p = direction * baseFrequency + offset;
    float value = 0.0, weight = 1.0, totalWeight = 0.0, frequency = baseFrequency;
    vec3 gradient = vec3(0);
    mat3 orientation = mat3(1);
    for (int i = 0; i < octaves; ++i) {
        vec4 sampleValue = noise3(p);
        if (ridged) {
            float ridge = 1.0 - abs(sampleValue.x);
            sampleValue.yzw *= -2.0 * ridge * sign(sampleValue.x);
            sampleValue.x = ridge * ridge;
        }
        value += sampleValue.x * weight;
        gradient += transpose(orientation) * sampleValue.yzw * weight * frequency;
        totalWeight += weight;
        p = noiseRotation * p * lacunarity;
        orientation = noiseRotation * orientation;
        frequency *= lacunarity;
        weight *= persistence;
    }
    return vec4(value, gradient) / totalWeight;
}

vec4 erodedDetail(vec3 direction, vec3 seed) {
    int octaves = int(params.fractal.x);
    if (shape.ocean.z <= 0.0 || octaves <= 1)
        return fractalNoise(direction, params.terrain.z, seed, octaves, params.fractal.y, params.fractal.z, false);
    vec3 p = direction * params.terrain.z + seed;
    NoiseDerivatives first = noiseDerivatives(p);
    float value = first.value, weight = 1.0, totalWeight = 1.0;
    float frequency = params.terrain.z;
    vec3 gradient = first.gradient * frequency;
    mat3 orientation = mat3(1);
    for (int i = 1; i < octaves; ++i) {
        p = noiseRotation * p * params.fractal.y;
        orientation = noiseRotation * orientation;
        frequency *= params.fractal.y;
        weight *= params.fractal.z;
        vec4 sampleValue = noise3(p);
        value += sampleValue.x * weight;
        gradient += transpose(orientation) * sampleValue.yzw * weight * frequency;
        totalWeight += weight;
    }
    vec4 detail = vec4(value, gradient) / totalWeight;
    vec3 slope = first.gradient - direction * dot(direction, first.gradient);
    float attenuation = 1.0 / (1.0 + shape.ocean.z * dot(slope, slope));
    vec3 slopeGradient = 2.0 * (params.terrain.z * first.hessian * slope -
                                slope * dot(direction, first.gradient));
    vec3 attenuationGradient = -shape.ocean.z * attenuation * attenuation * slopeGradient;
    vec4 coarse = vec4(first.value, first.gradient * params.terrain.z) / totalWeight;
    vec4 fine = detail - coarse;
    return vec4(coarse.x + attenuation * fine.x,
                coarse.yzw + attenuation * fine.yzw + fine.x * attenuationGradient);
}

vec2 smoothValue(float low, float high, float value) {
    float t = clamp((value - low) / (high - low), 0.0, 1.0);
    float derivative = (t > 0.0 && t < 1.0) ? 6.0 * t * (1.0 - t) / (high - low) : 0.0;
    return vec2(t * t * (3.0 - 2.0 * t), derivative);
}

vec2 limitHeight(float value) {
    float magnitude = abs(value);
    if (magnitude <= 0.75) return vec2(value, 1.0);
    float scale = 1.0 + 4.0 * (magnitude - 0.75);
    return vec2(sign(value) * (1.0 - 0.25 / scale), 1.0 / (scale * scale));
}

float geologicalCell(ivec2 cell, int stage) {
    int width = int(shape.geomorphology.z), height = int(shape.geomorphology.w);
    if (cell.y < 0) { cell.y = -1 - cell.y; cell.x += width / 2; }
    if (cell.y >= height) { cell.y = 2 * height - 1 - cell.y; cell.x += width / 2; }
    cell.x = (cell.x % width + width) % width;
    GeomorphCell sampleValue = geology.cells[cell.y * width + cell.x];
    return stage < 4 ? sampleValue.first[stage] : sampleValue.second[stage - 4];
}

float geologicalHeight(vec3 d, int stage) {
    const float pi = 3.14159265358979323846;
    d = normalize(d);
    float longitude = abs(d.x) + abs(d.z) < 1e-8 ? 0.0 : atan(d.z, d.x);
    vec2 position = vec2(longitude / (2.0 * pi) + 0.5,
                         asin(clamp(d.y, -1.0, 1.0)) / pi + 0.5)
                    * shape.geomorphology.zw - 0.5;
    ivec2 cell = ivec2(floor(position));
    vec2 f = fract(position);
    float result = mix(mix(geologicalCell(cell, stage), geologicalCell(cell + ivec2(1, 0), stage), f.x),
                       mix(geologicalCell(cell + ivec2(0, 1), stage),
                           geologicalCell(cell + ivec2(1, 1), stage), f.x), f.y);
    int width = int(shape.geomorphology.z), height = int(shape.geomorphology.w);
    if (position.y < 0.0 || position.y > float(height - 1)) {
        int row = position.y < 0.0 ? 0 : height - 1;
        float distanceFromRow = position.y < 0.0 ? -position.y : position.y - float(height - 1);
        float pole = (geologicalCell(ivec2(0, row), stage) +
                      geologicalCell(ivec2(width / 4, row), stage) +
                      geologicalCell(ivec2(width / 2, row), stage) +
                      geologicalCell(ivec2(3 * width / 4, row), stage)) * 0.25;
        result = mix(result, pole, clamp(distanceFromRow * 2.0, 0.0, 1.0));
    }
    return result;
}

vec4 geologicalFineNoise(vec3 direction) {
    vec3 p = direction * shape.geologicalFine.y + vec3(params.terrain.w) + vec3(73.2, 9.6, 21.7);
    mat3 orientation = mat3(1), derivativeMatrix = mat3(0);
    vec3 derivatives = vec3(0), gradient = vec3(0);
    float value = 0.0, weight = 1.0, total = 0.0, frequency = shape.geologicalFine.y;
    for (int i = 0; i < int(shape.geologicalFineExtra.x); ++i) {
        float visible = 1.0 - smoothstep(0.7 * shape.geologicalFineExtra.z,
                                          shape.geologicalFineExtra.z, frequency);
        if (visible > 0.0) {
            NoiseDerivatives n = noiseDerivatives(p);
            vec3 dn = transpose(orientation) * n.gradient;
            derivatives += dn * visible;
            derivativeMatrix += transpose(orientation) * n.hessian * orientation * frequency * visible;
            float factor = 1.0 / (1.0 + shape.geologicalFineExtra.y * dot(derivatives, derivatives));
            vec3 factorGradient = -2.0 * shape.geologicalFineExtra.y * factor * factor *
                                  transpose(derivativeMatrix) * derivatives;
            value += weight * visible * n.value * factor;
            gradient += weight * visible * (frequency * dn * factor + n.value * factorGradient);
        }
        total += weight;
        p = noiseRotation * p * shape.geologicalFine.z;
        orientation = noiseRotation * orientation;
        frequency *= shape.geologicalFine.z;
        weight *= shape.geologicalFine.w;
    }
    return vec4(value, gradient) / total;
}

void main() {
    vec2 uv = patchData.yz + grid.xy * patchData.w;
    vec3 direction = cubeDirection(int(patchData.x + 0.5), uv);
    drainageValue = 0.0;
    provinceValue = 0.0;
    if (shape.geomorphology.x > 0.5) {
        int stage = int(shape.geomorphology.y);
        float ground = geologicalHeight(direction, stage);
        if (params.options.z > 0.5) drainageValue = geologicalHeight(direction, 6);
        if (params.options.w > 0.5) {
            const float pi = 3.14159265358979323846;
            float longitude = abs(direction.x) + abs(direction.z) < 1e-8 ? 0.0 : atan(direction.z, direction.x);
            ivec2 cell = ivec2(floor(vec2(longitude / (2.0 * pi) + 0.5,
                                           asin(clamp(direction.y, -1.0, 1.0)) / pi + 0.5) *
                                      shape.geomorphology.zw));
            cell.y = clamp(cell.y, 0, int(shape.geomorphology.w) - 1);
            provinceValue = geologicalCell(cell, 7);
        }
        vec3 axis = abs(direction.y) > 0.99 ? vec3(1, 0, 0) : vec3(0, 1, 0);
        vec3 tangent = normalize(cross(axis, direction));
        vec3 bitangent = cross(direction, tangent);
        float stepSize = 3.14159265358979323846 / shape.geomorphology.z;
        float aPlus = geologicalHeight(direction + stepSize * tangent, stage);
        float aMinus = geologicalHeight(direction - stepSize * tangent, stage);
        float bPlus = geologicalHeight(direction + stepSize * bitangent, stage);
        float bMinus = geologicalHeight(direction - stepSize * bitangent, stage);
        float da = (aPlus - aMinus) / (2.0 * stepSize);
        float db = (bPlus - bMinus) / (2.0 * stepSize);
        vec3 gradient = tangent * da + bitangent * db;
        vec3 coarseGradient = gradient;
        if (stage == 3 && shape.geologicalFine.x > 0.0) {
            float slope = length(gradient) * params.terrain.y / params.terrain.x;
            float morphology = 0.3 + 0.7 * smoothstep(0.02, 0.3, slope);
            vec2 land = smoothValue(shape.ocean.x, shape.ocean.x + 0.08, ground);
            float bound = 1.0 - abs(ground);
            vec4 detail = geologicalFineNoise(direction);
            float scale = shape.geologicalFine.x * morphology;
            gradient += scale * (land.x * bound * detail.yzw +
                        detail.x * (land.y * bound - land.x * sign(ground)) * gradient);
            ground += scale * land.x * bound * detail.x;
        }
        float height = ground;
        if (shape.ocean.y > 0.5 && ground < shape.ocean.x) {
            height = shape.ocean.x;
            gradient = vec3(0);
        } else if (shape.ocean.y > 0.5) {
            aPlus = max(aPlus, shape.ocean.x); aMinus = max(aMinus, shape.ocean.x);
            bPlus = max(bPlus, shape.ocean.x); bMinus = max(bMinus, shape.ocean.x);
            gradient += tangent * ((aPlus - aMinus) / (2.0 * stepSize)) +
                        bitangent * ((bPlus - bMinus) / (2.0 * stepSize)) - coarseGradient;
        }
        gradient -= direction * dot(direction, gradient);
        surfaceNormal = normalize(direction - params.terrain.y * gradient /
                                  (params.terrain.x + params.terrain.y * height));
        float skirtDepth = min(params.fractal.w, params.terrain.x * patchData.w * 0.5);
        worldPosition = direction * (params.terrain.x + params.terrain.y * height - grid.z * skirtDepth);
        heightValue = ground;
        patchLevel = level;
        gl_Position = params.viewProjection * vec4(worldPosition, 1.0);
        return;
    }
    vec3 seed = vec3(params.terrain.w);
    // Keep the height calculation in sync with terrain_height.hpp.
    vec4 continent = fractalNoise(direction, shape.continents.x,
        seed + vec3(11.3, 27.1, 3.9), 3, params.fractal.y, params.fractal.z, false);
    continent.x += shape.continents.y;
    if (shape.coast.y > 0.0) {
        vec2 provisional = limitHeight(continent.x);
        vec2 floorMask = smoothValue(-shape.continents.z - 0.06,
                                      -shape.continents.z + 0.06, provisional.x);
        float base = -shape.continents.z + (provisional.x + shape.continents.z) * floorMask.x;
        vec3 baseGradient = continent.yzw * provisional.y *
            (floorMask.x + (provisional.x + shape.continents.z) * floorMask.y);
        float distanceFromSea = shape.ocean.w * base - shape.ocean.x;
        vec2 coastMask = smoothValue(0.05, 0.35, abs(distanceFromSea));
        if (coastMask.x < 1.0) {
            vec4 coast = fractalNoise(direction, shape.coast.x, seed + vec3(57.1, 34.8, 6.2),
                                      int(shape.coast.z), params.fractal.y, params.fractal.z, false);
            float blend = 1.0 - coastMask.x;
            vec3 blendGradient = -coastMask.y * sign(distanceFromSea) * shape.ocean.w * baseGradient;
            continent.yzw += shape.coast.y * (coast.yzw * blend + coast.x * blendGradient);
            continent.x += shape.coast.y * coast.x * blend;
        }
    }
    vec2 limitedContinent = limitHeight(continent.x);
    continent = vec4(limitedContinent.x, continent.yzw * limitedContinent.y);
    vec2 floorBlend = smoothValue(-shape.continents.z - 0.06,
                                   -shape.continents.z + 0.06, continent.x);
    float base = -shape.continents.z + (continent.x + shape.continents.z) * floorBlend.x;
    vec3 baseGradient = continent.yzw * (floorBlend.x + (continent.x + shape.continents.z) * floorBlend.y);
    vec2 land = smoothValue(shape.ocean.x - 0.05, shape.ocean.x + 0.1, base);
    vec3 landGradient = baseGradient * land.y;
    vec2 mask = vec2(0);
    vec3 maskGradient = vec3(0);
    vec4 mountains = vec4(0);
    if (land.x > 0.0 && shape.mountains.y > 0.0 && shape.mountains.w > 0.0) {
        vec4 maskNoise = noise3(direction * shape.mountains.z + seed + vec3(19.31, 7.77, 3.55));
        float threshold = 1.0 - (2.0 + shape.coast.w) * shape.mountains.w;
        mask = smoothValue(threshold, threshold + shape.coast.w, maskNoise.x);
        maskGradient = maskNoise.yzw * shape.mountains.z * mask.y;
        if (mask.x > 0.0) {
            mountains = fractalNoise(direction, shape.mountains.x,
                seed + vec3(37.4, 12.6, 51.2), int(shape.layerFractal.y),
                shape.layerFractal.z, shape.layerFractal.w, true);
        }
    }
    vec4 detail = vec4(0);
    if (shape.continents.w > 0.0)
        detail = erodedDetail(direction, seed);
    vec4 fine = vec4(0);
    if (shape.fine.y > 0.0)
        fine = fractalNoise(direction, shape.fine.x, seed + vec3(73.2, 9.6, 21.7),
                            int(shape.fine.w), shape.layerFractal.x, shape.fine.z, false) * shape.fine.y;
    float ground = shape.ocean.w * base + shape.continents.w * detail.x * (0.2 + 0.8 * land.x) +
                   shape.mountains.y * mountains.x * mask.x * land.x + fine.x;
    vec3 gradient = shape.ocean.w * baseGradient + fine.yzw +
        shape.continents.w * (detail.yzw * (0.2 + 0.8 * land.x) + 0.8 * detail.x * landGradient) +
        shape.mountains.y * (mountains.yzw * mask.x * land.x +
            mountains.x * (maskGradient * land.x + mask.x * landGradient));
    vec2 limitedGround = limitHeight(ground);
    ground = limitedGround.x;
    gradient *= limitedGround.y;
    float height = ground;
    if (shape.ocean.y > 0.5 && ground < shape.ocean.x) {
        height = shape.ocean.x;
        gradient = vec3(0);
    }
    vec3 tangentGradient = gradient - direction * dot(direction, gradient);
    surfaceNormal = normalize(direction - params.terrain.y * tangentGradient /
                              (params.terrain.x + params.terrain.y * height));
    float skirtDepth = min(params.fractal.w, params.terrain.x * patchData.w * 0.5);
    worldPosition = direction * (params.terrain.x + params.terrain.y * height -
                                 grid.z * skirtDepth);
    heightValue = ground;
    patchLevel = level;
    gl_Position = params.viewProjection * vec4(worldPosition, 1.0);
}
