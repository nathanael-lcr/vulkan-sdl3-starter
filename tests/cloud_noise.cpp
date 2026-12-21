#include "cloud_noise.hpp"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void run() {
    for (glm::vec3 p : {glm::vec3(.123f, .4f, .73f), glm::vec3(-.2f, .9f, .17f), glm::vec3(0.f)}) {
        const auto sample = cloud::periodicNoise(p);
        for (auto axis : {glm::vec3(1,0,0), glm::vec3(0,1,0), glm::vec3(0,0,1)})
            check(glm::length(sample - cloud::periodicNoise(p + axis)) < .0001f, "cloud noise is not periodic");
    }
    const auto pixels = cloud::noiseTexture();
    check(pixels == cloud::noiseTexture(), "cloud noise is not deterministic");
    std::size_t offset = 0, previous = 0;
    std::array<double, 4> minimum{255,255,255,255}, maximum{0,0,0,0};
    for (int level = 0; level < cloud::noiseLevels; ++level) {
        int size = cloud::noiseSize >> level;
        check(offset + std::size_t(size)*size*size*4 <= pixels.size(), "missing cloud mipmap");
        for (int z = 0; z < size; ++z) for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) for (int c = 0; c < 4; ++c) {
            auto index = offset + ((z*size+y)*size+x)*4+c;
            if (level == 0) {
                minimum[c] = std::min(minimum[c], double(pixels[index]));
                maximum[c] = std::max(maximum[c], double(pixels[index]));
            } else {
                unsigned sum = 0;
                for (int dz=0; dz<2; ++dz) for (int dy=0; dy<2; ++dy) for (int dx=0; dx<2; ++dx)
                    sum += pixels[previous + (((2*z+dz)*(2*size)+2*y+dy)*(2*size)+2*x+dx)*4+c];
                check(pixels[index] == (sum+4)/8, "cloud mip is not box filtered");
            }
        }
        previous = offset;
        offset += std::size_t(size)*size*size*4;
    }
    check(offset == pixels.size(), "incorrect cloud mipmap size");
    for (int c = 0; c < 4; ++c) check(maximum[c] - minimum[c] > 30, "cloud channel lacks variation");
}
}
int main() {
    try { run(); } catch (const std::exception& e) { std::cerr << "cloud_noise: " << e.what() << '\n'; return 1; }
}
