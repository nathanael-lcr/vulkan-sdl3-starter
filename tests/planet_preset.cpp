#include "planet_preset.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#ifndef _WIN32
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#endif
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using planet_preset::Settings;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class F> void rejects(F action, const char* message) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    check(bool(in), "read test file");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void write(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    check(bool(out), "write test file");
}
void replace(std::string& text, const std::string& from, const std::string& to) {
    const auto pos = text.find(from);
    check(pos != std::string::npos, "test replacement missing");
    text.replace(pos, from.size(), to);
}
void removeField(std::string& text, const std::string& name) {
    const auto pos = text.find(name + "=");
    check(pos != std::string::npos, "test field missing");
    text.erase(pos, text.find('\n', pos) - pos + 1);
}
void run(const fs::path& root) {
    using namespace planet_preset;
    const auto dir = root / "nested" / "presets";
    check(list(dir).empty() && fs::is_directory(dir), "list creates directory");

    Settings s;
    for (const auto& field : detail::floats) s.*(field.member) = field.low + (field.high - field.low) * .37f;
    for (const auto& field : detail::ints) s.*(field.member) = field.low + (field.high - field.low) / 3;
    for (const auto& field : detail::bools) s.*(field.member) = !(s.*(field.member));
    s.elevation = 123.45678f;
    s.minDepth = 2; s.maxDepth = 7;
    save(dir, "Z_9", s);
    const Settings loaded = load(dir, "Z_9");
    for (const auto& field : detail::floats) check(s.*(field.member) == loaded.*(field.member), "float roundtrip");
    for (const auto& field : detail::ints) check(s.*(field.member) == loaded.*(field.member), "int roundtrip");
    for (const auto& field : detail::bools) check(s.*(field.member) == loaded.*(field.member), "bool roundtrip");
    save(dir, "a-0", Settings{});
    save(dir, std::string(48, 'x'), Settings{});
    const auto original = read(dir / "Z_9.planet");
    rejects([&] { save(dir, "Z_9", Settings{}); }, "overwrite must be explicit");
    check(read(dir / "Z_9.planet") == original, "no-overwrite preserves original");
    Settings changed = s; changed.radius = 5000;
    save(dir, "Z_9", changed, true);
    check(load(dir, "Z_9").radius == 5000, "overwrite updates file");
    const auto overwritten = read(dir / "Z_9.planet");

    for (const auto& field : detail::floats) {
        Settings boundary;
        if (std::string(field.name) == "elevation") boundary.radius = 50000;
        if (std::string(field.name) == "radius") boundary.elevation = 100;
        if (field.member == &Settings::orbitalNearKm) boundary.orbitalFarKm = 1000;
        if (field.member == &Settings::orbitalFarKm) boundary.orbitalNearKm = 1;
        for (const auto& layer : detail::cloudLayers) {
            if (field.member == layer.base) boundary.*layer.top = 22;
            if (field.member == layer.top) boundary.*layer.base = 0;
        }
        boundary.*(field.member) = field.low;
        save(dir, "boundary", boundary, true);
        boundary.*(field.member) = field.high;
        save(dir, "boundary", boundary, true);
        Settings invalid = changed;
        invalid.*(field.member) = std::numeric_limits<float>::quiet_NaN();
        rejects([&] { save(dir, "Z_9", invalid, true); }, "reject NaN");
        invalid.*(field.member) = std::numeric_limits<float>::infinity();
        rejects([&] { save(dir, "Z_9", invalid, true); }, "reject infinity");
        invalid.*(field.member) = std::nextafter(field.low, -std::numeric_limits<float>::infinity());
        rejects([&] { save(dir, "Z_9", invalid, true); }, "reject below minimum");
        invalid.*(field.member) = std::nextafter(field.high, std::numeric_limits<float>::infinity());
        rejects([&] { save(dir, "Z_9", invalid, true); }, "reject above maximum");
    }
    for (const auto& field : detail::ints) {
        Settings boundary;
        if (std::string(field.name) == "maxDepth") boundary.minDepth = 0;
        boundary.*(field.member) = field.low;
        save(dir, "boundary", boundary, true);
        boundary.*(field.member) = field.high;
        save(dir, "boundary", boundary, true);
        Settings invalid = changed;
        invalid.*(field.member) = field.low - 1;
        rejects([&] { save(dir, "Z_9", invalid, true); }, "reject integer below minimum");
        invalid.*(field.member) = field.high + 1;
        rejects([&] { save(dir, "Z_9", invalid, true); }, "reject integer above maximum");
    }
    Settings invalid = changed;
    invalid.radius = 500; invalid.elevation = 401;
    rejects([&] { save(dir, "Z_9", invalid, true); }, "reject elevation relative to radius");
    invalid = changed; invalid.minDepth = 8; invalid.maxDepth = 7;
    rejects([&] { save(dir, "Z_9", invalid, true); }, "reject inverted depth");
    check(read(dir / "Z_9.planet") == overwritten, "invalid saves preserve original");
    fs::remove(dir / "boundary.planet");

    // Force a write failure after the staging file is created.
#ifndef _WIN32
    const pid_t child = ::fork();
    check(child >= 0, "fork for write failure");
    if (child == 0) {
        const rlimit limit{0, 0};
        if (::setrlimit(RLIMIT_FSIZE, &limit) != 0 || ::signal(SIGXFSZ, SIG_IGN) == SIG_ERR) _exit(2);
        try { save(dir, "Z_9", s, true); } catch (const std::exception&) { _exit(0); }
        _exit(1);
    }
    int status = 0;
    check(::waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0,
          "forced write failure");
#else
    {
        const auto locked_path = dir / "Z_9.planet";
        HANDLE lock = ::CreateFileW(locked_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        check(lock != INVALID_HANDLE_VALUE, "open locked preset");
        try {
            rejects([&] { save(dir, "Z_9", s, true); }, "reject locked target");
        } catch (...) {
            ::CloseHandle(lock);
            throw;
        }
        ::CloseHandle(lock);
    }
#endif
    check(read(dir / "Z_9.planet") == overwritten, "failed write preserves original");
    for (const auto& entry : fs::directory_iterator(dir))
        check(entry.path().filename().string().find(".planet-preset-") != 0, "staging file cleaned");

    std::atomic<int> successes{0};
    auto concurrent_save = [&] {
        try { save(dir, "race", s); ++successes; }
        catch (const std::exception&) {}
    };
    std::thread first(concurrent_save), second(concurrent_save);
    first.join();
    second.join();
    check(successes == 1 && load(dir, "race").radius == s.radius, "atomic no-overwrite save");
    fs::remove(dir / "race.planet");

    for (const std::string& name : {std::string(), std::string(49, 'x'), std::string("../x"),
                                    std::string("x.y"), std::string("a/b"), std::string("x y"),
                                    std::string("é"), std::string("x\0y", 3)}) {
        rejects([&] { save(dir, name, s); }, "reject invalid save name");
        rejects([&] { load(dir, name); }, "reject invalid load name");
    }
    rejects([&] { load(dir, "absent"); }, "reject missing file");

    const std::string good = read(dir / "a-0.planet");
    auto corrupt = [&](std::string text) {
        write(dir / "bad.planet", text);
        rejects([&] { load(dir, "bad"); }, "reject corrupt file");
    };
    std::string text = good;
    replace(text, "version=15\n", ""); corrupt(text);
    text = good; replace(text, "version=15\n", "version=16\n"); corrupt(text);
    text = good; replace(text, "version=15\n", "version=015\n"); corrupt(text);
    text = good; removeField(text, "mountainFalloff"); corrupt(text);
    text = good; removeField(text, "geoUplift"); corrupt(text);
    text = good; removeField(text, "geoFlowConcentration"); corrupt(text);
    text = good; removeField(text, "geoMountainCoverage"); corrupt(text);
    text = good; removeField(text, "geoContinentNoiseStrength"); corrupt(text);
    text = good; removeField(text, "atmosphereEnabled"); corrupt(text);
    text = good; removeField(text, "geoFineStrength"); corrupt(text);
    text = good; removeField(text, "geoRangeScale"); corrupt(text);
    text = good; removeField(text, "geoRangeLength"); corrupt(text);
    text = good; removeField(text, "waterWaves"); corrupt(text);
    text = good; removeField(text, "biomeTemperature"); corrupt(text);
    text = good; removeField(text, "cloud0BaseKm"); corrupt(text);
    text = good; removeField(text, "cloudSteps"); corrupt(text);
    text = good; removeField(text, "orbitalEnabled"); corrupt(text);
    text = good; replace(text, "cloud0BaseKm=9", "cloud0BaseKm=14"); corrupt(text);
    text = good; replace(text, "orbitalNearKm=20", "orbitalNearKm=130"); corrupt(text);
    corrupt(good + "geoThermalSteps=5\n");
    std::string legacy14 = good;
    replace(legacy14, "version=15\n", "version=14\n");
    bool newField = false;
    for (const auto& field : detail::floats) {
        newField = newField || std::string(field.name) == "worldUnitsPerKm";
        if (newField) removeField(legacy14, field.name);
    }
    removeField(legacy14, "cloudSteps");
    removeField(legacy14, "cloudLightSteps");
    removeField(legacy14, "cloudResolution");
    newField = false;
    for (const auto& field : detail::bools) {
        newField = newField || std::string(field.name) == "cloudsEnabled";
        if (newField) removeField(legacy14, field.name);
    }
    write(dir / "legacy.planet", legacy14);
    check(detail::serialize(load(dir, "legacy")) == good, "version 14 environment migration");
    corrupt(legacy14 + "cloudDensity=0.7\n");
    std::string legacy13 = legacy14;
    replace(legacy13, "version=14\n", "version=13\n");
    legacy13 += "geoTalus=35\ngeoThermalRate=0.35\ngeoRockResistance=0.75\ngeoSnowline=0.22\n"
                "geoGlacialStrength=0.06\ngeoThermalSteps=5\ngeoGlaciers=true\n";
    write(dir / "legacy.planet", legacy13);
    check(detail::serialize(load(dir, "legacy")) == good, "retired erosion parameters affect migration");
    text = legacy13; removeField(text, "geoTalus"); corrupt(text);
    text = legacy13; replace(text, "geoThermalSteps=5", "geoThermalSteps=41"); corrupt(text);
    text = legacy13; replace(text, "geoGlaciers=true", "geoGlaciers=1"); corrupt(text);
    corrupt(legacy13 + "geoTalus=35\n");
    std::string legacy12 = legacy13;
    replace(legacy12, "version=13\n", "version=12\n");
    for (const char* name : {"geoRangeLength", "waterWavelength", "waterNormalStrength", "waterSpeed",
                             "waterDistance", "waterSpecular", "waterRoughness", "biomeTemperature",
                             "biomeMoisture", "biomeLapse", "biomeFrequency", "biomeSnowTemperature",
                             "biomeRockSlope", "biomeBeachWidth", "waterWaves", "biomesEnabled"})
        removeField(legacy12, name);
    write(dir / "legacy.planet", legacy12);
    const auto oldMaterials = load(dir, "legacy");
    check(oldMaterials.geoRangeLength == 2.0f && !oldMaterials.waterWaves && !oldMaterials.biomesEnabled,
          "version 12 preserves chain length and legacy terrain colors");
    corrupt(legacy12 + "waterWaves=true\n");
    std::string legacy11 = legacy12;
    replace(legacy11, "version=12\n", "version=11\n");
    removeField(legacy11, "geoRangeScale");
    replace(legacy11, "radius=50000\n", "radius=10000\n");
    replace(legacy11, "elevation=60\n", "elevation=1000\n");
    write(dir / "legacy.planet", legacy11);
    const auto oldScale = load(dir, "legacy");
    check(oldScale.geoRangeScale == 1.0f && oldScale.radius == 10000.f && oldScale.elevation == 1000.f,
          "version 11 preserves saved planetary and geological scales");
    corrupt(legacy11 + "geoRangeScale=0.12\n");
    std::string legacy10 = legacy11;
    replace(legacy10, "version=11\n", "version=10\n");
    for (const char* name : {"geoFineStrength", "geoFineFrequency", "geoFineLacunarity",
                             "geoFinePersistence", "geoFineErosion", "geoFineOctaves"})
        removeField(legacy10, name);
    write(dir / "legacy.planet", legacy10);
    check(load(dir, "legacy").geoFineStrength == 0.0f, "version 10 preserves geological detail");
    std::string legacy9 = legacy10;
    replace(legacy9, "version=10\n", "version=9\n");
    for (const char* name : {"geoContinentNoiseStrength", "geoContinentNoiseFrequency",
                             "geoContinentNoiseLacunarity", "geoContinentNoisePersistence",
                             "geoContinentNoiseOctaves", "atmosphereThickness", "atmosphereRayleigh",
                             "atmosphereMie", "atmosphereAnisotropy", "atmosphereRayleighHeight",
                             "atmosphereMieHeight", "atmosphereSun", "atmosphereEnabled"})
        removeField(legacy9, name);
    write(dir / "legacy.planet", legacy9);
    check(load(dir, "legacy").geoContinentNoiseStrength == 0.0f &&
          !load(dir, "legacy").atmosphereEnabled, "version 9 preserves prior appearance");
    std::string legacy8 = legacy9;
    replace(legacy8, "version=9\n", "version=8\n");
    for (const char* name : {"geoMountainCoverage", "geoCanyonStrength", "geoSedimentation"})
        removeField(legacy8, name);
    write(dir / "legacy.planet", legacy8);
    check(load(dir, "legacy").geoCanyonStrength == Settings{}.geoCanyonStrength,
          "version 8 uses default province settings");
    std::string legacy7 = legacy8;
    replace(legacy7, "version=8\n", "version=7\n");
    for (const char* name : {"geoBasinStrength", "geoRidgeComplexity", "geoFlowConcentration",
                             "geoRockResistance"})
        removeField(legacy7, name);
    write(dir / "legacy.planet", legacy7);
    check(load(dir, "legacy").geoFlowConcentration == Settings{}.geoFlowConcentration,
          "version 7 uses default MFD settings");
    std::string legacy6 = legacy7;
    replace(legacy6, "version=7\n", "version=6\n");
    for (const char* name : {"geoRangeWidth", "geoUplift", "geoInitialVariation", "geoErodibility", "geoAreaExponent", "geoSlopeExponent",
                             "geoTalus", "geoThermalRate", "geoSnowline", "geoGlacialStrength",
                             "geoDetail", "geoResolution", "geoRanges", "geoFluvialSteps",
                             "geoThermalSteps", "geoEnabled", "geoGlaciers"})
        removeField(legacy6, name);
    write(dir / "legacy.planet", legacy6);
    check(!load(dir, "legacy").geoEnabled, "version 6 preserves legacy terrain");
    text = legacy6 + "geoUplift=0.5\n"; corrupt(text);
    std::string legacy5 = legacy6;
    replace(legacy5, "version=6\n", "version=5\n");
    removeField(legacy5, "mountainFalloff");
    write(dir / "legacy.planet", legacy5);
    check(load(dir, "legacy").mountainFalloff == 0.25f,
          "version 5 preserves the original mountain transition");
    text = legacy5 + "mountainFalloff=0.25\n"; corrupt(text);
    std::string legacy4 = legacy5;
    replace(legacy4, "version=5\n", "version=4\n");
    removeField(legacy4, "shadowStrength");
    removeField(legacy4, "shadowBias");
    removeField(legacy4, "shadows");
    write(dir / "legacy.planet", legacy4);
    check(load(dir, "legacy").shadows && load(dir, "legacy").shadowStrength == .8f &&
          load(dir, "legacy").shadowBias == .00025f,
          "version 4 enables default shadows");
    text = legacy4 + "shadows=true\n"; corrupt(text);
    text = good; removeField(text, "shadowStrength"); corrupt(text);
    text = good; removeField(text, "shadows"); corrupt(text);
    std::string legacy3 = legacy4;
    replace(legacy3, "version=4\n", "version=3\n");
    for (const char* name : {"coastFrequency", "coastStrength", "coastOctaves"})
        removeField(legacy3, name);
    write(dir / "legacy.planet", legacy3);
    check(load(dir, "legacy").coastStrength == 0.0f, "version 3 preserves coastline");
    text = legacy3 + "coastStrength=0\n"; corrupt(text);
    std::string legacy = legacy3;
    replace(legacy, "version=3\n", "version=2\n");
    for (const char* name : {"continentStrength", "fineFrequency", "fineStrength",
                             "finePersistence", "fineLacunarity", "fineOctaves", "mountainAbundance",
                             "mountainOctaves", "mountainLacunarity", "mountainPersistence"})
        removeField(legacy, name);
    legacy += "mountainThreshold=0.05\n";
    write(dir / "legacy.planet", legacy);
    const auto legacyLoaded = load(dir, "legacy");
    check(legacyLoaded.fineStrength == 0.0f && legacyLoaded.continentStrength == 1.0f,
          "legacy preset preserves detail and continents");
    check(legacyLoaded.mountainLacunarity == legacyLoaded.lacunarity &&
          legacyLoaded.mountainPersistence == legacyLoaded.persistence && legacyLoaded.mountainOctaves == 3,
          "legacy mountain fractal parameters preserved");
    check(std::abs(legacyLoaded.mountainAbundance - (1.0f - 0.05f) / 2.25f) < 1e-6f,
          "legacy mountain threshold converted");
    check(legacyLoaded.mountainAbundance > 0.0f && legacyLoaded.mountainAbundance < 1.0f,
          "legacy mountain abundance in range");
    text = legacy;
    replace(text, "version=2\n", "version=1\n");
    removeField(text, "erosion");
    write(dir / "legacy.planet", text);
    check(load(dir, "legacy").erosion == 0.0f, "version 1 presets disable erosion");
    fs::remove(dir / "legacy.planet");
    text = legacy; replace(text, "version=2\n", "version=1\n"); corrupt(text);
    text = good;
    removeField(text, "fineStrength"); corrupt(text);
    text = good;
    removeField(text, "coastStrength"); corrupt(text);
    text = legacy; removeField(text, "mountainThreshold"); corrupt(text);
    text = legacy; replace(text, "mountainThreshold=0.05", "mountainThreshold=0.9"); corrupt(text);
    corrupt(good + "mountainThreshold=0.05\n");
    corrupt(good + "radius=1000\n");
    corrupt(good + "unrecognized=1\n");
    text = good; replace(text, "oceanEnabled=true", "oceanEnabled=1"); corrupt(text);
    text = good; replace(text, "radius=50000", "radius=nan"); corrupt(text);
    text = good; replace(text, "radius=50000", "radius=50000junk"); corrupt(text);
    text = good; replace(text, "octaves=9", "octaves=999999999999999999999"); corrupt(text);
    text = good; replace(text, "minDepth=4", "minDepth=8"); replace(text, "maxDepth=12", "maxDepth=7"); corrupt(text);
    text = good; replace(text, "elevation=60\n", "elevation=40001\n"); corrupt(text);
    corrupt(good + "broken\n");
    fs::remove(dir / "bad.planet");

    write(dir / "ignored.txt", "");
    write(dir / "bad name.planet", "");
    fs::create_directory(dir / "folder.planet");
    std::error_code file_link_error;
    fs::create_symlink("a-0.planet", dir / "linked.planet", file_link_error);
#ifndef _WIN32
    check(!file_link_error, "create preset symlink");
#endif
    check(list(dir) == std::vector<std::string>({"Z_9", "a-0", std::string(48, 'x')}), "sorted regular preset list");
    if (!file_link_error) {
        rejects([&] { save(dir, "linked", s, true); }, "reject symlink target");
        rejects([&] { load(dir, "linked"); }, "reject symlink load");
    }
    check(read(dir / "a-0.planet") == good, "symlink target unchanged");
    std::error_code dir_link_error;
    fs::create_directory_symlink("nested", root / "linkdir", dir_link_error);
#ifndef _WIN32
    check(!dir_link_error, "create directory symlink");
#endif
    if (!dir_link_error) {
        const auto linked_dir = root / "linkdir" / "presets";
        save(linked_dir, "through-link", s);
        check(load(dir, "through-link").radius == s.radius, "save through directory symlink");
        save(linked_dir, "through-link", changed, true);
        check(load(dir, "through-link").radius == changed.radius, "overwrite through directory symlink");
        check(load(linked_dir, "a-0").radius == Settings{}.radius, "load through directory symlink");
        save(linked_dir / "new" / "subdir", "created", s);
        check(load(dir / "new" / "subdir", "created").radius == s.radius,
              "create directory through symlink");
        if (!file_link_error)
            rejects([&] { save(linked_dir, "linked", s, true); }, "reject preset symlink through directory symlink");
        const auto linked_names = list(linked_dir);
        check(std::find(linked_names.begin(), linked_names.end(), "through-link") != linked_names.end(),
              "list through directory symlink");
    }
    rejects([&] { save(dir, "folder", s, true); }, "reject directory target");
    rejects([&] { save(fs::path(std::string("invalid\0directory", 17)), "x", s); },
            "reject NUL in directory");
}
} // namespace

int main() {
#ifdef _WIN32
    const fs::path root = "planet-preset-test-" + std::to_string(::GetCurrentProcessId());
#else
    const fs::path root = "planet-preset-test-" + std::to_string(::getpid());
#endif
    try {
        check(fs::create_directory(root), "create isolated test directory");
        try { run(root); } catch (...) { fs::remove_all(root); throw; }
        fs::remove_all(root);
        std::cout << "planet preset tests passed\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& e) {
        std::cerr << "planet preset: " << e.what() << '\n';
        return EXIT_FAILURE;
    }
}
