#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include "terrain_visibility.hpp"
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "terrain_mesh: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

using Index = std::uint32_t;
using Triangle = std::array<Index, 3>;
Triangle canonical(Triangle t) {
    std::sort(t.begin(), t.end());
    return t;
}
Triangle oriented(Triangle t) {
    std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
    return t;
}

void grid(unsigned n) {
    const auto mesh = terrain::makeGrid(n);
    const unsigned stride = n + 1, base = stride * stride;
    check(mesh.vertices.size() == base + 4 * stride, "vertex count");
    check(mesh.triangles.size() == 6 * n * n + 24 * n, "triangle index count");
    check(mesh.lines.size() == 4 * n * stride + 2 * n * n, "line index count");
    for (unsigned y = 0; y <= n; ++y)
        for (unsigned x = 0; x <= n; ++x) {
            const auto v = mesh.vertices[y * stride + x];
            check(v.u == float(x) / n && v.v == float(y) / n && v.skirt == 0,
                  "regular surface coordinates");
        }

    std::set<std::pair<Index, Index>> expected_lines, actual_lines;
    for (unsigned y = 0; y <= n; ++y)
        for (unsigned x = 0; x <= n; ++x) {
            const Index i = y * stride + x;
            if (x < n) expected_lines.insert({i, i + 1});
            if (y < n) expected_lines.insert({i, i + stride});
            if (x < n && y < n) expected_lines.insert({i, i + stride + 1});
        }
    for (std::size_t i = 0; i < mesh.lines.size(); i += 2) {
        auto a = mesh.lines[i], b = mesh.lines[i + 1];
        check(a < base && b < base, "lines exclude skirts and invalid indices");
        if (a > b) std::swap(a, b);
        check(actual_lines.insert({a, b}).second, "duplicate grid line");
    }
    check(actual_lines == expected_lines, "grid lines must cover the surface triangle edges");

    const auto boundary = [=](unsigned edge, unsigned i) -> Index {
        switch (edge) {
        case 0: return i;
        case 1: return i * stride + n;
        case 2: return n * stride + n - i;
        default: return (n - i) * stride;
        }
    };
    std::multiset<Triangle> expected_skirts, actual_skirts;
    for (unsigned edge = 0; edge < 4; ++edge) {
        const Index start = base + edge * stride;
        for (unsigned i = 0; i <= n; ++i) {
            const auto a = mesh.vertices[boundary(edge, i)], b = mesh.vertices[start + i];
            check(a.u == b.u && a.v == b.v && b.skirt == 1, "skirt duplicate");
        }
        for (unsigned i = 0; i < n; ++i) {
            const auto a = boundary(edge, i), b = boundary(edge, i + 1);
            expected_skirts.insert(oriented({a, start + i, b}));
            expected_skirts.insert(oriented({b, start + i, start + i + 1}));
        }
    }

    std::vector<unsigned> cells(n * n, 0);
    std::vector<Triangle> first_triangle(n * n);
    for (std::size_t i = 0; i < mesh.triangles.size(); i += 3) {
        const Triangle t{mesh.triangles[i], mesh.triangles[i + 1], mesh.triangles[i + 2]};
        check(t[0] < mesh.vertices.size() && t[1] < mesh.vertices.size() &&
              t[2] < mesh.vertices.size(), "triangle indices in range");
        check(t[0] != t[1] && t[1] != t[2] && t[2] != t[0], "distinct triangle indices");
        if (t[0] >= base || t[1] >= base || t[2] >= base) {
            actual_skirts.insert(oriented(t));
            continue;
        }
        const auto a = mesh.vertices[t[0]], b = mesh.vertices[t[1]], c = mesh.vertices[t[2]];
        const float cross = (b.u - a.u) * (c.v - a.v) - (b.v - a.v) * (c.u - a.u);
        check(cross > 0 && std::abs(cross - 1.0f / (n * n)) < 1e-6f,
              "surface triangle area and winding");
        const unsigned min_x = std::min({t[0] % stride, t[1] % stride, t[2] % stride});
        const unsigned max_x = std::max({t[0] % stride, t[1] % stride, t[2] % stride});
        const unsigned min_y = std::min({t[0] / stride, t[1] / stride, t[2] / stride});
        const unsigned max_y = std::max({t[0] / stride, t[1] / stride, t[2] / stride});
        check(max_x == min_x + 1 && max_y == min_y + 1, "surface triangle within one cell");
        const auto cell = min_y * n + min_x;
        if (++cells[cell] == 1) {
            first_triangle[cell] = canonical(t);
        } else if (cells[cell] == 2) {
            const auto first = first_triangle[cell], second = canonical(t);
            std::vector<Index> shared;
            std::set_intersection(first.begin(), first.end(), second.begin(), second.end(),
                                  std::back_inserter(shared));
            check(shared.size() == 2 && shared[0] % stride != shared[1] % stride &&
                  shared[0] / stride != shared[1] / stride,
                  "surface triangles meet on a diagonal");
        }
    }
    check(std::all_of(cells.begin(), cells.end(), [](unsigned count) { return count == 2; }),
          "two surface triangles per cell");
    check(actual_skirts == expected_skirts, "skirt triangles cover every boundary segment");
}

