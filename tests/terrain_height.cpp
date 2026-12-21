#include "terrain_height.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "terrain_height: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

glm::vec3 erodedDetailGradient(const glm::vec3& direction, const terrain::HeightSettings& settings) {
    const glm::mat3 rotation(0.36f, 0.8f, -0.48f, -0.48f, 0.6f, 0.64f, 0.8f, 0.0f, 0.6f);
    glm::mat3 orientation(1.0f);
    glm::vec3 point = direction * settings.frequency + glm::vec3(settings.seed);
    const auto first = terrain::noiseDerivatives(point);
    float value = 0, total = 0, weight = 1, frequency = settings.frequency;
    glm::vec3 gradient(0);
    for (int i = 0; i < settings.octaves; ++i) {
        const auto n = terrain::noiseDerivatives(point);
        value += n.value * weight;
        gradient += glm::transpose(orientation) * n.gradient * weight * frequency;
        total += weight;
        point = rotation * point * settings.lacunarity;
        orientation = rotation * orientation;
        frequency *= settings.lacunarity;
        weight *= settings.persistence;
    }
    value /= total;
    gradient /= total;
    const glm::vec3 slope = first.gradient - direction * glm::dot(direction, first.gradient);
    const float attenuation = 1.0f / (1.0f + settings.erosion * glm::dot(slope, slope));
    const glm::vec3 slopeGradient = 2.0f * (settings.frequency * first.hessian * slope -
                                            slope * glm::dot(direction, first.gradient));
    const glm::vec3 coarseGradient = first.gradient * settings.frequency / total;
    return coarseGradient + attenuation * (gradient - coarseGradient) -
        (value - first.value / total) * settings.erosion * attenuation * attenuation * slopeGradient;
}

glm::vec3 fractalGradient(const glm::vec3& direction, float frequency, const glm::vec3& offset,
                          int octaves, float lacunarity, float persistence) {
    const glm::mat3 rotation(0.36f, 0.8f, -0.48f, -0.48f, 0.6f, 0.64f, 0.8f, 0.0f, 0.6f);
    glm::mat3 orientation(1.0f);
    glm::vec3 point = direction * frequency + offset, gradient(0);
    float weight = 1.0f, total = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        gradient += glm::transpose(orientation) * terrain::noiseDerivatives(point).gradient * (weight * frequency);
        total += weight;
        point = rotation * point * lacunarity;
        orientation = rotation * orientation;
        frequency *= lacunarity;
        weight *= persistence;
    }
    return gradient / total;
}
}

