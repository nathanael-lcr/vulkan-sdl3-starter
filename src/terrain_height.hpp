#pragma once

#include "geomorphology.hpp"
#include "terrain_noise.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace terrain {

struct HeightSettings {
    float frequency = 3.25f;
    float seed = 1.37f;
    int octaves = 9;
    float lacunarity = 2.0f;
    float persistence = 0.5f;
    float continentFrequency = 1.6f;
    float continentOffset = 0.0f;
    float oceanDepth = 0.65f;
    float detailStrength = 0.18f;
    float mountainFrequency = 12.0f;
    float mountainStrength = 0.45f;
    float mountainMaskFrequency = 2.3f;
    float mountainAbundance = (1.0f - 0.05f) / 2.25f;
    float seaLevel = 0.0f;
    bool oceanEnabled = true;
    float erosion = 1.5f;
    float continentStrength = 1.0f;
    float fineFrequency = 128.0f;
    float fineStrength = 0.035f;
    float finePersistence = 0.7f;
    int fineOctaves = 4;
    float fineLacunarity = 2.0f;
    int mountainOctaves = 3;
    float mountainLacunarity = 2.0f;
    float mountainPersistence = 0.5f;
    float coastFrequency = 12.0f;
    float coastStrength = 0.12f;
    int coastOctaves = 3;
    float mountainFalloff = 0.5f;
    const geomorphology::Terrain* geomorphology = nullptr;
    int geomorphologyStage = 3;
    float geologicalFineStrength = 0.0f;
    float geologicalFineFrequency = 256.0f;
    float geologicalFinePersistence = 0.5f;
    float geologicalFineLacunarity = 2.0f;
    int geologicalFineOctaves = 6;
    float geologicalFineErosion = 0.25f;
    float geologicalHeightScale = 0.1f;
    float geologicalFineMaxFrequency = 10000000.0f;
};

struct NoiseDerivatives {
    float value;
    glm::vec3 gradient;
    glm::mat3 hessian;
};

inline NoiseDerivatives noiseDerivatives(const glm::vec3& p) {
    const glm::vec3 cell = glm::floor(p), f = p - cell;
    const glm::vec3 s = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
    const glm::vec3 ds = 30.0f * f * f * (f - 1.0f) * (f - 1.0f);
    const glm::vec3 dds = 60.0f * f * (2.0f * f * f - 3.0f * f + 1.0f);
    const int x = static_cast<int>(cell.x), y = static_cast<int>(cell.y), z = static_cast<int>(cell.z);
    const float n000 = hashCell(x, y, z), n100 = hashCell(x + 1, y, z);
    const float n010 = hashCell(x, y + 1, z), n110 = hashCell(x + 1, y + 1, z);
    const float n001 = hashCell(x, y, z + 1), n101 = hashCell(x + 1, y, z + 1);
    const float n011 = hashCell(x, y + 1, z + 1), n111 = hashCell(x + 1, y + 1, z + 1);
    const auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
    const float a = mix(n000, n100, s.x), b = mix(n010, n110, s.x);
    const float c = mix(n001, n101, s.x), d = mix(n011, n111, s.x);
    const float lower = mix(a, b, s.y), upper = mix(c, d, s.y);
    const float dx0 = mix(n100 - n000, n110 - n010, s.y);
    const float dx1 = mix(n101 - n001, n111 - n011, s.y);
    const float dx = mix(dx0, dx1, s.z), dy = mix(b - a, d - c, s.z), dz = upper - lower;
    const float xy = mix(n110 - n010 - n100 + n000,
                         n111 - n011 - n101 + n001, s.z) * ds.x * ds.y;
    const float xz = (dx1 - dx0) * ds.x * ds.z;
    const float yz = (d - c - b + a) * ds.y * ds.z;
    return {2.0f * mix(lower, upper, s.z) - 1.0f,
            2.0f * glm::vec3(dx * ds.x, dy * ds.y, dz * ds.z),
            2.0f * glm::mat3(dx * dds.x, xy, xz, xy, dy * dds.y, yz, xz, yz, dz * dds.z)};
}

inline float fractalNoise(const glm::vec3& direction, float frequency, const glm::vec3& offset,
                          int octaves, float lacunarity, float persistence, bool ridged = false) {
    const glm::mat3 rotation(0.36f, 0.8f, -0.48f,
                             -0.48f, 0.6f, 0.64f,
                             0.8f, 0.0f, 0.6f);
    glm::vec3 p = direction * frequency + offset;
    float value = 0.0f, weight = 1.0f, totalWeight = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        float sample = noise(p);
        if (ridged) {
            sample = 1.0f - std::abs(sample);
            sample *= sample;
        }
        value += sample * weight;
        totalWeight += weight;
        p = rotation * p * lacunarity;
        weight *= persistence;
    }
    return value / totalWeight;
}

