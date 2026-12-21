#include "orbital_normal.hpp"
#include "environment_parameters.hpp"
#include <iostream>

namespace {
void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}
}
int main() {
    try {
        geomorphology::Terrain terrain;
        terrain.width = 128;
        terrain.height = 64;
        terrain.cells.resize(terrain.width * terrain.height);
        for (auto& cell : terrain.cells) cell.first.w = .2f;
        auto pixels = orbital::normalTexture(terrain, .01f);
        check(pixels.size() == 2097150, "cube mip chain size");
        for (auto pixel : pixels)
            check(glm::length(glm::vec3(glm::unpackHalf4x16(pixel))) < 1e-6f, "flat planet normal");
        for (int y = 0; y < terrain.height; ++y) for (int x = 0; x < terrain.width; ++x) {
            const float lat = ((y + .5f) / terrain.height - .5f) * geomorphology::pi;
            const float lon = ((x + .5f) / terrain.width - .5f) * 2 * geomorphology::pi;
            terrain.cells[y * terrain.width + x].first.w = .4f * std::cos(lat) * std::cos(lon);
        }
        const auto d = glm::normalize(glm::vec3(.6f, .3f, .7f));
        const auto n = glm::normalize(d + orbital::normalOffset(terrain, d, .01f, .001f));
        const auto gradient = .4f * (glm::vec3(1, 0, 0) - d * d.x);
        const auto expected = glm::normalize(d - .01f * gradient / (1 + .004f * d.x));
        check(glm::length(n - expected) < .0002f, "spherical height gradient orientation");
        const auto edgeA = orbital::cubeDirection(0, -1, .25f);
        const auto edgeB = orbital::cubeDirection(4, 1, .25f);
        check(glm::length(edgeA - edgeB) < 1e-6f, "cube face boundary orientation");
        check(glm::length(orbital::normalOffset(terrain, edgeA, .01f, .001f) -
                          orbital::normalOffset(terrain, edgeB, .01f, .001f)) < 1e-6f, "normal continuity");
        pixels = orbital::normalTexture(terrain, .01f);
        std::size_t previous = 0;
        for (int size = orbital::normalSize / 2; size >= 1; size /= 2) {
            const auto offset = previous + 6 * 4 * size * size;
            for (int face = 0; face < 6; ++face) {
                glm::vec4 sum{};
                for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx)
                    sum += glm::unpackHalf4x16(pixels[previous + face * 4 * size * size + dy * 2 * size + dx]);
                check(pixels[offset + face * size * size] == glm::packHalf4x16(sum * .25f),
                      "prefiltered mip normals");
            }
            previous = offset;
        }
        std::stop_source stop;
        stop.request_stop();
        bool cancelled = false;
        try { orbital::normalTexture(terrain, .01f, stop.get_token()); }
        catch (const geomorphology::detail::GenerationCancelled&) { cancelled = true; }
        check(cancelled, "normal generation cancellation");
        const auto physical = environment::physical(50000, 50000.f / 6371.f, 80, 1);
        check(std::abs(physical.x - 6371.f) < .001f, "Earth physical radius");
        check(glm::length(physical - environment::physical(100000, 100000.f / 6371.f, 80, 1)) > 0.f &&
              std::abs(physical.x - environment::physical(100000, 100000.f / 6371.f, 80, 1).x) < .001f,
              "physical distances independent of internal units");
        std::cout << "Orbital normal tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