int main() {
    {
        terrain::HeightSettings fine;
        fine.geologicalFineFrequency = 32.0f;
        fine.geologicalFineOctaves = 3;
        const glm::vec3 point = glm::normalize(glm::vec3(.31f, .52f, .79f));
        const auto sample = terrain::geologicalFineNoise(point, fine);
        for (int axis = 0; axis < 3; ++axis) {
            glm::vec3 delta(0.0f);
            delta[axis] = .0001f;
            const float numeric = (terrain::geologicalFineNoise(point + delta, fine).value -
                                   terrain::geologicalFineNoise(point - delta, fine).value) / .0002f;
            check(std::abs(numeric - sample.gradient[axis]) < .12f, "geological detail analytic gradient");
        }
        fine.geologicalFineMaxFrequency = 32.0f;
        check(terrain::geologicalFineNoise(point, fine).value == 0.0f, "unresolved geological octaves filtered");

        geomorphology::Terrain synthetic{64, 32, std::vector<geomorphology::Cell>(64 * 32)};
        for (auto& cell : synthetic.cells) {
            cell.first.z = .25f;
            cell.first.w = .25f;
        }
        fine.geomorphology = &synthetic;
        fine.geologicalFineStrength = .1f;
        fine.geologicalFineMaxFrequency = 10000000.0f;
        const float base = synthetic.sample(point, 3);
        const float detailed = terrain::terrainHeight(point, fine);
        check(std::abs(detailed - base) > 1e-5f && detailed == terrain::terrainHeight(point, fine),
              "final geological stage has deterministic subgrid detail");
        fine.geologicalFineOctaves = 1;
        check(std::abs(terrain::terrainHeight(point, fine) - detailed) > 1e-5f,
              "geological detail octaves affect height");
        fine.geologicalFineStrength = 0.0f;
        check(terrain::terrainHeight(point, fine) == base, "zero geological detail preserves base");
        fine.geologicalFineStrength = .1f;
        fine.geomorphologyStage = 2;
        check(terrain::terrainHeight(point, fine) == base, "intermediate stages remain unchanged");
        fine.geomorphologyStage = 3;
        fine.seaLevel = .3f;
        check(terrain::terrainHeight(point, fine) == base, "geological detail does not disturb submerged ground");
        fine.seaLevel = 0.0f;
        const glm::vec3 left = glm::normalize(glm::vec3(-1, .2f, -.000001f));
        const glm::vec3 right = glm::normalize(glm::vec3(-1, .2f, .000001f));
        check(std::abs(terrain::terrainHeight(left, fine) - terrain::terrainHeight(right, fine)) < .0001f,
              "geological detail is continuous across the longitude seam");
    }
    geomorphology::Settings geologySettings;
    geologySettings.width = 64;
    geologySettings.fluvialSteps = 2;
    const auto geology = geomorphology::generate(geologySettings);
    terrain::HeightSettings sampledGeology;
    sampledGeology.geomorphology = &geology;
    sampledGeology.geomorphologyStage = 2;
    sampledGeology.oceanEnabled = false;
    const glm::vec3 geologicalDirection = glm::normalize(glm::vec3(0.3f, 0.4f, 0.7f));
    check(terrain::height(geologicalDirection, sampledGeology) == geology.sample(geologicalDirection, 2),
          "collision samples selected geological stage");
    sampledGeology.oceanEnabled = true;
    sampledGeology.seaLevel = 0.4f;
    check(terrain::height(geologicalDirection, sampledGeology) ==
          std::max(geology.sample(geologicalDirection, 2), 0.4f),
          "geological collision respects ocean surface");
    terrain::HeightSettings coastBase;
    coastBase.coastStrength = 0.0f;
    terrain::HeightSettings detailedCoast = coastBase;
    detailedCoast.coastStrength = 0.4f;
    bool coastlineChanged = false, inlandChecked = false, coastFrequencyChanged = false;
    bool coastGradientChecked = false;
    terrain::HeightSettings otherCoastFrequency = detailedCoast;
    otherCoastFrequency.coastFrequency = 27.0f;
    for (int x = -20; x <= 20; ++x) for (int y = -20; y <= 20; ++y) {
        const glm::vec3 direction = glm::normalize(glm::vec3(x * 0.05f, y * 0.05f, 1));
        const float base = terrain::continentHeight(direction, coastBase);
        const float detailed = terrain::continentHeight(direction, detailedCoast);
        if (std::abs(base - coastBase.seaLevel) >= 0.35f) {
            check(base == detailed, "coast detail leaves inland continents unchanged");
            inlandChecked = true;
        }
        if (std::abs(base - coastBase.seaLevel) < 0.05f) {
            coastlineChanged |= std::abs(detailed - base) > 1e-4f;
            coastFrequencyChanged |= std::abs(detailed -
                terrain::continentHeight(direction, otherCoastFrequency)) > 1e-4f;
        }
        if (!coastGradientChecked && std::abs(base - coastBase.seaLevel) > 0.1f &&
            std::abs(base - coastBase.seaLevel) < 0.3f && std::abs(detailed) < 0.7f) {
            const glm::vec3 seed(detailedCoast.seed);
            const glm::vec3 continentOffset = seed + glm::vec3(11.3f, 27.1f, 3.9f);
            const glm::vec3 coastOffset = seed + glm::vec3(57.1f, 34.8f, 6.2f);
            const glm::vec3 baseGradient = fractalGradient(direction, detailedCoast.continentFrequency,
                continentOffset, 3, detailedCoast.lacunarity, detailedCoast.persistence);
            const glm::vec3 coastGradient = fractalGradient(direction, detailedCoast.coastFrequency,
                coastOffset, detailedCoast.coastOctaves, detailedCoast.lacunarity, detailedCoast.persistence);
            const float coastValue = terrain::fractalNoise(direction, detailedCoast.coastFrequency,
                coastOffset, detailedCoast.coastOctaves, detailedCoast.lacunarity, detailedCoast.persistence);
            const float t = (std::abs(base - coastBase.seaLevel) - 0.05f) / 0.30f;
            const float mask = 1.0f - terrain::smooth(0.05f, 0.35f, std::abs(base - coastBase.seaLevel));
            const float derivative = -6.0f * t * (1.0f - t) / 0.30f *
                                     (base > coastBase.seaLevel ? 1.0f : -1.0f);
            const glm::vec3 gradient = baseGradient + detailedCoast.coastStrength *
                (coastGradient * mask + coastValue * derivative * baseGradient);
            const glm::vec3 tangent = glm::normalize(glm::cross(direction, glm::vec3(0, 1, 0)));
            constexpr float step = 0.0001f;
            const float numeric = (terrain::continentHeight(glm::normalize(direction + step * tangent), detailedCoast) -
                terrain::continentHeight(glm::normalize(direction - step * tangent), detailedCoast)) / (2 * step);
            check(std::abs(numeric - glm::dot(gradient, tangent)) < 0.01f, "coast gradient");
            coastGradientChecked = true;
        }
    }
    check(inlandChecked && coastlineChanged && coastFrequencyChanged && coastGradientChecked,
          "independent coastline strength and frequency");
    terrain::HeightSettings scaledCoast = coastBase;
    scaledCoast.continentStrength = 0.5f;
    scaledCoast.seaLevel = -0.2f;
    terrain::HeightSettings scaledDetailedCoast = scaledCoast;
    scaledDetailedCoast.coastStrength = 0.4f;
    bool scaledShoreChanged = false;
    for (int x = -20; x <= 20; ++x) for (int y = -20; y <= 20; ++y) {
        const glm::vec3 direction = glm::normalize(glm::vec3(x * 0.05f, y * 0.05f, 1));
        const float base = terrain::continentHeight(direction, scaledCoast);
        if (std::abs(scaledCoast.continentStrength * base - scaledCoast.seaLevel) < 0.05f)
            scaledShoreChanged |= std::abs(terrain::continentHeight(direction, scaledDetailedCoast) - base) > 1e-4f;
    }
    check(scaledShoreChanged, "coast detail follows sea level and continent strength");
    terrain::HeightSettings anotherSeed = detailedCoast;
    anotherSeed.seed += 1.0f;
    check(terrain::continentHeight(glm::vec3(0, 0, 1), detailedCoast) !=
          terrain::continentHeight(glm::vec3(0, 0, 1), anotherSeed),
          "seed changes planet generation");
    check(terrain::fineDetailVisibility(0, 10000) == 1.0f &&
          terrain::fineDetailVisibility(3000, 10000) == 0.0f,
          "fine detail full near surface and faded far away");
    check(terrain::fineDetailVisibility(1000, 10000) > 0.0f &&
          terrain::fineDetailVisibility(1000, 10000) < 1.0f,
          "fine detail fades gradually");
    check(terrain::fineDetailVisibility(50, 500) == 1.0f,
          "detail remains full within maximum collision clearance");
    for (const glm::vec3 point : {glm::vec3(0.31f, -1.27f, 2.43f),
                                  glm::vec3(-2.61f, 0.74f, -0.36f)}) {
        const auto sample = terrain::noiseDerivatives(point);
        check(std::abs(sample.value - terrain::noise(point)) < 1e-6f, "noise value matches derivatives");
        for (int axis = 0; axis < 3; ++axis) {
            glm::vec3 offset(0);
            offset[axis] = 0.001f;
            const auto before = terrain::noiseDerivatives(point - offset);
            const auto after = terrain::noiseDerivatives(point + offset);
            check(std::abs((after.value - before.value) / 0.002f - sample.gradient[axis]) < 0.001f,
                  "analytic noise gradient");
            check(glm::length((after.gradient - before.gradient) / 0.002f - sample.hessian[axis]) < 0.005f,
                  "analytic noise Hessian");
        }
    }
    check(terrain::limitHeight(0.7f) == 0.7f, "ordinary heights unchanged");
    check(terrain::limitHeight(1.25f) < terrain::limitHeight(1.5f) &&
          terrain::limitHeight(1.5f) < 1.0f, "high peaks are not clipped");
    check(terrain::limitHeight(-1.5f) > -1.0f &&
          terrain::limitHeight(-1.5f) < terrain::limitHeight(-1.25f), "lower bound is smooth");
    constexpr float epsilon = 0.0001f;
    check(std::abs((terrain::limitHeight(0.75f + epsilon) -
                    terrain::limitHeight(0.75f - epsilon)) / (2 * epsilon) - 1.0f) < 0.002f,
          "height limit has continuous slope");
    terrain::HeightSettings settings;
    terrain::HeightSettings noErosion = settings;
    noErosion.erosion = 0.0f;
    const glm::vec3 sampleDirection = glm::normalize(glm::vec3(0.3f, 0.4f, 0.7f));
    const glm::vec3 tangent = glm::normalize(glm::cross(sampleDirection, glm::vec3(0, 1, 0)));
    const auto energy = [&](const glm::vec3& direction) {
        const auto first = terrain::noiseDerivatives(direction * settings.frequency + glm::vec3(settings.seed));
        const glm::vec3 slope = first.gradient - direction * glm::dot(direction, first.gradient);
        return glm::dot(slope, slope);
    };
    const auto first = terrain::noiseDerivatives(sampleDirection * settings.frequency + glm::vec3(settings.seed));
    const glm::vec3 slope = first.gradient - sampleDirection * glm::dot(sampleDirection, first.gradient);
    const glm::vec3 energyGradient = 2.0f * (settings.frequency * first.hessian * slope -
                                            slope * glm::dot(sampleDirection, first.gradient));
    const float energyDifference = (energy(glm::normalize(sampleDirection + 0.001f * tangent)) -
                                    energy(glm::normalize(sampleDirection - 0.001f * tangent))) / 0.002f;
    check(std::abs(energyDifference - glm::dot(energyGradient, tangent)) < 0.01f,
          "slope attenuation derivative");
    terrain::HeightSettings gradientSettings = settings;
    gradientSettings.octaves = 5;
    const float delta = 0.0001f;
    const float detailDifference =
        (terrain::erodedDetail(glm::normalize(sampleDirection + delta * tangent), gradientSettings) -
         terrain::erodedDetail(glm::normalize(sampleDirection - delta * tangent), gradientSettings)) / (2 * delta);
    check(std::abs(detailDifference - glm::dot(erodedDetailGradient(sampleDirection, gradientSettings), tangent)) < 0.02f,
          "eroded, rotated fBm gradient");
    check(std::abs(terrain::erodedDetail(sampleDirection, noErosion) -
        terrain::fractalNoise(sampleDirection, settings.frequency, glm::vec3(settings.seed),
                              settings.octaves, settings.lacunarity, settings.persistence)) < 1e-6f,
          "zero erosion preserves fBm");
    check(std::abs(terrain::erodedDetail(sampleDirection, settings) -
                   terrain::erodedDetail(sampleDirection, noErosion)) > 1e-5f,
          "slope affects fine detail");
    terrain::HeightSettings oneOctave = settings;
    oneOctave.octaves = 1;
    terrain::HeightSettings oneOctaveNoErosion = oneOctave;
    oneOctaveNoErosion.erosion = 0;
    check(std::abs(terrain::erodedDetail(sampleDirection, oneOctave) -
                   terrain::erodedDetail(sampleDirection, oneOctaveNoErosion)) < 1e-6f,
          "erosion leaves coarse octave intact");
    bool oceanFound = false, landFound = false, mountainChanged = false;
    terrain::HeightSettings strongMountains = settings;
    strongMountains.mountainStrength = 1.0f;
    strongMountains.mountainAbundance = 0.8f;
    strongMountains.continentOffset = 0.4f;
    strongMountains.seaLevel = -0.3f;
    terrain::HeightSettings sameWithoutMountains = strongMountains;
    sameWithoutMountains.mountainStrength = 0.0f;
    for (int x = -10; x <= 10; ++x) for (int y = -10; y <= 10; ++y) {
        const glm::vec3 direction = glm::normalize(glm::vec3(x * 0.1f, y * 0.1f, 1));
        const float h = terrain::height(direction, settings);
        check(std::isfinite(h) && h >= -1 && h <= 1, "height bounds");
        check(h == terrain::height(direction, settings), "deterministic height");
        const float ground = terrain::terrainHeight(direction, settings);
        oceanFound |= ground < settings.seaLevel;
        landFound |= ground > settings.seaLevel;
        check(std::abs(h - std::max(ground, settings.seaLevel)) < 1e-6f, "ocean surface");
        terrain::HeightSettings withoutOcean = settings;
        withoutOcean.oceanEnabled = false;
        check(terrain::height(direction, withoutOcean) == ground, "ocean toggle exposes seabed");
        mountainChanged |= terrain::terrainHeight(direction, strongMountains) >
                           terrain::terrainHeight(direction, sameWithoutMountains) + 1e-4f;
    }
    check(oceanFound && landFound, "continents and oceans");
    check(mountainChanged, "mountain strength affects land");
    terrain::HeightSettings extreme = settings;
    extreme.continentOffset = 0.6f;
    extreme.mountainStrength = 1.0f;
    extreme.mountainAbundance = 0.8f;
    extreme.detailStrength = 0.5f;
    extreme.seaLevel = -0.4f;
    terrain::HeightSettings weaker = extreme;
    weaker.mountainStrength = 0.9f;
    bool highPeakResponds = false;
    for (int x = -30; x <= 30; ++x) for (int y = -30; y <= 30; ++y) {
        const glm::vec3 direction = glm::normalize(glm::vec3(x * 0.05f, y * 0.05f, 1));
        const float h = terrain::terrainHeight(direction, extreme);
        check(std::isfinite(h) && h > -1 && h < 1, "extreme terrain remains bounded");
        highPeakResponds |= h > 0.9f &&
            h > terrain::terrainHeight(direction, weaker) + 1e-4f;
    }
    check(highPeakResponds, "high peaks still respond to mountain strength");
    for (float falloff : {0.01f, 0.25f, 0.5f, 1.0f}) {
        for (float noise : {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f}) {
            check(terrain::mountainMask(noise, 0.0f, falloff) == 0.0f, "zero abundance removes mountains");
            check(terrain::mountainMask(noise, 1.0f, falloff) == 1.0f, "full abundance covers all land");
            float previous = 0;
            for (int i = 1; i <= 100; ++i) {
                const float mask = terrain::mountainMask(noise, i / 100.0f, falloff);
                check(mask >= previous, "mountain abundance increases coverage");
                previous = mask;
            }
        }
    }
    check(terrain::mountainMask(-0.2f, 0.5f, 0.1f) == 0.0f &&
          terrain::mountainMask(0.2f, 0.5f, 0.1f) == 1.0f &&
          terrain::mountainMask(-0.2f, 0.5f, 1.0f) > 0.0f &&
          terrain::mountainMask(0.2f, 0.5f, 1.0f) < 1.0f,
          "falloff widens the transition around the abundance threshold");
    for (float noise : {-0.8f, -0.3f, 0.0f, 0.2f, 0.8f}) {
        for (float abundance : {0.1f, 0.3f, 0.5f, 0.7f, 0.9f}) {
            const float threshold = 1.0f - 2.25f * abundance;
            check(terrain::mountainMask(noise, abundance, 0.25f) ==
                      terrain::smooth(threshold, threshold + 0.25f, noise),
                  "legacy falloff preserves old mountain mask");
        }
    }
    terrain::HeightSettings narrowFalloff = strongMountains;
    narrowFalloff.mountainAbundance = 0.5f;
    narrowFalloff.mountainFalloff = 0.1f;
    terrain::HeightSettings wideFalloff = narrowFalloff;
    wideFalloff.mountainFalloff = 1.0f;
    bool falloffChangesTerrain = false;
    for (int x = -10; x <= 10; ++x) for (int y = -10; y <= 10; ++y) {
        const glm::vec3 direction = glm::normalize(glm::vec3(x * 0.1f, y * 0.1f, 1));
        falloffChangesTerrain |= std::abs(terrain::terrainHeight(direction, narrowFalloff) -
                                         terrain::terrainHeight(direction, wideFalloff)) > 1e-4f;
    }
    check(falloffChangesTerrain, "mountain falloff changes terrain height");
    terrain::HeightSettings flat = settings;
    flat.oceanEnabled = false;
    flat.continentStrength = 0;
    flat.detailStrength = 0;
    flat.mountainStrength = 0;
    flat.fineStrength = 0;
    for (const glm::vec3 direction : {glm::vec3(0, 0, 1), glm::vec3(1, 0, 0), glm::vec3(0, 1, 0)})
        check(terrain::height(direction, flat) == 0, "flat planet without layers");
    terrain::HeightSettings detailedFlat = flat;
    detailedFlat.fineStrength = 0.05f;
    const glm::vec3 a = glm::normalize(glm::vec3(0.13f, 0.21f, 1.0f));
    const glm::vec3 b = glm::normalize(glm::vec3(0.14f, 0.21f, 1.0f));
    check(std::abs(terrain::terrainHeight(a, detailedFlat) - terrain::terrainHeight(b, detailedFlat)) > 1e-4f,
          "independent fine detail on flat planet");
    terrain::HeightSettings detailedMountains = detailedFlat;
    detailedMountains.continentOffset = 0.6f;
    detailedMountains.seaLevel = -0.4f;
    detailedMountains.mountainAbundance = 1.0f;
    detailedMountains.mountainStrength = 0.5f;
    terrain::HeightSettings mountainsNoFine = detailedMountains;
    mountainsNoFine.fineStrength = 0.0f;
    check(std::abs(terrain::terrainHeight(a, detailedMountains) -
                   terrain::terrainHeight(a, mountainsNoFine)) > 1e-4f,
          "fine detail remains present on mountains");
    terrain::HeightSettings noMountains = detailedMountains;
    noMountains.mountainStrength = 0.0f;
    terrain::HeightSettings zeroAbundance = detailedMountains;
    zeroAbundance.mountainAbundance = 0.0f;
    check(terrain::terrainHeight(a, zeroAbundance) == terrain::terrainHeight(a, noMountains),
          "zero abundance removes mountain layer");
    check(terrain::terrainHeight(a, detailedMountains) > terrain::terrainHeight(a, noMountains),
          "full abundance adds mountains to land");
    check(std::abs(terrain::noise({0.99999f, -1.3f, 2.8f}) -
                   terrain::noise({1.00001f, -1.3f, 2.8f})) < 0.0001f,
          "continuous across cell boundaries");
    const glm::vec3 outside(0, 0, 1500);
    check(terrain::constrainAboveSurface(outside, {0, 0, 1}, 1000, 100, 2, settings) == outside,
          "unobstructed position");
    const glm::vec3 constrained = terrain::constrainAboveSurface({0, 0, 1}, {0, 0, 1},
                                                                 1000, 100, 2, settings);
    check(std::abs(glm::length(constrained) -
          terrain::surfaceRadius(constrained, 1000, 100, settings) - 2) < 0.001f, "ground clearance");
    const auto center = terrain::constrainAboveSurface({0, 0, 0}, {0, 1, 0}, 1000, 0, 2, settings);
    check(glm::length(center - glm::vec3(0, 1002, 0)) < 0.001f, "center fallback");
}