inline float smooth(float low, float high, float value) {
    const float t = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float fineDetailVisibility(float altitude, float radius) {
    const float nearDistance = std::max(100.0f, radius * 0.03f);
    const float farDistance = std::max(nearDistance + 100.0f, radius * 0.3f);
    return 1.0f - smooth(nearDistance, farDistance, altitude);
}

inline float limitHeight(float value) {
    const float magnitude = std::abs(value);
    if (magnitude <= 0.75f) return value;
    return std::copysign(1.0f - 0.25f / (1.0f + 4.0f * (magnitude - 0.75f)), value);
}

inline float mountainMask(float value, float abundance, float falloff) {
    const float threshold = 1.0f - (2.0f + falloff) * abundance;
    return smooth(threshold, threshold + falloff, value);
}

inline float erodedDetail(const glm::vec3& direction, const HeightSettings& s) {
    const glm::vec3 seed(s.seed);
    const float detail = fractalNoise(direction, s.frequency, seed, s.octaves,
                                      s.lacunarity, s.persistence);
    const NoiseDerivatives first = noiseDerivatives(direction * s.frequency + seed);
    const glm::vec3 slope = first.gradient - direction * glm::dot(direction, first.gradient);
    const float attenuation = 1.0f / (1.0f + s.erosion * glm::dot(slope, slope));
    float weight = 1.0f, totalWeight = 0.0f;
    for (int i = 0; i < s.octaves; ++i) {
        totalWeight += weight;
        weight *= s.persistence;
    }
    const float coarse = first.value / totalWeight;
    return coarse + attenuation * (detail - coarse);
}

inline float continentHeight(const glm::vec3& direction, const HeightSettings& s) {
    const glm::vec3 seed(s.seed);
    float continent = fractalNoise(direction, s.continentFrequency,
        seed + glm::vec3(11.3f, 27.1f, 3.9f), 3, s.lacunarity, s.persistence) + s.continentOffset;
    if (s.coastStrength > 0.0f) {
        const float unmodified = limitHeight(continent);
        const float floorBlend = smooth(-s.oceanDepth - 0.06f, -s.oceanDepth + 0.06f, unmodified);
        const float base = -s.oceanDepth + (unmodified + s.oceanDepth) * floorBlend;
        const float coastMask = 1.0f - smooth(0.05f, 0.35f, std::abs(s.continentStrength * base - s.seaLevel));
        if (coastMask > 0.0f)
            continent += s.coastStrength * coastMask * fractalNoise(direction, s.coastFrequency,
                seed + glm::vec3(57.1f, 34.8f, 6.2f), s.coastOctaves, s.lacunarity, s.persistence);
    }
    return limitHeight(continent);
}

struct GeologicalFineSample {
    float value;
    glm::vec3 gradient;
};

// Mirrors the cumulative derivative attenuation in the vertex shader.
inline GeologicalFineSample geologicalFineNoise(glm::vec3 direction, const HeightSettings& s) {
    const glm::mat3 rotation(0.36f, 0.8f, -0.48f, -0.48f, 0.6f, 0.64f, 0.8f, 0.0f, 0.6f);
    glm::vec3 p = direction * s.geologicalFineFrequency + glm::vec3(s.seed) + glm::vec3(73.2f, 9.6f, 21.7f);
    glm::mat3 orientation(1.0f), derivativeMatrix(0.0f);
    glm::vec3 derivatives(0.0f), gradient(0.0f);
    float value = 0.0f, weight = 1.0f, total = 0.0f, frequency = s.geologicalFineFrequency;
    for (int i = 0; i < s.geologicalFineOctaves; ++i) {
        const float visible = 1.0f - smooth(0.7f * s.geologicalFineMaxFrequency,
                                            s.geologicalFineMaxFrequency, frequency);
        if (visible > 0.0f) {
            const auto n = noiseDerivatives(p);
            const glm::vec3 dn = glm::transpose(orientation) * n.gradient;
            derivatives += dn * visible;
            derivativeMatrix += glm::transpose(orientation) * n.hessian * orientation * (frequency * visible);
            const float factor = 1.0f / (1.0f + s.geologicalFineErosion * glm::dot(derivatives, derivatives));
            const glm::vec3 factorGradient = -2.0f * s.geologicalFineErosion * factor * factor *
                                             glm::transpose(derivativeMatrix) * derivatives;
            value += weight * visible * n.value * factor;
            gradient += weight * visible * (frequency * dn * factor + n.value * factorGradient);
        }
        total += weight;
        p = rotation * p * s.geologicalFineLacunarity;
        orientation = rotation * orientation;
        frequency *= s.geologicalFineLacunarity;
        weight *= s.geologicalFinePersistence;
    }
    return {value / total, gradient / total};
}

inline float geologicalFineHeight(const glm::vec3& direction, float base, const HeightSettings& s) {
    const glm::vec3 axis = std::abs(direction.y) > 0.99f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    const glm::vec3 tangent = glm::normalize(glm::cross(axis, direction));
    const glm::vec3 bitangent = glm::cross(direction, tangent);
    const float step = geomorphology::pi / s.geomorphology->width;
    const auto sample = [&](const glm::vec3& d) { return s.geomorphology->sample(d, s.geomorphologyStage); };
    const float a = (sample(direction + step * tangent) - sample(direction - step * tangent)) / (2.0f * step);
    const float b = (sample(direction + step * bitangent) - sample(direction - step * bitangent)) / (2.0f * step);
    const float slope = std::sqrt(a * a + b * b) * s.geologicalHeightScale;
    const float morphology = 0.3f + 0.7f * smooth(0.02f, 0.3f, slope);
    const float land = smooth(s.seaLevel, s.seaLevel + 0.08f, base);
    return base + s.geologicalFineStrength * morphology * land * (1.0f - std::abs(base)) *
                  geologicalFineNoise(direction, s).value;
}

// Keep this height function in sync with planet.vert for camera collision.
inline float terrainHeight(const glm::vec3& direction, const HeightSettings& s) {
    if (s.geomorphology) {
        const glm::vec3 d = glm::normalize(direction);
        const float base = s.geomorphology->sample(d, s.geomorphologyStage);
        return s.geomorphologyStage == 3 && s.geologicalFineStrength > 0.0f
            ? geologicalFineHeight(d, base, s) : base;
    }
    const glm::vec3 seed(s.seed);
    const float continent = continentHeight(direction, s);
    const float floorBlend = smooth(-s.oceanDepth - 0.06f, -s.oceanDepth + 0.06f, continent);
    const float base = -s.oceanDepth + (continent + s.oceanDepth) * floorBlend;
    const float land = smooth(s.seaLevel - 0.05f, s.seaLevel + 0.1f, base);
    float mountainHeight = 0.0f;
    if (land > 0.0f && s.mountainStrength > 0.0f && s.mountainAbundance > 0.0f) {
        const float maskNoise = noise(direction * s.mountainMaskFrequency +
                                      seed + glm::vec3(19.31f, 7.77f, 3.55f));
        const float mask = mountainMask(maskNoise, s.mountainAbundance, s.mountainFalloff);
        if (mask > 0.0f) {
            const float mountains = fractalNoise(direction, s.mountainFrequency,
                seed + glm::vec3(37.4f, 12.6f, 51.2f), s.mountainOctaves,
                s.mountainLacunarity, s.mountainPersistence, true);
            mountainHeight = s.mountainStrength * mountains * mask * land;
        }
    }
    const float detail = s.detailStrength > 0.0f ? erodedDetail(direction, s) : 0.0f;
    float fine = 0.0f;
    if (s.fineStrength > 0.0f)
        fine = s.fineStrength * fractalNoise(direction, s.fineFrequency,
            seed + glm::vec3(73.2f, 9.6f, 21.7f), s.fineOctaves, s.fineLacunarity, s.finePersistence);
    return limitHeight(s.continentStrength * base +
                       s.detailStrength * detail * (0.2f + 0.8f * land) + mountainHeight + fine);
}

inline float height(const glm::vec3& direction, const HeightSettings& settings) {
    const float ground = terrainHeight(direction, settings);
    return settings.oceanEnabled ? std::max(ground, settings.seaLevel) : ground;
}

inline float surfaceRadius(const glm::vec3& position, float radius, float amplitude,
                           const HeightSettings& settings) {
    const float distance = glm::length(position);
    const glm::vec3 direction = distance > 0.0001f ? position / distance : glm::vec3(0, 0, 1);
    return radius + amplitude * height(direction, settings);
}

inline glm::vec3 constrainAboveSurface(const glm::vec3& position, const glm::vec3& fallbackDirection,
                                       float radius, float amplitude, float clearance,
                                       const HeightSettings& settings) {
    const float distance = glm::length(position);
    const glm::vec3 direction = distance > 0.0001f ? position / distance : fallbackDirection;
    const float minimum = surfaceRadius(direction, radius, amplitude, settings) + clearance;
    return distance < minimum ? direction * minimum : position;
}

} // namespace terrain
