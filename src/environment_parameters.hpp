#pragma once

#include <glm/glm.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace environment {
struct Parameters {
    glm::vec4 physical;
    glm::vec4 scattering;
    glm::vec4 clouds;
    glm::vec4 cloudQuality;
    glm::vec4 orbital;
    glm::vec4 debug;
    std::array<glm::vec4, 8> cloudLayers;
    std::array<glm::vec4, 8> cloudMotion;
};
static_assert(sizeof(Parameters) == 352);
static_assert(offsetof(Parameters, cloudLayers) == 96);
static_assert(offsetof(Parameters, cloudMotion) == 224);

inline glm::vec4 physical(float seaRadiusWorld, float worldUnitsPerKm, float topKm, float exposure) {
    return {seaRadiusWorld / worldUnitsPerKm, worldUnitsPerKm, topKm, exposure};
}
std::vector<std::uint8_t> cloudNoise();
} // namespace environment
