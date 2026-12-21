#include "orbital_normal.hpp"

namespace orbital {
std::vector<std::uint64_t> normalTexture(const geomorphology::Terrain& terrain, float heightScale,
                                       std::stop_token stop) {
    if (terrain.cells.empty() || terrain.width <= 0)
        throw std::invalid_argument("orbital normals require a heightfield");
    std::vector<std::uint64_t> pixels;
    pixels.reserve(6 * normalSize * normalSize * 4 / 3 + 6);
    for (int face = 0; face < 6; ++face) for (int y = 0; y < normalSize; ++y) {
        if (y % 16 == 0) geomorphology::detail::checkCancelled(stop);
        for (int x = 0; x < normalSize; ++x) {
            const glm::vec3 d = cubeDirection(face, 2.f * (x + .5f) / normalSize - 1.f,
                                             2.f * (y + .5f) / normalSize - 1.f);
            pixels.push_back(glm::packHalf4x16(glm::vec4(normalOffset(
                terrain, d, heightScale, 1.f / normalSize), terrain.sample(d, 3))));
        }
    }
    std::size_t previous = 0;
    for (int size = normalSize / 2; size >= 1; size /= 2) {
        geomorphology::detail::checkCancelled(stop);
        const std::size_t offset = pixels.size();
        for (int face = 0; face < 6; ++face) for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x) {
                glm::vec4 sum{};
                for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx)
                    sum += glm::unpackHalf4x16(pixels[previous + face * 4 * size * size +
                        (2 * y + dy) * 2 * size + 2 * x + dx]);
                pixels.push_back(glm::packHalf4x16(sum * .25f));
            }
        previous = offset;
    }
    return pixels;
}
} // namespace orbital
