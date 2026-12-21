#pragma once

#include "terrain_noise.hpp"
#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <stop_token>
#include <optional>
#include <vector>

namespace geomorphology {

constexpr float pi = 3.14159265358979323846f;
constexpr int stageCount = 4;

struct Settings {
    int width = 1024;
    std::uint32_t seed = 137;
    int ranges = 5;
    float widthRadians = 0.22f;
    float rangeScale = 0.03f;
    float lengthRadians = 2.0f;
    float uplift = 0.7f;
    float basinStrength = 0.16f;
    float ridgeComplexity = 0.85f;
    float mountainCoverage = 0.55f;
    float canyonStrength = 0.65f;
    float sedimentation = 0.35f;
    float continentNoiseStrength = 0.12f;
    float continentNoiseFrequency = 4.0f;
    float continentNoiseLacunarity = 2.0f;
    float continentNoisePersistence = 0.5f;
    int continentNoiseOctaves = 5;
    float initialVariation = 0.035f;
    int fluvialSteps = 16;
    float erodibility = 0.02f;
    float areaExponent = 0.5f;
    float slopeExponent = 1.0f;
    float flowConcentration = 1.1f;
    float detailStrength = 0.015f;
    float seaLevel = 0.0f;
    float heightScale = 0.01f;
    bool operator==(const Settings&) const = default;
};

struct Cell {
    glm::vec4 first{};  // uplift, initial, fluvial, final
    glm::vec4 second{}; // reserved, reserved, drainage, province
};
static_assert(sizeof(Cell) == 8 * sizeof(float));

struct Terrain {
    int width = 0, height = 0;
    std::vector<Cell> cells;

    float at(int x, int y, int stage) const {
        if (y < 0) { y = -1 - y; x += width / 2; }
        if (y >= height) { y = 2 * height - 1 - y; x += width / 2; }
        x = (x % width + width) % width;
        const Cell& c = cells[static_cast<std::size_t>(y) * width + x];
        return stage < 4 ? c.first[stage] : c.second[stage - 4];
    }

    float sample(const glm::vec3& direction, int stage) const {
        if (cells.empty() || stage < 0 || stage >= stageCount)
            throw std::invalid_argument("invalid geomorphology sample");
        const glm::vec3 d = glm::normalize(direction);
        const float fx = (std::atan2(d.z, d.x) / (2.0f * pi) + 0.5f) * width - 0.5f;
        const float fy = (std::asin(std::clamp(d.y, -1.0f, 1.0f)) / pi + 0.5f) * height - 0.5f;
        const int x = static_cast<int>(std::floor(fx)), y = static_cast<int>(std::floor(fy));
        const float tx = fx - x, ty = fy - y;
        float result = glm::mix(glm::mix(at(x, y, stage), at(x + 1, y, stage), tx),
                                glm::mix(at(x, y + 1, stage), at(x + 1, y + 1, stage), tx), ty);
        if (fy < 0.0f || fy > height - 1.0f) {
            const int row = fy < 0.0f ? 0 : height - 1;
            const float distance = fy < 0.0f ? -fy : fy - (height - 1.0f);
            const float pole = (at(0, row, stage) + at(width / 4, row, stage) +
                                at(width / 2, row, stage) + at(3 * width / 4, row, stage)) * 0.25f;
            result = glm::mix(result, pole, std::clamp(distance * 2.0f, 0.0f, 1.0f));
        }
        return result;
    }
};

inline void validate(const Settings& s) {
    const auto in = [](float x, float a, float b) { return std::isfinite(x) && x >= a && x <= b; };
    if (s.width < 32 || s.width > 1024 || s.width % 2 ||
        s.ranges < 1 || s.ranges > 12 || !in(s.widthRadians, 0.03f, 0.4f) ||
        !in(s.rangeScale, 0.01f, 1.0f) ||
        !in(s.lengthRadians, 0.2f, 3.0f) ||
        !in(s.uplift, 0.0f, 1.0f) || !in(s.basinStrength, 0.0f, 0.4f) ||
        !in(s.ridgeComplexity, 0.0f, 1.0f) || !in(s.mountainCoverage, 0.0f, 1.0f) ||
        !in(s.canyonStrength, 0.0f, 1.0f) || !in(s.sedimentation, 0.0f, 1.0f) ||
        !in(s.continentNoiseStrength, 0.0f, 0.4f) ||
        !in(s.continentNoiseFrequency, 0.5f, 32.0f) ||
        !in(s.continentNoiseLacunarity, 1.1f, 3.0f) ||
        !in(s.continentNoisePersistence, 0.1f, 0.9f) ||
        s.continentNoiseOctaves < 1 || s.continentNoiseOctaves > 8 ||
        !in(s.initialVariation, 0.0f, 0.1f) ||
        s.fluvialSteps < 0 || s.fluvialSteps > 80 ||
        !in(s.erodibility, 0.0f, 0.2f) || !in(s.areaExponent, 0.0f, 1.0f) ||
        !in(s.slopeExponent, 0.5f, 2.0f) || !in(s.flowConcentration, 1.0f, 8.0f) ||
        !in(s.detailStrength, 0.0f, 0.1f) ||
        !in(s.seaLevel, -0.4f, 0.4f) || !in(s.heightScale, 0.0f, 0.8f))
        throw std::invalid_argument("invalid geomorphology settings");
}

namespace detail {
struct GenerationCancelled : std::exception {
    const char* what() const noexcept override { return "geomorphology generation cancelled"; }
};
inline void checkCancelled(std::stop_token stop) {
    if (stop.stop_requested()) throw GenerationCancelled{};
}
struct Random {
    std::uint32_t state;
    std::uint32_t next() {
        state = state * 1664525u + 1013904223u;
        return state;
    }
    float unit() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
};

struct Grid {
    int width, height, count;
    std::vector<glm::vec3> position;
    std::vector<float> area;
    std::vector<std::array<int, 8>> neighbors;
    std::vector<std::array<float, 8>> distance;

