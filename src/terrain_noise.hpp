#pragma once

#include <glm/glm.hpp>
#include <cstdint>

namespace terrain {

inline float hashCell(int x, int y, int z) {
    std::uint32_t h = std::uint32_t(x) * 0x8da6b343u ^
                      std::uint32_t(y) * 0xd8163841u ^
                      std::uint32_t(z) * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return static_cast<float>(h >> 8) * (1.0f / 16777215.0f);
}

inline float noise(const glm::vec3& p) {
    const glm::vec3 cell = glm::floor(p);
    const glm::vec3 f = p - cell;
    const glm::vec3 s = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
    const int x = static_cast<int>(cell.x), y = static_cast<int>(cell.y), z = static_cast<int>(cell.z);
    const auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
    const float a = mix(hashCell(x, y, z), hashCell(x + 1, y, z), s.x);
    const float b = mix(hashCell(x, y + 1, z), hashCell(x + 1, y + 1, z), s.x);
    const float c = mix(hashCell(x, y, z + 1), hashCell(x + 1, y, z + 1), s.x);
    const float d = mix(hashCell(x, y + 1, z + 1), hashCell(x + 1, y + 1, z + 1), s.x);
    return mix(mix(a, b, s.y), mix(c, d, s.y), s.z) * 2.0f - 1.0f;
}

} // namespace terrain
