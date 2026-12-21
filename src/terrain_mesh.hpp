#pragma once

#include "planet.hpp"

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace terrain {

struct GridVertex { float u, v, skirt; };
struct Instance { float face, u, v, width, level; };
struct Grid {
    std::vector<GridVertex> vertices;
    std::vector<std::uint32_t> triangles, lines;
};

// resolution is the number of cells per side. Vertices are row-major; each
// skirt edge has its own duplicated corners. Surface triangles are CCW in UV.
// Face mappings may reverse that winding, so render with culling disabled.
inline Grid makeGrid(unsigned resolution) {
    if (resolution < 2 || resolution > 64)
        throw std::invalid_argument("terrain resolution must be in [2, 64]");

    const unsigned n = resolution;
    const unsigned stride = n + 1;
    Grid grid;
    grid.vertices.reserve(stride * stride + 4 * stride);
    grid.triangles.reserve(6 * n * n + 24 * n);
    grid.lines.reserve(4 * n * stride + 2 * n * n);
    for (unsigned y = 0; y <= n; ++y)
        for (unsigned x = 0; x <= n; ++x)
            grid.vertices.push_back({float(x) / n, float(y) / n, 0.0f});

    for (unsigned y = 0; y < n; ++y) {
        for (unsigned x = 0; x < n; ++x) {
            const std::uint32_t a = y * stride + x, b = a + 1;
            const std::uint32_t d = a + stride, c = d + 1;
            grid.triangles.insert(grid.triangles.end(), {a, b, c, a, c, d});
            grid.lines.insert(grid.lines.end(), {a, c});
        }
    }
    for (unsigned y = 0; y <= n; ++y)
        for (unsigned x = 0; x < n; ++x) {
            const std::uint32_t a = y * stride + x;
            grid.lines.insert(grid.lines.end(), {a, a + 1});
        }
    for (unsigned x = 0; x <= n; ++x)
        for (unsigned y = 0; y < n; ++y) {
            const std::uint32_t a = y * stride + x;
            grid.lines.insert(grid.lines.end(), {a, a + stride});
        }

    // Counterclockwise perimeter: each side wall reverses its surface edge.
    for (unsigned edge = 0; edge < 4; ++edge) {
        const auto boundary = [=](unsigned i) -> std::uint32_t {
            switch (edge) {
            case 0: return i;
            case 1: return i * stride + n;
            case 2: return n * stride + n - i;
            default: return (n - i) * stride;
            }
        };
        const auto start = static_cast<std::uint32_t>(grid.vertices.size());
        for (unsigned i = 0; i <= n; ++i) {
            const auto v = grid.vertices[boundary(i)];
            grid.vertices.push_back({v.u, v.v, 1.0f});
        }
        for (unsigned i = 0; i < n; ++i) {
            const auto a = boundary(i), b = boundary(i + 1);
            grid.triangles.insert(grid.triangles.end(),
                                  {a, start + i, b, b, start + i, start + i + 1});
        }
    }
    return grid;
}

// u,v are the lower corner in cube-face coordinates, not the patch centre.
// The supported depth matches planet::generate and retains float precision.
inline std::vector<Instance> makeInstances(const std::vector<planet::Patch>& leaves) {
    std::vector<Instance> instances;
    instances.reserve(leaves.size());
    for (const auto& patch : leaves) {
        if (static_cast<unsigned>(patch.face) > 5 || patch.depth > 24 ||
            patch.x >= (std::uint32_t{1} << patch.depth) ||
            patch.y >= (std::uint32_t{1} << patch.depth))
            throw std::invalid_argument("invalid planet patch");
        const double width = std::ldexp(2.0, -static_cast<int>(patch.depth));
        instances.push_back({static_cast<float>(patch.face),
                             static_cast<float>(-1.0 + width * patch.x),
                             static_cast<float>(-1.0 + width * patch.y),
                             static_cast<float>(width), static_cast<float>(patch.depth)});
    }
    return instances;
}
} // namespace terrain
