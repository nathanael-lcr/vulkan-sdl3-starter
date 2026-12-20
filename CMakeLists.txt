cmake_minimum_required(VERSION 3.20)
project(vulkan_starter VERSION 0.1.0 LANGUAGES CXX)

find_package(Vulkan REQUIRED)
find_package(SDL3 3.2 REQUIRED CONFIG)

add_executable(vulkan_starter src/main.cpp)
target_compile_features(vulkan_starter PRIVATE cxx_std_20)
target_link_libraries(vulkan_starter PRIVATE SDL3::SDL3 Vulkan::Vulkan)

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
endif()