void instances() {
    using planet::Face;
    check(terrain::makeInstances({}).empty(), "empty leaves");
    std::vector<planet::Patch> patches;
    for (unsigned face = 0; face < 6; ++face)
        for (unsigned depth = 0; depth <= 5; ++depth)
            for (unsigned y = 0; y < (1u << depth); ++y)
                for (unsigned x = 0; x < (1u << depth); ++x)
                    patches.push_back({static_cast<Face>(face), depth, x, y});
    patches.push_back({Face::negative_z, 24, (1u << 24) - 1, (1u << 24) - 1});
    const auto result = terrain::makeInstances(patches);
    check(result.size() == patches.size(), "instance count");
    for (std::size_t i = 0; i < patches.size(); ++i) {
        const auto p = patches[i];
        const auto v = result[i];
        const double width = std::ldexp(2.0, -static_cast<int>(p.depth));
        check(v.face == static_cast<float>(p.face) && v.level == float(p.depth) &&
              v.width == float(width) && v.u == float(-1 + width * p.x) &&
              v.v == float(-1 + width * p.y), "instance face, origin, width and level");
        check(v.u >= -1 && v.v >= -1 && double(v.u) + v.width <= 1 &&
              double(v.v) + v.width <= 1, "instance inside face");
    }

    const auto frustum = [] {
        planet::Config config;
        config.horizon_culling = false;
        config.min_depth = config.max_depth = 4;
        const auto mesh = planet::generate(config, false);
        const auto patches = terrain::makeInstances(mesh.leaves);
        const glm::mat4 view = glm::lookAt(glm::vec3(0, 0, 3), glm::vec3(0), glm::vec3(0, 1, 0));
        const glm::mat4 projection = glm::perspective(glm::radians(12.0f), 1.0f, 0.1f, 10.0f);
        const glm::mat4 matrix = projection * view;
        const auto planes = terrain::frustumPlanes(matrix);
        unsigned culled = 0, retained = 0;
        for (const auto& patch : patches) {
            const bool keep = terrain::visible(patch, 1.0f, 0.2f, planes);
            keep ? ++retained : ++culled;
            if (keep) continue;
            for (int y = 0; y <= 4; ++y) for (int x = 0; x <= 4; ++x) {
                const float u = patch.u + patch.width * x / 4.0f;
                const float v = patch.v + patch.width * y / 4.0f;
                glm::vec3 cube;
                switch (static_cast<int>(patch.face)) {
                case 0: cube = {1, u, v}; break;
                case 1: cube = {-1, u, v}; break;
                case 2: cube = {u, 1, v}; break;
                case 3: cube = {u, -1, v}; break;
                case 4: cube = {u, v, 1}; break;
                default: cube = {u, v, -1}; break;
                }
                for (float radius : {0.8f, 1.0f, 1.2f}) {
                    const glm::vec4 clip = matrix * glm::vec4(glm::normalize(cube) * radius, 1.0f);
                    const bool inside = clip.w > 0 && clip.x >= -clip.w && clip.x <= clip.w &&
                        clip.y >= -clip.w && clip.y <= clip.w && clip.z >= 0 && clip.z <= clip.w;
                    check(!inside, "visible displaced patch incorrectly culled by frustum");
                }
            }
        }
        check(culled > 0 && retained > 0, "frustum culling rejects some patches");
    };
    frustum();

    planet::Config config;
    config.max_depth = 4;
    const auto generated = planet::generate(config);
    check(terrain::makeInstances(generated.leaves).size() == generated.leaves.size(),
          "generated planet leaves accepted");
    const auto rejected = [](planet::Patch p) {
        try { (void)terrain::makeInstances({p}); }
        catch (const std::invalid_argument&) { return true; }
        return false;
    };
    check(rejected({static_cast<Face>(6), 0, 0, 0}), "invalid face");
    check(rejected({Face::positive_x, 25, 0, 0}), "depth above planet limit");
    check(rejected({Face::positive_x, std::numeric_limits<unsigned>::max(), 0, 0}),
          "extreme depth");
    check(rejected({Face::positive_x, 0, 1, 0}) && rejected({Face::positive_x, 2, 0, 4}),
          "out of bounds patch coordinates");
}
} // namespace

int main() {
    for (unsigned n = 2; n <= 64; ++n) grid(n);
    for (unsigned n : {0u, 1u, 65u, std::numeric_limits<unsigned>::max()}) {
        bool rejected = false;
        try { (void)terrain::makeGrid(n); }
        catch (const std::invalid_argument&) { rejected = true; }
        check(rejected, "invalid resolution");
    }
    instances();
}
