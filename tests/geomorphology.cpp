#include "geomorphology.hpp"

#include <cmath>
#include <iostream>
#include <queue>
#include <stdexcept>

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void provinceTests() {
    using namespace geomorphology;
    Settings s;
    s.width = 128;
    s.rangeScale = 1.0f;
    s.widthRadians = 0.12f;
    s.ridgeComplexity = 0.6f;
    s.heightScale = 0.1f;
    s.initialVariation = 0.0f;
    s.detailStrength = 0.0f;
    s.continentNoiseStrength = 0.0f;
    const detail::Grid g(s.width);
    {
        std::vector<float> base(g.count), baseUplift(g.count), changed(g.count), changedUplift(g.count);
        detail::tectonics(g, s, base, baseUplift);
        auto noisy = s;
        noisy.continentNoiseStrength = 0.3f;
        detail::tectonics(g, noisy, changed, changedUplift);
        check(changed != base, "continental noise does not affect terrain");
        auto oneOctave = noisy;
        oneOctave.continentNoiseOctaves = 1;
        std::vector<float> single(g.count), singleUplift(g.count);
        detail::tectonics(g, oneOctave, single, singleUplift);
        check(single != changed, "continental noise octaves have no effect");
        auto differentSeed = noisy;
        ++differentSeed.seed;
        check(detail::continentNoise(glm::normalize(glm::vec3(1, .2f, .3f)), noisy, g.width) !=
              detail::continentNoise(glm::normalize(glm::vec3(1, .2f, .3f)), differentSeed, g.width),
              "continental noise seed has no effect");
        auto filtered = noisy;
        filtered.continentNoiseFrequency = float(g.width) / (4.0f * pi);
        check(detail::continentNoise(glm::vec3(1, 0, 0), filtered, g.width) == 0.0f,
              "undersampled continental noise is not filtered");
        const glm::vec3 a = glm::normalize(glm::vec3(-1, .2f, -.000001f));
        const glm::vec3 b = glm::normalize(glm::vec3(-1, .2f, .000001f));
        check(std::abs(detail::continentNoise(a, noisy, g.width) -
                       detail::continentNoise(b, noisy, g.width)) < 0.0001f,
              "continental noise seam");
    }
    for (std::uint32_t seed : {137u, 42u, 7919u}) {
        s.seed = seed;
        std::vector<float> h(g.count), uplift(g.count);
        std::vector<detail::ProvinceField> fields;
        detail::tectonics(g, s, h, uplift, &fields);
        const auto initial = h;
        std::array<double, 9> areas{};
        double land = 0.0;
        for (int i = 0; i < g.count; ++i) {
            check(std::isfinite(fields[i].erodibility) && fields[i].erodibility > 0.0f,
                  "invalid province erodibility");
            if (h[i] <= s.seaLevel) continue;
            land += g.area[i];
            areas[static_cast<int>(fields[i].kind)] += g.area[i];
        }
        check(areas[static_cast<int>(detail::ProvinceKind::plains)] > 0.15 * land,
              "insufficient plains");
        check(areas[static_cast<int>(detail::ProvinceKind::mountains)] < 0.35 * land,
              "mountain belts dominate land");
        for (int kind = 1; kind < 9; ++kind)
            check(areas[kind] > 0.0, "missing geological regime");
        detail::fluvial(g, s, uplift, h, &fields);
        double gentle = 0.0, finalLand = 0.0;
        for (int i = 0; i < g.count; ++i) {
            if (h[i] <= s.seaLevel) continue;
            finalLand += g.area[i];
            float steepness = 0.0f;
            for (int k : {1, 3, 4, 6})
                steepness = std::max(steepness,
                    std::abs(h[i] - h[g.neighbors[i][k]]) / g.distance[i][k] * s.heightScale);
            if (steepness < 0.03f) gentle += g.area[i];
        }
        check(gentle > 0.12 * finalLand, "erosion destroys broad gentle terrain");

        auto noCanyons = s;
        noCanyons.canyonStrength = 0.0f;
        noCanyons.sedimentation = 0.0f;
        auto withCanyons = s;
        withCanyons.canyonStrength = 1.0f;
        withCanyons.sedimentation = 0.0f;
        std::vector<float> h0(g.count), u0(g.count), h1(g.count), u1(g.count);
        std::vector<detail::ProvinceField> f0, f1;
        detail::tectonics(g, noCanyons, h0, u0, &f0);
        detail::tectonics(g, withCanyons, h1, u1, &f1);
        check(h0 == h1, "canyon control changes tectonic terrain");
        detail::fluvial(g, noCanyons, u0, h0, &f0);
        detail::fluvial(g, withCanyons, u1, h1, &f1);
        double incision = 0.0, canyonArea = 0.0;
        for (int i = 0; i < g.count; ++i)
            if (fields[i].kind == detail::ProvinceKind::canyon && initial[i] > s.seaLevel) {
                incision += (h0[i] - h1[i]) * g.area[i];
                canyonArea += g.area[i];
            }
        check(canyonArea > 0.0 && incision / canyonArea > 0.002,
              "variable canyon erodibility does not increase incision");
    }

    s.seed = 137;
    auto noMountains = s;
    noMountains.mountainCoverage = 0.0f;
    std::vector<float> h(g.count), uplift(g.count);
    std::vector<detail::ProvinceField> fields;
    detail::tectonics(g, noMountains, h, uplift, &fields);
    for (const auto& field : fields)
        check(field.kind != detail::ProvinceKind::mountains &&
              field.kind != detail::ProvinceKind::volcanic, "zero mountain coverage");
    auto almostNoMountains = noMountains;
    almostNoMountains.mountainCoverage = 0.00001f;
    std::vector<float> almostHeight(g.count), almostUplift(g.count);
    detail::tectonics(g, almostNoMountains, almostHeight, almostUplift);
    for (int i = 0; i < g.count; ++i)
        check(std::abs(almostHeight[i] - h[i]) < 0.001f, "mountain coverage discontinuity");

    const auto belts = detail::provinces(s);
    bool curved = false, branched = false;
    for (const auto& belt : belts) {
        for (const auto& segment : belt.segments) {
            branched |= segment.branch && segment.strength0 > 0.0f;
            if (!segment.branch)
                curved |= std::abs(glm::dot(segment.normal, belt.normal)) < 0.98f;
        }
    }
    check(curved && branched, "belt centerlines lack curvature or branches");
}