    explicit Grid(int w, std::stop_token stop = {}) : width(w), height(w / 2), count(width * height),
        position(count), area(count), neighbors(count), distance(count) {
        constexpr int dx[] = {-1, 0, 1, -1, 1, -1, 0, 1};
        constexpr int dy[] = {-1, -1, -1, 0, 0, 1, 1, 1};
        for (int y = 0; y < height; ++y) {
            if (y % 16 == 0) checkCancelled(stop);
            const float lat = ((y + 0.5f) / height - 0.5f) * pi;
            for (int x = 0; x < width; ++x) {
                const int i = y * width + x;
                const float lon = ((x + 0.5f) / width - 0.5f) * 2.0f * pi;
                position[i] = {std::cos(lat) * std::cos(lon), std::sin(lat), std::cos(lat) * std::sin(lon)};
                area[i] = std::cos(lat);
                for (int k = 0; k < 8; ++k) {
                    int xx = x + dx[k], yy = y + dy[k];
                    if (yy < 0) { yy = -1 - yy; xx += width / 2; }
                    if (yy >= height) { yy = 2 * height - 1 - yy; xx += width / 2; }
                    xx = (xx + width) % width;
                    neighbors[i][k] = yy * width + xx;
                }
            }
        }
        for (int i = 0; i < count; ++i) {
            if (i % 4096 == 0) checkCancelled(stop);
            for (int k = 0; k < 8; ++k) {
                const glm::vec3 delta = position[i] - position[neighbors[i][k]];
                distance[i][k] = std::max(2.0f * std::asin(std::min(0.5f * glm::length(delta), 1.0f)), 1e-6f);
            }
        }
    }
};

enum class ProvinceKind : unsigned char {
    ocean, plains, mountains, basin, plateau, highlands, rift, volcanic, canyon
};

struct ProvinceField {
    float erodibility = 1.0f;
    float uplift = 0.0f;
    float deposition = 0.0f;
    float baseLevel = 0.0f;
    ProvinceKind kind = ProvinceKind::ocean;
};

inline float smooth(float low, float high, float value) {
    const float t = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float continentNoise(glm::vec3 direction, const Settings& s, int width) {
    const glm::mat3 rotation(0.36f, 0.8f, -0.48f, -0.48f, 0.6f, 0.64f, 0.8f, 0.0f, 0.6f);
    glm::vec3 p = direction * s.continentNoiseFrequency +
                  glm::vec3(float(s.seed % 100000u) * 0.0137f, 11.3f, 27.1f);
    float value = 0.0f, weight = 1.0f, total = 0.0f, frequency = s.continentNoiseFrequency;
    const float limit = float(width) / (4.0f * pi);
    for (int octave = 0; octave < s.continentNoiseOctaves; ++octave) {
        const float visibility = 1.0f - smooth(limit * 0.7f, limit, frequency);
        if (visibility > 0.0f) value += terrain::noise(p) * weight * visibility;
        total += weight;
        p = rotation * p * s.continentNoiseLacunarity;
        frequency *= s.continentNoiseLacunarity;
        weight *= s.continentNoisePersistence;
    }
    return total > 0.0f ? value / total : 0.0f;
}

struct BeltSegment {
    glm::vec3 a, delta, normal;
    float inverseLengthSquared, along0, along1, width0, width1, strength0, strength1;
    bool branch;
};

struct Province {
    glm::vec3 center, tangent, normal;
    float length, width, side, strength, phase, crustLength;
    std::vector<BeltSegment> segments;
};

inline glm::vec3 catmullRom(const glm::vec3& a, const glm::vec3& b, const glm::vec3& c,
                            const glm::vec3& d, float t) {
    return glm::normalize(0.5f * ((2.0f * b) + (-a + c) * t +
        (2.0f * a - 5.0f * b + 4.0f * c - d) * t * t +
        (-a + 3.0f * b - 3.0f * c + d) * t * t * t));
}

inline void addSegment(Province& province, glm::vec3 a, glm::vec3 b, float along0, float along1,
                       float width0, float width1, float strength0, float strength1, bool branch) {
    const glm::vec3 delta = b - a;
    const float lengthSquared = glm::dot(delta, delta);
    if (lengthSquared <= 1e-12f) return;
    province.segments.push_back({a, delta, glm::normalize(glm::cross(a, b)), 1.0f / lengthSquared,
                                along0, along1, width0, width1, strength0, strength1, branch});
}

inline std::vector<Province> provinces(const Settings& s) {
    Random random{s.seed};
    std::vector<Province> result;
    result.reserve(s.ranges);
    for (int i = 0; i < s.ranges; ++i) {
        const float y = random.unit() * 1.5f - 0.75f;
        const float lon = 2.0f * pi * random.unit();
        const glm::vec3 center(std::sqrt(1.0f - y * y) * std::cos(lon), y,
                               std::sqrt(1.0f - y * y) * std::sin(lon));
        const glm::vec3 east = glm::normalize(glm::cross(glm::vec3(0, 1, 0), center));
        const glm::vec3 north = glm::cross(center, east);
        const float angle = 2.0f * pi * random.unit();
        const glm::vec3 tangent = std::cos(angle) * east + std::sin(angle) * north;
        Province r{center, tangent, glm::cross(center, tangent), 0.65f + 0.35f * random.unit(),
                   s.widthRadians * (0.7f + 0.6f * random.unit()),
                   random.unit() < 0.5f ? -1.0f : 1.0f,
                   0.65f + 0.35f * random.unit(), random.unit(), 0.0f, {}};
        r.crustLength = r.length;
        r.length *= s.rangeScale * s.lengthRadians * 0.5f;
        r.width *= s.rangeScale;
        constexpr int spans = 12, subdivisions = 4, segmentCount = spans * subdivisions;
        std::array<glm::vec3, spans + 1> knots;
        std::array<float, spans + 1> widths, strengths;
        std::array<glm::vec2, spans + 1> offsets{};
        const float bend = (0.9f + 0.4f * random.unit()) * s.ridgeComplexity;
        const float phase0 = 2.0f * pi * random.unit(), phase1 = 2.0f * pi * random.unit();
        const float turns0 = 1.0f + 0.5f * random.unit(), turns1 = 2.5f + 0.5f * random.unit();
        // Integrate changing fault strike, then spline the centerline on the sphere.
        for (int k = 1; k <= spans; ++k) {
            const float t = (k - 0.5f) / spans;
            const float heading = bend * (std::sin(2.0f * pi * turns0 * t + phase0) +
                                          0.5f * std::sin(2.0f * pi * turns1 * t + phase1));
            offsets[k] = offsets[k - 1] + (2.0f * r.length / spans) *
                         glm::vec2(std::cos(heading), std::sin(heading));
        }
        const glm::vec2 midpoint = offsets[spans / 2];
        for (int k = 0; k <= spans; ++k) {
            const glm::vec2 offset = offsets[k] - midpoint;
            const float angular = glm::length(offset);
            const glm::vec3 displacement = tangent * offset.x + r.normal * offset.y;
            knots[k] = angular > 0.0f
                ? center * std::cos(angular) + displacement * (std::sin(angular) / angular)
                : center;
            widths[k] = 0.65f + 0.7f * random.unit();
            strengths[k] = 0.5f + 0.5f * random.unit();
        }
        std::array<glm::vec3, segmentCount + 1> points;
        for (int k = 0; k < spans; ++k) {
            for (int j = 0; j < subdivisions; ++j) {
                const float t = float(j) / subdivisions;
                points[k * subdivisions + j] = catmullRom(knots[std::max(0, k - 1)], knots[k],
                                               knots[k + 1], knots[std::min(spans, k + 2)], t);
            }
        }
        points[segmentCount] = knots[spans];
        for (int k = 0; k < segmentCount; ++k) {
            const int knot = k / subdivisions;
            const float t0 = float(k % subdivisions) / subdivisions;
            const float t1 = float(k % subdivisions + 1) / subdivisions;
            addSegment(r, points[k], points[k + 1], float(k) / segmentCount, float(k + 1) / segmentCount,
                       glm::mix(widths[knot], widths[knot + 1], t0),
                       glm::mix(widths[knot], widths[knot + 1], t1),
                       glm::mix(strengths[knot], strengths[knot + 1], t0),
                       glm::mix(strengths[knot], strengths[knot + 1], t1), false);
        }
        for (int b = 0; b < 4; ++b) {
            const int anchor = (b + 1) * segmentCount / 5;
            const glm::vec3 origin = points[anchor];
            const glm::vec3 forward = glm::normalize(points[anchor + 1] - points[anchor - 1]);
            const glm::vec3 lateral = glm::normalize(glm::cross(origin, forward)) * (b % 2 == 0 ? r.side : -r.side);
            const float direction = b < 2 ? 1.0f : -1.0f;
            glm::vec3 previous = origin;
            for (int j = 1; j <= 6; ++j) {
                const float t = j / 6.0f;
                const float lateralBend = 0.30f * t + 0.10f * std::sin(pi * t) +
                                          0.06f * std::sin(2.0f * pi * t);
                const glm::vec3 next = glm::normalize(origin + forward * (direction * r.length * 0.40f * t) +
                                                       lateral * (s.ridgeComplexity * r.length * lateralBend));
                addSegment(r, previous, next, float(anchor) / segmentCount, float(anchor) / segmentCount, 0.65f, 0.65f,
                           s.ridgeComplexity * (0.95f - 0.50f * (j - 1) / 6.0f),
                           s.ridgeComplexity * (0.95f - 0.50f * t), true);
                previous = next;
            }
        }
        result.push_back(std::move(r));
    }
    return result;
}

inline void tectonics(const Grid& g, const Settings& s, std::vector<float>& initial,
                      std::vector<float>& uplift, std::vector<ProvinceField>* fields = nullptr,
                      std::stop_token stop = {}) {
    const auto ranges = provinces(s);
    if (fields) fields->resize(g.count);
    for (int i = 0; i < g.count; ++i) {
        if (i % 1024 == 0) checkCancelled(stop);
        float continent = 0, mountains = 0, basin = 0, plateau = 0, highlands = 0;
        float rift = 0, volcanic = 0, canyon = 0;
        const glm::vec3 p = g.position[i];
        for (const Province& r : ranges) {
            const float front = glm::dot(p, r.center);
            if (front <= 0.0f) continue;
            const float along = std::atan2(glm::dot(p, r.tangent), front);
            const float across = std::asin(std::clamp(glm::dot(p, r.normal), -1.0f, 1.0f));
            const float mainCrust = std::exp(-0.5f * (along * along / (1.35f * r.crustLength * r.crustLength) +
                                                       across * across / 0.55f));
            const float peninsulaAlong = (along - (0.35f + 0.25f * r.phase) * r.crustLength) / (0.32f * r.crustLength);
            const float peninsulaAcross = (across - r.side * 0.58f) / 0.23f;
            const float gulfAlong = (along + (0.25f + 0.30f * r.phase) * r.crustLength) / (0.25f * r.crustLength);
            const float gulfAcross = (across - r.side * 0.57f) / 0.19f;
            const float continentShape = std::clamp(mainCrust +
                0.24f * std::exp(-0.5f * (peninsulaAlong * peninsulaAlong + peninsulaAcross * peninsulaAcross)) -
                0.20f * std::exp(-0.5f * (gulfAlong * gulfAlong + gulfAcross * gulfAcross)), 0.0f, 1.0f);
            continent = std::max(continent, continentShape);
            const float support = 1.1f * r.length + 8.0f * r.width;
            if (support < pi && front < std::cos(support)) continue;
            float bestMain = -2.0f, mainSide = 0.0f, mainAlong = 0.0f;
            float rangeMountain = 0.0f;
            for (const BeltSegment& segment : r.segments) {
                const float t = std::clamp(glm::dot(p - segment.a, segment.delta) *
                                           segment.inverseLengthSquared, 0.0f, 1.0f);
                const glm::vec3 nearest = glm::normalize(segment.a + t * segment.delta);
                const float cosine = glm::dot(p, nearest);
                if (!segment.branch && cosine > bestMain) {
                    bestMain = cosine;
                    mainSide = glm::dot(p, segment.normal) < 0.0f ? -1.0f : 1.0f;
                    mainAlong = glm::mix(segment.along0, segment.along1, t);
                }
                if (s.mountainCoverage <= 0.0f) continue;
                const float width = r.width * glm::mix(segment.width0, segment.width1, t) *
                                    (0.25f + 0.75f * s.mountainCoverage);
                const float maximumDistance = 2.7f * width;
                if (cosine < 1.0f - 0.5f * maximumDistance * maximumDistance) continue;
                const float distance = glm::length(p - nearest);
                const float ratio = distance / width;
                float belt = (0.65f * std::exp(-ratio / 0.75f) +
                              0.35f * std::exp(-ratio / 0.20f)) *
                             (1.0f - smooth(1.6f, 2.7f, ratio));
                const float position = glm::mix(segment.along0, segment.along1, t);
                const float end = smooth(0.0f, 0.10f, position) *
                                  (1.0f - smooth(0.90f, 1.0f, position));
                if (!segment.branch) {
                    const float signedRatio = glm::dot(p, segment.normal) < 0.0f ? -ratio : ratio;
                    const float offset = 0.9f + 0.25f * std::sin(pi * position + 2.0f * r.phase);
                    const float first = std::exp(-std::abs(signedRatio - offset) / 0.32f) *
                                        smooth(0.05f, 0.25f, position) *
                                        (1.0f - smooth(0.55f, 0.83f, position));
                    const float second = std::exp(-std::abs(signedRatio + offset * 1.3f) / 0.35f) *
                                         smooth(0.25f, 0.48f, position) *
                                         (1.0f - smooth(0.75f, 0.95f, position));
                    belt = std::max(belt, s.ridgeComplexity * 0.60f * std::max(first, second) *
                                         (1.0f - smooth(2.1f, 2.7f, ratio)));
                }
                rangeMountain = std::max(rangeMountain, belt *
                                         glm::mix(segment.strength0, segment.strength1, t) * end *
                                         smooth(0.0f, 0.1f, s.mountainCoverage));
            }
            if (bestMain <= -1.0f) continue;
            const float distance = std::sqrt(std::max(0.0f, 2.0f - 2.0f * bestMain));
            const float regionalOffset = (r.phase - 0.5f) * 0.7f +
                                         (mainAlong - 0.5f) * (0.5f + 0.4f * r.phase);
            const float sideDistance = mainSide * r.side * distance / r.width - regionalOffset;
            const float end = smooth(0.0f, 0.12f, mainAlong) *
                              (1.0f - smooth(0.88f, 1.0f, mainAlong));
            const auto band = [](float x, float a, float b, float c, float d) {
                return smooth(a, b, x) * (1.0f - smooth(c, d, x));
            };
            const float region = end * band(mainAlong, 0.06f, 0.22f, 0.70f, 0.94f);
            const float basinHere = band(sideDistance, 1.0f, 1.5f, 2.2f, 2.9f) * region;
            const float plateauHere = band(sideDistance, 2.6f, 3.5f, 4.9f, 6.0f) * region;
            const float riftHere = band(sideDistance, -5.6f, -5.2f, -4.7f, -4.3f) * region *
                                   band(mainAlong, 0.10f, 0.25f, 0.55f, 0.78f);
            const float highlandsHere = band(sideDistance, -6.5f, -5.4f, -2.7f, -1.8f) * region;
            const float canyonHere = plateauHere * smooth(0.20f, 0.65f, mainAlong);
            float cones = 0.0f;
            for (float anchor : {0.25f + 0.08f * r.phase, 0.68f - 0.08f * r.phase}) {
                const float ds = (mainAlong - anchor) * (2.0f * r.length);
                const float dc = distance - 1.4f * r.width;
                const float radial = std::sqrt(ds * ds + dc * dc);
                cones = std::max(cones, 1.0f - smooth(0.0f, 0.6f * r.width, radial));
            }
            mountains = std::max(mountains, r.strength * rangeMountain);
            basin = std::max(basin, basinHere);
            plateau = std::max(plateau, plateauHere);
            highlands = std::max(highlands, highlandsHere);
            rift = std::max(rift, riftHere);
            canyon = std::max(canyon, canyonHere);
            volcanic = std::max(volcanic, cones * end * s.mountainCoverage);
        }
        if (s.continentNoiseStrength > 0.0f)
            continent = std::clamp(continent + s.continentNoiseStrength * continentNoise(p, s, g.width),
                                   0.0f, 1.0f);
        const float land = smooth(0.48f, 0.70f, continent);
        mountains *= land; basin *= land; plateau *= land; highlands *= land;
        rift *= land; volcanic *= land; canyon *= land;
        uplift[i] = s.uplift * (mountains + 0.14f * plateau + 0.08f * highlands + 0.25f * volcanic);
        const float irregularity = s.initialVariation > 0.0f
            ? terrain::noise(p * 35.0f + glm::vec3(float(s.seed) * 0.0137f)) : 0.0f;
        initial[i] = -0.24f + 0.32f * land + 0.025f * continent * land + 0.75f * uplift[i] -
                     s.basinStrength * 0.35f * basin - 0.075f * rift +
                     s.initialVariation * irregularity * (0.025f * land + 0.25f * mountains);
        if (fields) {
            ProvinceField& field = (*fields)[i];
            field.erodibility = std::clamp(0.08f + 0.35f * mountains + 0.30f * highlands +
                                           0.20f * plateau + 1.8f * s.canyonStrength * canyon +
                                           0.45f * rift + 0.08f * basin, 0.08f, 3.0f);
            field.uplift = s.uplift * (0.55f * mountains + 0.14f * plateau +
                                        0.08f * highlands + 0.12f * volcanic);
            field.deposition = s.sedimentation * (0.7f * basin + 0.25f * land * (1.0f - mountains));
            field.baseLevel = 0.025f * basin - 0.04f * s.canyonStrength * canyon;
            float score = land > 0.5f ? 0.20f : 1.0f;
            field.kind = land > 0.5f ? ProvinceKind::plains : ProvinceKind::ocean;
            const auto choose = [&](float value, ProvinceKind kind) {
                if (value > score) { score = value; field.kind = kind; }
            };
            choose(highlands * 0.65f, ProvinceKind::highlands);
            choose(plateau * 0.80f, ProvinceKind::plateau);
            choose(basin * 0.90f, ProvinceKind::basin);
            choose(canyon * 1.10f, ProvinceKind::canyon);
            choose(rift * 1.10f, ProvinceKind::rift);
            choose(mountains * 1.25f, ProvinceKind::mountains);
            choose(volcanic * 1.70f, ProvinceKind::volcanic);
        }
    }
}

struct Routing {
    struct Entry { float height; int index; };
    std::vector<float> filled, area;
    std::vector<std::array<float, 8>> weights;
    std::vector<int> receiver, order;
    std::vector<int> parent, rank;
    std::vector<unsigned char> visited, outlet;
    std::vector<Entry> queue;
};

// Priority flood removes closed pits. Equal-height flats drain to their flood
// parent, giving a strict topological order even across the longitude seam.
inline void route(const Grid& g, const std::vector<float>& height, float seaLevel, Routing& r,
                  float concentration = 1.1f, std::stop_token stop = {}) {
    checkCancelled(stop);
    const auto greater = [](const Routing::Entry& a, const Routing::Entry& b) {
        return a.height == b.height ? a.index > b.index : a.height > b.height;
    };
    r.filled = height;
    r.area = g.area;
    r.receiver.assign(g.count, -1);
    r.weights.assign(g.count, {});
    r.parent.assign(g.count, -1);
    r.rank.resize(g.count);
    r.visited.assign(g.count, 0);
    r.outlet.assign(g.count, 0);
    r.order.clear();
    r.order.reserve(g.count);
    r.queue.clear();
    r.queue.reserve(g.count);
    const auto push = [&](Routing::Entry entry) {
        r.queue.push_back(entry);
        std::push_heap(r.queue.begin(), r.queue.end(), greater);
    };
    for (int i = 0; i < g.count; ++i) {
        if (i % 4096 == 0) checkCancelled(stop);
        if (height[i] <= seaLevel) {
            r.visited[i] = r.outlet[i] = 1;
            r.rank[i] = static_cast<int>(r.order.size());
            r.order.push_back(i);
            if (std::any_of(g.neighbors[i].begin(), g.neighbors[i].end(),
                            [&](int j) { return height[j] > seaLevel; }))
                push({height[i], i});
        }
    }
    if (r.order.empty()) {
        const int lowest = static_cast<int>(std::min_element(height.begin(), height.end()) - height.begin());
        push({height[lowest], lowest});
        r.visited[lowest] = r.outlet[lowest] = 1;
        r.rank[lowest] = 0;
        r.order.push_back(lowest);
    }
    std::size_t processed = 0;
    while (!r.queue.empty()) {
        if (processed++ % 4096 == 0) checkCancelled(stop);
        std::pop_heap(r.queue.begin(), r.queue.end(), greater);
        const Routing::Entry current = r.queue.back();
        r.queue.pop_back();
        if (!r.outlet[current.index]) {
            r.rank[current.index] = static_cast<int>(r.order.size());
            r.order.push_back(current.index);
        }
        for (int next : g.neighbors[current.index]) {
            if (r.visited[next]) continue;
            r.visited[next] = 1;
            r.parent[next] = current.index;
            r.filled[next] = std::max(height[next], current.height);
            push({r.filled[next], next});
        }
    }
    for (int i : r.order) {
        if (i % 4096 == 0) checkCancelled(stop);
        if (r.outlet[i]) continue;
        float bestSlope = 0.0f;
        int best = r.parent[i];
        std::array<float, 8> slopes{};
        for (int k = 0; k < 8; ++k) {
            const int j = g.neighbors[i][k];
            if (r.rank[j] >= r.rank[i]) continue;
            const float slope = (r.filled[i] - r.filled[j]) / g.distance[i][k];
            slopes[k] = std::max(0.0f, slope);
            if (slope > bestSlope) { bestSlope = slope; best = j; }
        }
        r.receiver[i] = best;
        if (bestSlope > 0.0f) {
            float total = 0.0f;
            for (int k = 0; k < 8; ++k) {
                r.weights[i][k] = slopes[k] > 0.0f
                    ? (concentration == 1.0f ? slopes[k] / bestSlope :
                       std::pow(slopes[k] / bestSlope, concentration)) : 0.0f;
                total += r.weights[i][k];
            }
            for (float& weight : r.weights[i]) weight /= total;
        } else {
            for (int k = 0; k < 8; ++k)
                if (g.neighbors[i][k] == best) { r.weights[i][k] = 1.0f; break; }
        }
    }
    for (auto it = r.order.rbegin(); it != r.order.rend(); ++it) {
        if (processed++ % 4096 == 0) checkCancelled(stop);
        const int i = *it;
        for (int k = 0; k < 8; ++k)
            if (r.weights[i][k] > 0.0f)
                r.area[g.neighbors[i][k]] += r.area[i] * r.weights[i][k];
    }
}

inline Routing route(const Grid& g, const std::vector<float>& height, float seaLevel,
                     float concentration = 1.1f) {
    Routing r;
    route(g, height, seaLevel, r, concentration);
    return r;
}

// Solve the monotone implicit stream-power equation with fixed MFD weights.
inline float implicitMultiStreamStep(const Grid& g, const Routing& r, int i,
                                     const std::vector<float>& height, float source,
                                     float coefficient, float exponent) {
    if (coefficient == 0.0f) return source;
    if (exponent == 1.0f) {
        float estimate = source;
        for (int iteration = 0; iteration < 9; ++iteration) {
            float numerator = source, denominator = 1.0f;
            for (int k = 0; k < 8; ++k) {
                const int j = g.neighbors[i][k];
                if (r.weights[i][k] <= 0.0f || height[j] >= estimate) continue;
                const float alpha = coefficient * r.weights[i][k] / g.distance[i][k];
                numerator += alpha * height[j];
                denominator += alpha;
            }
            const float next = numerator / denominator;
            if (std::abs(next - estimate) < 1e-7f) return next;
            estimate = next;
        }
        return estimate;
    }
    float low = source, high = source;
    for (int k = 0; k < 8; ++k)
        if (r.weights[i][k] > 0.0f) low = std::min(low, height[g.neighbors[i][k]]);
    for (int iteration = 0; iteration < 24; ++iteration) {
        const float mid = (low + high) * 0.5f;
        float residual = mid - source;
        for (int k = 0; k < 8; ++k) {
            if (r.weights[i][k] <= 0.0f) continue;
            const float slope = std::max(0.0f, mid - height[g.neighbors[i][k]]) / g.distance[i][k];
            residual += coefficient * r.weights[i][k] * std::pow(slope, exponent);
        }
        if (residual > 0.0f) high = mid;
        else low = mid;
    }
    return (low + high) * 0.5f;
}

inline double depositSediment(const Grid& g, const Settings& s,
                              const std::vector<ProvinceField>& fields, const Routing& r,
                              std::vector<float>& height, std::vector<float>& sediment,
                              std::stop_token stop = {}) {
    double exported = 0.0;
    for (auto it = r.order.rbegin(); it != r.order.rend(); ++it) {
        if (std::distance(r.order.rbegin(), it) % 4096 == 0) checkCancelled(stop);
        const int i = *it, receiver = r.receiver[i];
        if (receiver < 0) { exported += sediment[i]; continue; }
        float distance = 1.0f;
        for (int k = 0; k < 8; ++k)
            if (g.neighbors[i][k] == receiver) { distance = g.distance[i][k]; break; }
        const float slope = std::max(0.0f, height[i] - height[receiver]) *
                            s.heightScale / distance;
        const float fraction = fields[i].deposition * (1.0f - smooth(0.01f, 0.08f, slope));
        const float deposited = std::min(sediment[i] * fraction, 0.01f * g.area[i]);
        height[i] += deposited / g.area[i];
        const float remaining = sediment[i] - deposited;
        for (int k = 0; k < 8; ++k)
            if (r.weights[i][k] > 0.0f)
                sediment[g.neighbors[i][k]] += remaining * r.weights[i][k];
    }
    return exported;
}

inline void fluvial(const Grid& g, const Settings& s, const std::vector<float>& uplift,
                    std::vector<float>& height, const std::vector<ProvinceField>* fields = nullptr,
                    std::stop_token stop = {}, Routing* workspace = nullptr) {
    Routing local;
    Routing& r = workspace ? *workspace : local;
    std::vector<float> sediment(g.count);
    const float areaScale = (512.0f / g.width) * (512.0f / g.width);
    for (int step = 0; step < s.fluvialSteps; ++step) {
        checkCancelled(stop);
        route(g, height, s.seaLevel, r, s.flowConcentration, stop);
        std::fill(sediment.begin(), sediment.end(), 0.0f);
        for (int i : r.order) {
            if (i % 4096 == 0) checkCancelled(stop);
            if (r.receiver[i] < 0) continue;
            const float source = r.filled[i] + 0.01f * (fields ? (*fields)[i].uplift : uplift[i]);
            const float area = r.area[i] * areaScale;
            const float k = fields ? (*fields)[i].erodibility : 1.0f;
            const float coefficient = 0.1f * s.erodibility * k * std::pow(area, s.areaExponent);
            height[i] = implicitMultiStreamStep(g, r, i, height, source, coefficient, s.slopeExponent);
            if (fields) {
                const float base = s.seaLevel + (*fields)[i].baseLevel;
                height[i] = std::max(height[i], std::min(source, base));
                sediment[i] = std::max(0.0f, source - height[i]) * g.area[i];
            }
        }
        if (fields && s.sedimentation > 0.0f)
            depositSediment(g, s, *fields, r, height, sediment, stop);
    }
}

inline void details(const Grid& g, const Settings& s, std::vector<float>& height, std::stop_token stop = {}) {
    if (s.detailStrength <= 0.0f) return;
    const std::vector<float> base = height;
    for (int i = 0; i < g.count; ++i) {
        if (i % 4096 == 0) checkCancelled(stop);
        if (base[i] <= s.seaLevel) continue;
        const int west = g.neighbors[i][3], east = g.neighbors[i][4];
        const int south = g.neighbors[i][1], north = g.neighbors[i][6];
        const float sx = (base[east] - base[west]) / (g.distance[i][3] + g.distance[i][4]);
        const float sy = (base[north] - base[south]) / (g.distance[i][1] + g.distance[i][6]);
        const float slope = std::sqrt(sx * sx + sy * sy) * s.heightScale;
        const float mask = std::clamp(slope * 2.0f, 0.0f, 1.0f);
        const glm::vec3 p = g.position[i];
        const float strata = std::sin(150.0f * base[i] + 2.0f * p.x + 0.013f * s.seed);
        height[i] += s.detailStrength * mask * strata;
    }
}
} // namespace detail

Terrain generate(const Settings& s, const detail::Grid& grid);
Terrain generate(const Settings& s);

class Generator {
    std::unique_ptr<detail::Grid> grid_;
    std::optional<Settings> tectonicKey_, fluvialKey_;
    std::vector<float> initial_, uplift_, fluvial_, heights_;
    std::vector<detail::ProvinceField> fields_;
    detail::Routing routing_;
public:
    struct CacheStats { bool tectonics = false, fluvial = false; int fluvialSteps = 0; };
    CacheStats cacheStats{};
    Terrain generate(const Settings& s, std::stop_token stop = {});
};

} // namespace geomorphology
