#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace shadow {

inline glm::mat4 projection(const glm::vec3& camera, float surfaceRadius, float radius,
                            float elevation, const glm::vec3& lightDirection) {
    const float distance = glm::length(camera);
    const glm::vec3 radial = distance > 0.0001f ? camera / distance : glm::vec3(0, 0, 1);
    const float outerRadius = radius + elevation;
    const float blend = std::clamp((distance - surfaceRadius) / (radius * 1.5f), 0.0f, 1.0f);
    const glm::vec3 focus = radial * surfaceRadius * (1.0f - blend);
    const float extent = glm::mix(std::max(100.0f, radius * 0.08f), outerRadius * 1.2f, blend);
    const glm::vec3 light = glm::normalize(lightDirection);
    const glm::vec3 up = std::abs(light.y) > 0.95f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    const float depth = 2.0f * outerRadius + 1.0f;
    glm::mat4 orthographic = glm::ortho(-extent, extent, -extent, extent, 0.1f, 2.0f * depth);
    orthographic[1][1] *= -1.0f;
    return orthographic * glm::lookAt(focus + light * depth, focus, up);
}

} // namespace shadow
