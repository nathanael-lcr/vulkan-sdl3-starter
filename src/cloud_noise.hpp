#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace cloud {
constexpr int noiseSize = 64;
constexpr int noiseLevels = 7;

inline int wrap(int x, int period) { int r = x % period; return r < 0 ? r + period : r; }
inline std::uint32_t hash(int x, int y, int z, int period, std::uint32_t seed) {
    std::uint32_t h = seed ^ (std::uint32_t(wrap(x, period)) * 0x8da6b343u)
                           ^ (std::uint32_t(wrap(y, period)) * 0xd8163841u)
                           ^ (std::uint32_t(wrap(z, period)) * 0xcb1ab31fu);
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; return h ^ (h >> 16);
}
inline float unit(std::uint32_t h) { return float(h & 0xffffu) / 65536.f; }
inline float perlin(glm::vec3 uv, int period, std::uint32_t seed) {
    const glm::vec3 p = uv * float(period), base = glm::floor(p), f = p - base;
    const glm::vec3 t = f * f * f * (f * (f * 6.f - 15.f) + 10.f);
    const glm::ivec3 b(base);
    float values[2][2][2];
    for (int z = 0; z < 2; ++z) for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x) {
        const auto h = hash(b.x+x, b.y+y, b.z+z, period, seed);
        const int axis = int(h % 3u);
        glm::vec3 g(0.f);
        g[(axis+1)%3] = (h & 4u) ? 0.70710678f : -0.70710678f;
        g[(axis+2)%3] = (h & 8u) ? 0.70710678f : -0.70710678f;
        values[z][y][x] = glm::dot(g, f - glm::vec3(x,y,z));
    }
    float yz[2][2];
    for (int z = 0; z < 2; ++z) for (int y = 0; y < 2; ++y)
        yz[z][y] = glm::mix(values[z][y][0], values[z][y][1], t.x);
    return glm::mix(glm::mix(yz[0][0], yz[0][1], t.y), glm::mix(yz[1][0], yz[1][1], t.y), t.z);
}
inline float worley(glm::vec3 uv, int period, std::uint32_t seed) {
    const glm::vec3 p = uv * float(period), base = glm::floor(p);
    const glm::ivec3 b(base);
    float nearest = 3.f;
    for (int z = -1; z <= 1; ++z) for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        auto h = hash(b.x+x, b.y+y, b.z+z, period, seed);
        glm::vec3 point = base + glm::vec3(x,y,z) + glm::vec3(unit(h), unit(h >> 8), unit(h >> 16));
        glm::vec3 d = p - point;
        nearest = std::min(nearest, glm::dot(d,d));
    }
    return std::clamp(1.f - std::sqrt(nearest) * 0.9f, 0.f, 1.f);
}
inline glm::vec4 periodicNoise(glm::vec3 uv) {
    const float p = .5f + .8f * (perlin(uv, 4, 17) * .65f + perlin(uv, 8, 29) * .35f);
    const float w = worley(uv, 6, 43);
    const float cells = worley(uv, 12, 73);
    const float fine = .5f + .8f * (perlin(uv, 16, 97) * .65f + perlin(uv, 32, 113) * .35f);
    return glm::clamp(glm::vec4(p, w, cells, fine), 0.f, 1.f);
}
inline std::vector<std::uint8_t> noiseTexture() {
    std::vector<std::uint8_t> pixels;
    pixels.reserve(4 * (64 * 64 * 64 + 32 * 32 * 32 + 16 * 16 * 16 + 8 * 8 * 8 + 4 * 4 * 4 + 2 * 2 * 2 + 1));
    for (int z = 0; z < noiseSize; ++z) for (int y = 0; y < noiseSize; ++y) for (int x = 0; x < noiseSize; ++x) {
        glm::vec4 n = periodicNoise((glm::vec3(x,y,z) + .5f) / float(noiseSize));
        for (int c = 0; c < 4; ++c) pixels.push_back(std::uint8_t(std::lround(n[c] * 255.f)));
    }
    std::size_t previous = 0;
    for (int size = noiseSize / 2; size >= 1; size /= 2) {
        const std::size_t offset = pixels.size();
        for (int z = 0; z < size; ++z) for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) for (int c = 0; c < 4; ++c) {
            unsigned sum = 0;
            for (int dz = 0; dz < 2; ++dz) for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx)
                sum += pixels[previous + (((2*z+dz)*(2*size) + 2*y+dy)*(2*size) + 2*x+dx)*4 + c];
            pixels.push_back(std::uint8_t((sum + 4) / 8));
        }
        previous = offset;
    }
    return pixels;
}
} // namespace cloud
