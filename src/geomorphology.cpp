#include "geomorphology.hpp"

namespace geomorphology {
namespace {
Settings tectonicKey(Settings s) {
    s.fluvialSteps = 0;
    s.erodibility = s.areaExponent = s.detailStrength = s.seaLevel = s.heightScale = 0.0f;
    s.slopeExponent = s.flowConcentration = 1.0f;
    return s;
}
Settings fluvialKey(Settings s) {
    s.detailStrength = 0.0f;
    return s;
}
Terrain finish(const Settings& s, const detail::Grid& grid, const std::vector<float>& initial,
               const std::vector<float>& uplift, const std::vector<float>& fluvial,
               const std::vector<detail::ProvinceField>& fields, std::vector<float>& heights,
               detail::Routing& routing, std::stop_token stop) {
    heights = fluvial;
    detail::checkCancelled(stop);
    detail::details(grid, s, heights, stop);
    detail::route(grid, heights, s.seaLevel, routing, s.flowConcentration, stop);
    Terrain terrain{s.width, s.width / 2, std::vector<Cell>(grid.count)};
    const float areaScale = (512.0f / grid.width) * (512.0f / grid.width);
    for (int i = 0; i < grid.count; ++i) {
        if (i % 4096 == 0) detail::checkCancelled(stop);
        terrain.cells[i].first = glm::clamp(
            glm::vec4(uplift[i], initial[i], fluvial[i], routing.filled[i]), glm::vec4(-1), glm::vec4(1));
        terrain.cells[i].second = {0.0f, 0.0f, std::log1p(routing.area[i] * areaScale),
                                   static_cast<float>(fields[i].kind)};
    }
    return terrain;
}
}

Terrain generate(const Settings& s, const detail::Grid& grid) {
    validate(s);
    if (grid.width != s.width) throw std::invalid_argument("geomorphology grid resolution mismatch");
    std::vector<float> initial(grid.count), uplift(grid.count), heights;
    std::vector<detail::ProvinceField> fields;
    detail::tectonics(grid, s, initial, uplift, &fields);
    auto fluvial = initial;
    detail::Routing routing;
    detail::fluvial(grid, s, uplift, fluvial, &fields, {}, &routing);
    return finish(s, grid, initial, uplift, fluvial, fields, heights, routing, {});
}

Terrain generate(const Settings& s) {
    validate(s);
    return generate(s, detail::Grid(s.width));
}

Terrain Generator::generate(const Settings& s, std::stop_token stop) {
    validate(s);
    detail::checkCancelled(stop);
    cacheStats = {};
    if (!grid_ || grid_->width != s.width) {
        tectonicKey_.reset();
        fluvialKey_.reset();
        grid_ = std::make_unique<detail::Grid>(s.width, stop);
        initial_.resize(grid_->count);
        uplift_.resize(grid_->count);
    }
    const auto tk = tectonicKey(s), fk = fluvialKey(s);
    cacheStats.tectonics = tectonicKey_ && *tectonicKey_ == tk;
    if (!cacheStats.tectonics) {
        tectonicKey_.reset();
        fluvialKey_.reset();
        detail::tectonics(*grid_, s, initial_, uplift_, &fields_, stop);
        tectonicKey_ = tk;
    }
    cacheStats.fluvial = fluvialKey_ && *fluvialKey_ == fk;
    if (cacheStats.fluvial) cacheStats.fluvialSteps = s.fluvialSteps;
    if (!cacheStats.fluvial) {
        auto previous = fk;
        if (fluvialKey_) {
            previous.fluvialSteps = fluvialKey_->fluvialSteps;
            if (previous == *fluvialKey_ && s.fluvialSteps > previous.fluvialSteps)
                cacheStats.fluvialSteps = previous.fluvialSteps;
        }
        fluvialKey_.reset();
        if (cacheStats.fluvialSteps == 0) fluvial_ = initial_;
        auto remaining = s;
        remaining.fluvialSteps -= cacheStats.fluvialSteps;
        detail::fluvial(*grid_, remaining, uplift_, fluvial_, &fields_, stop, &routing_);
        fluvialKey_ = fk;
    }
    return finish(s, *grid_, initial_, uplift_, fluvial_, fields_, heights_, routing_, stop);
}
} // namespace geomorphology
