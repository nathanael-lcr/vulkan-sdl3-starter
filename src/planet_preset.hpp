#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace planet_preset {

#define PLANET_CLOUD_FLOATS(X, N, BASE, TOP, COVER, DENSITY, WIND, SPEED, SCALE) \
    X(cloud##N##BaseKm, BASE, 0.f, 18.f) \
    X(cloud##N##TopKm, TOP, .1f, 22.f) \
    X(cloud##N##Coverage, COVER, 0.f, 1.f) \
    X(cloud##N##Density, DENSITY, 0.f, 3.f) \
    X(cloud##N##Wind, WIND, -180.f, 180.f) \
    X(cloud##N##Speed, SPEED, 0.f, 100.f) \
    X(cloud##N##ScaleKm, SCALE, 5.f, 600.f)
// The bounds match the controls in the planet editor.
#define PLANET_PRESET_FLOATS(X) \
    X(radius, 50000.f, 500.f, 150000.f) \
    X(elevation, 60.f, 0.f, 40000.f) \
    X(frequency, 3.25f, .5f, 20.f) \
    X(seed, 1.37f, 0.f, 100.f) \
    X(lacunarity, 2.f, 1.1f, 3.f) \
    X(persistence, .5f, .1f, .9f) \
    X(skirtDepth, 100.f, 0.f, 200.f) \
    X(continentFrequency, 1.6f, .2f, 10.f) \
    X(continentOffset, 0.f, -.6f, .6f) \
    X(coastFrequency, 12.f, 1.f, 80.f) \
    X(coastStrength, .12f, 0.f, .5f) \
    X(oceanDepth, .65f, .05f, 1.f) \
    X(detailStrength, .18f, 0.f, .5f) \
    X(erosion, 1.5f, 0.f, 4.f) \
    X(continentStrength, 1.f, 0.f, 2.f) \
    X(fineFrequency, 128.f, 8.f, 1024.f) \
    X(fineStrength, .035f, 0.f, .25f) \
    X(finePersistence, .7f, .1f, .9f) \
    X(fineLacunarity, 2.f, 1.1f, 3.f) \
    X(mountainFrequency, 12.f, 1.f, 40.f) \
    X(mountainStrength, .45f, 0.f, 1.f) \
    X(mountainMaskFrequency, 2.3f, .2f, 10.f) \
    X(mountainAbundance, ((1.f - .05f) / 2.25f), 0.f, 1.f) \
    X(mountainFalloff, .5f, .01f, 1.f) \
    X(mountainLacunarity, 2.f, 1.1f, 3.f) \
    X(mountainPersistence, .5f, .1f, .9f) \
    X(seaLevel, 0.f, -.4f, .4f) \
    X(lightAzimuth, 35.f, -180.f, 180.f) \
    X(lightElevation, 40.f, -90.f, 90.f) \
    X(ambient, .35f, 0.f, 1.f) \
    X(shadowStrength, .8f, 0.f, 1.f) \
    X(shadowBias, .000002f, .0000001f, .001f) \
    X(geoRangeWidth, .22f, .03f, .4f) \
    X(geoRangeScale, .03f, .01f, 1.f) \
    X(geoRangeLength, 2.f, .2f, 3.f) \
    X(geoUplift, .7f, 0.f, 1.f) \
    X(geoBasinStrength, .16f, 0.f, .4f) \
    X(geoRidgeComplexity, .85f, 0.f, 1.f) \
    X(geoMountainCoverage, .55f, 0.f, 1.f) \
    X(geoCanyonStrength, .65f, 0.f, 1.f) \
    X(geoSedimentation, .35f, 0.f, 1.f) \
    X(geoContinentNoiseStrength, .12f, 0.f, .4f) \
    X(geoContinentNoiseFrequency, 4.f, .5f, 32.f) \
    X(geoContinentNoiseLacunarity, 2.f, 1.1f, 3.f) \
    X(geoContinentNoisePersistence, .5f, .1f, .9f) \
    X(geoInitialVariation, .035f, 0.f, .1f) \
    X(geoErodibility, .02f, 0.f, .2f) \
    X(geoAreaExponent, .5f, 0.f, 1.f) \
    X(geoSlopeExponent, 1.f, .5f, 2.f) \
    X(geoFlowConcentration, 1.1f, 1.f, 8.f) \
    X(geoDetail, .015f, 0.f, .1f) \
    X(geoFineStrength, .05f, 0.f, .1f) \
    X(geoFineFrequency, 256.f, 16.f, 1024.f) \
    X(geoFineLacunarity, 2.f, 1.1f, 3.f) \
    X(geoFinePersistence, .5f, .1f, .9f) \
    X(geoFineErosion, .25f, 0.f, 4.f) \
    X(atmosphereThickness, .08f, .005f, .3f) \
    X(atmosphereRayleigh, 1.f, 0.f, 4.f) \
    X(atmosphereMie, 1.f, 0.f, 4.f) \
    X(atmosphereAnisotropy, .76f, 0.f, .95f) \
    X(atmosphereRayleighHeight, .25f, .02f, 1.f) \
    X(atmosphereMieHeight, .1f, .01f, 1.f) \
    X(atmosphereSun, 10.f, 0.f, 30.f) \
    X(waterWavelength, .16f, .001f, 500.f) \
    X(waterNormalStrength, .7f, 0.f, 2.f) \
    X(waterSpeed, 1.f, 0.f, 5.f) \
    X(waterDistance, 80.f, .1f, 10000.f) \
    X(waterSpecular, 1.f, 0.f, 4.f) \
    X(waterRoughness, .16f, .06f, .6f) \
    X(biomeTemperature, 0.f, -.6f, .6f) \
    X(biomeMoisture, 0.f, -.6f, .6f) \
    X(biomeLapse, 50.f, 0.f, 150.f) \
    X(biomeFrequency, 5.f, 1.f, 20.f) \
    X(biomeSnowTemperature, .34f, 0.f, .6f) \
    X(biomeRockSlope, 40.f, 10.f, 80.f) \
    X(biomeBeachWidth, .04f, .0001f, 100.f) \
    X(speed, 3000.f, 1.f, 5000.f) \
    X(groundClearance, .016f, .0001f, 50.f) \
    X(splitThreshold, .25f, .05f, 4.f) \
    X(worldUnitsPerKm, (50000.f / 6371.f), .1f, 1000.f) \
    X(airHeightKm, 80.f, 30.f, 150.f) \
    X(rayleighHeightKm, 8.f, 2.f, 20.f) \
    X(mieHeightKm, 1.2f, .2f, 5.f) \
    X(multipleScattering, .25f, 0.f, 1.f) \
    X(ozone, 1.f, 0.f, 3.f) \
    X(exposure, 1.f, .1f, 4.f) \
    X(cloudDensity, .7f, 0.f, 4.f) \
    X(cloudForward, .65f, 0.f, .9f) \
    X(cloudShadow, .65f, 0.f, 1.f) \
    X(cloudDetail, .5f, 0.f, 1.f) \
    X(cloudWindMultiplier, 1.f, 0.f, 10.f) \
    X(orbitalStrength, 1.f, 0.f, 3.f) \
    X(orbitalNearKm, 20.f, 1.f, 200.f) \
    X(orbitalFarKm, 120.f, 2.f, 1000.f) \
    PLANET_CLOUD_FLOATS(X, 0, 9.f, 13.f, .22f, .15f, 35.f, 35.f, 180.f) \
    PLANET_CLOUD_FLOATS(X, 1, 7.f, 12.f, .16f, .11f, 25.f, 30.f, 300.f) \
    PLANET_CLOUD_FLOATS(X, 2, 3.f, 6.5f, .22f, .6f, 10.f, 20.f, 100.f) \
    PLANET_CLOUD_FLOATS(X, 3, 2.5f, 7.f, .12f, .3f, 15.f, 18.f, 220.f) \
    PLANET_CLOUD_FLOATS(X, 4, .6f, 2.5f, .35f, .75f, -15.f, 12.f, 90.f) \
    PLANET_CLOUD_FLOATS(X, 5, .15f, 1.7f, .1f, .45f, -10.f, 8.f, 250.f) \
    PLANET_CLOUD_FLOATS(X, 6, .5f, 3.5f, .2f, 1.f, 5.f, 15.f, 65.f) \
    PLANET_CLOUD_FLOATS(X, 7, .7f, 17.5f, .055f, 1.2f, 20.f, 22.f, 90.f)
#define PLANET_PRESET_INTS(X) \
    X(octaves, 9, 1, 10) \
    X(fineOctaves, 4, 1, 6) \
    X(mountainOctaves, 3, 1, 6) \
    X(coastOctaves, 3, 1, 5) \
    X(geoResolution, 3, 0, 3) \
    X(geoRanges, 5, 1, 12) \
    X(geoFluvialSteps, 16, 0, 80) \
    X(geoContinentNoiseOctaves, 5, 1, 8) \
    X(geoFineOctaves, 6, 1, 8) \
    X(gridResolution, 12, 2, 32) \
    X(minDepth, 4, 0, 8) \
    X(maxDepth, 12, 0, 14) \
    X(maxLeaves, 20000, 6, 100000) \
    X(cloudSteps, 40, 16, 64) \
    X(cloudLightSteps, 4, 1, 8) \
    X(cloudResolution, 1, 0, 2)
#define PLANET_PRESET_BOOLS(X) \
    X(oceanEnabled, true) \
    X(waterWaves, true) \
    X(biomesEnabled, true) \
    X(wireframe, false) \
    X(lodColors, false) \
    X(horizonCulling, true) \
    X(frustumCulling, true) \
    X(shadows, true) \
    X(geoEnabled, true) \
    X(atmosphereEnabled, true) \
    X(adaptiveSpeed, true) \
    X(groundCollision, true) \
    X(cloudsEnabled, true) \
    X(orbitalEnabled, true) \
    X(cloud0Enabled, true) \
    X(cloud1Enabled, true) \
    X(cloud2Enabled, true) \
    X(cloud3Enabled, true) \
    X(cloud4Enabled, true) \
    X(cloud5Enabled, true) \
    X(cloud6Enabled, true) \
    X(cloud7Enabled, true)

struct Settings {
#define PLANET_DECLARE_NUMBER(name, value, low, high) decltype(value) name = value;
    PLANET_PRESET_FLOATS(PLANET_DECLARE_NUMBER)
    PLANET_PRESET_INTS(PLANET_DECLARE_NUMBER)
#undef PLANET_DECLARE_NUMBER
#define PLANET_DECLARE_BOOL(name, value) bool name = value;
    PLANET_PRESET_BOOLS(PLANET_DECLARE_BOOL)
#undef PLANET_DECLARE_BOOL
};

namespace detail {
struct FloatField { const char* name; float Settings::*member; float low, high; };
struct IntField { const char* name; int Settings::*member; int low, high; };
struct BoolField { const char* name; bool Settings::*member; };
#define PLANET_FLOAT_FIELD(name, value, low, high) FloatField{#name, &Settings::name, low, high},
inline constexpr FloatField floats[] = { PLANET_PRESET_FLOATS(PLANET_FLOAT_FIELD) };
#undef PLANET_FLOAT_FIELD
#define PLANET_INT_FIELD(name, value, low, high) IntField{#name, &Settings::name, low, high},
inline constexpr IntField ints[] = { PLANET_PRESET_INTS(PLANET_INT_FIELD) };
#undef PLANET_INT_FIELD
#define PLANET_BOOL_FIELD(name, value) BoolField{#name, &Settings::name},
inline constexpr BoolField bools[] = { PLANET_PRESET_BOOLS(PLANET_BOOL_FIELD) };
#undef PLANET_BOOL_FIELD
#undef PLANET_PRESET_FLOATS
#undef PLANET_PRESET_INTS
#undef PLANET_PRESET_BOOLS
#undef PLANET_CLOUD_FLOATS

struct CloudFields {
    const char* name;
    float Settings::*base;
    float Settings::*top;
    float Settings::*coverage;
    float Settings::*density;
    float Settings::*wind;
    float Settings::*speed;
    float Settings::*scale;
    bool Settings::*enabled;
};
#define PLANET_CLOUD_FIELDS(N, NAME) \
    CloudFields{NAME, &Settings::cloud##N##BaseKm, &Settings::cloud##N##TopKm, \
        &Settings::cloud##N##Coverage, &Settings::cloud##N##Density, &Settings::cloud##N##Wind, \
        &Settings::cloud##N##Speed, &Settings::cloud##N##ScaleKm, &Settings::cloud##N##Enabled}
inline constexpr CloudFields cloudLayers[] = {
    PLANET_CLOUD_FIELDS(0, "Cirrus"), PLANET_CLOUD_FIELDS(1, "Cirrostratus"),
    PLANET_CLOUD_FIELDS(2, "Altocumulus"), PLANET_CLOUD_FIELDS(3, "Altostratus"),
    PLANET_CLOUD_FIELDS(4, "Stratocumulus"), PLANET_CLOUD_FIELDS(5, "Stratus"),
    PLANET_CLOUD_FIELDS(6, "Cumulus"), PLANET_CLOUD_FIELDS(7, "Cumulonimbus")};
#undef PLANET_CLOUD_FIELDS

inline void check_name(const std::string& name) {
    if (name.empty() || name.size() > 48 ||
        !std::all_of(name.begin(), name.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || c == '_' || c == '-';
        })) throw std::invalid_argument("Nom invalide : lettres, chiffres, _ ou - (1 a 48 caracteres)");
}
inline void validate(const Settings& s) {
    for (const auto& f : floats) {
        const float v = s.*(f.member);
        if (!std::isfinite(v) || v < f.low || v > f.high)
            throw std::invalid_argument(std::string("Valeur de configuration invalide : ") + f.name);
    }
    for (const auto& f : ints) {
        const int v = s.*(f.member);
        if (v < f.low || v > f.high)
            throw std::invalid_argument(std::string("Valeur de configuration invalide : ") + f.name);
    }
    if (s.elevation > s.radius * .8f || s.minDepth > s.maxDepth)
        throw std::invalid_argument("Valeurs de configuration incoherentes");
    if (s.orbitalNearKm >= s.orbitalFarKm)
        throw std::invalid_argument("Distances de transition des normales incoherentes");
    for (const auto& layer : cloudLayers)
        if (s.*layer.base >= s.*layer.top)
            throw std::invalid_argument(std::string("Altitudes nuageuses incoherentes : ") + layer.name);
}
#ifndef _WIN32
[[noreturn]] inline void io_error(const std::string& operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}
class Fd {
    int fd_;
public:
    explicit Fd(int fd = -1) : fd_(fd) {}
    ~Fd() { if (fd_ >= 0) ::close(fd_); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& other) noexcept : fd_(other.release()) {}
    Fd& operator=(Fd&& other) noexcept {
        if (this != &other) { if (fd_ >= 0) ::close(fd_); fd_ = other.release(); }
        return *this;
    }
    int get() const { return fd_; }
    int release() { int result = fd_; fd_ = -1; return result; }
};

// Directory links are allowed; subsequent operations are relative to the opened directory.
inline Fd open_directory(const std::filesystem::path& path, bool create) {
    Fd current(::open(path.is_absolute() ? "/" : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (current.get() < 0) io_error("open preset directory");
    for (const auto& component : path.relative_path()) {
        const std::string part = component.string();
        if (part.empty() || part == ".") continue;
        if (part.find('\0') != std::string::npos)
            throw std::invalid_argument("invalid preset directory");
        int next = ::openat(current.get(), part.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (next < 0 && errno == ENOENT && create) {
            if (::mkdirat(current.get(), part.c_str(), 0777) < 0 && errno != EEXIST)
                io_error("create preset directory");
            next = ::openat(current.get(), part.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        }
        if (next < 0) io_error("open preset directory component");
        current = Fd(next);
    }
    return current;
}
#endif
inline std::string serialize(const Settings& s) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<float>::max_digits10) << "version=15\n";
    for (const auto& f : floats) out << f.name << '=' << s.*(f.member) << '\n';
    for (const auto& f : ints) out << f.name << '=' << s.*(f.member) << '\n';
    for (const auto& f : bools) out << f.name << '=' << (s.*(f.member) ? "true" : "false") << '\n';
    if (!out) throw std::runtime_error("cannot serialize preset");
    return out.str();
}
template<class T> inline T number(const std::string& text) {
    T value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
        throw std::invalid_argument("invalid preset number: " + text);
    return value;
}
inline Settings parse(const std::string& text) {
    Settings s;
    int version = 0;
    float oldThreshold = 0.0f;
    bool oldThresholdSeen = false;
    struct RetiredField { const char* name; int firstVersion; float low, high; bool integer, boolean; };
    constexpr RetiredField retired[] = {
        {"geoTalus", 7, 10.f, 80.f, false, false},
        {"geoThermalRate", 7, 0.f, 1.f, false, false},
        {"geoRockResistance", 8, 0.f, 1.f, false, false},
        {"geoSnowline", 7, -.2f, .8f, false, false},
        {"geoGlacialStrength", 7, 0.f, .2f, false, false},
        {"geoThermalSteps", 7, 0.f, 40.f, true, false},
        {"geoGlaciers", 7, 0.f, 1.f, false, true}};
    std::array<bool, std::size(retired)> retiredSeen{};
    std::array<bool, 1 + std::size(floats) + std::size(ints) + std::size(bools)> seen{};
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto equals = line.find('=');
        if (equals == std::string::npos) throw std::invalid_argument("invalid preset line");
        const std::string key = line.substr(0, equals), value = line.substr(equals + 1);
        std::size_t index = 0;
        bool found = false;
        auto claim = [&] { if (seen[index]) throw std::invalid_argument("duplicate preset key: " + key); seen[index] = found = true; };
        if (key == "version") {
            claim();
            if (value != "1" && value != "2" && value != "3" && value != "4" && value != "5" && value != "6" && value != "7" && value != "8" && value != "9" && value != "10" && value != "11" && value != "12" && value != "13" && value != "14" && value != "15")
                throw std::invalid_argument("unsupported preset version");
            version = number<int>(value);
        }
        ++index;
        if (key == "mountainThreshold") {
            if (oldThresholdSeen) throw std::invalid_argument("duplicate preset key: " + key);
            oldThreshold = number<float>(value);
            oldThresholdSeen = found = true;
        }
        for (const auto& f : floats) { if (key == f.name) { claim(); s.*(f.member) = number<float>(value); } ++index; }
        for (const auto& f : ints) { if (key == f.name) { claim(); s.*(f.member) = number<int>(value); } ++index; }
        for (const auto& f : bools) {
            if (key == f.name) {
                claim();
                if (value != "true" && value != "false") throw std::invalid_argument("invalid preset boolean: " + key);
                s.*(f.member) = value == "true";
            }
            ++index;
        }
        for (std::size_t i = 0; i < std::size(retired); ++i) if (key == retired[i].name) {
            if (retiredSeen[i]) throw std::invalid_argument("duplicate preset key: " + key);
            retiredSeen[i] = found = true;
            const auto& f = retired[i];
            if (f.boolean) {
                if (value != "true" && value != "false")
                    throw std::invalid_argument("invalid retired preset boolean: " + key);
            } else {
                const float v = f.integer ? static_cast<float>(number<int>(value)) : number<float>(value);
                if (!std::isfinite(v) || v < f.low || v > f.high)
                    throw std::invalid_argument("invalid retired preset value: " + key);
            }
        }
        if (!found) throw std::invalid_argument("unknown preset key: " + key);
    }
    for (std::size_t i = 0; i < std::size(retired); ++i) {
        const bool required = version >= retired[i].firstVersion && version <= 13;
        if (required != retiredSeen[i])
            throw std::invalid_argument(std::string(required ? "missing preset key: " : "unknown preset key: ") +
                                        retired[i].name);
    }
    const auto legacyFloat = [&](const char* name) {
        for (std::size_t i = 0; i < std::size(floats); ++i) {
            if (std::strcmp(floats[i].name, name) == 0) {
                if (seen[1 + i]) throw std::invalid_argument(std::string("unknown preset key: ") + name);
                seen[1 + i] = true;
                return;
            }
        }
        throw std::logic_error("missing legacy field mapping");
    };
    const auto legacyInt = [&](const char* name) {
        for (std::size_t i = 0; i < std::size(ints); ++i) {
            if (std::strcmp(ints[i].name, name) == 0) {
                const std::size_t index = 1 + std::size(floats) + i;
                if (seen[index]) throw std::invalid_argument(std::string("unknown preset key: ") + name);
                seen[index] = true;
                return;
            }
        }
        throw std::logic_error("missing legacy field mapping");
    };
    const auto legacyBool = [&](const char* name) {
        for (std::size_t i = 0; i < std::size(bools); ++i) {
            if (std::strcmp(bools[i].name, name) == 0) {
                const std::size_t index = 1 + std::size(floats) + std::size(ints) + i;
                if (seen[index]) throw std::invalid_argument(std::string("unknown preset key: ") + name);
                seen[index] = true;
                return;
            }
        }
        throw std::logic_error("missing legacy field mapping");
    };
    if (version >= 1 && version <= 14) {
        bool environmentField = false;
        for (const auto& f : floats) {
            environmentField = environmentField || std::strcmp(f.name, "worldUnitsPerKm") == 0;
            if (environmentField) legacyFloat(f.name);
        }
        legacyInt("cloudSteps");
        legacyInt("cloudLightSteps");
        legacyInt("cloudResolution");
        environmentField = false;
        for (const auto& f : bools) {
            environmentField = environmentField || std::strcmp(f.name, "cloudsEnabled") == 0;
            if (environmentField) legacyBool(f.name);
        }
    }
    if (version >= 1 && version <= 12) {
        for (const char* name : {"geoRangeLength", "waterWavelength", "waterNormalStrength", "waterSpeed",
                                 "waterDistance", "waterSpecular", "waterRoughness", "biomeTemperature",
                                 "biomeMoisture", "biomeLapse", "biomeFrequency", "biomeSnowTemperature",
                                 "biomeRockSlope", "biomeBeachWidth"})
            legacyFloat(name);
        legacyBool("waterWaves");
        legacyBool("biomesEnabled");
        s.waterWaves = false;
        s.biomesEnabled = false;
    }
    if (version >= 1 && version <= 11) {
        legacyFloat("geoRangeScale");
        s.geoRangeScale = 1.0f;
    }
    if (version >= 1 && version <= 10) {
        for (const char* name : {"geoFineStrength", "geoFineFrequency", "geoFineLacunarity",
                                 "geoFinePersistence", "geoFineErosion"})
            legacyFloat(name);
        legacyInt("geoFineOctaves");
        s.geoFineStrength = 0.0f;
    }
    if (version >= 1 && version <= 9) {
        for (const char* name : {"geoContinentNoiseStrength", "geoContinentNoiseFrequency",
                                 "geoContinentNoiseLacunarity", "geoContinentNoisePersistence",
                                 "atmosphereThickness", "atmosphereRayleigh", "atmosphereMie",
                                 "atmosphereAnisotropy", "atmosphereRayleighHeight",
                                 "atmosphereMieHeight", "atmosphereSun"})
            legacyFloat(name);
        legacyInt("geoContinentNoiseOctaves");
        legacyBool("atmosphereEnabled");
        s.geoContinentNoiseStrength = 0.0f;
        s.atmosphereEnabled = false;
    }
    if (version >= 1 && version <= 8) {
        for (const char* name : {"geoMountainCoverage", "geoCanyonStrength", "geoSedimentation"})
            legacyFloat(name);
    }
    if (version >= 1 && version <= 7) {
        for (const char* name : {"geoBasinStrength", "geoRidgeComplexity", "geoFlowConcentration"})
            legacyFloat(name);
    }
    if (version >= 1 && version <= 6) {
        for (const char* name : {"geoRangeWidth", "geoUplift", "geoInitialVariation", "geoErodibility", "geoAreaExponent", "geoSlopeExponent",
                                 "geoDetail"}) legacyFloat(name);
        for (const char* name : {"geoResolution", "geoRanges", "geoFluvialSteps"})
            legacyInt(name);
        legacyBool("geoEnabled");
        s.geoEnabled = false;
    }
    if (version >= 1 && version <= 5) {
        legacyFloat("mountainFalloff");
        s.mountainFalloff = 0.25f;
    }
    if (version >= 1 && version <= 4) {
        legacyFloat("shadowStrength");
        legacyFloat("shadowBias");
        legacyBool("shadows");
        s.shadowBias = .00025f;
    }
    if (version >= 1 && version <= 3) {
        legacyFloat("coastFrequency");
        legacyFloat("coastStrength");
        legacyInt("coastOctaves");
        s.coastStrength = 0.0f;
    }
    if (version == 1 || version == 2) {
        if (!oldThresholdSeen || !std::isfinite(oldThreshold) || oldThreshold < -.8f || oldThreshold > .8f)
            throw std::invalid_argument("invalid legacy mountain threshold");
        legacyFloat("mountainAbundance");
        legacyFloat("continentStrength");
        legacyFloat("fineFrequency");
        legacyFloat("fineStrength");
        legacyFloat("finePersistence");
        legacyFloat("fineLacunarity");
        legacyFloat("mountainLacunarity");
        legacyFloat("mountainPersistence");
        legacyInt("fineOctaves");
        legacyInt("mountainOctaves");
        s.mountainAbundance = (1.0f - oldThreshold) / 2.25f;
        s.fineStrength = 0.0f;
        s.mountainLacunarity = s.lacunarity;
        s.mountainPersistence = s.persistence;
    } else if (oldThresholdSeen) {
        throw std::invalid_argument("unknown preset key: mountainThreshold");
    }
    if (version == 1) {
        legacyFloat("erosion");
        s.erosion = 0.0f;
    }
    if (!std::all_of(seen.begin(), seen.end(), [](bool b) { return b; }))
        throw std::invalid_argument("missing preset key");
    validate(s);
    return s;
}
} // namespace detail

// Versions 1 through 4 use one key=value per line; booleans are exactly true or false.
// File publication is atomic; directory links are allowed, preset links are not.
#ifndef _WIN32
inline void save(const std::filesystem::path& directory, const std::string& name,
                 const Settings& settings, bool overwrite = false) {
    detail::check_name(name);
    detail::validate(settings);
    const std::string content = detail::serialize(settings);
    auto dir = detail::open_directory(directory, true);
    const std::string target = name + ".planet";
    struct stat status{};
    if (::fstatat(dir.get(), target.c_str(), &status, AT_SYMLINK_NOFOLLOW) == 0) {
        if (!S_ISREG(status.st_mode)) throw std::runtime_error("preset target is not a regular file");
        if (!overwrite) throw std::runtime_error("La configuration existe deja ; autorisez son ecrasement pour la remplacer");
    } else if (errno != ENOENT) detail::io_error("inspect preset target");

    static std::atomic<unsigned long long> sequence{0};
    std::string staging;
    detail::Fd file;
    for (int attempt = 0; attempt < 100; ++attempt) {
        staging = ".planet-preset-" + std::to_string(::getpid()) + "-" + std::to_string(sequence.fetch_add(1));
        int fd = ::openat(dir.get(), staging.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
        if (fd >= 0) { file = detail::Fd(fd); break; }
        if (errno != EEXIST) detail::io_error("create temporary preset");
    }
    if (file.get() < 0) throw std::runtime_error("cannot create temporary preset");
    struct Cleanup {
        int dir; const std::string& name;
        ~Cleanup() { ::unlinkat(dir, name.c_str(), 0); }
    } cleanup{dir.get(), staging};
    std::size_t offset = 0;
    while (offset < content.size()) {
        const ssize_t count = ::write(file.get(), content.data() + offset, content.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { if (count == 0) errno = EIO; detail::io_error("write preset"); }
        offset += static_cast<std::size_t>(count);
    }
    if (::fsync(file.get()) < 0) detail::io_error("sync preset");
    if (::close(file.release()) < 0) detail::io_error("close preset");
    if (overwrite) {
        if (::renameat(dir.get(), staging.c_str(), dir.get(), target.c_str()) < 0)
            detail::io_error("replace preset");
    } else {
        if (::linkat(dir.get(), staging.c_str(), dir.get(), target.c_str(), 0) < 0)
            detail::io_error("publish preset");
    }
}

inline Settings load(const std::filesystem::path& directory, const std::string& name) {
    detail::check_name(name);
    auto dir = detail::open_directory(directory, false);
    detail::Fd file(::openat(dir.get(), (name + ".planet").c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    if (file.get() < 0) detail::io_error("open preset");
    struct stat status{};
    if (::fstat(file.get(), &status) < 0) detail::io_error("inspect preset");
    if (!S_ISREG(status.st_mode)) throw std::runtime_error("preset is not a regular file");
    std::string content;
    char buffer[4096];
    for (;;) {
        ssize_t count = ::read(file.get(), buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) detail::io_error("read preset");
        if (count == 0) break;
        content.append(buffer, static_cast<std::size_t>(count));
        if (content.size() > 1024 * 1024) throw std::runtime_error("preset file too large");
    }
    return detail::parse(content);
}

inline std::vector<std::string> list(const std::filesystem::path& directory) {
    auto fd = detail::open_directory(directory, true);
    DIR* raw = ::fdopendir(fd.get());
    if (!raw) detail::io_error("list presets");
    fd.release();
    struct Dir { DIR* value; ~Dir() { ::closedir(value); } } dir{raw};
    std::vector<std::string> names;
    for (;;) {
        errno = 0;
        const dirent* entry = ::readdir(raw);
        if (!entry) { if (errno) detail::io_error("list presets"); break; }
        const std::string file = entry->d_name;
        constexpr const char suffix[] = ".planet";
        if (file.size() <= sizeof(suffix) - 1 || file.compare(file.size() - (sizeof(suffix) - 1), sizeof(suffix) - 1, suffix) != 0) continue;
        const std::string name = file.substr(0, file.size() - (sizeof(suffix) - 1));
        try { detail::check_name(name); } catch (const std::invalid_argument&) { continue; }
        struct stat status{};
        if (::fstatat(::dirfd(raw), file.c_str(), &status, AT_SYMLINK_NOFOLLOW) < 0) {
            if (errno == ENOENT) continue;
            detail::io_error("inspect listed preset");
        }
        if (S_ISREG(status.st_mode)) names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}
#else
namespace detail {
[[noreturn]] inline void win_error(const std::string& operation, DWORD error = ::GetLastError()) {
    throw std::system_error(static_cast<int>(error), std::system_category(), operation);
}
class Handle {
    HANDLE handle_ = INVALID_HANDLE_VALUE;
public:
    explicit Handle(HANDLE handle = INVALID_HANDLE_VALUE) : handle_(handle) {}
    ~Handle() { if (handle_ != INVALID_HANDLE_VALUE) ::CloseHandle(handle_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : handle_(other.release()) {}
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            if (handle_ != INVALID_HANDLE_VALUE) ::CloseHandle(handle_);
            handle_ = other.release();
        }
        return *this;
    }
    HANDLE get() const { return handle_; }
    HANDLE release() { HANDLE result = handle_; handle_ = INVALID_HANDLE_VALUE; return result; }
};

inline std::wstring extended_path(const std::filesystem::path& path) {
    const std::wstring value = path.wstring();
    if (value.compare(0, 4, L"\\\\?\\") == 0) return value;
    if (value.compare(0, 4, L"\\\\.\\") == 0)
        throw std::invalid_argument("invalid preset directory");
    if (value.compare(0, 2, L"\\\\") == 0) return L"\\\\?\\UNC\\" + value.substr(2);
    return L"\\\\?\\" + value;
}
inline BY_HANDLE_FILE_INFORMATION information(HANDLE handle) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!::GetFileInformationByHandle(handle, &info)) win_error("inspect preset");
    return info;
}
inline void check_regular(HANDLE handle) {
    const auto info = information(handle);
    if (::GetFileType(handle) != FILE_TYPE_DISK ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        throw std::runtime_error("preset is not a regular file");
}
struct Directory {
    std::wstring path;
    std::vector<Handle> handles;
    HANDLE get() const { return handles.back().get(); }
    std::wstring file(const std::wstring& name) const {
        return path + (path.empty() || path.back() == L'\\' ? L"" : L"\\") + name;
    }
};
inline Directory open_directory(const std::filesystem::path& input, bool create) {
    if (input.native().find(L'\0') != std::wstring::npos)
        throw std::invalid_argument("invalid preset directory");
    const auto path = std::filesystem::absolute(input.empty() ? std::filesystem::path(L".") : input).lexically_normal();
    Directory result;
    auto current = path.root_path();
    if (current.empty()) throw std::invalid_argument("invalid preset directory");
    auto pin = [&](const std::filesystem::path& part, bool may_create) {
        const auto full = extended_path(part);
        auto open = [&](DWORD flags) {
            return ::CreateFileW(full.c_str(), FILE_READ_ATTRIBUTES,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_BACKUP_SEMANTICS | flags, nullptr);
        };
        Handle entry(open(FILE_FLAG_OPEN_REPARSE_POINT));
        if (entry.get() == INVALID_HANDLE_VALUE && ::GetLastError() == ERROR_FILE_NOT_FOUND && may_create) {
            if (!::CreateDirectoryW(full.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS)
                win_error("create preset directory");
            entry = Handle(open(FILE_FLAG_OPEN_REPARSE_POINT));
        }
        if (entry.get() == INVALID_HANDLE_VALUE) win_error("open preset directory");
        const auto info = information(entry.get());
        const bool reparse = (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        if (!reparse && !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            throw std::runtime_error("preset directory component is not a directory");
        result.handles.push_back(std::move(entry));
        if (reparse) {
            Handle resolved(open(0));
            if (resolved.get() == INVALID_HANDLE_VALUE) win_error("open linked preset directory");
            if (!(information(resolved.get()).dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                throw std::runtime_error("preset directory component is not a directory");
            result.handles.push_back(std::move(resolved));
        }
    };
    pin(current, false);
    for (const auto& component : path.relative_path()) {
        if (component.empty() || component == L".") continue;
        current /= component;
        pin(current, create);
    }
    result.path = extended_path(current);
    return result;
}
inline std::wstring filename(const std::string& name) {
    return std::wstring(name.begin(), name.end()) + L".planet";
}
} // namespace detail

inline void save(const std::filesystem::path& directory, const std::string& name,
                 const Settings& settings, bool overwrite = false) {
    detail::check_name(name);
    detail::validate(settings);
    const std::string content = detail::serialize(settings);
    auto dir = detail::open_directory(directory, true);
    const auto target = dir.file(detail::filename(name));
    {
        detail::Handle existing(::CreateFileW(target.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
        if (existing.get() != INVALID_HANDLE_VALUE) {
            detail::check_regular(existing.get());
            if (!overwrite) throw std::runtime_error("La configuration existe deja ; autorisez son ecrasement pour la remplacer");
        } else {
            const DWORD error = ::GetLastError();
            if (error != ERROR_FILE_NOT_FOUND) detail::win_error("inspect preset target", error);
        }
    }
    static std::atomic<unsigned long long> sequence{0};
    detail::Handle file;
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto staging = dir.file(L".planet-preset-" + std::to_wstring(::GetCurrentProcessId()) +
                                      L"-" + std::to_wstring(sequence.fetch_add(1)));
        file = detail::Handle(::CreateFileW(staging.c_str(), GENERIC_WRITE | DELETE, 0, nullptr,
                                            CREATE_NEW, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (file.get() != INVALID_HANDLE_VALUE) break;
        const DWORD error = ::GetLastError();
        if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS)
            detail::win_error("create temporary preset", error);
    }
    if (file.get() == INVALID_HANDLE_VALUE) throw std::runtime_error("cannot create temporary preset");
    struct Cleanup {
        HANDLE file; bool active = true;
        ~Cleanup() {
            if (active) {
                FILE_DISPOSITION_INFO disposition{TRUE};
                ::SetFileInformationByHandle(file, FileDispositionInfo, &disposition, sizeof(disposition));
            }
        }
    } cleanup{file.get()};
    std::size_t offset = 0;
    while (offset < content.size()) {
        DWORD written = 0;
        const auto chunk = static_cast<DWORD>((std::min)(content.size() - offset, std::size_t{0x7fffffff}));
        if (!::WriteFile(file.get(), content.data() + offset, chunk, &written, nullptr))
            detail::win_error("write preset");
        if (written == 0) throw std::runtime_error("write preset returned no data");
        offset += written;
    }
    if (!::FlushFileBuffers(file.get())) detail::win_error("sync preset");
    const std::wstring destination = target;
    const std::size_t bytes = offsetof(FILE_RENAME_INFO, FileName) + destination.size() * sizeof(wchar_t);
    std::vector<std::max_align_t> storage((bytes + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
    auto* rename = reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
    rename->ReplaceIfExists = overwrite ? TRUE : FALSE;
    rename->RootDirectory = nullptr;
    rename->FileNameLength = static_cast<DWORD>(destination.size() * sizeof(wchar_t));
    std::memcpy(rename->FileName, destination.data(), rename->FileNameLength);
    if (!::SetFileInformationByHandle(file.get(), FileRenameInfo, rename, static_cast<DWORD>(bytes)))
        detail::win_error("publish preset");
    cleanup.active = false;
}

inline Settings load(const std::filesystem::path& directory, const std::string& name) {
    detail::check_name(name);
    auto dir = detail::open_directory(directory, false);
    const auto path = dir.file(detail::filename(name));
    detail::Handle file(::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (file.get() == INVALID_HANDLE_VALUE) detail::win_error("open preset");
    detail::check_regular(file.get());
    std::string content;
    char buffer[4096];
    for (;;) {
        DWORD count = 0;
        if (!::ReadFile(file.get(), buffer, sizeof(buffer), &count, nullptr)) detail::win_error("read preset");
        if (!count) break;
        content.append(buffer, count);
        if (content.size() > 1024 * 1024) throw std::runtime_error("preset file too large");
    }
    return detail::parse(content);
}

inline std::vector<std::string> list(const std::filesystem::path& directory) {
    auto dir = detail::open_directory(directory, true);
    WIN32_FIND_DATAW data{};
    HANDLE raw = ::FindFirstFileW(dir.file(L"*").c_str(), &data);
    if (raw == INVALID_HANDLE_VALUE) {
        if (::GetLastError() == ERROR_FILE_NOT_FOUND) return {};
        detail::win_error("list presets");
    }
    struct Find { HANDLE handle; ~Find() { ::FindClose(handle); } } find{raw};
    std::vector<std::string> names;
    do {
        if (data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        const std::wstring file = data.cFileName;
        constexpr wchar_t suffix[] = L".planet";
        if (file.size() <= 7 || file.compare(file.size() - 7, 7, suffix) != 0) continue;
        const std::wstring wide_name = file.substr(0, file.size() - 7);
        if (!std::all_of(wide_name.begin(), wide_name.end(), [](wchar_t c) { return c <= 127; })) continue;
        const std::string name(wide_name.begin(), wide_name.end());
        try { detail::check_name(name); } catch (const std::invalid_argument&) { continue; }
        names.push_back(name);
    } while (::FindNextFileW(raw, &data));
    if (::GetLastError() != ERROR_NO_MORE_FILES) detail::win_error("list presets");
    std::sort(names.begin(), names.end());
    return names;
}
#endif
} // namespace planet_preset