void beltScaleTests() {
    using namespace geomorphology;
    Settings s;
    for (std::uint32_t seed : {137u, 42u, 7919u}) {
        s.seed = seed;
        const auto small = detail::provinces(s);
        auto largeSettings = s;
        largeSettings.rangeScale = 1.0f;
        const auto large = detail::provinces(largeSettings);
        const auto repeat = detail::provinces(s);
        auto shortSettings = s;
        shortSettings.lengthRadians *= 0.5f;
        const auto shorter = detail::provinces(shortSettings);
        for (std::size_t i = 0; i < small.size(); ++i) {
            const auto& belt = small[i];
            check(belt.center == large[i].center && belt.crustLength == large[i].crustLength,
                  "belt scale changes continental structure");
            check(std::abs(belt.width / large[i].width - s.rangeScale) < 1e-6f,
                  "belt width does not follow geological scale");
            check(belt.width == shorter[i].width && belt.crustLength == shorter[i].crustLength &&
                  belt.center == shorter[i].center,
                  "length control changes width or continental structure");
            check(std::abs(belt.length - 2.0f * shorter[i].length) < 1e-6f,
                  "length control does not shorten the belt");
            check(belt.segments[0].a != shorter[i].segments[0].a, "length control leaves centerline unchanged");
            float length = 0.0f;
            int reversals = 0, previousSign = 0;
            glm::vec3 previousNormal{};
            bool first = true;
            for (std::size_t j = 0; j < belt.segments.size(); ++j) {
                const auto& segment = belt.segments[j];
                check(segment.a == repeat[i].segments[j].a &&
                      segment.delta == repeat[i].segments[j].delta, "non-deterministic belt geometry");
                check(std::abs(glm::length(segment.a) - 1.0f) < 1e-5f &&
                      std::abs(glm::length(segment.a + segment.delta) - 1.0f) < 1e-5f,
                      "belt leaves spherical surface");
                if (segment.branch) continue;
                length += 2.0f * std::asin(0.5f * glm::length(segment.delta));
                if (!first) {
                    const float turn = glm::dot(glm::cross(previousNormal, segment.normal), segment.a);
                    if (std::abs(turn) > 0.001f) {
                        const int sign = turn > 0.0f ? 1 : -1;
                        if (previousSign && sign != previousSign) ++reversals;
                        previousSign = sign;
                    }
                }
                previousNormal = segment.normal;
                first = false;
            }
            check(reversals >= 2, "mountain belt does not meander repeatedly");
            check(length + 5.4f * 1.35f * belt.width * (0.25f + 0.75f * s.mountainCoverage) < 0.05f * 2.0f,
                  "default belt and foothills exceed 5 percent of planet diameter");
            check(length > 1.8f * belt.length, "belt collapses under scaling");
        }
    }
    s.seed = 137;
    s.width = 512;
    s.initialVariation = s.detailStrength = s.continentNoiseStrength = 0.0f;
    s.mountainCoverage = s.uplift = s.basinStrength = 0.0f;
    const detail::Grid g(s.width);
    std::vector<float> h(g.count), u(g.count), largeHeight(g.count), largeUplift(g.count);
    detail::tectonics(g, s, h, u);
    auto large = s;
    large.rangeScale = 1.0f;
    detail::tectonics(g, large, largeHeight, largeUplift);
    double landArea = 0.0, changedCoast = 0.0;
    for (int i = 0; i < g.count; ++i) {
        if (h[i] > s.seaLevel) landArea += g.area[i];
        if ((h[i] > s.seaLevel) != (largeHeight[i] > s.seaLevel)) changedCoast += g.area[i];
    }
    check(changedCoast < 0.01 * landArea, "reducing mountain scale changes continental extent");
    s.mountainCoverage = 0.55f;
    s.uplift = 0.7f;
    detail::tectonics(g, s, h, u);
    large.mountainCoverage = s.mountainCoverage;
    large.uplift = s.uplift;
    detail::tectonics(g, large, largeHeight, largeUplift);
    double mountainArea = 0.0, largeMountainArea = 0.0;
    for (int i = 0; i < g.count; ++i) {
        if (u[i] > 0.15f) mountainArea += g.area[i];
        if (largeUplift[i] > 0.15f) largeMountainArea += g.area[i];
    }
    check(mountainArea > 0.0 && mountainArea < 0.1 * largeMountainArea,
          "smaller geological scale does not localize mountain uplift");
}

