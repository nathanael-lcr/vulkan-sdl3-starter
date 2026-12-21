cmake_minimum_required(VERSION 3.20)
project(vulkan_starter VERSION 0.1.0 LANGUAGES CXX)

find_package(Vulkan REQUIRED)
find_package(SDL3 3.2 REQUIRED CONFIG)
find_package(glm REQUIRED CONFIG)
find_package(Threads REQUIRED)
find_program(GLSLC glslc REQUIRED)

include(FetchContent)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9b
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(imgui)

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC SDL3::SDL3 Vulkan::Vulkan)

foreach(shader planet.vert planet.frag atmosphere.vert atmosphere.frag environment_volume.frag orbital_normal.comp)
    add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${shader}.spv
        COMMAND ${GLSLC} -O ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
                -o ${CMAKE_CURRENT_BINARY_DIR}/${shader}.spv
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/atmosphere.glsl
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/surface.glsl
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/environment.glsl
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/clouds.glsl
        VERBATIM)
    list(APPEND SHADER_OUTPUTS ${CMAKE_CURRENT_BINARY_DIR}/${shader}.spv)
endforeach()
add_custom_target(shaders DEPENDS ${SHADER_OUTPUTS})

add_library(geomorphology STATIC src/geomorphology.cpp src/orbital_normal.cpp src/environment_resources.cpp)
target_compile_features(geomorphology PUBLIC cxx_std_20)
target_include_directories(geomorphology PUBLIC src)
target_link_libraries(geomorphology PUBLIC glm::glm)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(geomorphology PRIVATE -Wall -Wextra -Wpedantic $<$<CONFIG:Debug>:-O2>)
endif()

add_executable(vulkan_starter src/main.cpp)
add_dependencies(vulkan_starter shaders)
target_compile_features(vulkan_starter PRIVATE cxx_std_20)
target_compile_definitions(vulkan_starter PRIVATE SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(vulkan_starter PRIVATE SDL3::SDL3 Vulkan::Vulkan glm::glm imgui geomorphology Threads::Threads)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(vulkan_starter PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(gpu_selection_test tests/gpu_selection.cpp)
    target_compile_features(gpu_selection_test PRIVATE cxx_std_20)
    target_include_directories(gpu_selection_test PRIVATE src)
    target_link_libraries(gpu_selection_test PRIVATE Vulkan::Vulkan)
    add_test(NAME gpu_selection COMMAND gpu_selection_test)
    add_executable(planet_test tests/planet.cpp)
    target_compile_features(planet_test PRIVATE cxx_std_20)
    target_include_directories(planet_test PRIVATE src)
    target_link_libraries(planet_test PRIVATE glm::glm)
    add_test(NAME planet COMMAND planet_test)
    add_executable(terrain_mesh_test tests/terrain_mesh.cpp)
    target_compile_features(terrain_mesh_test PRIVATE cxx_std_20)
    target_include_directories(terrain_mesh_test PRIVATE src)
    target_link_libraries(terrain_mesh_test PRIVATE glm::glm)
    add_test(NAME terrain_mesh COMMAND terrain_mesh_test)
    add_executable(terrain_height_test tests/terrain_height.cpp)
    target_compile_features(terrain_height_test PRIVATE cxx_std_20)
    target_include_directories(terrain_height_test PRIVATE src)
    target_link_libraries(terrain_height_test PRIVATE glm::glm geomorphology)
    add_test(NAME terrain_height COMMAND terrain_height_test)
    add_executable(geomorphology_test tests/geomorphology.cpp)
    target_compile_features(geomorphology_test PRIVATE cxx_std_20)
    target_include_directories(geomorphology_test PRIVATE src)
    target_link_libraries(geomorphology_test PRIVATE glm::glm geomorphology)
    add_test(NAME geomorphology COMMAND geomorphology_test)
    add_executable(planet_preset_test tests/planet_preset.cpp)
    target_compile_features(planet_preset_test PRIVATE cxx_std_20)
    target_include_directories(planet_preset_test PRIVATE src)
    add_test(NAME planet_preset COMMAND planet_preset_test)
    add_executable(shadow_projection_test tests/shadow_projection.cpp)
    target_compile_features(shadow_projection_test PRIVATE cxx_std_20)
    target_include_directories(shadow_projection_test PRIVATE src)
    target_link_libraries(shadow_projection_test PRIVATE glm::glm)
    add_test(NAME shadow_projection COMMAND shadow_projection_test)
    add_executable(camera_input_test tests/camera_input.cpp)
    target_compile_features(camera_input_test PRIVATE cxx_std_20)
    target_include_directories(camera_input_test PRIVATE src)
    target_link_libraries(camera_input_test PRIVATE SDL3::SDL3 glm::glm)
    add_test(NAME camera_input COMMAND camera_input_test)
    add_executable(water_normal_test tests/water_normal.cpp)
    target_compile_features(water_normal_test PRIVATE cxx_std_20)
    target_include_directories(water_normal_test PRIVATE src)
    target_link_libraries(water_normal_test PRIVATE glm::glm)
    add_test(NAME water_normal COMMAND water_normal_test)
    add_executable(cloud_noise_test tests/cloud_noise.cpp)
    target_compile_features(cloud_noise_test PRIVATE cxx_std_20)
    target_include_directories(cloud_noise_test PRIVATE src)
    target_link_libraries(cloud_noise_test PRIVATE glm::glm)
    add_test(NAME cloud_noise COMMAND cloud_noise_test)
    add_executable(orbital_normal_test tests/orbital_normal.cpp)
    target_compile_features(orbital_normal_test PRIVATE cxx_std_20)
    target_include_directories(orbital_normal_test PRIVATE src)
    target_link_libraries(orbital_normal_test PRIVATE geomorphology glm::glm)
    add_test(NAME orbital_normal COMMAND orbital_normal_test)
endif()
