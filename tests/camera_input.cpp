#include "camera_input.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "camera: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool near(const glm::vec3& a, const glm::vec3& b) {
    return glm::length(a - b) < 0.0001f;
}
}

int main() {
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    const glm::vec3 forward(0, 0, -1);
    const auto move = [&](bool focused = true, bool captured = false) {
        return camera_input::displacement(keys.data(), forward, 10.0f, 0.5f, focused, captured);
    };
    keys[SDL_SCANCODE_W] = true;
    check(near(move(), {0, 0, -5}), "forward without mouse capture");
    check(near(move(false), {0, 0, 0}), "unfocused window");
    check(near(move(true, true), {0, 0, 0}), "ImGui keyboard capture");
    keys[SDL_SCANCODE_W] = false;
    keys[SDL_SCANCODE_Z] = true;
    check(near(move(), {0, 0, -5}), "AZERTY forward");
    keys[SDL_SCANCODE_Z] = false;
    keys[SDL_SCANCODE_UP] = true;
    keys[SDL_SCANCODE_RIGHT] = true;
    check(std::abs(glm::length(move()) - 5.0f) < 0.0001f && move().x > 0 && move().z < 0,
          "normalized diagonal movement");
    keys[SDL_SCANCODE_RSHIFT] = true;
    check(std::abs(glm::length(move()) - 20.0f) < 0.0001f, "right shift boost");
    keys.fill(false);
    keys[SDL_SCANCODE_SPACE] = true;
    check(near(move(), {0, 5, 0}), "vertical movement");
    keys[SDL_SCANCODE_RCTRL] = true;
    check(near(move(), {0, 0, 0}), "opposing vertical keys");

    float yaw = 0, pitch = 0;
    camera_input::rotate(yaw, pitch, 100, -10000);
    check(std::abs(yaw - 0.25f) < 0.0001f && pitch == 1.55f, "mouse rotation and pitch clamp");
    const float units = 50000.f / 6371.f;
    check(std::abs(camera_input::adaptiveScale(units, 50000.f) -
                   camera_input::adaptiveScale(1000.f, 6371000.f)) < 1e-7f,
          "adaptive speed independent of world unit scale");
    const float surfaceSpeedMeters = 3000.f * camera_input::adaptiveScale(.002f * units, 50000.f) *
                                    1000.f / units;
    check(surfaceSpeedMeters > 1.f && surfaceSpeedMeters < 10.f,
          "usable near-ground speed at Earth scale");
    check(camera_input::adaptiveScale(1000.f, 50000.f) > camera_input::adaptiveScale(10.f, 50000.f),
          "orbital movement accelerates continuously with altitude");
}
