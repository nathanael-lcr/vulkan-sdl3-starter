#pragma once

#include "geomorphology.hpp"
#include <glm/gtc/packing.hpp>
#include <algorithm>
#include <cstdint>
#include <vector>

namespace orbital {
constexpr int normalSize = 512;
constexpr int normalLevels = 10;

inline glm::vec3 cubeDirection(int face, float u, float v) {
    switch (face) {
    case 0: return glm::normalize(glm::vec3(1, -v, -u));
    case 1: return glm::normalize(glm::vec3(-1, -v, u));
    case 2: return glm::normalize(glm::vec3(u, 1, v));
    case 3: return glm::normalize(glm::vec3(u, -1, -v));
    case 4: return glm::normalize(glm::vec3(u, -v, 1));
    default: return glm::normalize(glm::vec3(-u, -v, -1));
    }
}

inline glm::vec3 normalOffset(const geomorphology::Terrain& terrain, glm::vec3 direction,
                             float heightScale, float footprint) {
    const float epsilon = std::max(footprint, geomorphology::pi / (2.f * terrain.width));
    glm::vec3 gradient{};
    for (int axis = 0; axis < 3; ++axis) {
        glm::vec3 offset{};
        offset[axis] = epsilon;
        gradient[axis] = (terrain.sample(glm::normalize(direction + offset), 3) -
                          terrain.sample(glm::normalize(direction - offset), 3)) / (2 * epsilon);
    }
    gradient -= direction * glm::dot(direction, gradient);
    const float radius = std::max(1.f + heightScale * terrain.sample(direction, 3), .2f);
    return glm::normalize(direction - heightScale * gradient / radius) - direction;
}

std::vector<std::uint64_t> normalTexture(const geomorphology::Terrain& terrain, float heightScale,
                                       std::stop_token stop = {});
} // namespace orbital
