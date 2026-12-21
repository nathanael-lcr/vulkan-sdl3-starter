#include "water_normal.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void run() {
    for (glm::vec2 uv : {glm::vec2(.1f, .4f), glm::vec2(-.2f, .9f), glm::vec2(.0f, .0f)}) {
        const auto n = water::periodicNormal(uv);
        check(glm::length(n - water::periodicNormal(uv + glm::vec2(1, 0))) < 1e-5f &&
              glm::length(n - water::periodicNormal(uv + glm::vec2(0, 1))) < 1e-5f,
              "water normal map does not tile");
        check(std::abs(glm::length(n) - 1.0f) < 1e-6f && n.z > 0.0f,
              "invalid water normal");
    }
    const auto pixels = water::normalTexture();
    check(pixels == water::normalTexture(), "water normal map is not reproducible");
    std::size_t offset = 0;
    double nearVariance = 0.0, farVariance = 0.0;
    for (int level = 0; level < water::normalLevels; ++level) {
        const int size = water::normalSize >> level;
        double variance = 0.0;
        check(offset + size * size * 4 <= pixels.size(), "missing water mipmap");
        for (int i = 0; i < size * size; ++i) {
            const auto index = offset + i * 4;
            const glm::vec3 n = glm::vec3(pixels[index], pixels[index + 1], pixels[index + 2]) / 127.5f - 1.0f;
            check(n.z > .7f && pixels[index + 3] == 255, "invalid encoded water normal");
            variance += n.x * n.x + n.y * n.y;
        }
        if (level == 0) nearVariance = variance / (size * size);
        if (level == water::normalLevels - 1) farVariance = variance;
        offset += size * size * 4;
    }
    check(offset == pixels.size(), "incorrect water mipmap offsets");
    check(nearVariance > .01 && farVariance < .01 * nearVariance,
          "water mipmaps do not attenuate unresolved waves");
}
}

int main() {
    try { run(); } catch (const std::exception& e) {
        std::cerr << "water_normal: " << e.what() << '\n';
        return 1;
    }
}