void sphericalFlowTests() {
    using namespace geomorphology;
    const detail::Grid g(64);
    const glm::vec3 outlet = glm::normalize(glm::vec3(.45f, .35f, .82f));
    std::vector<float> height(g.count);
    for (int i = 0; i < g.count; ++i) height[i] = 1.0f - glm::dot(g.position[i], outlet);
    const auto routing = detail::route(g, height, 0.08f);
    const auto face = [](glm::vec3 p) {
        const glm::vec3 a = glm::abs(p);
        if (a.x >= a.y && a.x >= a.z) return p.x > 0 ? 0 : 1;
        if (a.y >= a.z) return p.y > 0 ? 2 : 3;
        return p.z > 0 ? 4 : 5;
    };
    std::array<bool, 6> crossed{};
    for (int i = 0; i < g.count; ++i) for (int k = 0; k < 8; ++k) {
        const int j = g.neighbors[i][k];
        if (routing.weights[i][k] > 0 && face(g.position[i]) != face(g.position[j]))
            crossed[face(g.position[i])] = true;
        const float angular = 2.0f * std::asin(std::min(0.5f * glm::length(g.position[i] - g.position[j]), 1.0f));
        check(std::abs(angular - g.distance[i][k]) < 1e-6f, "spherical neighbor distance");
    }
    check(std::all_of(crossed.begin(), crossed.end(), [](bool value) { return value; }),
          "drainage does not cross every cube face");

    Settings s;
    s.width = g.width;
    s.heightScale = 0.1f;
    std::vector<detail::ProvinceField> fields(g.count);
    std::vector<float> sediment(g.count), surface = height;
    double input = 0.0, initialMass = 0.0;
    for (int i = 0; i < g.count; ++i) {
        fields[i].deposition = 0.4f;
        sediment[i] = 0.002f * g.area[i];
        input += sediment[i];
        initialMass += double(surface[i]) * g.area[i];
    }
    const double exported = detail::depositSediment(g, s, fields, routing, surface, sediment);
    double finalMass = 0.0;
    for (int i = 0; i < g.count; ++i) finalMass += double(surface[i]) * g.area[i];
    check(std::abs(finalMass - initialMass + exported - input) < 1e-4 * input,
          "sediment mass is not conserved");
    check(finalMass > initialMass && exported > 0.0, "sediment is not deposited and exported");
}

