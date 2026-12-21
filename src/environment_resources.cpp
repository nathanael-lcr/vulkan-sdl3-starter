#include "environment_parameters.hpp"
#include "cloud_noise.hpp"

namespace environment {
std::vector<std::uint8_t> cloudNoise() { return cloud::noiseTexture(); }
} // namespace environment
