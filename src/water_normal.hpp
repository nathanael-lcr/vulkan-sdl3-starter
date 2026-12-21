#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace water {
constexpr int normalSize = 128;
constexpr int normalLevels = 8;

inline glm::vec3 periodicNormal(glm::vec2 uv) {
    constexpr std::array<glm::vec2, 6> directions{
        glm::vec2(1, 2), glm::vec2(-2, 1), glm::vec2(3, 4),
        glm::vec2(-5, 2), glm::vec2(7, 3), glm::vec2(-4, 9)};
    glm::vec2 gradient{};
    for (std::size_t i = 0; i < directions.size(); ++i) {
        const float phase = 6.28318530718f * glm::dot(directions[i], uv) + float(i) * 1.73f;
        gradient += glm::normalize(directions[i]) * (0.22f / (1.0f + float(i))) * std::cos(phase);
    }
    return glm::normalize(glm::vec3(-gradient, 1.0f));
}

inline std::vector<std::uint8_t> normalTexture() {
    std::vector<std::uint8_t> pixels;
    pixels.reserve((normalSize * normalSize * 4 * 4) / 3);
    for (int y = 0; y < normalSize; ++y) for (int x = 0; x < normalSize; ++x) {
        const auto n = periodicNormal(glm::vec2(x + 0.5f, y + 0.5f) / float(normalSize));
        for (int c = 0; c < 3; ++c)
            pixels.push_back(static_cast<std::uint8_t>(std::round((n[c] * 0.5f + 0.5f) * 255.0f)));
        pixels.push_back(255);
    }
    std::size_t previousOffset = 0;
    for (int size = normalSize / 2; size >= 1; size /= 2) {
        const std::size_t offset = pixels.size();
        for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) for (int c = 0; c < 4; ++c) {
            unsigned sum = 0;
            for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx)
                sum += pixels[previousOffset + ((2 * y + dy) * (2 * size) + 2 * x + dx) * 4 + c];
            pixels.push_back(static_cast<std::uint8_t>((sum + 2) / 4));
        }
        previousOffset = offset;
    }
    return pixels;
}
} // namespace water
