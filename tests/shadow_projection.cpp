#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE

#include "shadow_projection.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
glm::vec3 project(const glm::mat4& matrix, const glm::vec3& point) {
    const glm::vec4 p = matrix * glm::vec4(point, 1.0f);
    return glm::vec3(p) / p.w;
}
void run() {
    constexpr float radius = 10000.0f;
    const glm::vec3 light = glm::normalize(glm::vec3(.5f, .4f, .7f));
    const glm::mat4 near = shadow::projection({0, 0, radius + 1}, radius, radius, 1000, light);
    const glm::vec3 ground = project(near, {0, 0, radius});
    const glm::vec3 caster = project(near, glm::vec3(0, 0, radius) + 100.0f * light);
    check(std::abs(ground.x) < 1e-3f && std::abs(ground.y) < 1e-3f, "ground near center");
    check(glm::length(glm::vec2(ground - caster)) < 1e-4f && caster.z < ground.z,
          "caster and receiver share light ray with correct depth");
    for (glm::vec3 direction : {glm::vec3(0, 1, 0), glm::vec3(0, -1, 0), light}) {
        const auto far = shadow::projection({0, 0, 30000}, radius, radius, 1000, direction);
        for (glm::vec3 point : {glm::vec3(11000, 0, 0), glm::vec3(-11000, 0, 0),
                                glm::vec3(0, 11000, 0), glm::vec3(0, -11000, 0),
                                glm::vec3(0, 0, 11000), glm::vec3(0, 0, -11000)}) {
            const auto p = project(far, point);
            check(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
                  std::abs(p.x) <= 1.0f && std::abs(p.y) <= 1.0f && p.z >= 0.0f && p.z <= 1.0f,
                  "far projection contains entire planet with finite coordinates");
        }
    }
}
} // namespace

int main() {
    try { run(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