void coastalFloodTests() {
    using namespace geomorphology;
    const detail::Grid g(32);
    for (int fixture = 0; fixture < 3; ++fixture) {
        std::vector<float> heights(g.count);
        for (int i = 0; i < g.count; ++i)
            heights[i] = fixture == 0 ? -0.5f : fixture == 1 ? 0.5f :
                         0.3f * std::sin(i * 0.17f) + 0.4f * g.position[i].y;
        auto filled = heights;
        std::vector<int> parent(g.count, -1), landOrder;
        std::vector<bool> visited(g.count, false), outlets(g.count, false);
        using Entry = std::pair<float, int>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
        for (int i = 0; i < g.count; ++i) if (heights[i] <= 0.0f) {
            queue.emplace(heights[i], i);
            visited[i] = outlets[i] = true;
        }
        if (queue.empty()) {
            const int lowest = static_cast<int>(std::min_element(heights.begin(), heights.end()) - heights.begin());
            queue.emplace(heights[lowest], lowest);
            visited[lowest] = outlets[lowest] = true;
        }
        while (!queue.empty()) {
            const auto [height, i] = queue.top();
            queue.pop();
            if (!outlets[i]) landOrder.push_back(i);
            for (int j : g.neighbors[i]) if (!visited[j]) {
                visited[j] = true;
                parent[j] = i;
                filled[j] = std::max(heights[j], height);
                queue.emplace(filled[j], j);
            }
        }
        const auto optimized = detail::route(g, heights, 0.0f);
        check(optimized.filled == filled && optimized.parent == parent,
              "coastal frontier changes priority-flood drainage");
        std::vector<int> optimizedLand;
        for (int i : optimized.order) if (!optimized.outlet[i]) optimizedLand.push_back(i);
        check(optimizedLand == landOrder, "coastal frontier changes land topological order");
        check(optimized.order.size() == heights.size(), "optimized flood loses ocean outlets");
        if (fixture == 0)
            check(optimized.area == g.area, "fully submerged planet changes drainage area");
    }
}

