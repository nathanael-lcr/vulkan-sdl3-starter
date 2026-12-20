#include "gpu_selection.hpp"

#include <cstdlib>
#include <iostream>

int main() {
    const std::vector<GpuCandidate> gpus{
        {VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU, true},
        {VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, true},
        {VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, false},
        {VK_PHYSICAL_DEVICE_TYPE_CPU, true},
    };
    const std::vector<GpuCandidate> fallback{
        {VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, false},
        {VK_PHYSICAL_DEVICE_TYPE_CPU, true},
        {VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU, true},
    };
    if (chooseGpu(gpus, std::nullopt) != 1 ||
        chooseGpu(gpus, 0) != 0 ||
        chooseGpu(gpus, 2).has_value() ||
        chooseGpu(gpus, 42).has_value() ||
        chooseGpu(fallback, std::nullopt) != 2 ||
        chooseGpu({{VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, false}}, std::nullopt).has_value() ||
        chooseGpu({}, std::nullopt).has_value()) {
        std::cerr << "Échec de la sélection du GPU\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
