#pragma once

#include <SDL3/SDL.h>
#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>

namespace camera_input {

inline float adaptiveScale(float altitude, float radius) {
    return std::clamp(altitude / (radius * .02f), .00002f, 1.f);
}

inline void rotate(float& yaw, float& pitch, float dx, float dy) {
    yaw += dx * 0.0025f;
    pitch = std::clamp(pitch - dy * 0.0025f, -1.55f, 1.55f);
}

inline glm::vec3 displacement(const bool* keys, const glm::vec3& forward,
                              float speed, float dt, bool focused, bool keyboardCaptured) {
    if (!focused || keyboardCaptured) return glm::vec3(0);

    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0, 1, 0)));
    glm::vec3 direction(0);
    if (keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_Z] || keys[SDL_SCANCODE_UP]) direction += forward;
    if (keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN]) direction -= forward;
    if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) direction += right;
    if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_Q] || keys[SDL_SCANCODE_LEFT]) direction -= right;
    if (keys[SDL_SCANCODE_E] || keys[SDL_SCANCODE_SPACE]) direction.y += 1;
    if (keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL] || keys[SDL_SCANCODE_C]) direction.y -= 1;
    const float length = glm::length(direction);
    if (length == 0) return glm::vec3(0);
    const float boost = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT] ? 4.0f : 1.0f;
    return direction / length * speed * boost * dt;
}

} // namespace camera_input