void run() {
    provinceTests();
    beltScaleTests();
    sphericalFlowTests();
    coastalFloodTests();
    geomorphology::Settings settings;
    settings.width = 64;
    settings.rangeScale = 1.0f;
    settings.widthRadians = 0.12f;
    settings.ridgeComplexity = 0.6f;
    settings.heightScale = 0.1f;
    settings.fluvialSteps = 5;
    const geomorphology::detail::Grid grid(settings.width);
    std::vector<float> height(grid.count), uplift(grid.count);
    geomorphology::detail::tectonics(grid, settings, height, uplift);
    const auto initial = height;
    auto simpler = settings;
    simpler.ridgeComplexity = 0.0f;
    simpler.basinStrength = 0.0f;
    std::vector<float> simpleHeight(grid.count), simpleUplift(grid.count);
    geomorphology::detail::tectonics(grid, simpler, simpleHeight, simpleUplift);
    check(simpleUplift != uplift && simpleHeight != height,
          "structural ridge and basin controls have no effect");
    const auto routing = geomorphology::detail::route(grid, height, settings.seaLevel);
    std::vector<int> rank(grid.count);
    for (int i = 0; i < grid.count; ++i) rank[routing.order[i]] = i;
    double areaIn = 0.0, areaOut = 0.0;
    int multipleReceivers = 0;
    for (int i = 0; i < grid.count; ++i) {
        areaIn += grid.area[i];
        const int receiver = routing.receiver[i];
        if (receiver >= 0) {
            check(rank[receiver] < rank[i], "flow cycle");
            check(routing.filled[receiver] <= routing.filled[i], "flow uphill");
            check(std::find(grid.neighbors[i].begin(), grid.neighbors[i].end(), receiver) !=
                  grid.neighbors[i].end(), "flow adjacency");
            float sum = 0.0f;
            int branches = 0;
            for (int k = 0; k < 8; ++k) {
                const float weight = routing.weights[i][k];
                check(weight >= 0.0f && std::isfinite(weight), "invalid MFD weight");
                if (weight > 0.0f) {
                    ++branches;
                    const int j = grid.neighbors[i][k];
                    check(rank[j] < rank[i] && routing.filled[j] <= routing.filled[i],
                          "MFD flow not downhill and acyclic");
                    sum += weight;
                }
            }
            check(std::abs(sum - 1.0f) < 1e-5f, "MFD weights do not sum to one");
            if (branches > 1) {
                ++multipleReceivers;
                for (float n : {0.5f, 1.0f, 1.7f, 2.0f}) {
                    const float source = routing.filled[i] + 0.03f, coefficient = 0.01f;
                    const float result = geomorphology::detail::implicitMultiStreamStep(
                        grid, routing, i, routing.filled, source, coefficient, n);
                    float residual = result - source;
                    for (int k = 0; k < 8; ++k) {
                        const float slope = std::max(0.0f, result - routing.filled[grid.neighbors[i][k]]) /
                                            grid.distance[i][k];
                        residual += coefficient * routing.weights[i][k] * std::pow(slope, n);
                    }
                    check(result <= source + 1e-6f && std::abs(residual) < 1e-5f,
                          "MFD implicit stream-power equation");
                }
            }
        } else {
            check(initial[i] <= settings.seaLevel, "unexpected inland outlet");
            areaOut += routing.area[i];
        }
    }
    check(std::abs(areaIn - areaOut) < areaIn * 1e-5, "drainage area not conserved");
    check(multipleReceivers > 100, "MFD did not distribute flow");
    const std::vector<float> closedBasin(grid.count, 0.5f);
    const auto basinRouting = geomorphology::detail::route(grid, closedBasin, 0.0f);
    check(std::count(basinRouting.receiver.begin(), basinRouting.receiver.end(), -1) == 1,
          "closed world should have one lowest-point outlet");
    for (int i = 0; i < grid.count; ++i)
        rank[basinRouting.order[i]] = i;
    for (int i = 0; i < grid.count; ++i)
        check(basinRouting.receiver[i] < 0 || rank[basinRouting.receiver[i]] < rank[i],
              "flat-basin drainage cycle");
    geomorphology::detail::fluvial(grid, settings, uplift, height);
    check(height != initial, "fluvial stage has no effect");
    for (float value : height) check(std::isfinite(value), "unstable fluvial height");

    settings.detailStrength = 0;
    const auto beforeDetail = height;
    geomorphology::detail::details(grid, settings, height);
    check(height == beforeDetail, "zero detail changes terrain");

    const auto first = geomorphology::generate(settings);
    const auto second = geomorphology::generate(settings);
    geomorphology::Generator generator;
    const auto cached = generator.generate(settings);
    check(cached.cells.size() == first.cells.size() &&
          cached.cells[0].first == first.cells[0].first &&
          cached.cells[0].second == first.cells[0].second,
          "cached topology changes generation");
    const auto verifyCached = [&](const geomorphology::Settings& s, bool tectonics, bool fluvial) {
        const auto result = generator.generate(s);
        const auto reference = geomorphology::generate(s);
        check(generator.cacheStats.tectonics == tectonics && generator.cacheStats.fluvial == fluvial,
              "incorrect stage-cache invalidation");
        for (std::size_t i = 0; i < reference.cells.size(); ++i)
            check(result.cells[i].first == reference.cells[i].first &&
                  result.cells[i].second == reference.cells[i].second, "cached terrain differs from reference");
    };
    verifyCached(settings, true, true);
    auto edited = settings;
    edited.detailStrength = 0.02f;
    verifyCached(edited, true, true);
    edited.fluvialSteps += 2;
    verifyCached(edited, true, false);
    check(generator.cacheStats.fluvialSteps == settings.fluvialSteps, "fluvial iteration prefix not reused");
    edited.fluvialSteps -= 1;
    verifyCached(edited, true, false);
    check(generator.cacheStats.fluvialSteps == 0, "shortened simulation reuses excess erosion steps");
    edited.erodibility += 0.01f;
    verifyCached(edited, true, false);
    edited.heightScale += 0.05f;
    verifyCached(edited, true, false);
    edited.seaLevel += 0.01f;
    verifyCached(edited, true, false);
    edited.canyonStrength += 0.1f;
    verifyCached(edited, false, false);
    ++edited.seed;
    verifyCached(edited, false, false);
    std::stop_source cancellation;
    cancellation.request_stop();
    bool cancelled = false;
    try { generator.generate(settings, cancellation.get_token()); }
    catch (const geomorphology::detail::GenerationCancelled&) { cancelled = true; }
    check(cancelled, "obsolete terrain generation is not cancelled");
    verifyCached(edited, true, true);
    check(first.cells.size() == second.cells.size(), "inconsistent dimensions");
    for (std::size_t i = 0; i < first.cells.size(); ++i)
        check(first.cells[i].first == second.cells[i].first &&
              first.cells[i].second == second.cells[i].second, "nondeterministic generation");
    settings.seed++;
    const auto other = geomorphology::generate(settings);
    bool differs = false;
    for (std::size_t i = 0; i < first.cells.size(); ++i)
        differs |= first.cells[i].first != other.cells[i].first;
    check(differs, "seed has no effect");
    geomorphology::Settings noNoise = settings;
    noNoise.initialVariation = 0.0f;
    noNoise.detailStrength = 0.0f;
    noNoise.continentNoiseStrength = 0.0f;
    const auto structural = geomorphology::generate(noNoise);
    std::vector<float> structuralHeights;
    structuralHeights.reserve(structural.cells.size());
    for (const auto& cell : structural.cells) structuralHeights.push_back(cell.first.w);
    const auto [low, high] = std::minmax_element(structuralHeights.begin(), structuralHeights.end());
    check(*high - *low > 0.3f, "structural relief disappears without noise");
    const auto structuralRouting = geomorphology::detail::route(grid, structuralHeights, noNoise.seaLevel);
    std::vector<int> tributaries(grid.count, 0);
    for (int receiver : structuralRouting.receiver) if (receiver >= 0) ++tributaries[receiver];
    check(std::count_if(tributaries.begin(), tributaries.end(), [](int n) { return n >= 2; }) > 5,
          "drainage does not branch without noise");
    for (int stage = 0; stage < geomorphology::stageCount; ++stage) {
        const float west = first.sample(glm::normalize(glm::vec3(-1, .2f, -.000001f)), stage);
        const float east = first.sample(glm::normalize(glm::vec3(-1, .2f, .000001f)), stage);
        check(std::isfinite(west) && std::abs(west - east) < 1e-4f, "longitude seam");
        check(std::isfinite(first.sample(glm::vec3(0, 1, 0), stage)), "north pole");
        check(std::isfinite(first.sample(glm::vec3(0, -1, 0), stage)), "south pole");
        for (float pole : {-1.0f, 1.0f}) {
            const float a = first.sample(glm::normalize(glm::vec3(0.00001f, pole, 0)), stage);
            const float b = first.sample(glm::normalize(glm::vec3(0, pole, 0.00001f)), stage);
            check(std::abs(a - b) < 1e-5f, "polar seam");
        }
        for (int axis = 0; axis < 3; ++axis) for (int signA : {-1, 1}) for (int signB : {-1, 1}) {
            const int a = axis, b = (axis + 1) % 3, c = (axis + 2) % 3;
            glm::vec3 onFaceA(0), onFaceB(0);
            onFaceA[a] = float(signA); onFaceA[b] = float(signB) * (1.0f - 1e-6f);
            onFaceB[a] = float(signA) * (1.0f - 1e-6f); onFaceB[b] = float(signB);
            onFaceA[c] = onFaceB[c] = 0.37f;
            check(std::abs(first.sample(onFaceA, stage) - first.sample(onFaceB, stage)) < 1e-4f,
                  "cube-face geological seam");
        }
    }
    std::vector<float> finalHeight;
    finalHeight.reserve(first.cells.size());
    for (const auto& cell : first.cells) finalHeight.push_back(cell.first.w);
    const auto finalDrainage = geomorphology::detail::route(grid, finalHeight, settings.seaLevel);
    for (int i = 0; i < grid.count; ++i)
        check(std::abs(finalDrainage.filled[i] - finalHeight[i]) < 1e-5f,
              "final terrain contains an unfilled drainage sink");
    settings.width = 63;
    try { geomorphology::generate(settings); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid resolution accepted");
}
}

int main() {
    try { run(); }
    catch (const std::exception& e) { std::cerr << "geomorphology: " << e.what() << '\n'; return 1; }
    return 0;
}
