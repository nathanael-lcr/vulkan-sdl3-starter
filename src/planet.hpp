#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <queue>
#include <stdexcept>
#include <vector>

// CPU-only, header-only cube-sphere. All distances and positions share one
// coordinate system. Lines are independent pairs; shared edges are not merged.
namespace planet {

struct Vec3 { double x, y, z; };
struct Color { float r, g, b, a; };
enum class Face : std::uint8_t { positive_x, negative_x, positive_y, negative_y, positive_z, negative_z };

struct Config {
    Vec3 center{0, 0, 0};
    double radius = 1;
    Vec3 camera{0, 0, 3};
    unsigned min_depth = 0;
    unsigned max_depth = 8; // At most 24.
    std::size_t max_leaves = 65536; // 6..1,000,000, including visible unsplit roots.
    double split_threshold = 1; // Split when patch size / camera distance exceeds this.
    bool horizon_culling = true;
    double max_elevation = 0; // Bounds the absolute displacement from radius.
};

struct Patch {
    Face face;
    unsigned depth;
    std::uint32_t x, y; // Coordinates in a 2^depth square on the face.
};
struct Vertex {
    Vec3 position;
    Color color;
    unsigned level;
};
struct Stats {
    std::size_t visited = 0; // Roots and children tested, including culled nodes.
    std::size_t culled = 0;
    std::size_t splits = 0;
    std::size_t leaves = 0;
    std::size_t lines = 0;
    unsigned deepest_level = 0;
    bool budget_limited = false; // min_depth is best-effort when the budget is exhausted.
};
struct Mesh {
    std::vector<Patch> leaves;
    std::vector<Vertex> vertices; // Two consecutive vertices per line, four lines per leaf.
    Stats stats;
};

namespace detail {
struct V { long double x, y, z; };
inline V add(V a, V b) { return {a.x+b.x, a.y+b.y, a.z+b.z}; }
inline V sub(V a, V b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
inline V mul(V a, long double s) { return {a.x*s, a.y*s, a.z*s}; }
inline long double dot(V a, V b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline long double length(V a) { return std::hypot(a.x, a.y, a.z); }
inline V unit(V a) { return mul(a, 1 / length(a)); }
inline V vec(Vec3 a) { return {a.x, a.y, a.z}; }
inline bool finite(Vec3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

inline V direction(Face face, long double u, long double v) {
    switch (face) {
    case Face::positive_x: return unit({1, u, v});
    case Face::negative_x: return unit({-1, u, v});
    case Face::positive_y: return unit({u, 1, v});
    case Face::negative_y: return unit({u, -1, v});
    case Face::positive_z: return unit({u, v, 1});
    case Face::negative_z: return unit({u, v, -1});
    }
    return {1, 0, 0};
}

inline Color color(unsigned level) {
    constexpr std::array<Color, 8> colors{{
        {0.35f, 0.75f, 1.0f, 1.0f}, {0.25f, 1.0f, 0.45f, 1.0f},
        {1.0f, 0.85f, 0.2f, 1.0f}, {1.0f, 0.45f, 0.15f, 1.0f},
        {1.0f, 0.25f, 0.4f, 1.0f}, {0.85f, 0.35f, 1.0f, 1.0f},
        {0.4f, 0.5f, 1.0f, 1.0f}, {0.25f, 1.0f, 0.9f, 1.0f}
    }};
    return colors[level % colors.size()];
}

struct Node {
    Patch patch;
    long double score;
    bool mandatory;
    std::uint64_t order;
};
struct LowerPriority {
    bool operator()(const Node& a, const Node& b) const {
        if (a.mandatory != b.mandatory) return !a.mandatory;
        if (a.score != b.score) return a.score < b.score;
        return a.order > b.order;
    }
};

inline void bounds(const Patch& p, long double& u, long double& v, long double& width) {
    width = std::ldexp(2.0L, -static_cast<int>(p.depth));
    u = -1 + width * p.x;
    v = -1 + width * p.y;
}
} // namespace detail

// Throws std::invalid_argument for non-finite/out-of-range inputs or coordinates
// that cannot be represented in the output. Rebuilds the adaptive tree per call.
inline Mesh generate(const Config& config, bool generate_wireframe = true) {
    using namespace detail;
    const long double max_double = std::numeric_limits<double>::max();
    if (!finite(config.center) || !finite(config.camera) ||
        !std::isfinite(config.radius) || config.radius <= 0 ||
        !std::isfinite(config.max_elevation) || config.max_elevation < 0 ||
        config.max_elevation >= config.radius ||
        !std::isfinite(config.split_threshold) || config.split_threshold <= 0 ||
        config.max_depth > 24 || config.min_depth > config.max_depth ||
        config.max_leaves < 6 || config.max_leaves > 1000000 ||
        std::abs(static_cast<long double>(config.center.x)) + config.radius > max_double ||
        std::abs(static_cast<long double>(config.center.y)) + config.radius > max_double ||
        std::abs(static_cast<long double>(config.center.z)) + config.radius > max_double) {
        throw std::invalid_argument("invalid planet configuration");
    }
    const V camera = sub(vec(config.camera), vec(config.center));
    const long double camera_distance = length(camera);
    if (!std::isfinite(camera_distance)) {
        throw std::invalid_argument("camera distance is not representable");
    }
    const long double inner_radius = config.radius - config.max_elevation;
    const long double outer_radius = config.radius + config.max_elevation;
    // Refine around the nearest radius of the displacement shell, rather than
    // subtracting its full thickness from every patch's distance.
    const long double lod_radius = std::clamp(camera_distance, inner_radius, outer_radius);
    const bool cull = config.horizon_culling && camera_distance > outer_radius;
    const V camera_direction = cull ? mul(camera, 1 / camera_distance) : V{0, 0, 0};
    const long double horizon_cosine = cull ?
        (inner_radius / camera_distance) * (inner_radius / outer_radius) -
        std::sqrt(std::max(0.0L, 1 - (inner_radius / camera_distance) * (inner_radius / camera_distance))) *
        std::sqrt(std::max(0.0L, 1 - (inner_radius / outer_radius) * (inner_radius / outer_radius))) : -1;
    Mesh mesh;
    std::priority_queue<Node, std::vector<Node>, LowerPriority> queue;
    std::uint64_t order = 0;

    const auto visit = [&](Patch p) {
        ++mesh.stats.visited;
        long double u, v, width;
        bounds(p, u, v, width);
        const V middle = direction(p.face, u + width/2, v + width/2);
        long double cos_radius = 1;
        for (int dy = 0; dy <= 1; ++dy)
            for (int dx = 0; dx <= 1; ++dx)
                cos_radius = std::min(cos_radius, dot(middle, direction(p.face, u + dx*width, v + dy*width)));
        cos_radius = std::clamp(cos_radius, -1.0L, 1.0L);

        if (cull) {
            // The patch lies in the convex cone through its four corners.
            const long double h = std::clamp(dot(camera_direction, middle), -1.0L, 1.0L);
            const long double max_dot = h >= cos_radius ? 1 :
                h*cos_radius + std::sqrt(std::max(0.0L, 1-h*h)) *
                                   std::sqrt(std::max(0.0L, 1-cos_radius*cos_radius));
            if (max_dot < horizon_cosine - 1e-12L) {
                ++mesh.stats.culled;
                return;
            }
        }
        const long double chord = std::sqrt(std::max(0.0L, 2*(1-cos_radius)));
        const long double distance = length(sub(camera, mul(middle, lod_radius)));
        const long double relative_distance =
            std::max(distance / config.radius - chord * lod_radius / config.radius, 1e-12L);
        queue.push({p, width / relative_distance, p.depth < config.min_depth, order++});
    };

    for (unsigned face = 0; face < 6; ++face)
        visit({static_cast<Face>(face), 0, 0, 0});

    while (!queue.empty()) {
        const Node node = queue.top();
        queue.pop();
        const Patch p = node.patch;
        const bool wants_split = p.depth < config.max_depth &&
            (node.mandatory || node.score > config.split_threshold);
        if (wants_split && mesh.leaves.size() + queue.size() + 4 <= config.max_leaves) {
            ++mesh.stats.splits;
            for (std::uint32_t y = 0; y < 2; ++y)
                for (std::uint32_t x = 0; x < 2; ++x)
                    visit({p.face, p.depth + 1, 2*p.x + x, 2*p.y + y});
        } else {
            if (wants_split) mesh.stats.budget_limited = true;
            mesh.leaves.push_back(p);
            mesh.stats.deepest_level = std::max(mesh.stats.deepest_level, p.depth);
        }
    }
    mesh.stats.leaves = mesh.leaves.size();
    mesh.stats.lines = mesh.leaves.size() * 4;
    if (!generate_wireframe) return mesh;
    mesh.vertices.reserve(mesh.stats.lines * 2);
    for (const Patch& p : mesh.leaves) {
        long double u, v, width;
        bounds(p, u, v, width);
        const std::array<V, 4> corners{{
            direction(p.face, u, v), direction(p.face, u + width, v),
            direction(p.face, u + width, v + width), direction(p.face, u, v + width)
        }};
        for (unsigned i = 0; i < 4; ++i) {
            for (unsigned index : {i, (i + 1) % 4}) {
                const V position = add(vec(config.center), mul(corners[index], config.radius));
                mesh.vertices.push_back({{static_cast<double>(position.x), static_cast<double>(position.y),
                                          static_cast<double>(position.z)}, color(p.depth), p.depth});
            }
        }
    }
    return mesh;
}
} // namespace planet
