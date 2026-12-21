#pragma once

#include "terrain_mesh.hpp"

#include <glm/glm.hpp>

#include <array>
#include <cmath>

namespace terrain {

inline std::array<glm::vec4, 6> frustumPlanes(const glm::mat4& m) {
    const auto row = [&](int n) {
        return glm::vec4(m[0][n], m[1][n], m[2][n], m[3][n]);
    };
    const glm::vec4 x = row(0), y = row(1), z = row(2), w = row(3);
    return {w + x, w - x, w + y, w - y, z, w - z};
}

inline bool visible(const Instance& patch, float radius, float maxElevation,
                    const std::array<glm::vec4, 6>& planes) {
    const float u = patch.u + patch.width * 0.5f;
    const float v = patch.v + patch.width * 0.5f;
    glm::vec3 cube;
    switch (static_cast<int>(patch.face)) {
    case 0: cube = {1, u, v}; break;
    case 1: cube = {-1, u, v}; break;
    case 2: cube = {u, 1, v}; break;
    case 3: cube = {u, -1, v}; break;
    case 4: cube = {u, v, 1}; break;
    default: cube = {u, v, -1}; break;
    }
    const glm::vec3 center = glm::normalize(cube) * radius;
    // Normalizing a point on a cube face is 1-Lipschitz: |cube| is at least 1.
    const float bound = radius * patch.width * 0.707107f + maxElevation;
    for (const glm::vec4& plane : planes) {
        const glm::vec3 normal(plane);
        if (glm::dot(normal, center) + plane.w < -bound * glm::length(normal)) return false;
    }
    return true;
}

} // namespace terrain
