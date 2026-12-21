#include "planet.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <tuple>

namespace {
void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "planet: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}
using Key = std::tuple<unsigned, unsigned, std::uint32_t, std::uint32_t>;
Key key(const planet::Patch& p) {
    return {static_cast<unsigned>(p.face), p.depth, p.x, p.y};
}

planet::Vec3 direction(planet::Face face, double u, double v) {
    planet::Vec3 p{};
    switch (face) {
    case planet::Face::positive_x: p = {1, u, v}; break;
    case planet::Face::negative_x: p = {-1, u, v}; break;
    case planet::Face::positive_y: p = {u, 1, v}; break;
    case planet::Face::negative_y: p = {u, -1, v}; break;
    case planet::Face::positive_z: p = {u, v, 1}; break;
    case planet::Face::negative_z: p = {u, v, -1}; break;
    }
    const double n = std::hypot(p.x, p.y, p.z);
    return {p.x/n, p.y/n, p.z/n};
}

void geometry_and_stats() {
    planet::Config c;
    c.center = {10, -5, 2};
    c.radius = 3;
    c.camera = {10, -5, 20};
    c.horizon_culling = false;
    c.min_depth = c.max_depth = 2;
    auto m = planet::generate(c);
    check(m.leaves.size() == 6*16 && m.vertices.size() == 8*m.leaves.size(), "uniform geometry count");
    check(m.stats.visited == 126 && m.stats.splits == 30 && m.stats.culled == 0 &&
          m.stats.lines == 4*m.stats.leaves && m.stats.deepest_level == 2 &&
          !m.stats.budget_limited, "uniform statistics");
    std::set<Key> patches;
    for (const auto& p : m.leaves)
        check(p.depth == 2 && p.x < 4 && p.y < 4 && patches.insert(key(p)).second, "patch identity");
    for (const auto& vertex : m.vertices) {
        const auto& p = vertex.position;
        check(std::abs(std::hypot(p.x-c.center.x, p.y-c.center.y, p.z-c.center.z)-c.radius) < 1e-12,
              "vertex on translated sphere");
        check(vertex.level == 2 && vertex.color.r >= 0 && vertex.color.r <= 1 &&
              vertex.color.g >= 0 && vertex.color.g <= 1 && vertex.color.b >= 0 &&
              vertex.color.b <= 1 && vertex.color.a == 1, "vertex level and color");
    }
    for (std::size_t i = 0; i < m.vertices.size(); i += 8) {
        for (std::size_t edge = 0; edge < 4; ++edge) {
            const auto& a = m.vertices[i + 2*edge + 1].position;
            const auto& b = m.vertices[i + 2*((edge+1)%4)].position;
            check(a.x == b.x && a.y == b.y && a.z == b.z, "closed line loop");
        }
    }
}

void lod_and_budget() {
    planet::Config c;
    c.horizon_culling = false;
    c.max_depth = 5;
    c.camera = {0, 0, 1000};
    auto far = planet::generate(c);
    c.camera = {0, 0, 1.1};
    auto near = planet::generate(c);
    check(far.stats.leaves == 6 && near.stats.leaves > far.stats.leaves, "distance LOD");
    check(near.stats.deepest_level == c.max_depth, "LOD depth limit");
    check(std::any_of(near.leaves.begin(), near.leaves.end(), [](const auto& p) { return p.depth < 5; }),
          "adaptive levels");
    c.min_depth = c.max_depth = 5;
    c.max_leaves = 11;
    auto limited = planet::generate(c);
    check(limited.stats.leaves <= c.max_leaves && limited.stats.leaves == 9 &&
          limited.stats.budget_limited && limited.stats.splits == 1, "leaf budget");
    c.max_leaves = 6;
    limited = planet::generate(c);
    check(limited.stats.leaves == 6 && limited.stats.budget_limited, "root budget");
    c.max_depth = c.min_depth = 0;
    auto roots = planet::generate(c);
    check(roots.stats.leaves == 6 && !roots.stats.budget_limited, "depth zero");
}

void horizon() {
    planet::Config c;
    c.radius = 2;
    c.center = {8, -4, 3};
    c.min_depth = c.max_depth = 4;
    c.horizon_culling = false;
    c.camera = {10.5, -2.7, 7};
    const auto full = planet::generate(c);
    c.horizon_culling = true;
    for (const planet::Vec3 position : {planet::Vec3{10.5, -2.7, 7},
                                        planet::Vec3{8, -4, 5.000001},
                                        planet::Vec3{-1000, 700, -400}}) {
        c.camera = position;
        const auto visible = planet::generate(c);
        check(visible.stats.culled > 0 && visible.stats.leaves < full.stats.leaves, "horizon culling");
        check(visible.stats.visited == 6 + 4*visible.stats.splits &&
              visible.stats.visited == visible.stats.culled + visible.stats.splits + visible.stats.leaves,
              "culled tree accounting");
        std::set<Key> retained;
        for (const auto& p : visible.leaves) retained.insert(key(p));
        const planet::Vec3 camera{c.camera.x-c.center.x, c.camera.y-c.center.y, c.camera.z-c.center.z};
        // At fixed depth, every patch containing a sampled visible point must survive.
        for (const auto& p : full.leaves) {
            if (retained.count(key(p))) continue;
            const double width = std::ldexp(2.0, -static_cast<int>(p.depth));
            for (int y = 0; y <= 8; ++y) for (int x = 0; x <= 8; ++x) {
                const auto d = direction(p.face, -1 + width*(p.x+x/8.0), -1 + width*(p.y+y/8.0));
                check(camera.x*d.x + camera.y*d.y + camera.z*d.z < c.radius + 1e-10,
                      "visible surface incorrectly culled");
            }
        }
    }
    c.camera = c.center;
    auto inside = planet::generate(c);
    check(inside.stats.culled == 0 && inside.stats.leaves == full.stats.leaves, "camera inside sphere");
    c.camera = {c.center.x + c.radius, c.center.y, c.center.z};
    check(planet::generate(c).stats.culled == 0, "camera on surface");
}

void elevated_horizon() {
    planet::Config c;
    c.camera = {0, 0, 3};
    c.max_elevation = 0.2;
    c.min_depth = c.max_depth = 4;
    c.horizon_culling = false;
    const auto full = planet::generate(c, false);
    check(full.vertices.empty() && full.stats.leaves == full.leaves.size(), "instance-only quadtree");
    c.horizon_culling = true;
    const auto visible = planet::generate(c, false);
    std::set<Key> retained;
    for (const auto& p : visible.leaves) retained.insert(key(p));
    const double inner = c.radius - c.max_elevation;
    const double outer = c.radius + c.max_elevation;
    for (const auto& p : full.leaves) {
        if (retained.count(key(p))) continue;
        const double width = std::ldexp(2.0, -static_cast<int>(p.depth));
        for (int y = 0; y <= 4; ++y) for (int x = 0; x <= 4; ++x) {
            const auto d = direction(p.face, -1 + width*(p.x+x/4.0), -1 + width*(p.y+y/4.0));
            const planet::Vec3 ray{outer*d.x, outer*d.y, outer*d.z - c.camera.z};
            const double ray2 = ray.x*ray.x + ray.y*ray.y + ray.z*ray.z;
            const double t = std::clamp(-c.camera.z*ray.z/ray2, 0.0, 1.0);
            const double closest2 = (ray.x*t)*(ray.x*t) + (ray.y*t)*(ray.y*t) +
                                    (c.camera.z + ray.z*t)*(c.camera.z + ray.z*t);
            check(closest2 < inner*inner + 1e-10, "visible elevated terrain incorrectly culled");
        }
    }
    c.camera = {0, 0, 1.1};
    check(planet::generate(c, false).stats.culled == 0, "camera inside elevation bound");
}

void elevated_lod() {
    planet::Config c;
    c.radius = 10000;
    c.max_elevation = 1000;
    c.camera = {0, 0, 10002};
    c.min_depth = 4;
    c.max_depth = 12;
    c.max_leaves = 20000;
    c.split_threshold = 0.25;
    auto near = planet::generate(c, false);
    check(near.stats.deepest_level == 12 && !near.stats.budget_limited,
          "surface LOD retains detail without exhausting budget");
    check(near.stats.leaves < 8000, "elevation shell does not over-refine nearby patches");
    c.camera = {0, 0, 10998};
    near = planet::generate(c, false);
    check(near.stats.deepest_level == 12 && !near.stats.budget_limited,
          "mountain-top LOD retains detail");
}

void invalid_inputs() {
    planet::Config c;
    const auto rejected = [](const planet::Config& config) {
        try { (void)planet::generate(config); } catch (const std::invalid_argument&) { return true; }
        return false;
    };
    c.radius = 0; check(rejected(c), "zero radius");
    c.radius = std::numeric_limits<double>::quiet_NaN(); check(rejected(c), "NaN radius");
    c = {}; c.camera.x = std::numeric_limits<double>::infinity(); check(rejected(c), "infinite camera");
    c = {}; c.split_threshold = 0; check(rejected(c), "zero threshold");
    c = {}; c.max_depth = 25; check(rejected(c), "depth overflow");
    c = {}; c.min_depth = 2; c.max_depth = 1; check(rejected(c), "inverted depth range");
    c = {}; c.max_leaves = 5; check(rejected(c), "small budget");
    c = {}; c.max_leaves = 1000001; check(rejected(c), "large budget");
    c = {}; c.max_elevation = 1; check(rejected(c), "elevation exceeds radius");
    c = {}; c.center.x = std::numeric_limits<double>::max(); c.radius = c.center.x;
    check(rejected(c), "unrepresentable geometry");
}
} // namespace

int main() {
    geometry_and_stats();
    lod_and_budget();
    horizon();
    elevated_horizon();
    elevated_lod();
    invalid_inputs();
}
