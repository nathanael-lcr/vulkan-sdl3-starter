#pragma once

#include <vulkan/vulkan.h>

#include <cstddef>
#include <optional>
#include <vector>

struct GpuCandidate {
    VkPhysicalDeviceType type;
    bool compatible;
};

inline int gpuPriority(VkPhysicalDeviceType type) {
    switch (type) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 3;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 2;
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return 0;
    default: return 1;
    }
}

// Sans choix explicite, préférer le GPU dédié compatible, puis l'intégré.
// En cas d'égalité, conserver l'ordre d'énumération du pilote Vulkan.
inline std::optional<std::size_t> chooseGpu(
    const std::vector<GpuCandidate>& candidates, std::optional<std::size_t> requested) {
    if (requested) {
        if (*requested < candidates.size() && candidates[*requested].compatible) return requested;
        return std::nullopt;
    }
    std::optional<std::size_t> best;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        if (candidates[i].compatible &&
            (!best || gpuPriority(candidates[i].type) > gpuPriority(candidates[*best].type))) {
            best = i;
        }
    }
    return best;
}
