#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include "gpu_selection.hpp"
#include "camera_input.hpp"
#include "planet.hpp"
#include "planet_preset.hpp"
#include "shadow_projection.hpp"
#include "terrain_height.hpp"
#include "terrain_mesh.hpp"
#include "terrain_visibility.hpp"
#include "water_normal.hpp"
#include "cloud_noise.hpp"
#include "environment_parameters.hpp"
#include "orbital_normal.hpp"

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

void check(VkResult result, const char* operation) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::string(operation) + " (VkResult " +
                                 std::to_string(result) + ")");
    }
}

void checkSDL(bool success, const char* operation) {
    if (!success) {
        throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
    }
}

struct QueueFamilies {
    std::optional<uint32_t> graphics;
    std::optional<uint32_t> present;

    bool complete() const { return graphics.has_value() && present.has_value(); }
};

struct Options {
    uint64_t frameLimit = 0;
    std::optional<std::size_t> gpu;
    bool listGpus = false;
};

const char* gpuTypeName(VkPhysicalDeviceType type) {
    switch (type) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return "dédié";
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return "intégré";
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return "virtuel";
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return "CPU";
    default: return "autre";
    }
}

class Application {
public:
    Application() = default;
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    ~Application() {
        geomorphStop_.request_stop();
        if (geomorphTask_.valid()) geomorphTask_.wait();
        // initialize() peut échouer à n'importe quelle étape : chaque handle
        // est initialisé à null et libéré uniquement s'il a été créé.
        if (device_ != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(device_);
            if (imguiVulkanInitialized_) ImGui_ImplVulkan_Shutdown();
            if (imguiSdlInitialized_) ImGui_ImplSDL3_Shutdown();
            if (imguiContext_) ImGui::DestroyContext();
            destroyBuffer(gridBuffer_);
            destroyBuffer(instanceBuffer_);
            destroyBuffer(shadowInstanceBuffer_);
            destroyBuffer(triangleBuffer_);
            destroyBuffer(lineBuffer_);
            destroySwapchain();
            if (shapeDescriptorPool_) vkDestroyDescriptorPool(device_, shapeDescriptorPool_, nullptr);
            destroyBuffer(shapeBuffer_);
            destroyBuffer(geomorphBuffer_);
            destroyBuffer(environmentBuffer_);
            destroyTexture(cloudTexture_);
            destroyTexture(orbitalTexture_);
            if (normalPipeline_) vkDestroyPipeline(device_, normalPipeline_, nullptr);
            if (normalPipelineLayout_) vkDestroyPipelineLayout(device_, normalPipelineLayout_, nullptr);
            destroyBuffer(waterUploadBuffer_);
            if (waterSampler_) vkDestroySampler(device_, waterSampler_, nullptr);
            if (waterView_) vkDestroyImageView(device_, waterView_, nullptr);
            if (waterImage_) vkDestroyImage(device_, waterImage_, nullptr);
            if (waterMemory_) vkFreeMemory(device_, waterMemory_, nullptr);
            if (shapeDescriptorLayout_) vkDestroyDescriptorSetLayout(device_, shapeDescriptorLayout_, nullptr);
            if (shadowFramebuffer_) vkDestroyFramebuffer(device_, shadowFramebuffer_, nullptr);
            if (shadowRenderPass_) vkDestroyRenderPass(device_, shadowRenderPass_, nullptr);
            if (shadowSampler_) vkDestroySampler(device_, shadowSampler_, nullptr);
            if (shadowView_) vkDestroyImageView(device_, shadowView_, nullptr);
            if (shadowImage_) vkDestroyImage(device_, shadowImage_, nullptr);
            if (shadowMemory_) vkFreeMemory(device_, shadowMemory_, nullptr);
            if (imageAvailable_) vkDestroySemaphore(device_, imageAvailable_, nullptr);
            if (frameFence_) vkDestroyFence(device_, frameFence_, nullptr);
            if (commandPool_) vkDestroyCommandPool(device_, commandPool_, nullptr);
            vkDestroyDevice(device_, nullptr);
        }
        if (surface_) SDL_Vulkan_DestroySurface(instance_, surface_, nullptr);
        if (instance_) vkDestroyInstance(instance_, nullptr);
        if (window_) SDL_DestroyWindow(window_);
        if (sdlInitialized_) SDL_Quit();
    }

    void run(const Options& options) {
        initialize(options);
        if (options.listGpus) return;
        bool running = true;
        uint64_t frames = 0;
        uint64_t lastTicks = SDL_GetTicksNS();
        while (running) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                ImGui_ImplSDL3_ProcessEvent(&event);
                if (event.type == SDL_EVENT_QUIT ||
                    (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)) {
                    running = false;
                } else if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                           event.type == SDL_EVENT_WINDOW_RESTORED) {
                    framebufferResized_ = true;
                } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                           event.button.button == SDL_BUTTON_RIGHT &&
                           !ImGui::GetIO().WantCaptureMouse) {
                    checkSDL(SDL_SetWindowRelativeMouseMode(window_, true), "Capture de la souris");
                    looking_ = true;
                } else if ((event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                            event.button.button == SDL_BUTTON_RIGHT) ||
                           event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                    checkSDL(SDL_SetWindowRelativeMouseMode(window_, false), "Libération de la souris");
                    looking_ = false;
                } else if (event.type == SDL_EVENT_MOUSE_MOTION && looking_) {
                    camera_input::rotate(yaw_, pitch_, event.motion.xrel, event.motion.yrel);
                }
            }
            if (!running) break;
            const uint64_t now = SDL_GetTicksNS();
            const float dt = std::min(static_cast<float>((now - lastTicks) / 1e9), 0.1f);
            lastTicks = now;

            int width = 0, height = 0;
            checkSDL(SDL_GetWindowSizeInPixels(window_, &width, &height),
                     "Lecture de la taille de la fenêtre");
            if (width <= 0 || height <= 0 ||
                (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED)) {
                // Une swapchain de taille nulle n'est pas valide.
                SDL_Delay(16);
                continue;
            }
            if (framebufferResized_) {
                recreateSwapchain();
            }
            updateCamera(dt);
            if (drawFrame() && options.frameLimit != 0 && ++frames >= options.frameLimit) {
                running = false;
            }
        }
        check(vkDeviceWaitIdle(device_), "Attente de la fin des opérations GPU");
    }

private:
    void initialize(const Options& options) {
        checkSDL(SDL_Init(SDL_INIT_VIDEO), "Initialisation de SDL");
        sdlInitialized_ = true;
        window_ = SDL_CreateWindow("Planète quadtree - Vulkan + SDL3", 1280, 720,
                                   SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
        checkSDL(window_ != nullptr, "Création de la fenêtre");
        createInstance();
        checkSDL(SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_),
                 "Création de la surface Vulkan");
        selectPhysicalDevice(options.gpu, options.listGpus);
        if (options.listGpus) return;
        createDevice();
        createCommandsAndSync();
        createShadowResources();
        createWaterResources();
        createEnvironmentResources();
        createShapeResources();
        createSwapchain();
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        imguiContext_ = true;
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::StyleColorsDark();
        if (!ImGui_ImplSDL3_InitForVulkan(window_)) throw std::runtime_error("Initialisation ImGui SDL3");
        imguiSdlInitialized_ = true;
        initImGuiVulkan();
    }

    void createInstance() {
        Uint32 extensionCount = 0;
        const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&extensionCount);
        checkSDL(extensions != nullptr, "Extensions Vulkan de SDL");

        VkApplicationInfo app{};
        app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app.pApplicationName = "Vulkan SDL3 starter";
        app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
        app.pEngineName = "No engine";
        app.engineVersion = VK_MAKE_VERSION(0, 1, 0);
        app.apiVersion = VK_API_VERSION_1_0;

        VkInstanceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        info.pApplicationInfo = &app;
        info.enabledExtensionCount = extensionCount;
        info.ppEnabledExtensionNames = extensions;
        check(vkCreateInstance(&info, nullptr, &instance_), "Création de l'instance Vulkan");
    }

    QueueFamilies findQueueFamilies(VkPhysicalDevice device) const {
        uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
        std::vector<VkQueueFamilyProperties> properties(count);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &count, properties.data());
        QueueFamilies families;
        for (uint32_t i = 0; i < count; ++i) {
            if (properties[i].queueCount == 0) continue;
            if (properties[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) families.graphics = i;
            VkBool32 supported = VK_FALSE;
            check(vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface_, &supported),
                  "Vérification de la présentation");
            if (supported) families.present = i;
            if (families.complete()) break;
        }
        return families;
    }

    bool supportsSwapchain(VkPhysicalDevice device) const {
        uint32_t count = 0;
        check(vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr),
              "Lecture des extensions du périphérique");
        std::vector<VkExtensionProperties> extensions(count);
        check(vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data()),
              "Lecture des extensions du périphérique");
        const bool hasExtension = std::any_of(extensions.begin(), extensions.end(),
            [](const VkExtensionProperties& extension) {
                return std::strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
            });
        if (!hasExtension) return false;
        uint32_t formatCount = 0, modeCount = 0;
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface_, &formatCount, nullptr),
              "Lecture des formats de surface");
        check(vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface_, &modeCount, nullptr),
              "Lecture des modes de présentation");
        return formatCount > 0 && modeCount > 0;
    }

    VkFormat shadowDepthFormat(VkPhysicalDevice device) const {
        for (VkFormat candidate : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(device, candidate, &properties);
            const VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                                                 VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
            if ((properties.optimalTilingFeatures & needed) == needed) return candidate;
        }
        return VK_FORMAT_UNDEFINED;
    }

    void selectPhysicalDevice(std::optional<std::size_t> requested, bool listOnly) {
        uint32_t count = 0;
        check(vkEnumeratePhysicalDevices(instance_, &count, nullptr), "Recherche des GPU");
        if (count == 0) throw std::runtime_error("Aucun périphérique Vulkan disponible");
        std::vector<VkPhysicalDevice> devices(count);
        check(vkEnumeratePhysicalDevices(instance_, &count, devices.data()), "Recherche des GPU");
        std::vector<GpuCandidate> candidates;
        std::vector<QueueFamilies> queueFamilies;
        std::vector<VkPhysicalDeviceProperties> properties;
        for (std::size_t i = 0; i < devices.size(); ++i) {
            VkPhysicalDeviceProperties info{};
            vkGetPhysicalDeviceProperties(devices[i], &info);
            const QueueFamilies families = findQueueFamilies(devices[i]);
            const bool compatible = families.complete() && supportsSwapchain(devices[i]) &&
                                    shadowDepthFormat(devices[i]) != VK_FORMAT_UNDEFINED;
            properties.push_back(info);
            queueFamilies.push_back(families);
            candidates.push_back({info.deviceType, compatible});
            std::cout << "[" << i << "] " << info.deviceName << " (" << gpuTypeName(info.deviceType)
                      << ", " << (compatible ? "compatible" : "incompatible avec cette fenêtre")
                      << ")\n";
        }
        if (listOnly) return;
        const auto selected = chooseGpu(candidates, requested);
        if (!selected) {
            if (requested) {
                throw std::runtime_error("GPU demandé inexistant ou incompatible ; consulter la liste ci-dessus");
            }
            throw std::runtime_error("Aucun GPU compatible avec la surface et la swapchain");
        }
        physicalDevice_ = devices[*selected];
        families_ = queueFamilies[*selected];
        std::cout << "Périphérique Vulkan sélectionné : [" << *selected << "] "
                  << properties[*selected].deviceName << '\n';
    }

    void createDevice() {
        // Les familles graphique et présentation peuvent être différentes.
        const std::set<uint32_t> uniqueFamilies{*families_.graphics, *families_.present};
        const float priority = 1.0f;
        std::vector<VkDeviceQueueCreateInfo> queues;
        for (uint32_t family : uniqueFamilies) {
            VkDeviceQueueCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            info.queueFamilyIndex = family;
            info.queueCount = 1;
            info.pQueuePriorities = &priority;
            queues.push_back(info);
        }
        const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        info.queueCreateInfoCount = static_cast<uint32_t>(queues.size());
        info.pQueueCreateInfos = queues.data();
        info.enabledExtensionCount = 1;
        info.ppEnabledExtensionNames = extensions;
        check(vkCreateDevice(physicalDevice_, &info, nullptr, &device_),
              "Création du périphérique logique");
        vkGetDeviceQueue(device_, *families_.graphics, 0, &graphicsQueue_);
        vkGetDeviceQueue(device_, *families_.present, 0, &presentQueue_);
    }

    void createCommandsAndSync() {
        VkCommandPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool.queueFamilyIndex = *families_.graphics;
        check(vkCreateCommandPool(device_, &pool, nullptr, &commandPool_), "Création du command pool");

        VkCommandBufferAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocation.commandPool = commandPool_;
        allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocation.commandBufferCount = 1;
        check(vkAllocateCommandBuffers(device_, &allocation, &commandBuffer_),
              "Allocation du command buffer");

        VkSemaphoreCreateInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        check(vkCreateSemaphore(device_, &semaphore, nullptr, &imageAvailable_),
              "Création du sémaphore d'acquisition");
        VkFenceCreateInfo fence{};
        fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        // La première image ne doit pas attendre une soumission inexistante.
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        check(vkCreateFence(device_, &fence, nullptr, &frameFence_), "Création de la fence");
    }

    struct Buffer {
        VkBuffer handle = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize capacity = 0;
    };

    struct Texture {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
        VkImageView storageView = VK_NULL_HANDLE;
        uint32_t size = 0, levels = 0;
        bool cube = false, initialized = false;
    };

    void destroyTexture(Texture& texture) {
        if (texture.sampler) vkDestroySampler(device_, texture.sampler, nullptr);
        if (texture.view) vkDestroyImageView(device_, texture.view, nullptr);
        if (texture.storageView) vkDestroyImageView(device_, texture.storageView, nullptr);
        if (texture.image) vkDestroyImage(device_, texture.image, nullptr);
        if (texture.memory) vkFreeMemory(device_, texture.memory, nullptr);
        texture = {};
    }

    void createTexture(Texture& texture, VkFormat format, uint32_t size, uint32_t levels, bool cube,
                       uint32_t height = 0) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice_, format, &properties);
        const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                                             (height ? VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT : 0);
        if ((properties.optimalTilingFeatures & required) != required)
            throw std::runtime_error("Format de texture filtre indisponible");
        texture.size = size;
        texture.levels = levels;
        texture.cube = cube;
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
        image.imageType = cube || height ? VK_IMAGE_TYPE_2D : VK_IMAGE_TYPE_3D;
        image.format = format;
        image.extent = {size, height ? height : size, cube || height ? 1u : size};
        image.mipLevels = levels;
        image.arrayLayers = cube ? 6 : 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (cube && normalCompute_) image.usage |= VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (height) image.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device_, &image, nullptr, &texture.image), "Creation de la texture planetaire");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, texture.image, &requirements);
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memory);
        uint32_t type = memory.memoryTypeCount;
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i)
            if ((requirements.memoryTypeBits & (1u << i)) &&
                (memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
                type = i;
                break;
            }
        if (type == memory.memoryTypeCount) throw std::runtime_error("Memoire de texture planetaire indisponible");
        VkMemoryAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = type;
        check(vkAllocateMemory(device_, &allocation, nullptr, &texture.memory), "Allocation de la texture planetaire");
        check(vkBindImageMemory(device_, texture.image, texture.memory, 0), "Liaison de la texture planetaire");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = texture.image;
        view.viewType = cube ? VK_IMAGE_VIEW_TYPE_CUBE : height ? VK_IMAGE_VIEW_TYPE_2D : VK_IMAGE_VIEW_TYPE_3D;
        view.format = format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, cube ? 6u : 1u};
        check(vkCreateImageView(device_, &view, nullptr, &texture.view), "Vue de la texture planetaire");
        if (cube && normalCompute_) {
            view.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
            view.subresourceRange.levelCount = 1;
            check(vkCreateImageView(device_, &view, nullptr, &texture.storageView), "Vue de calcul des normales");
        }
        VkSamplerCreateInfo sampler{};
        sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW =
            cube || height ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sampler.maxLod = float(levels - 1);
        check(vkCreateSampler(device_, &sampler, nullptr, &texture.sampler), "Sampler de la texture planetaire");
    }

    template<class T> void uploadTexture(Texture& texture, const std::vector<T>& pixels) {
        std::vector<VkBufferImageCopy> regions;
        VkDeviceSize offset = 0;
        for (uint32_t level = 0; level < texture.levels; ++level) {
            const uint32_t size = texture.size >> level;
            VkBufferImageCopy region{};
            region.bufferOffset = offset;
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, texture.cube ? 6u : 1u};
            region.imageExtent = {size, size, texture.cube ? 1u : size};
            regions.push_back(region);
            offset += VkDeviceSize(size) * size * (texture.cube ? 6u : size) * (texture.cube ? sizeof(T) : 4);
        }
        if (offset != pixels.size() * sizeof(T))
            throw std::runtime_error("Taille de texture planetaire incoherente");
        Buffer staging;
        try {
            uploadBuffer(staging, pixels, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
            check(vkResetCommandBuffer(commandBuffer_, 0), "Reinitialisation du transfert planetaire");
            VkCommandBufferBeginInfo begin{};
            begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            check(vkBeginCommandBuffer(commandBuffer_, &begin), "Debut du transfert planetaire");
            VkImageMemoryBarrier barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            barrier.oldLayout = texture.initialized ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = texture.image;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, texture.levels, 0, texture.cube ? 6u : 1u};
            barrier.srcAccessMask = texture.initialized ? VK_ACCESS_SHADER_READ_BIT : 0;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(commandBuffer_, texture.initialized ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT :
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
            vkCmdCopyBufferToImage(commandBuffer_, staging.handle, texture.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   static_cast<uint32_t>(regions.size()), regions.data());
            barrier.oldLayout = barrier.newLayout;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                 0, 0, nullptr, 0, nullptr, 1, &barrier);
            check(vkEndCommandBuffer(commandBuffer_), "Fin du transfert planetaire");
            VkSubmitInfo submit{};
            submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &commandBuffer_;
            check(vkQueueSubmit(graphicsQueue_, 1, &submit, VK_NULL_HANDLE), "Transfert planetaire");
            check(vkQueueWaitIdle(graphicsQueue_), "Attente du transfert planetaire");
            texture.initialized = true;
        } catch (...) {
            destroyBuffer(staging);
            throw;
        }
        destroyBuffer(staging);
    }

    void createEnvironmentResources() {
        uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice_, &count, nullptr);
        std::vector<VkQueueFamilyProperties> queues(count);
        vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice_, &count, queues.data());
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice_, VK_FORMAT_R16G16B16A16_SFLOAT, &properties);
        const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT |
            VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        normalCompute_ = (queues[*families_.graphics].queueFlags & VK_QUEUE_COMPUTE_BIT) &&
                         (properties.optimalTilingFeatures & required) == required;
        createTexture(cloudTexture_, VK_FORMAT_R8G8B8A8_UNORM, cloud::noiseSize, cloud::noiseLevels, false);
        uploadTexture(cloudTexture_, environment::cloudNoise());
        createTexture(orbitalTexture_, VK_FORMAT_R16G16B16A16_SFLOAT, orbital::normalSize, orbital::normalLevels, true);
        clearOrbitalTexture();
    }

    void clearOrbitalTexture() {
        check(vkResetCommandBuffer(commandBuffer_, 0), "Reinitialisation de la cube map");
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(commandBuffer_, &begin), "Debut de la cube map");
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = orbitalTexture_.image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, orbital::normalLevels, 0, 6};
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &barrier);
        VkClearColorValue zero{};
        vkCmdClearColorImage(commandBuffer_, orbitalTexture_.image, barrier.newLayout, &zero, 1, &barrier.subresourceRange);
        barrier.oldLayout = barrier.newLayout;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &barrier);
        check(vkEndCommandBuffer(commandBuffer_), "Fin de la cube map");
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commandBuffer_;
        check(vkQueueSubmit(graphicsQueue_, 1, &submit, VK_NULL_HANDLE), "Initialisation de la cube map");
        check(vkQueueWaitIdle(graphicsQueue_), "Attente de la cube map");
        orbitalTexture_.initialized = true;
    }

    void createNormalPipeline() {
        VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(glm::vec4)};
        VkPipelineLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &shapeDescriptorLayout_;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &push;
        check(vkCreatePipelineLayout(device_, &layout, nullptr, &normalPipelineLayout_), "Layout du calcul des normales");
        VkShaderModule shader = loadShader("orbital_normal.comp");
        VkComputePipelineCreateInfo pipeline{};
        pipeline.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        pipeline.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                          VK_SHADER_STAGE_COMPUTE_BIT, shader, "main", nullptr};
        pipeline.layout = normalPipelineLayout_;
        const VkResult result = vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &pipeline, nullptr, &normalPipeline_);
        vkDestroyShaderModule(device_, shader, nullptr);
        check(result, "Pipeline du calcul des normales");
    }

    void computeOrbitalNormals(const geomorphology::Settings& settings) {
        check(vkResetCommandBuffer(commandBuffer_, 0), "Reinitialisation du calcul des normales");
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(commandBuffer_, &begin), "Debut du calcul des normales");
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = orbitalTexture_.image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, orbital::normalLevels, 0, 6};
        barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &barrier);
        vkCmdBindPipeline(commandBuffer_, VK_PIPELINE_BIND_POINT_COMPUTE, normalPipeline_);
        vkCmdBindDescriptorSets(commandBuffer_, VK_PIPELINE_BIND_POINT_COMPUTE, normalPipelineLayout_,
                                0, 1, &shapeDescriptorSet_, 0, nullptr);
        const glm::vec4 parameters{settings.heightScale, float(settings.width), float(settings.width / 2), 0};
        vkCmdPushConstants(commandBuffer_, normalPipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(parameters), &parameters);
        vkCmdDispatch(commandBuffer_, orbital::normalSize / 8, orbital::normalSize / 8, 6);
        for (uint32_t level = 1; level < orbital::normalLevels; ++level) {
            VkImageMemoryBarrier transitions[2]{barrier, barrier};
            transitions[0].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 1, 0, 6};
            transitions[0].oldLayout = level == 1 ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            transitions[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            transitions[0].srcAccessMask = level == 1 ? VK_ACCESS_SHADER_WRITE_BIT : VK_ACCESS_TRANSFER_WRITE_BIT;
            transitions[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            transitions[1].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 6};
            transitions[1].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
            transitions[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            transitions[1].srcAccessMask = 0;
            transitions[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 2, transitions);
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 6};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 6};
            const int32_t sourceSize = orbital::normalSize >> (level - 1), targetSize = sourceSize / 2;
            blit.srcOffsets[1] = {sourceSize, sourceSize, 1};
            blit.dstOffsets[1] = {targetSize, targetSize, 1};
            vkCmdBlitImage(commandBuffer_, orbitalTexture_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           orbitalTexture_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            barrier.subresourceRange = transitions[0].subresourceRange;
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                 0, 0, nullptr, 0, nullptr, 1, &barrier);
        }
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, orbital::normalLevels - 1, 1, 0, 6};
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &barrier);
        check(vkEndCommandBuffer(commandBuffer_), "Fin du calcul des normales");
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commandBuffer_;
        check(vkQueueSubmit(graphicsQueue_, 1, &submit, VK_NULL_HANDLE), "Calcul des normales");
        check(vkQueueWaitIdle(graphicsQueue_), "Attente du calcul des normales");
    }

    void destroyVolumeTargets() {
        if (volumeFramebuffer_) vkDestroyFramebuffer(device_, volumeFramebuffer_, nullptr);
        volumeFramebuffer_ = VK_NULL_HANDLE;
        destroyTexture(volumeRadiance_);
        destroyTexture(volumeTransmittance_);
        volumeExtent_ = {};
    }

    VkExtent2D requestedVolumeExtent() const {
        const uint32_t divisor = 1u << std::max(1, environmentSettings_.cloudResolution);
        return {std::max(1u, (extent_.width + divisor - 1) / divisor),
                std::max(1u, (extent_.height + divisor - 1) / divisor)};
    }

    void createVolumeTargets() {
        destroyVolumeTargets();
        volumeExtent_ = requestedVolumeExtent();
        createTexture(volumeRadiance_, VK_FORMAT_R16G16B16A16_SFLOAT, volumeExtent_.width, 1, false, volumeExtent_.height);
        createTexture(volumeTransmittance_, VK_FORMAT_R16G16B16A16_SFLOAT, volumeExtent_.width, 1, false, volumeExtent_.height);
        VkImageView views[] = {volumeRadiance_.view, volumeTransmittance_.view};
        VkFramebufferCreateInfo framebuffer{};
        framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebuffer.renderPass = volumeRenderPass_;
        framebuffer.attachmentCount = 2;
        framebuffer.pAttachments = views;
        framebuffer.width = volumeExtent_.width;
        framebuffer.height = volumeExtent_.height;
        framebuffer.layers = 1;
        check(vkCreateFramebuffer(device_, &framebuffer, nullptr, &volumeFramebuffer_), "Framebuffer volumetrique");
        VkDescriptorImageInfo images[] = {
            {volumeRadiance_.sampler, volumeRadiance_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {volumeTransmittance_.sampler, volumeTransmittance_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        VkWriteDescriptorSet writes[2]{};
        for (uint32_t i = 0; i < 2; ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = shapeDescriptorSet_;
            writes[i].dstBinding = 8 + i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[i].pImageInfo = &images[i];
        }
        vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
    }

    void createVolumePass() {
        VkAttachmentDescription attachments[2]{};
        VkAttachmentReference references[2]{};
        for (uint32_t i = 0; i < 2; ++i) {
            attachments[i].format = VK_FORMAT_R16G16B16A16_SFLOAT;
            attachments[i].samples = VK_SAMPLE_COUNT_1_BIT;
            attachments[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            attachments[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            attachments[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            attachments[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            attachments[i].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            attachments[i].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            references[i] = {i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        }
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 2;
        subpass.pColorAttachments = references;
        VkSubpassDependency dependencies[2]{};
        dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        dependencies[0].dstSubpass = 0;
        dependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dependencies[1].srcSubpass = 0;
        dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo pass{};
        pass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        pass.attachmentCount = 2;
        pass.pAttachments = attachments;
        pass.subpassCount = 1;
        pass.pSubpasses = &subpass;
        pass.dependencyCount = 2;
        pass.pDependencies = dependencies;
        check(vkCreateRenderPass(device_, &pass, nullptr, &volumeRenderPass_), "Passe volumetrique");
        createVolumeTargets();
    }

    struct ShaderParameters {
        glm::mat4 viewProjection{1.0f};
        glm::vec4 terrain{};
        glm::vec4 fractal{};
        glm::vec4 light{};
        glm::vec4 options{};
    };
    static_assert(sizeof(ShaderParameters) == 128);

    struct ShapeParameters {
        glm::vec4 continents{};
        glm::vec4 mountains{};
        glm::vec4 ocean{};
        glm::vec4 fine{};
        glm::vec4 layerFractal{};
        glm::vec4 coast{};
        glm::mat4 lightViewProjection{1.0f};
        glm::vec4 cameraShadow{};
        glm::vec4 shadowSettings{};
        glm::vec4 geomorphology{};
        glm::mat4 atmosphereRays{1.0f};
        glm::vec4 atmosphere{};
        glm::vec4 atmosphereDetail{};
        glm::vec4 geologicalFine{};
        glm::vec4 geologicalFineExtra{};
        glm::vec4 water{};
        glm::vec4 waterDetail{};
        glm::vec4 climate{};
        glm::vec4 biomes{};
    };
    static_assert(sizeof(ShapeParameters) == 400);

    void createWaterResources() {
        const auto pixels = water::normalTexture();
        uploadBuffer(waterUploadBuffer_, pixels, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.extent = {water::normalSize, water::normalSize, 1};
        image.mipLevels = water::normalLevels;
        image.arrayLayers = 1;
        image.format = VK_FORMAT_R8G8B8A8_UNORM;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device_, &image, nullptr, &waterImage_), "Creation de la normal map de l'eau");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, waterImage_, &requirements);
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memory);
        uint32_t type = memory.memoryTypeCount;
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i)
            if ((requirements.memoryTypeBits & (1u << i)) &&
                (memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
                type = i;
                break;
            }
        if (type == memory.memoryTypeCount) throw std::runtime_error("Memoire de normal map indisponible");
        VkMemoryAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = type;
        check(vkAllocateMemory(device_, &allocation, nullptr, &waterMemory_), "Allocation de la normal map");
        check(vkBindImageMemory(device_, waterImage_, waterMemory_, 0), "Liaison de la normal map");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = waterImage_;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = image.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, water::normalLevels, 0, 1};
        check(vkCreateImageView(device_, &view, nullptr, &waterView_), "Vue de la normal map");
        VkSamplerCreateInfo sampler{};
        sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sampler.maxLod = float(water::normalLevels - 1);
        check(vkCreateSampler(device_, &sampler, nullptr, &waterSampler_), "Sampler de la normal map");

        check(vkResetCommandBuffer(commandBuffer_, 0), "Reinitialisation du transfert de normal map");
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(commandBuffer_, &begin), "Debut du transfert de normal map");
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = waterImage_;
        barrier.subresourceRange = view.subresourceRange;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &barrier);
        std::array<VkBufferImageCopy, water::normalLevels> regions{};
        VkDeviceSize offset = 0;
        for (int level = 0; level < water::normalLevels; ++level) {
            const uint32_t size = water::normalSize >> level;
            auto& region = regions[level];
            region.bufferOffset = offset;
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, static_cast<uint32_t>(level), 0, 1};
            region.imageExtent = {size, size, 1};
            offset += VkDeviceSize(size) * size * 4;
        }
        vkCmdCopyBufferToImage(commandBuffer_, waterUploadBuffer_.handle, waterImage_,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, regions.size(), regions.data());
        barrier.oldLayout = barrier.newLayout;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &barrier);
        check(vkEndCommandBuffer(commandBuffer_), "Fin du transfert de normal map");
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commandBuffer_;
        check(vkQueueSubmit(graphicsQueue_, 1, &submit, VK_NULL_HANDLE), "Transfert de la normal map");
        check(vkQueueWaitIdle(graphicsQueue_), "Attente du transfert de normal map");
        destroyBuffer(waterUploadBuffer_);
    }

    void createShadowResources() {
        const VkFormat format = shadowDepthFormat(physicalDevice_);
        if (format == VK_FORMAT_UNDEFINED)
            throw std::runtime_error("Aucun format de profondeur echantillonnable pour les ombres");
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.extent = {shadowResolution_, shadowResolution_, 1};
        image.mipLevels = image.arrayLayers = 1;
        image.format = format;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device_, &image, nullptr, &shadowImage_), "Creation de la carte d'ombre");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, shadowImage_, &requirements);
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memory);
        uint32_t type = memory.memoryTypeCount;
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            if ((requirements.memoryTypeBits & (1u << i)) &&
                (memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
                type = i;
                break;
            }
        }
        if (type == memory.memoryTypeCount) throw std::runtime_error("Memoire de carte d'ombre indisponible");
        VkMemoryAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = type;
        check(vkAllocateMemory(device_, &allocation, nullptr, &shadowMemory_), "Allocation de la carte d'ombre");
        check(vkBindImageMemory(device_, shadowImage_, shadowMemory_, 0), "Liaison de la carte d'ombre");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = shadowImage_;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(device_, &view, nullptr, &shadowView_), "Vue de la carte d'ombre");
        VkSamplerCreateInfo sampler{};
        sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        sampler.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
        sampler.compareEnable = VK_TRUE;
        sampler.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        check(vkCreateSampler(device_, &sampler, nullptr, &shadowSampler_), "Sampler de la carte d'ombre");

        VkAttachmentDescription attachment{};
        attachment.format = format;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        VkAttachmentReference depth{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.pDepthStencilAttachment = &depth;
        VkSubpassDependency dependencies[2]{};
        dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        dependencies[0].dstSubpass = 0;
        dependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        dependencies[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                       VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dependencies[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dependencies[1].srcSubpass = 0;
        dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        dependencies[1].srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                       VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dependencies[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo renderPass{};
        renderPass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        renderPass.attachmentCount = 1;
        renderPass.pAttachments = &attachment;
        renderPass.subpassCount = 1;
        renderPass.pSubpasses = &subpass;
        renderPass.dependencyCount = 2;
        renderPass.pDependencies = dependencies;
        check(vkCreateRenderPass(device_, &renderPass, nullptr, &shadowRenderPass_), "Render pass des ombres");
        VkFramebufferCreateInfo framebuffer{};
        framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebuffer.renderPass = shadowRenderPass_;
        framebuffer.attachmentCount = 1;
        framebuffer.pAttachments = &shadowView_;
        framebuffer.width = framebuffer.height = shadowResolution_;
        framebuffer.layers = 1;
        check(vkCreateFramebuffer(device_, &framebuffer, nullptr, &shadowFramebuffer_), "Framebuffer des ombres");
    }

    void createShapeResources() {
        VkDescriptorSetLayoutBinding bindings[10]{};
        bindings[0].binding = 0;
        bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        bindings[0].descriptorCount = 1;
        bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        bindings[1].binding = 1;
        bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[1].descriptorCount = 1;
        bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        bindings[2].binding = 2;
        bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[2].descriptorCount = 1;
        bindings[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
        bindings[3].binding = 3;
        bindings[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[3].descriptorCount = 1;
        bindings[3].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        for (uint32_t i = 4; i < 7; ++i) {
            bindings[i].binding = i;
            bindings[i].descriptorType = i == 4 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            bindings[i].descriptorCount = 1;
            bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        bindings[7] = {7, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        bindings[8] = {8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        bindings[9] = {9, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout.bindingCount = 10;
        layout.pBindings = bindings;
        check(vkCreateDescriptorSetLayout(device_, &layout, nullptr, &shapeDescriptorLayout_),
              "Création du descriptor layout du relief");
        VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2},
                                        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 6},
                                        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1},
                                        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1}};
        VkDescriptorPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool.maxSets = 1;
        pool.poolSizeCount = 4;
        pool.pPoolSizes = sizes;
        check(vkCreateDescriptorPool(device_, &pool, nullptr, &shapeDescriptorPool_),
              "Création du descriptor pool du relief");
        VkDescriptorSetAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocation.descriptorPool = shapeDescriptorPool_;
        allocation.descriptorSetCount = 1;
        allocation.pSetLayouts = &shapeDescriptorLayout_;
        check(vkAllocateDescriptorSets(device_, &allocation, &shapeDescriptorSet_),
              "Allocation du descriptor du relief");
        uploadBuffer(shapeBuffer_, std::vector<ShapeParameters>{ShapeParameters{}}, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        uploadBuffer(geomorphBuffer_, std::vector<geomorphology::Cell>{geomorphology::Cell{}},
                     VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        uploadBuffer(environmentBuffer_, std::vector<environment::Parameters>{environment::Parameters{}},
                     VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        VkDescriptorBufferInfo buffer{shapeBuffer_.handle, 0, sizeof(ShapeParameters)};
        VkDescriptorImageInfo image{shadowSampler_, shadowView_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkDescriptorBufferInfo geomorphBuffer{geomorphBuffer_.handle, 0, VK_WHOLE_SIZE};
        VkDescriptorImageInfo waterImage{waterSampler_, waterView_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorBufferInfo environmentBuffer{environmentBuffer_.handle, 0, sizeof(environment::Parameters)};
        VkDescriptorImageInfo cloudImage{cloudTexture_.sampler, cloudTexture_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo orbitalImage{orbitalTexture_.sampler, orbitalTexture_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo normalStorage{VK_NULL_HANDLE, orbitalTexture_.storageView, VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet writes[8]{};
        for (auto& write : writes) {
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = shapeDescriptorSet_;
        }
        writes[0].dstBinding = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[0].pBufferInfo = &buffer;
        writes[1].dstBinding = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[1].pImageInfo = &image;
        writes[2].dstBinding = 2;
        writes[2].descriptorCount = 1;
        writes[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[2].pBufferInfo = &geomorphBuffer;
        writes[3].dstBinding = 3;
        writes[3].descriptorCount = 1;
        writes[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[3].pImageInfo = &waterImage;
        writes[4].dstBinding = 4;
        writes[4].descriptorCount = 1;
        writes[4].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[4].pBufferInfo = &environmentBuffer;
        writes[5].dstBinding = 5;
        writes[5].descriptorCount = 1;
        writes[5].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[5].pImageInfo = &cloudImage;
        writes[6].dstBinding = 6;
        writes[6].descriptorCount = 1;
        writes[6].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[6].pImageInfo = &orbitalImage;
        writes[7].dstBinding = 7;
        writes[7].descriptorCount = 1;
        writes[7].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        writes[7].pImageInfo = &normalStorage;
        vkUpdateDescriptorSets(device_, normalCompute_ ? 8 : 7, writes, 0, nullptr);
        if (normalCompute_) createNormalPipeline();
    }

    VkShaderModule loadShader(const char* name) {
        const std::string path = std::string(SHADER_DIR) + "/" + name + ".spv";
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) throw std::runtime_error("Impossible d'ouvrir le shader " + path);
        const auto size = file.tellg();
        if (size <= 0 || size % 4 != 0) throw std::runtime_error("Shader SPIR-V invalide : " + path);
        std::vector<uint32_t> code(static_cast<std::size_t>(size) / 4);
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(code.data()), size))
            throw std::runtime_error("Lecture du shader " + path);
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = code.size() * sizeof(uint32_t);
        info.pCode = code.data();
        VkShaderModule module = VK_NULL_HANDLE;
        check(vkCreateShaderModule(device_, &info, nullptr, &module), "Création du shader");
        return module;
    }

    void createPipeline() {
        VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(ShaderParameters)};
        VkPipelineLayoutCreateInfo layout{};
        layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &push;
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &shapeDescriptorLayout_;
        check(vkCreatePipelineLayout(device_, &layout, nullptr, &pipelineLayout_),
              "Création du pipeline layout");

        VkShaderModule vert = loadShader("planet.vert");
        VkShaderModule frag = VK_NULL_HANDLE;
        VkShaderModule atmosphereVert = VK_NULL_HANDLE;
        VkShaderModule atmosphereFrag = VK_NULL_HANDLE;
        VkShaderModule volumeFrag = VK_NULL_HANDLE;
        try {
            frag = loadShader("planet.frag");
            VkPipelineShaderStageCreateInfo stages[2]{};
            stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
            stages[0].module = vert;
            stages[0].pName = "main";
            stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            stages[1].module = frag;
            stages[1].pName = "main";
            VkVertexInputBindingDescription bindings[] = {
                {0, sizeof(terrain::GridVertex), VK_VERTEX_INPUT_RATE_VERTEX},
                {1, sizeof(terrain::Instance), VK_VERTEX_INPUT_RATE_INSTANCE}};
            VkVertexInputAttributeDescription attributes[] = {
                {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(terrain::GridVertex, u)},
                {1, 1, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(terrain::Instance, face)},
                {2, 1, VK_FORMAT_R32_SFLOAT, offsetof(terrain::Instance, level)}};
            VkPipelineVertexInputStateCreateInfo vertex{};
            vertex.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
            vertex.vertexBindingDescriptionCount = 2;
            vertex.pVertexBindingDescriptions = bindings;
            vertex.vertexAttributeDescriptionCount = 3;
            vertex.pVertexAttributeDescriptions = attributes;
            VkPipelineInputAssemblyStateCreateInfo assembly{};
            assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
            assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            VkPipelineViewportStateCreateInfo viewport{};
            viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
            viewport.viewportCount = 1;
            viewport.scissorCount = 1;
            VkPipelineRasterizationStateCreateInfo raster{};
            raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
            raster.polygonMode = VK_POLYGON_MODE_FILL;
            raster.cullMode = VK_CULL_MODE_NONE;
            raster.lineWidth = 1.0f;
            VkPipelineMultisampleStateCreateInfo multisample{};
            multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
            multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
            VkPipelineDepthStencilStateCreateInfo depth{};
            depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
            depth.depthTestEnable = VK_TRUE;
            depth.depthWriteEnable = VK_TRUE;
            depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
            VkPipelineColorBlendAttachmentState color{};
            color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                   VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            VkPipelineColorBlendStateCreateInfo blend{};
            blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
            blend.attachmentCount = 1;
            blend.pAttachments = &color;
            VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            VkPipelineDynamicStateCreateInfo dynamic{};
            dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
            dynamic.dynamicStateCount = 2;
            dynamic.pDynamicStates = dynamicStates;
            VkGraphicsPipelineCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
            info.stageCount = 2;
            info.pStages = stages;
            info.pVertexInputState = &vertex;
            info.pInputAssemblyState = &assembly;
            info.pViewportState = &viewport;
            info.pRasterizationState = &raster;
            info.pMultisampleState = &multisample;
            info.pDepthStencilState = &depth;
            info.pColorBlendState = &blend;
            info.pDynamicState = &dynamic;
            info.layout = pipelineLayout_;
            info.renderPass = renderPass_;
            check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_),
                  "Création du pipeline de la planète");
            assembly.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
            check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &wirePipeline_),
                  "Création du pipeline filaire");
            assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            blend.attachmentCount = 0;
            blend.pAttachments = nullptr;
            info.stageCount = 1;
            info.renderPass = shadowRenderPass_;
            check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &shadowPipeline_),
                  "Creation du pipeline des ombres");
            atmosphereVert = loadShader("atmosphere.vert");
            atmosphereFrag = loadShader("atmosphere.frag");
            stages[0].module = atmosphereVert;
            stages[1].module = atmosphereFrag;
            vertex.vertexBindingDescriptionCount = 0;
            vertex.vertexAttributeDescriptionCount = 0;
            depth.depthTestEnable = VK_FALSE;
            depth.depthWriteEnable = VK_FALSE;
            blend.attachmentCount = 1;
            blend.pAttachments = &color;
            info.stageCount = 2;
            info.renderPass = renderPass_;
            check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &atmospherePipeline_),
                  "Creation du pipeline atmospherique");
            volumeFrag = loadShader("environment_volume.frag");
            stages[1].module = volumeFrag;
            VkPipelineColorBlendAttachmentState volumeColors[] = {color, color};
            blend.attachmentCount = 2;
            blend.pAttachments = volumeColors;
            info.renderPass = volumeRenderPass_;
            check(vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &volumePipeline_),
                  "Pipeline volumetrique");
        } catch (...) {
            if (volumeFrag) vkDestroyShaderModule(device_, volumeFrag, nullptr);
            if (atmosphereFrag) vkDestroyShaderModule(device_, atmosphereFrag, nullptr);
            if (atmosphereVert) vkDestroyShaderModule(device_, atmosphereVert, nullptr);
            if (frag) vkDestroyShaderModule(device_, frag, nullptr);
            vkDestroyShaderModule(device_, vert, nullptr);
            throw;
        }
        vkDestroyShaderModule(device_, atmosphereFrag, nullptr);
        vkDestroyShaderModule(device_, volumeFrag, nullptr);
        vkDestroyShaderModule(device_, atmosphereVert, nullptr);
        vkDestroyShaderModule(device_, frag, nullptr);
        vkDestroyShaderModule(device_, vert, nullptr);
    }

    void initImGuiVulkan() {
        if (imageViews_.size() < 2) throw std::runtime_error("ImGui nécessite au moins deux images de swapchain");
        ImGui_ImplVulkan_InitInfo info{};
        info.ApiVersion = VK_API_VERSION_1_0;
        info.Instance = instance_;
        info.PhysicalDevice = physicalDevice_;
        info.Device = device_;
        info.QueueFamily = *families_.graphics;
        info.Queue = graphicsQueue_;
        info.RenderPass = renderPass_;
        info.MinImageCount = 2;
        info.ImageCount = static_cast<uint32_t>(imageViews_.size());
        info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
        info.DescriptorPoolSize = 16;
        info.CheckVkResultFn = [](VkResult result) { check(result, "Backend Vulkan ImGui"); };
        if (!ImGui_ImplVulkan_Init(&info)) throw std::runtime_error("Initialisation ImGui Vulkan");
        imguiVulkanInitialized_ = true;
    }

    glm::vec3 forward() const {
        return {std::cos(pitch_) * std::cos(yaw_), std::sin(pitch_),
                std::cos(pitch_) * std::sin(yaw_)};
    }

    terrain::HeightSettings heightSettings() const {
        return {frequency_, seed_, octaves_, lacunarity_, persistence_,
                continentFrequency_, continentOffset_, oceanDepth_, detailStrength_,
                mountainFrequency_, mountainStrength_, mountainMaskFrequency_,
                mountainAbundance_, seaLevel_, oceanEnabled_, erosion_, continentStrength_,
                fineFrequency_, fineStrength_, finePersistence_, fineOctaves_, fineLacunarity_,
                mountainOctaves_, mountainLacunarity_, mountainPersistence_,
                coastFrequency_, coastStrength_, coastOctaves_, mountainFalloff_,
                geomorphEnabled_ && !geomorphTerrain_.cells.empty() ? &geomorphTerrain_ : nullptr,
                geomorphStage_, geoFineStrength_, geoFineFrequency_, geoFinePersistence_,
                geoFineLacunarity_, geoFineOctaves_, geoFineErosion_,
                elevation_ / static_cast<float>(planetConfig_.radius),
                std::ldexp(static_cast<float>(gridResolution_) * 0.25f, planetConfig_.max_depth)};
    }

    void updateCamera(float dt) {
        const bool* keys = SDL_GetKeyboardState(nullptr);
        const terrain::HeightSettings settings = heightSettings();
        const float radius = static_cast<float>(planetConfig_.radius);
        const float surface = terrain::surfaceRadius(cameraPosition_, radius, elevation_, settings);
        const float altitude = glm::length(cameraPosition_) - surface;
        const float scale = adaptiveSpeed_ ? camera_input::adaptiveScale(altitude, radius) : 1.f;
        const glm::vec3 movement = camera_input::displacement(keys, forward(), speed_ * scale, dt,
            SDL_GetKeyboardFocus() == window_, ImGui::GetIO().WantCaptureKeyboard);
        if (!groundCollision_) {
            cameraPosition_ += movement;
            return;
        }
        const float maxStep = std::max(1.0f, (radius - elevation_) * 0.25f);
        const int steps = std::clamp(static_cast<int>(std::ceil(glm::length(movement) / maxStep)), 1, 128);
        const glm::vec3 step = movement / static_cast<float>(steps);
        for (int i = 0; i < steps; ++i) {
            const float distance = glm::length(cameraPosition_);
            const glm::vec3 fallback = distance > 0.0001f ? cameraPosition_ / distance : glm::vec3(0, 0, 1);
            cameraPosition_ = terrain::constrainAboveSurface(cameraPosition_ + step, fallback,
                radius, elevation_, groundClearance_, settings);
        }
    }

    void destroyBuffer(Buffer& buffer) {
        if (buffer.handle) vkDestroyBuffer(device_, buffer.handle, nullptr);
        if (buffer.memory) vkFreeMemory(device_, buffer.memory, nullptr);
        buffer = {};
    }

    template<typename T>
    void uploadBuffer(Buffer& target, const std::vector<T>& data, VkBufferUsageFlags usage) {
        if (data.empty()) return;
        const VkDeviceSize bytes = data.size() * sizeof(T);
        if (bytes > target.capacity) {
            destroyBuffer(target);
            VkBufferCreateInfo buffer{};
            buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            buffer.size = bytes;
            buffer.usage = usage;
            buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            check(vkCreateBuffer(device_, &buffer, nullptr, &target.handle), "Création du buffer de terrain");
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device_, target.handle, &requirements);
            VkPhysicalDeviceMemoryProperties memory{};
            vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memory);
            uint32_t type = memory.memoryTypeCount;
            for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
                const auto flags = memory.memoryTypes[i].propertyFlags;
                if ((requirements.memoryTypeBits & (1u << i)) &&
                    (flags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) ==
                        (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
                    type = i;
                    break;
                }
            }
            if (type == memory.memoryTypeCount) throw std::runtime_error("Mémoire visible par le CPU indisponible");
            VkMemoryAllocateInfo allocation{};
            allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            allocation.allocationSize = requirements.size;
            allocation.memoryTypeIndex = type;
            check(vkAllocateMemory(device_, &allocation, nullptr, &target.memory), "Allocation du buffer de terrain");
            check(vkBindBufferMemory(device_, target.handle, target.memory, 0), "Liaison du buffer de terrain");
            target.capacity = bytes;
        }
        void* mapped = nullptr;
        check(vkMapMemory(device_, target.memory, 0, bytes, 0, &mapped), "Mapping du buffer de terrain");
        std::memcpy(mapped, data.data(), static_cast<std::size_t>(bytes));
        vkUnmapMemory(device_, target.memory);
    }

    planet_preset::Settings capturePreset() const {
        planet_preset::Settings s = environmentSettings_;
        s.radius = static_cast<float>(planetConfig_.radius);
        s.elevation = elevation_;
        s.frequency = frequency_;
        s.seed = seed_;
        s.octaves = octaves_;
        s.lacunarity = lacunarity_;
        s.persistence = persistence_;
        s.skirtDepth = skirtDepth_;
        s.continentFrequency = continentFrequency_;
        s.continentOffset = continentOffset_;
        s.coastFrequency = coastFrequency_;
        s.coastStrength = coastStrength_;
        s.coastOctaves = coastOctaves_;
        s.oceanDepth = oceanDepth_;
        s.detailStrength = detailStrength_;
        s.erosion = erosion_;
        s.continentStrength = continentStrength_;
        s.fineFrequency = fineFrequency_;
        s.fineStrength = fineStrength_;
        s.finePersistence = finePersistence_;
        s.fineOctaves = fineOctaves_;
        s.fineLacunarity = fineLacunarity_;
        s.mountainFrequency = mountainFrequency_;
        s.mountainStrength = mountainStrength_;
        s.mountainMaskFrequency = mountainMaskFrequency_;
        s.mountainAbundance = mountainAbundance_;
        s.mountainFalloff = mountainFalloff_;
        s.mountainOctaves = mountainOctaves_;
        s.mountainLacunarity = mountainLacunarity_;
        s.mountainPersistence = mountainPersistence_;
        s.seaLevel = seaLevel_;
        s.oceanEnabled = oceanEnabled_;
        s.waterWaves = waterWaves_;
        s.waterWavelength = waterWavelength_;
        s.waterNormalStrength = waterNormalStrength_;
        s.waterSpeed = waterSpeed_;
        s.waterDistance = waterDistance_;
        s.waterSpecular = waterSpecular_;
        s.waterRoughness = waterRoughness_;
        s.biomesEnabled = biomesEnabled_;
        s.biomeTemperature = biomeTemperature_;
        s.biomeMoisture = biomeMoisture_;
        s.biomeLapse = biomeLapse_;
        s.biomeFrequency = biomeFrequency_;
        s.biomeSnowTemperature = biomeSnowTemperature_;
        s.biomeRockSlope = biomeRockSlope_;
        s.biomeBeachWidth = biomeBeachWidth_;
        s.gridResolution = gridResolution_;
        s.wireframe = wireframe_;
        s.lodColors = lodColors_;
        s.minDepth = static_cast<int>(planetConfig_.min_depth);
        s.maxDepth = static_cast<int>(planetConfig_.max_depth);
        s.maxLeaves = static_cast<int>(planetConfig_.max_leaves);
        s.splitThreshold = static_cast<float>(planetConfig_.split_threshold);
        s.horizonCulling = planetConfig_.horizon_culling;
        s.frustumCulling = frustumCulling_;
        s.lightAzimuth = lightAzimuth_;
        s.lightElevation = lightElevation_;
        s.ambient = ambient_;
        s.shadows = shadows_;
        s.shadowStrength = shadowStrength_;
        s.shadowBias = shadowBias_;
        s.geoEnabled = geomorphEnabled_;
        s.geoResolution = geomorphResolution_;
        s.geoRanges = geomorphSettings_.ranges;
        s.geoRangeWidth = geomorphSettings_.widthRadians;
        s.geoRangeScale = geomorphSettings_.rangeScale;
        s.geoRangeLength = geomorphSettings_.lengthRadians;
        s.geoUplift = geomorphSettings_.uplift;
        s.geoBasinStrength = geomorphSettings_.basinStrength;
        s.geoRidgeComplexity = geomorphSettings_.ridgeComplexity;
        s.geoMountainCoverage = geomorphSettings_.mountainCoverage;
        s.geoCanyonStrength = geomorphSettings_.canyonStrength;
        s.geoSedimentation = geomorphSettings_.sedimentation;
        s.geoContinentNoiseStrength = geomorphSettings_.continentNoiseStrength;
        s.geoContinentNoiseFrequency = geomorphSettings_.continentNoiseFrequency;
        s.geoContinentNoiseLacunarity = geomorphSettings_.continentNoiseLacunarity;
        s.geoContinentNoisePersistence = geomorphSettings_.continentNoisePersistence;
        s.geoContinentNoiseOctaves = geomorphSettings_.continentNoiseOctaves;
        s.geoInitialVariation = geomorphSettings_.initialVariation;
        s.geoFluvialSteps = geomorphSettings_.fluvialSteps;
        s.geoErodibility = geomorphSettings_.erodibility;
        s.geoAreaExponent = geomorphSettings_.areaExponent;
        s.geoSlopeExponent = geomorphSettings_.slopeExponent;
        s.geoFlowConcentration = geomorphSettings_.flowConcentration;
        s.geoDetail = geomorphSettings_.detailStrength;
        s.geoFineStrength = geoFineStrength_;
        s.geoFineFrequency = geoFineFrequency_;
        s.geoFineLacunarity = geoFineLacunarity_;
        s.geoFinePersistence = geoFinePersistence_;
        s.geoFineErosion = geoFineErosion_;
        s.geoFineOctaves = geoFineOctaves_;
        s.atmosphereEnabled = atmosphereEnabled_;
        s.atmosphereThickness = atmosphereThickness_;
        s.atmosphereRayleigh = atmosphereRayleigh_;
        s.atmosphereMie = atmosphereMie_;
        s.atmosphereAnisotropy = atmosphereAnisotropy_;
        s.atmosphereRayleighHeight = atmosphereRayleighHeight_;
        s.atmosphereMieHeight = atmosphereMieHeight_;
        s.atmosphereSun = atmosphereSun_;
        s.speed = speed_;
        s.adaptiveSpeed = adaptiveSpeed_;
        s.groundCollision = groundCollision_;
        s.groundClearance = groundClearance_;
        return s;
    }

    void applyPreset(const planet_preset::Settings& s) {
        environmentSettings_ = s;
        planetConfig_.radius = s.radius;
        elevation_ = s.elevation;
        frequency_ = s.frequency;
        seed_ = s.seed;
        octaves_ = s.octaves;
        lacunarity_ = s.lacunarity;
        persistence_ = s.persistence;
        skirtDepth_ = s.skirtDepth;
        continentFrequency_ = s.continentFrequency;
        continentOffset_ = s.continentOffset;
        coastFrequency_ = s.coastFrequency;
        coastStrength_ = s.coastStrength;
        coastOctaves_ = s.coastOctaves;
        oceanDepth_ = s.oceanDepth;
        detailStrength_ = s.detailStrength;
        erosion_ = s.erosion;
        continentStrength_ = s.continentStrength;
        fineFrequency_ = s.fineFrequency;
        fineStrength_ = s.fineStrength;
        finePersistence_ = s.finePersistence;
        fineOctaves_ = s.fineOctaves;
        fineLacunarity_ = s.fineLacunarity;
        mountainFrequency_ = s.mountainFrequency;
        mountainStrength_ = s.mountainStrength;
        mountainMaskFrequency_ = s.mountainMaskFrequency;
        mountainAbundance_ = s.mountainAbundance;
        mountainFalloff_ = s.mountainFalloff;
        mountainOctaves_ = s.mountainOctaves;
        mountainLacunarity_ = s.mountainLacunarity;
        mountainPersistence_ = s.mountainPersistence;
        seaLevel_ = s.seaLevel;
        oceanEnabled_ = s.oceanEnabled;
        waterWaves_ = s.waterWaves;
        waterWavelength_ = s.waterWavelength;
        waterNormalStrength_ = s.waterNormalStrength;
        waterSpeed_ = s.waterSpeed;
        waterDistance_ = s.waterDistance;
        waterSpecular_ = s.waterSpecular;
        waterRoughness_ = s.waterRoughness;
        biomesEnabled_ = s.biomesEnabled;
        biomeTemperature_ = s.biomeTemperature;
        biomeMoisture_ = s.biomeMoisture;
        biomeLapse_ = s.biomeLapse;
        biomeFrequency_ = s.biomeFrequency;
        biomeSnowTemperature_ = s.biomeSnowTemperature;
        biomeRockSlope_ = s.biomeRockSlope;
        biomeBeachWidth_ = s.biomeBeachWidth;
        gridResolution_ = s.gridResolution;
        wireframe_ = s.wireframe;
        lodColors_ = s.lodColors;
        planetConfig_.min_depth = static_cast<unsigned>(s.minDepth);
        planetConfig_.max_depth = static_cast<unsigned>(s.maxDepth);
        planetConfig_.max_leaves = static_cast<std::size_t>(s.maxLeaves);
        planetConfig_.split_threshold = s.splitThreshold;
        planetConfig_.horizon_culling = s.horizonCulling;
        frustumCulling_ = s.frustumCulling;
        lightAzimuth_ = s.lightAzimuth;
        lightElevation_ = s.lightElevation;
        ambient_ = s.ambient;
        shadows_ = s.shadows;
        shadowStrength_ = s.shadowStrength;
        shadowBias_ = s.shadowBias;
        geomorphEnabled_ = s.geoEnabled;
        geomorphResolution_ = s.geoResolution;
        geomorphSettings_.ranges = s.geoRanges;
        geomorphSettings_.widthRadians = s.geoRangeWidth;
        geomorphSettings_.rangeScale = s.geoRangeScale;
        geomorphSettings_.lengthRadians = s.geoRangeLength;
        geomorphSettings_.uplift = s.geoUplift;
        geomorphSettings_.basinStrength = s.geoBasinStrength;
        geomorphSettings_.ridgeComplexity = s.geoRidgeComplexity;
        geomorphSettings_.mountainCoverage = s.geoMountainCoverage;
        geomorphSettings_.canyonStrength = s.geoCanyonStrength;
        geomorphSettings_.sedimentation = s.geoSedimentation;
        geomorphSettings_.continentNoiseStrength = s.geoContinentNoiseStrength;
        geomorphSettings_.continentNoiseFrequency = s.geoContinentNoiseFrequency;
        geomorphSettings_.continentNoiseLacunarity = s.geoContinentNoiseLacunarity;
        geomorphSettings_.continentNoisePersistence = s.geoContinentNoisePersistence;
        geomorphSettings_.continentNoiseOctaves = s.geoContinentNoiseOctaves;
        geomorphSettings_.initialVariation = s.geoInitialVariation;
        geomorphSettings_.fluvialSteps = s.geoFluvialSteps;
        geomorphSettings_.erodibility = s.geoErodibility;
        geomorphSettings_.areaExponent = s.geoAreaExponent;
        geomorphSettings_.slopeExponent = s.geoSlopeExponent;
        geomorphSettings_.flowConcentration = s.geoFlowConcentration;
        geomorphSettings_.detailStrength = s.geoDetail;
        geoFineStrength_ = s.geoFineStrength;
        geoFineFrequency_ = s.geoFineFrequency;
        geoFineLacunarity_ = s.geoFineLacunarity;
        geoFinePersistence_ = s.geoFinePersistence;
        geoFineErosion_ = s.geoFineErosion;
        geoFineOctaves_ = s.geoFineOctaves;
        atmosphereEnabled_ = s.atmosphereEnabled;
        atmosphereThickness_ = s.atmosphereThickness;
        atmosphereRayleigh_ = s.atmosphereRayleigh;
        atmosphereMie_ = s.atmosphereMie;
        atmosphereAnisotropy_ = s.atmosphereAnisotropy;
        atmosphereRayleighHeight_ = s.atmosphereRayleighHeight;
        atmosphereMieHeight_ = s.atmosphereMieHeight;
        atmosphereSun_ = s.atmosphereSun;
        speed_ = s.speed;
        adaptiveSpeed_ = s.adaptiveSpeed;
        groundCollision_ = s.groundCollision;
        groundClearance_ = s.groundClearance;
        hasPlanet_ = false;
        visibilityBuilt_ = false;
    }

    const std::filesystem::path& presetDirectory() {
        if (presetDirectory_.empty()) {
            std::unique_ptr<char, decltype(&SDL_free)> path(
                SDL_GetPrefPath("vulkan-sdl3-starter", "planete"), &SDL_free);
            if (!path) throw std::runtime_error(std::string("Dossier de configuration : ") + SDL_GetError());
            const std::string utf8(path.get());
            presetDirectory_ = std::filesystem::path(std::u8string(utf8.begin(), utf8.end())) / "presets";
        }
        return presetDirectory_;
    }

    void presetControls() {
        if (!ImGui::CollapsingHeader("Configurations", ImGuiTreeNodeFlags_DefaultOpen)) return;
        if (!presetListed_) {
            try {
                presetNames_ = planet_preset::list(presetDirectory());
            } catch (const std::exception& error) {
                presetStatus_ = error.what();
                presetError_ = true;
            }
            presetListed_ = true;
        }
        ImGui::InputText("Nom", presetName_, sizeof(presetName_));
        if (ImGui::BeginCombo("Configurations disponibles", "Choisir...")) {
            for (const auto& name : presetNames_) {
                if (ImGui::Selectable(name.c_str(), name == presetName_))
                    std::snprintf(presetName_, sizeof(presetName_), "%s", name.c_str());
            }
            ImGui::EndCombo();
        }
        ImGui::Checkbox("Autoriser l'ecrasement", &overwritePreset_);
        const bool save = ImGui::Button("Sauvegarder");
        ImGui::SameLine();
        const bool load = ImGui::Button("Charger");
        ImGui::SameLine();
        const bool refresh = ImGui::Button("Actualiser");
        if (save || load || refresh) {
            try {
                if (save) {
                    planet_preset::save(presetDirectory(), presetName_, capturePreset(), overwritePreset_);
                    overwritePreset_ = false;
                    presetStatus_ = "Configuration sauvegardee.";
                } else if (load) {
                    applyPreset(planet_preset::load(presetDirectory(), presetName_));
                    presetStatus_ = "Configuration chargee.";
                } else {
                    presetStatus_ = "Liste actualisee.";
                }
                if (save || refresh) presetNames_ = planet_preset::list(presetDirectory());
                presetError_ = false;
            } catch (const std::exception& error) {
                presetStatus_ = error.what();
                presetError_ = true;
                std::cerr << "Configuration : " << error.what() << '\n';
            }
        }
        if (!presetDirectory_.empty()) {
            const auto utf8 = presetDirectory_.u8string();
            const std::string displayPath(utf8.begin(), utf8.end());
            ImGui::TextWrapped("Dossier : %s", displayPath.c_str());
        }
        if (!presetStatus_.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, presetError_ ? ImVec4(1, .4f, .3f, 1) : ImVec4(.4f, 1, .5f, 1));
            ImGui::TextWrapped("%s", presetStatus_.c_str());
            ImGui::PopStyleColor();
        }
    }

    void prepareFrame() {
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowSize(ImVec2(440, 640), ImGuiCond_FirstUseEver);
        ImGui::Begin("Planete - debug", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PushItemWidth(185.0f);
        const ImGuiIO& io = ImGui::GetIO();
        ImGui::Text("%.1f FPS / %.2f ms", io.Framerate, io.Framerate > 0 ? 1000.0f / io.Framerate : 0.0f);
        if (geomorphEnabled_) {
            if (geomorphTask_.valid())
                ImGui::TextUnformatted(geomorphTerrain_.cells.empty() ? "Generation en cours : relief provisoire." :
                                      "Generation en cours : dernier terrain conserve.");
            else
                ImGui::Text("Dernier calcul : %.1f ms", geomorphMilliseconds_);
        }
        frameTimes_[frameTimeIndex_] = io.DeltaTime * 1000.0f;
        frameTimeIndex_ = (frameTimeIndex_ + 1) % frameTimes_.size();
        const bool tabs = ImGui::BeginTabBar("Navigation");
        if (tabs && ImGui::BeginTabItem("Camera")) {
            ImGui::BeginChild("Camera options");
            ImGui::PushItemWidth(185.0f);
            const float units = environmentSettings_.worldUnitsPerKm;
            ImGui::Text("Position (km) : %.1f  %.1f  %.1f",
                        cameraPosition_.x / units, cameraPosition_.y / units, cameraPosition_.z / units);
            const float groundRadius = terrain::surfaceRadius(cameraPosition_, static_cast<float>(planetConfig_.radius),
                                                              elevation_, this->heightSettings());
            ImGui::Text("Altitude sol (m, approx.) : %.1f",
                        1000.f * (glm::length(cameraPosition_) - groundRadius) / units);
            float speedKm = speed_ / units;
            if (ImGui::SliderFloat("Vitesse max (km/s)", &speedKm, 1.f / units, 5000.f / units, "%.2f",
                                  ImGuiSliderFlags_Logarithmic))
                speed_ = speedKm * units;
            ImGui::Checkbox("Vitesse adaptative", &adaptiveSpeed_);
            ImGui::Checkbox("Collision avec le sol", &groundCollision_);
            if (groundCollision_) {
                float clearance = groundClearance_ * 1000.f / units;
                if (ImGui::SliderFloat("Marge au sol (m)", &clearance, std::max(.1f, .1f / units), 50.f, "%.1f"))
                    groundClearance_ = clearance * units / 1000.f;
            }
            if (ImGui::Button("Reinitialiser camera")) {
                cameraPosition_ = {0, 0, static_cast<float>(planetConfig_.radius) * 2.5f};
                yaw_ = -1.5707963f;
                pitch_ = 0;
            }
            ImGui::BeginDisabled(!geomorphEnabled_ || geomorphTerrain_.cells.empty());
            if (ImGui::Button("Observer un massif (500 km)")) {
                const auto peak = std::max_element(geomorphTerrain_.cells.begin(), geomorphTerrain_.cells.end(),
                    [](const auto& a, const auto& b) {
                        const bool mountainA = std::abs(a.second.w - 2.f) < .5f;
                        const bool mountainB = std::abs(b.second.w - 2.f) < .5f;
                        return mountainA != mountainB ? !mountainA : a.first.w < b.first.w;
                    });
                int index = static_cast<int>(peak - geomorphTerrain_.cells.begin());
                float highestLit = -std::numeric_limits<float>::infinity();
                const glm::vec3 light = glm::normalize(glm::vec3(shaderParameters_.light));
                for (std::size_t i = 0; i < geomorphTerrain_.cells.size(); ++i) {
                    const auto& cell = geomorphTerrain_.cells[i];
                    if (std::abs(cell.second.w - 2.f) >= .5f || cell.first.w <= highestLit) continue;
                    const float latitude = ((i / geomorphTerrain_.width + .5f) / geomorphTerrain_.height - .5f) *
                                           geomorphology::pi;
                    const float longitude = ((i % geomorphTerrain_.width + .5f) / geomorphTerrain_.width - .5f) *
                                            2.f * geomorphology::pi;
                    const glm::vec3 direction(std::cos(latitude) * std::cos(longitude), std::sin(latitude),
                                              std::cos(latitude) * std::sin(longitude));
                    if (glm::dot(direction, light) <= .2f) continue;
                    index = static_cast<int>(i);
                    highestLit = cell.first.w;
                }
                const float lat = ((index / geomorphTerrain_.width + .5f) / geomorphTerrain_.height - .5f) *
                                  geomorphology::pi;
                const float lon = ((index % geomorphTerrain_.width + .5f) / geomorphTerrain_.width - .5f) *
                                  2.f * geomorphology::pi;
                const glm::vec3 radial(std::cos(lat) * std::cos(lon), std::sin(lat), std::cos(lat) * std::sin(lon));
                const float surface = terrain::surfaceRadius(radial * static_cast<float>(planetConfig_.radius),
                    static_cast<float>(planetConfig_.radius), elevation_, this->heightSettings());
                cameraPosition_ = radial * (surface + 500.f * units);
                yaw_ = std::atan2(-radial.z, -radial.x);
                pitch_ = std::asin(-radial.y);
            }
            ImGui::EndDisabled();
            ImGui::SeparatorText("Commandes");
            ImGui::TextUnformatted("Clic droit maintenu sur la scene : regarder\n"
                                   "ZQSD/WASD ou fleches : se deplacer\n"
                                   "E/Espace : monter | C/Ctrl : descendre\n"
                                   "Maj : accelerer | Echap : quitter");
            ImGui::Text("Souris : %s | Clavier : %s", looking_ ? "capturee" : "libre",
                        SDL_GetKeyboardFocus() != window_ ? "inactif" :
                        ImGui::GetIO().WantCaptureKeyboard ? "ImGui" : "camera");
            ImGui::PopItemWidth();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (tabs && ImGui::BeginTabItem("Configs")) {
            ImGui::BeginChild("Preset options");
            ImGui::PushItemWidth(185.0f);
            presetControls();
            ImGui::PopItemWidth();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (tabs && ImGui::BeginTabItem("Planete")) {
            ImGui::BeginChild("Planet options");
            ImGui::PushItemWidth(185.0f);
            ImGui::SeparatorText("Rendu");
            ImGui::Checkbox("Wireframe (couleurs LOD)", &wireframe_);
            ImGui::Checkbox("Colorer le relief par LOD", &lodColors_);
            ImGui::SliderInt("Resolution par patch", &gridResolution_, 2, 32);
            ImGui::Checkbox("Generation geomorphologique", &geomorphEnabled_);
            if (ImGui::CollapsingHeader("Relief", ImGuiTreeNodeFlags_DefaultOpen)) {
                const float units = environmentSettings_.worldUnitsPerKm;
                float radius = static_cast<float>(planetConfig_.radius) / units;
                if (ImGui::SliderFloat("Rayon (km)", &radius, 500.f / units, 150000.f / units, "%.0f",
                                       ImGuiSliderFlags_Logarithmic))
                    planetConfig_.radius = radius * units;
                float elevationKm = elevation_ / units;
                if (ImGui::SliderFloat("Amplitude generale (km)", &elevationKm, 0.f,
                    std::min(30.f, static_cast<float>(planetConfig_.radius) * .8f / units), "%.2f"))
                    elevation_ = elevationKm * units;
                ImGui::SliderFloat("Graine", &seed_, 0.0f, 100.0f, "%.2f");
                if (ImGui::Button("Nouvelle planete aleatoire")) {
                    static std::mt19937 generator(std::random_device{}());
                    std::uniform_int_distribution<int> distribution(0, 9999);
                    int next = distribution(generator);
                    if (next == static_cast<int>(std::round(seed_ * 100.0f))) next = (next + 1) % 10000;
                    seed_ = static_cast<float>(next) / 100.0f;
                }
                if (!geomorphEnabled_) {
                    ImGui::SliderFloat("Frequence detail principal", &frequency_, 0.5f, 20.0f, "%.2f",
                                       ImGuiSliderFlags_Logarithmic);
                    ImGui::SliderInt("Octaves detail principal", &octaves_, 1, 10);
                    ImGui::SliderFloat("Lacunarite continents et detail", &lacunarity_, 1.1f, 3.0f, "%.2f");
                    ImGui::SliderFloat("Persistance continents et detail", &persistence_, 0.1f, 0.9f, "%.2f");
                }
                ImGui::SliderFloat("Profondeur des jupes", &skirtDepth_, 0.0f, 200.0f, "%.1f");
            }
            if (geomorphEnabled_ && ImGui::CollapsingHeader("Geomorphologie")) {
                const char* resolutions[] = {"128 x 64", "256 x 128", "512 x 256", "1024 x 512"};
                ImGui::Combo("Resolution simulation", &geomorphResolution_, resolutions, IM_ARRAYSIZE(resolutions));
                ImGui::SliderInt("Nombre de chaines", &geomorphSettings_.ranges, 1, 12);
                ImGui::SliderFloat("Echelle des chaines", &geomorphSettings_.rangeScale, .01f, 1.0f, "%.3f",
                                   ImGuiSliderFlags_Logarithmic);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Reduit longueur et largeur sans retrecir les continents.\n"
                                      "Par defaut, une chaine mesure moins de 5 %% du diametre planetaire.");
                ImGui::SliderFloat("Largeur des chaines", &geomorphSettings_.widthRadians, .03f, .4f, "%.3f");
                ImGui::SliderFloat("Longueur des chaines", &geomorphSettings_.lengthRadians, .2f, 3.0f, "%.2f");
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Longueur independante de la largeur et des continents.\n"
                                      "La longueur varie entre 65 et 100 %% de la valeur nominale.");
                ImGui::Text("Longueur nominale (km) : %.0f",
                            planetConfig_.radius * geomorphSettings_.rangeScale * geomorphSettings_.lengthRadians /
                            environmentSettings_.worldUnitsPerKm);
                ImGui::Text("Largeur (km) : %.0f ; relief/rayon : %.2f %%",
                            planetConfig_.radius * geomorphSettings_.widthRadians * geomorphSettings_.rangeScale /
                            environmentSettings_.worldUnitsPerKm,
                            100.0f * elevation_ / static_cast<float>(planetConfig_.radius));
                if (geomorphSettings_.widthRadians * geomorphSettings_.rangeScale <
                    2.0f * geomorphology::pi / (128 << geomorphResolution_))
                    ImGui::TextWrapped("Chaines sous la taille d'une cellule : augmenter la resolution de simulation.");
                ImGui::SliderFloat("Surrection tectonique", &geomorphSettings_.uplift, 0.0f, 1.0f, "%.2f");
                ImGui::SliderFloat("Complexite des chaines", &geomorphSettings_.ridgeComplexity, 0.0f, 1.0f, "%.2f");
                ImGui::SliderFloat("Etendue des montagnes", &geomorphSettings_.mountainCoverage, 0.0f, 1.0f, "%.2f");
                ImGui::SliderFloat("Profondeur des bassins", &geomorphSettings_.basinStrength, 0.0f, .4f, "%.2f");
                ImGui::SliderFloat("Irregularite initiale", &geomorphSettings_.initialVariation, 0.0f, .1f, "%.3f");
                if (ImGui::TreeNode("Erosion fluviale")) {
                    ImGui::SliderInt("Iterations fluviales", &geomorphSettings_.fluvialSteps, 0, 80);
                    ImGui::SliderFloat("Erodabilite K", &geomorphSettings_.erodibility, 0.0f, .2f, "%.3f");
                    ImGui::SliderFloat("Exposant aire m", &geomorphSettings_.areaExponent, 0.0f, 1.0f, "%.2f");
                    ImGui::SliderFloat("Exposant pente n", &geomorphSettings_.slopeExponent, 0.5f, 2.0f, "%.2f");
                    ImGui::SliderFloat("Concentration du drainage MFD", &geomorphSettings_.flowConcentration, 1.0f, 8.0f, "%.1f");
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Valeur basse : repartition diffuse ; valeur haute : flux plus concentres.");
                    ImGui::SliderFloat("Incision des canyons", &geomorphSettings_.canyonStrength, 0.0f, 1.0f, "%.2f");
                    ImGui::SliderFloat("Sedimentation", &geomorphSettings_.sedimentation, 0.0f, 1.0f, "%.2f");
                    ImGui::TreePop();
                }
                if (ImGui::TreeNode("Details de simulation")) {
                    ImGui::SliderFloat("Details geologiques", &geomorphSettings_.detailStrength, 0.0f, .1f, "%.3f");
                    ImGui::TreePop();
                }
                if (ImGui::TreeNode("Details rapproches (GPU)")) {
                    ImGui::SliderFloat("Amplitude", &geoFineStrength_, 0.0f, .1f, "%.3f");
                    ImGui::SliderFloat("Frequence", &geoFineFrequency_, 16.0f, 1024.0f, "%.1f",
                                       ImGuiSliderFlags_Logarithmic);
                    ImGui::SliderInt("Octaves", &geoFineOctaves_, 1, 8);
                    ImGui::SliderFloat("Lacunarite", &geoFineLacunarity_, 1.1f, 3.0f, "%.2f");
                    ImGui::SliderFloat("Persistance", &geoFinePersistence_, .1f, .9f, "%.2f");
                    ImGui::SliderFloat("Attenuation par derivees", &geoFineErosion_, 0.0f, 4.0f, "%.2f");
                    ImGui::TextWrapped("Details proceduraux modules par le relief ; visibles a l'etape finale.");
                    ImGui::TreePop();
                }
                if (ImGui::TreeNode("Visualisation de la simulation")) {
                    const char* stages[] = {"Surrection", "Terrain initial", "Fluvial", "Final"};
                    ImGui::Combo("Etape affichee", &geomorphStage_, stages, IM_ARRAYSIZE(stages));
                    ImGui::Checkbox("Afficher le drainage", &geomorphDrainage_);
                    ImGui::Checkbox("Afficher les provinces", &geomorphProvinces_);
                    if (geomorphProvinces_)
                        ImGui::TextWrapped("Bleu : ocean, vert : plaines, gris : montagnes, jaune : bassins, "
                                           "orange : plateaux, vert clair : hautes terres, violet : rifts, "
                                           "rouge : volcans, brun : canyons.");
                    ImGui::Text("Generation CPU : %.1f ms", geomorphMilliseconds_);
                    ImGui::Text("Cache : tectonique %s, fluvial %s", geomorphCacheStats_.tectonics ? "reutilise" : "recalcule",
                                geomorphCacheStats_.fluvial ? "reutilise" : "recalcule");
                    ImGui::Text("Iterations fluviales reutilisees : %d", geomorphCacheStats_.fluvialSteps);
                    ImGui::TreePop();
                }
            }
            if (ImGui::CollapsingHeader("Continents et oceans")) {
                if (geomorphEnabled_) {
                    ImGui::SeparatorText("Forme fractale des continents");
                    ImGui::SliderFloat("Amplitude bruit continental", &geomorphSettings_.continentNoiseStrength, 0.0f, .4f, "%.3f");
                    ImGui::SliderFloat("Frequence bruit continental", &geomorphSettings_.continentNoiseFrequency, .5f, 32.0f, "%.2f",
                                       ImGuiSliderFlags_Logarithmic);
                    ImGui::SliderInt("Octaves bruit continental", &geomorphSettings_.continentNoiseOctaves, 1, 8);
                    ImGui::SliderFloat("Lacunarite bruit continental", &geomorphSettings_.continentNoiseLacunarity, 1.1f, 3.0f, "%.2f");
                    ImGui::SliderFloat("Persistance bruit continental", &geomorphSettings_.continentNoisePersistence, .1f, .9f, "%.2f");
                    ImGui::TextWrapped("Les frequences trop fines pour la resolution de simulation sont filtrees.");
                }
                if (!geomorphEnabled_) {
                    ImGui::SliderFloat("Relief des continents", &continentStrength_, 0.0f, 2.0f, "%.2f");
                    ImGui::SliderFloat("Frequence continents (taille)", &continentFrequency_, 0.2f, 10.0f, "%.2f",
                                       ImGuiSliderFlags_Logarithmic);
                    ImGui::SliderFloat("Niveau des continents", &continentOffset_, -0.6f, 0.6f, "%.2f");
                    ImGui::SliderFloat("Detail des cotes", &coastStrength_, 0.0f, 0.5f, "%.3f");
                    ImGui::SliderFloat("Frequence des cotes", &coastFrequency_, 1.0f, 80.0f, "%.1f",
                                       ImGuiSliderFlags_Logarithmic);
                    ImGui::SliderInt("Octaves des cotes", &coastOctaves_, 1, 5);
                    ImGui::SliderFloat("Profondeur oceanique", &oceanDepth_, 0.05f, 1.0f, "%.2f");
                    ImGui::SliderFloat("Amplitude detail principal", &detailStrength_, 0.0f, 0.5f, "%.2f");
                    ImGui::SliderFloat("Erosion par la pente", &erosion_, 0.0f, 4.0f, "%.2f");
                }
                ImGui::Checkbox("Afficher les oceans", &oceanEnabled_);
                ImGui::SliderFloat("Niveau de la mer", &seaLevel_, -0.4f, 0.4f, "%.2f");
            }
            if (!geomorphEnabled_ && ImGui::CollapsingHeader("Montagnes")) {
                ImGui::SliderFloat("Frequence montagnes", &mountainFrequency_, 1.0f, 40.0f, "%.2f",
                                   ImGuiSliderFlags_Logarithmic);
                ImGui::SliderFloat("Hauteur montagnes", &mountainStrength_, 0.0f, 1.0f, "%.2f");
                ImGui::SliderFloat("Frequence masque", &mountainMaskFrequency_, 0.2f, 10.0f, "%.2f",
                                   ImGuiSliderFlags_Logarithmic);
                ImGui::SliderFloat("Abondance montagnes", &mountainAbundance_, 0.0f, 1.0f, "%.2f");
                ImGui::SliderFloat("Falloff montagnes", &mountainFalloff_, 0.01f, 1.0f, "%.2f");
                ImGui::SliderInt("Octaves montagnes", &mountainOctaves_, 1, 6);
                ImGui::SliderFloat("Lacunarite montagnes", &mountainLacunarity_, 1.1f, 3.0f, "%.2f");
                ImGui::SliderFloat("Persistance montagnes", &mountainPersistence_, 0.1f, 0.9f, "%.2f");
            }
            if (!geomorphEnabled_ && ImGui::CollapsingHeader("Details fins")) {
                ImGui::SliderFloat("Amplitude details fins", &fineStrength_, 0.0f, 0.25f, "%.3f");
                ImGui::SliderFloat("Frequence details fins", &fineFrequency_, 8.0f, 1024.0f, "%.1f",
                                   ImGuiSliderFlags_Logarithmic);
                ImGui::SliderInt("Octaves details fins", &fineOctaves_, 1, 6);
                ImGui::SliderFloat("Lacunarite details fins", &fineLacunarity_, 1.1f, 3.0f, "%.2f");
                ImGui::SliderFloat("Persistance details fins", &finePersistence_, 0.1f, 0.9f, "%.2f");
                ImGui::TextWrapped("Les details fins s'estompent a distance.");
            }
            ImGui::PopItemWidth();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (tabs && ImGui::BeginTabItem("Surface")) {
            ImGui::BeginChild("Surface options");
            ImGui::PushItemWidth(185.0f);
            if (ImGui::CollapsingHeader("Eau et reflets", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Checkbox("Normal map animee", &waterWaves_);
                float wavelength = waterWavelength_ * 1000.f / environmentSettings_.worldUnitsPerKm;
                if (ImGui::SliderFloat("Taille des vagues (m)", &wavelength,
                    std::max(1.f, 1.f / environmentSettings_.worldUnitsPerKm),
                    std::min(1000.f, 500000.f / environmentSettings_.worldUnitsPerKm), "%.1f",
                                      ImGuiSliderFlags_Logarithmic))
                    waterWavelength_ = wavelength * environmentSettings_.worldUnitsPerKm / 1000.f;
                ImGui::SliderFloat("Force des normales", &waterNormalStrength_, 0.0f, 2.0f, "%.2f");
                ImGui::SliderFloat("Vitesse des vagues", &waterSpeed_, 0.0f, 5.0f, "%.2f");
                float waveDistance = waterDistance_ / environmentSettings_.worldUnitsPerKm;
                if (ImGui::SliderFloat("Distance des vagues (km)", &waveDistance,
                    std::max(.1f, .1f / environmentSettings_.worldUnitsPerKm),
                    std::min(100.f, 10000.f / environmentSettings_.worldUnitsPerKm), "%.1f",
                                      ImGuiSliderFlags_Logarithmic))
                    waterDistance_ = waveDistance * environmentSettings_.worldUnitsPerKm;
                ImGui::SliderFloat("Intensite des reflets", &waterSpecular_, 0.0f, 4.0f, "%.2f");
                ImGui::SliderFloat("Rugosite de l'eau", &waterRoughness_, .06f, .6f, "%.2f");
                ImGui::TextWrapped("Deux normal maps defilantes, mipmaps et projection triplanaire sans raccord de faces. "
                                      "Les vagues s'estompent avec la distance.");
            }
            if (ImGui::CollapsingHeader("Biomes", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Checkbox("Couleurs des biomes", &biomesEnabled_);
                float temperatureC = biomeTemperature_ * 50.f;
                if (ImGui::SliderFloat("Decalage temperature (C)", &temperatureC, -30.f, 30.f, "%.1f"))
                    biomeTemperature_ = temperatureC / 50.f;
                ImGui::SliderFloat("Humidite globale", &biomeMoisture_, -.6f, .6f, "%.2f");
                float lapse = biomeLapse_ * .12f;
                if (ImGui::SliderFloat("Refroidissement (C/km)", &lapse, 0.f, 18.f, "%.1f"))
                    biomeLapse_ = lapse / .12f;
                ImGui::SliderFloat("Frequence du climat", &biomeFrequency_, 1.0f, 20.0f, "%.1f");
                float snowC = biomeSnowTemperature_ * 50.f - 20.f;
                if (ImGui::SliderFloat("Seuil neige (C)", &snowC, -20.f, 10.f, "%.1f"))
                    biomeSnowTemperature_ = (snowC + 20.f) / 50.f;
                ImGui::SliderFloat("Pente rocheuse (degres)", &biomeRockSlope_, 10.0f, 80.0f, "%.0f");
                float beach = biomeBeachWidth_ * 1000.f / environmentSettings_.worldUnitsPerKm;
                if (ImGui::SliderFloat("Largeur des plages (m)", &beach,
                    std::max(.1f, .1f / environmentSettings_.worldUnitsPerKm),
                    std::min(100.f, 100000.f / environmentSettings_.worldUnitsPerKm), "%.1f",
                    ImGuiSliderFlags_Logarithmic))
                    biomeBeachWidth_ = beach * environmentSettings_.worldUnitsPerKm / 1000.f;
                ImGui::TextWrapped("Deserts, savanes, prairies, forets, toundra, roche et neige. "
                                      "Climat procedural : latitude, altitude et humidite regionale.");
            }
            if (ImGui::CollapsingHeader("Relief orbital", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Checkbox("Normales orbitales filtrees", &environmentSettings_.orbitalEnabled);
                ImGui::SliderFloat("Intensite des normales orbitales", &environmentSettings_.orbitalStrength, 0.f, 3.f, "%.2f");
                ImGui::SliderFloat("Debut transition (km)", &environmentSettings_.orbitalNearKm, 1.f,
                                   std::min(200.f, environmentSettings_.orbitalFarKm - 1.f), "%.0f");
                ImGui::SliderFloat("Fin transition (km)", &environmentSettings_.orbitalFarKm,
                                   environmentSettings_.orbitalNearKm + 1.f, 1000.f, "%.0f");
                ImGui::Text("Calcul des normales : %s", normalCompute_ ? "Vulkan Compute" : "reference CPU");
                ImGui::TextWrapped("Cube map derivee du terrain final, 512 x 512 x 6, dix mipmaps. "
                                   "Preserve les pentes geologiques sans changer la geometrie ni le LOD.");
            }
            ImGui::PopItemWidth();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        elevation_ = std::min(elevation_, static_cast<float>(planetConfig_.radius) * 0.8f);
        planetConfig_.max_elevation = elevation_;
        if (geomorphEnabled_) {
            geomorphSettings_.width = 128 << geomorphResolution_;
            geomorphSettings_.seed = static_cast<std::uint32_t>(std::lround(seed_ * 100.0f));
            geomorphSettings_.seaLevel = seaLevel_;
            geomorphSettings_.heightScale = elevation_ / static_cast<float>(planetConfig_.radius);
        }
        if (!geomorphRequestedSettings_ || *geomorphRequestedSettings_ != geomorphSettings_) {
            geomorphRequestedSettings_ = geomorphSettings_;
            geomorphRequestTime_ = ImGui::GetTime();
        }
        if (geomorphTask_.valid()) {
            if (!geomorphEnabled_ || geomorphTaskSettings_ != geomorphSettings_) geomorphStop_.request_stop();
            if (geomorphTask_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                std::optional<GeomorphResult> result;
                try {
                    result = geomorphTask_.get();
                } catch (const geomorphology::detail::GenerationCancelled&) {
                    // Obsolete parameters are superseded by the next request.
                }
                if (result && geomorphEnabled_ && result->settings == geomorphSettings_) {
                    uploadBuffer(geomorphBuffer_, result->terrain.cells, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
                    VkDescriptorBufferInfo buffer{geomorphBuffer_.handle, 0, VK_WHOLE_SIZE};
                    VkWriteDescriptorSet write{};
                    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                    write.dstSet = shapeDescriptorSet_;
                    write.dstBinding = 2;
                    write.descriptorCount = 1;
                    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                    write.pBufferInfo = &buffer;
                    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
                    if (normalCompute_) computeOrbitalNormals(result->settings);
                    else uploadTexture(orbitalTexture_, result->normals);
                    orbitalReady_ = true;
                    geomorphTerrain_ = std::move(result->terrain);
                    builtGeomorphSettings_ = result->settings;
                    geomorphMilliseconds_ = result->milliseconds;
                    geomorphCacheStats_ = result->cacheStats;
                }
            }
        }
        if (geomorphEnabled_ && !geomorphTask_.valid() &&
            (geomorphTerrain_.cells.empty() || geomorphSettings_ != builtGeomorphSettings_) &&
            !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
            (geomorphTerrain_.cells.empty() || ImGui::GetTime() - geomorphRequestTime_ >= 0.15)) {
            geomorphTaskSettings_ = geomorphSettings_;
            geomorphStop_ = std::stop_source{};
            geomorphTask_ = std::async(std::launch::async, [this, settings = geomorphTaskSettings_,
                                                          stop = geomorphStop_.get_token()] {
                const auto start = std::chrono::steady_clock::now();
                auto terrain = geomorphGenerator_.generate(settings, stop);
                auto normals = normalCompute_ ? std::vector<std::uint64_t>{} :
                    orbital::normalTexture(terrain, settings.heightScale, stop);
                return GeomorphResult{std::move(terrain), settings,
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
                    geomorphGenerator_.cacheStats, std::move(normals)};
            });
        }
        if (tabs && ImGui::BeginTabItem("Ciel")) {
            ImGui::BeginChild("Sky options");
            ImGui::PushItemWidth(185.f);
            auto& s = environmentSettings_;
            if (ImGui::CollapsingHeader("Calibration physique", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Text("Rayon : %.1f km | amplitude : %.2f km", planetConfig_.radius / s.worldUnitsPerKm,
                            elevation_ / s.worldUnitsPerKm);
                ImGui::TextWrapped("Distances physiques en km ; vent en m/s ; extinction en km^-1. "
                                   "La grille et la camera conservent leurs unites internes.");
                if (ImGui::TreeNode("Echelle interne (avance)")) {
                    ImGui::SliderFloat("Unites internes par km", &s.worldUnitsPerKm, .1f, 1000.f, "%.4f",
                                       ImGuiSliderFlags_Logarithmic);
                    ImGui::TreePop();
                }
            }
            if (ImGui::CollapsingHeader("Atmosphere", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Checkbox("Diffusion atmospherique", &atmosphereEnabled_);
                ImGui::SliderFloat("Sommet atmosphere (km)", &s.airHeightKm, 30.f, 150.f, "%.0f");
                ImGui::SliderFloat("Hauteur Rayleigh (km)", &s.rayleighHeightKm, 2.f, 20.f, "%.2f");
                ImGui::SliderFloat("Hauteur Mie (km)", &s.mieHeightKm, .2f, 5.f, "%.2f");
                ImGui::SliderFloat("Rayleigh (artistique)", &atmosphereRayleigh_, 0.f, 4.f, "%.2f");
                ImGui::SliderFloat("Mie (artistique)", &atmosphereMie_, 0.f, 4.f, "%.2f");
                ImGui::SliderFloat("Anisotropie Mie", &atmosphereAnisotropy_, 0.f, .95f, "%.2f");
                ImGui::SliderFloat("Diffusion multiple (approx.)", &s.multipleScattering, 0.f, 1.f, "%.2f");
                ImGui::SliderFloat("Absorption ozone", &s.ozone, 0.f, 3.f, "%.2f");
                ImGui::SliderFloat("Intensite solaire", &atmosphereSun_, 0.f, 30.f, "%.1f");
                ImGui::SliderFloat("Exposition globale", &s.exposure, .1f, 4.f, "%.2f");
            }
            if (ImGui::CollapsingHeader("Nuages volumetriques", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Checkbox("Activer les nuages", &s.cloudsEnabled);
                ImGui::SliderFloat("Extinction nuageuse (km^-1)", &s.cloudDensity, 0.f, 4.f, "%.2f");
                ImGui::SliderFloat("Diffusion vers l'avant", &s.cloudForward, 0.f, .9f, "%.2f");
                ImGui::SliderFloat("Ombres nuageuses", &s.cloudShadow, 0.f, 1.f, "%.2f");
                ImGui::SliderFloat("Detail des densites", &s.cloudDetail, 0.f, 1.f, "%.2f");
                ImGui::SliderFloat("Multiplicateur vent", &s.cloudWindMultiplier, 0.f, 10.f, "%.2f");
                ImGui::SliderInt("Pas de vue", &s.cloudSteps, 16, 64);
                ImGui::SliderInt("Pas d'auto-ombrage", &s.cloudLightSteps, 1, 8);
                const char* resolutions[] = {"Native", "Demi-resolution", "Quart de resolution"};
                ImGui::Combo("Volume orbital", &s.cloudResolution, resolutions, IM_ARRAYSIZE(resolutions));
                ImGui::TextWrapped("Seul le volume est sous-echantillonne ; terrain et limbe restent natifs. "
                                   "Reconstruction guidee par la profondeur, repli natif pres du sol.");
                for (const auto& layer : planet_preset::detail::cloudLayers) {
                    if (!ImGui::TreeNode(layer.name)) continue;
                    ImGui::Checkbox("Actif", &(s.*layer.enabled));
                    ImGui::SliderFloat("Base (km)", &(s.*layer.base), 0.f, std::min(18.f, s.*layer.top - .1f), "%.2f");
                    ImGui::SliderFloat("Sommet (km)", &(s.*layer.top), s.*layer.base + .1f, 22.f, "%.2f");
                    ImGui::SliderFloat("Couverture", &(s.*layer.coverage), 0.f, 1.f, "%.3f");
                    ImGui::SliderFloat("Densite relative", &(s.*layer.density), 0.f, 3.f, "%.2f");
                    ImGui::SliderFloat("Direction vent", &(s.*layer.wind), -180.f, 180.f, "%.0f deg");
                    ImGui::SliderFloat("Vent (m/s)", &(s.*layer.speed), 0.f, 100.f, "%.1f");
                    ImGui::SliderFloat("Taille des formations (km)", &(s.*layer.scale), 5.f, 600.f, "%.0f",
                                       ImGuiSliderFlags_Logarithmic);
                    ImGui::TreePop();
                }
            }
            if (ImGui::CollapsingHeader("Diagnostic", ImGuiTreeNodeFlags_DefaultOpen)) {
                const char* modes[] = {"Rendu normal", "Densite nuageuse", "Couleurs des couches", "Diffusion atmospherique",
                                       "Transmittance atmospherique", "Normales du terrain"};
                ImGui::Combo("Visualisation", &environmentDebug_, modes, IM_ARRAYSIZE(modes));
                if (ImGui::BeginCombo("Couche isolee", environmentLayer_ < 0 ? "Toutes" :
                                     planet_preset::detail::cloudLayers[environmentLayer_].name)) {
                    if (ImGui::Selectable("Toutes", environmentLayer_ < 0)) environmentLayer_ = -1;
                    for (int i = 0; i < 8; ++i)
                        if (ImGui::Selectable(planet_preset::detail::cloudLayers[i].name, environmentLayer_ == i))
                            environmentLayer_ = i;
                    ImGui::EndCombo();
                }
                ImGui::TextWrapped("Les nuages restent actifs lorsque l'atmosphere est desactivee. "
                                   "Bruit 3D prefiltre ; echantillonnage stable sans jitter temporel.");
            }
            ImGui::PopItemWidth();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (tabs && ImGui::BeginTabItem("Lumiere")) {
            ImGui::BeginChild("Light options");
            ImGui::PushItemWidth(185.0f);
            if (ImGui::CollapsingHeader("Soleil et ombres", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::SliderFloat("Azimut", &lightAzimuth_, -180.0f, 180.0f, "%.0f deg");
                ImGui::SliderFloat("Elevation lumiere", &lightElevation_, -90.0f, 90.0f, "%.0f deg");
                ImGui::SliderFloat("Ambiance", &ambient_, 0.0f, 1.0f, "%.2f");
                ImGui::Checkbox("Ombres du relief", &shadows_);
                if (shadows_) {
                    ImGui::SliderFloat("Intensite des ombres", &shadowStrength_, 0.0f, 1.0f, "%.2f");
                    const float depthMeters = (4.f * (static_cast<float>(planetConfig_.radius) + elevation_) + 1.9f) *
                                              1000.f / environmentSettings_.worldUnitsPerKm;
                    float biasMeters = shadowBias_ * depthMeters;
                    if (ImGui::SliderFloat("Biais anti-acne (m)", &biasMeters,
                        std::max(.1f, depthMeters * 1e-7f), std::min(5000.f, depthMeters * .001f), "%.1f",
                        ImGuiSliderFlags_Logarithmic))
                        shadowBias_ = biasMeters / depthMeters;
                    ImGui::Text("Carte: %u x %u | casteurs: %u", shadowResolution_, shadowResolution_,
                                wireframe_ || shadowStrength_ <= 0.0f ? 0u : shadowInstanceCount_);
                }
                ImGui::TextWrapped("La carte d'ombre suit la camera et couvre une zone limitee pres du sol.");
            }
            ImGui::PopItemWidth();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        const bool lodTab = tabs && ImGui::BeginTabItem("LOD");
        if (lodTab) {
            ImGui::BeginChild("LOD options");
            ImGui::PushItemWidth(185.0f);
            ImGui::SeparatorText("Quadtree");
            int minDepth = static_cast<int>(planetConfig_.min_depth);
            int maxDepth = static_cast<int>(planetConfig_.max_depth);
            if (ImGui::SliderInt("LOD minimum", &minDepth, 0, 8))
                planetConfig_.min_depth = static_cast<unsigned>(std::min(minDepth, maxDepth));
            if (ImGui::SliderInt("LOD maximum", &maxDepth, 0, 14))
                planetConfig_.max_depth = static_cast<unsigned>(std::max(maxDepth, static_cast<int>(planetConfig_.min_depth)));
            float threshold = static_cast<float>(planetConfig_.split_threshold);
            if (ImGui::SliderFloat("Seuil de subdivision", &threshold, 0.05f, 4.0f, "%.2f",
                                   ImGuiSliderFlags_Logarithmic))
                planetConfig_.split_threshold = threshold;
            int budget = static_cast<int>(planetConfig_.max_leaves);
            if (ImGui::SliderInt("Budget de patches", &budget, 6, 100000, "%d", ImGuiSliderFlags_Logarithmic))
                planetConfig_.max_leaves = static_cast<std::size_t>(budget);
            ImGui::Checkbox("Culling horizon", &planetConfig_.horizon_culling);
            ImGui::Checkbox("Culling hors champ", &frustumCulling_);
            ImGui::Checkbox("Figer le LOD", &freezeLod_);
        }

        const float altitudeBound = glm::length(cameraPosition_) -
                                    static_cast<float>(planetConfig_.radius) - elevation_;
        const float nearPlane = std::clamp(altitudeBound * .01f, environmentSettings_.worldUnitsPerKm * .0001f, 10.f);
        const float farPlane = std::max(100000.0f, glm::length(cameraPosition_) +
            static_cast<float>(planetConfig_.radius) + elevation_ + 1.0f);
        glm::mat4 projection = glm::perspective(glm::radians(60.0f),
            static_cast<float>(extent_.width) / static_cast<float>(extent_.height), nearPlane, farPlane);
        projection[1][1] *= -1.0f;
        shaderParameters_.viewProjection = projection * glm::lookAt(cameraPosition_, cameraPosition_ + forward(), glm::vec3(0, 1, 0));

        planetConfig_.camera = {cameraPosition_.x, cameraPosition_.y, cameraPosition_.z};
        const bool changed = !hasPlanet_ ||
            planetConfig_.camera.x != builtConfig_.camera.x ||
            planetConfig_.camera.y != builtConfig_.camera.y ||
            planetConfig_.camera.z != builtConfig_.camera.z ||
            planetConfig_.radius != builtConfig_.radius ||
            planetConfig_.max_elevation != builtConfig_.max_elevation ||
            planetConfig_.min_depth != builtConfig_.min_depth ||
            planetConfig_.max_depth != builtConfig_.max_depth ||
            planetConfig_.max_leaves != builtConfig_.max_leaves ||
            planetConfig_.split_threshold != builtConfig_.split_threshold ||
            planetConfig_.horizon_culling != builtConfig_.horizon_culling;
        bool rebuilt = false;
        if (!hasPlanet_ || (!freezeLod_ && changed)) {
            const uint64_t start = SDL_GetTicksNS();
            const planet::Mesh mesh = planet::generate(planetConfig_, false);
            levelCounts_.fill(0);
            for (const auto& patch : mesh.leaves) ++levelCounts_[patch.depth];
            allInstances_ = terrain::makeInstances(mesh.leaves);
            planetStats_ = mesh.stats;
            buildMilliseconds_ = (SDL_GetTicksNS() - start) / 1e6;
            builtConfig_ = planetConfig_;
            hasPlanet_ = true;
            rebuilt = true;
            shadowVisibilityBuilt_ = false;
        }
        if (uploadedGridResolution_ != gridResolution_) {
            const terrain::Grid grid = terrain::makeGrid(static_cast<unsigned>(gridResolution_));
            uploadBuffer(gridBuffer_, grid.vertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
            uploadBuffer(triangleBuffer_, grid.triangles, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
            uploadBuffer(lineBuffer_, grid.lines, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
            triangleIndexCount_ = static_cast<uint32_t>(grid.triangles.size());
            lineIndexCount_ = static_cast<uint32_t>(grid.lines.size());
            uploadedGridResolution_ = gridResolution_;
        }
        const bool viewChanged = std::memcmp(glm::value_ptr(lastCullingMatrix_),
                                             glm::value_ptr(shaderParameters_.viewProjection),
                                             sizeof(glm::mat4)) != 0;
        if (rebuilt || !visibilityBuilt_ || viewChanged || frustumCulling_ != lastFrustumCulling_ ||
            planetConfig_.radius != lastCullingRadius_ || elevation_ != lastCullingElevation_ ||
            skirtDepth_ != lastCullingSkirt_) {
            std::vector<terrain::Instance> visible;
            visible.reserve(allInstances_.size());
            const auto planes = terrain::frustumPlanes(shaderParameters_.viewProjection);
            for (const auto& instance : allInstances_) {
                if (!frustumCulling_ || terrain::visible(instance, static_cast<float>(planetConfig_.radius),
                                                          elevation_ + skirtDepth_, planes))
                    visible.push_back(instance);
            }
            uploadBuffer(instanceBuffer_, visible, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
            instanceCount_ = static_cast<uint32_t>(visible.size());
            lastCullingMatrix_ = shaderParameters_.viewProjection;
            lastFrustumCulling_ = frustumCulling_;
            lastCullingRadius_ = planetConfig_.radius;
            lastCullingElevation_ = elevation_;
            lastCullingSkirt_ = skirtDepth_;
            visibilityBuilt_ = true;
        }
        if (lodTab) {
            ImGui::SeparatorText("Statistiques");
            ImGui::PlotLines("Temps image (ms)", frameTimes_.data(), static_cast<int>(frameTimes_.size()),
                             static_cast<int>(frameTimeIndex_), nullptr, 0.0f, 50.0f, ImVec2(0, 40));
            ImGui::Text("Patches: %zu / %zu", planetStats_.leaves, planetConfig_.max_leaves);
            ImGui::Text("Patches visibles: %u (hors champ: %zu)", instanceCount_,
                        allInstances_.size() - instanceCount_);
            ImGui::Text("Noeuds visites: %zu | rejetes: %zu", planetStats_.visited, planetStats_.culled);
            ImGui::Text("Subdivisions: %zu | LOD atteint: %u", planetStats_.splits, planetStats_.deepest_level);
            ImGui::Text("Triangles: %llu | calcul LOD: %.2f ms",
                        static_cast<unsigned long long>(instanceCount_) * triangleIndexCount_ / 3,
                        buildMilliseconds_);
            ImGui::Text("Lignes: %llu | sommets par patch: %d x %d",
                        static_cast<unsigned long long>(instanceCount_) * lineIndexCount_ / 2,
                        gridResolution_ + 1, gridResolution_ + 1);
            if (planetStats_.budget_limited) ImGui::TextColored(ImVec4(1, .6f, .2f, 1), "Budget de patches atteint");
            if (ImGui::CollapsingHeader("Repartition et couleurs des LOD")) {
                for (unsigned level = 0; level < levelCounts_.size(); ++level) {
                    if (!levelCounts_[level]) continue;
                    const auto color = planet::detail::color(level);
                    ImGui::TextColored(ImVec4(color.r, color.g, color.b, 1), "LOD %u : %zu patches",
                                       level, levelCounts_[level]);
                }
            }
            ImGui::PopItemWidth();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (tabs) ImGui::EndTabBar();
        ImGui::PopItemWidth();
        ImGui::End();
        ImGui::Render();
        const VkExtent2D wantedVolume = requestedVolumeExtent();
        if (wantedVolume.width != volumeExtent_.width || wantedVolume.height != volumeExtent_.height)
            createVolumeTargets();

        shaderParameters_.terrain = {static_cast<float>(planetConfig_.radius), elevation_, frequency_, seed_};
        shaderParameters_.fractal = {static_cast<float>(octaves_), lacunarity_, persistence_, skirtDepth_};
        const float azimuth = glm::radians(lightAzimuth_);
        const float lightHeight = glm::radians(lightElevation_);
        shaderParameters_.light = {std::cos(lightHeight) * std::cos(azimuth), std::sin(lightHeight),
                                   std::cos(lightHeight) * std::sin(azimuth), ambient_};
        shaderParameters_.options = {wireframe_ ? 1.0f : 0.0f, lodColors_ ? 1.0f : 0.0f,
                                     geomorphEnabled_ && geomorphDrainage_ ? 1.0f : 0.0f,
                                     geomorphEnabled_ && geomorphProvinces_ ? 1.0f : 0.0f};
        const float detailGroundRadius = terrain::surfaceRadius(
            cameraPosition_, static_cast<float>(planetConfig_.radius), elevation_, this->heightSettings());
        const float fineVisibility = terrain::fineDetailVisibility(
            glm::length(cameraPosition_) - detailGroundRadius, static_cast<float>(planetConfig_.radius));
        shadowMatrix_ = shadow::projection(cameraPosition_, detailGroundRadius,
            static_cast<float>(planetConfig_.radius), elevation_, glm::vec3(shaderParameters_.light));
        const bool shadowsActive = shadows_ && shadowStrength_ > 0.0f && !wireframe_;
        if (shadowsActive) {
            if (!shadowVisibilityBuilt_) {
                planet::Config shadowConfig = builtConfig_;
                shadowConfig.horizon_culling = false;
                shadowAllInstances_ = terrain::makeInstances(planet::generate(shadowConfig, false).leaves);
            }
            const bool matrixChanged = std::memcmp(glm::value_ptr(lastShadowMatrix_),
                glm::value_ptr(shadowMatrix_), sizeof(glm::mat4)) != 0;
            if (!shadowVisibilityBuilt_ || matrixChanged || lastShadowSkirt_ != skirtDepth_) {
                const auto planes = terrain::frustumPlanes(shadowMatrix_);
                std::vector<terrain::Instance> casters;
                casters.reserve(shadowAllInstances_.size());
                for (const auto& instance : shadowAllInstances_) {
                    if (terrain::visible(instance, static_cast<float>(planetConfig_.radius),
                                         elevation_ + skirtDepth_, planes))
                        casters.push_back(instance);
                }
                uploadBuffer(shadowInstanceBuffer_, casters, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
                shadowInstanceCount_ = static_cast<uint32_t>(casters.size());
                lastShadowMatrix_ = shadowMatrix_;
                lastShadowSkirt_ = skirtDepth_;
                shadowVisibilityBuilt_ = true;
            }
        }
        const glm::vec3 cameraRight = glm::normalize(glm::cross(forward(), glm::vec3(0, 1, 0)));
        const glm::vec3 cameraUp = glm::cross(cameraRight, forward());
        const float halfFov = std::tan(glm::radians(30.0f));
        const glm::mat4 atmosphereRays(
            glm::vec4(cameraRight * (halfFov * static_cast<float>(extent_.width) / extent_.height), 0.0f),
            glm::vec4(-cameraUp * halfFov, 0.0f), glm::vec4(forward(), 0.0f), glm::vec4(0.0f));
        const float atmosphereRadius = static_cast<float>(planetConfig_.radius) +
            (oceanEnabled_ ? elevation_ * seaLevel_ : 0.0f);
        const auto& s = environmentSettings_;
        const bool cloudRendering = s.cloudsEnabled && !wireframe_ && !lodColors_ &&
                                    !(geomorphEnabled_ && (geomorphDrainage_ || geomorphProvinces_));
        const float volumeBlend = glm::smoothstep(150.f, 250.f,
            (glm::length(cameraPosition_) - detailGroundRadius) / s.worldUnitsPerKm);
        volumeActive_ = cloudRendering && s.cloudResolution > 0 && environmentDebug_ != 5 &&
                        geomorphEnabled_ && !geomorphTerrain_.cells.empty() && geomorphStage_ == 3 && volumeBlend > 0;
        const ShapeParameters shape{
            {continentFrequency_, continentOffset_, oceanDepth_, detailStrength_},
            {mountainFrequency_, mountainStrength_, mountainMaskFrequency_, mountainAbundance_},
            {seaLevel_, oceanEnabled_ ? 1.0f : 0.0f, erosion_, continentStrength_},
            {fineFrequency_, fineStrength_ * fineVisibility, finePersistence_, static_cast<float>(fineOctaves_)},
            {fineLacunarity_, static_cast<float>(mountainOctaves_), mountainLacunarity_, mountainPersistence_},
            {coastFrequency_, coastStrength_, static_cast<float>(coastOctaves_), mountainFalloff_},
            shadowMatrix_, {cameraPosition_, shadowsActive ? shadowStrength_ : 0.0f},
            {shadowBias_, volumeActive_ ? volumeBlend : 0.f, float(extent_.width), float(extent_.height)},
            {geomorphEnabled_ && !geomorphTerrain_.cells.empty() ? 1.0f : 0.0f, static_cast<float>(geomorphStage_),
             static_cast<float>(geomorphTerrain_.width), static_cast<float>(geomorphTerrain_.height)},
            atmosphereRays, {atmosphereThickness_, atmosphereRayleigh_, atmosphereMie_, atmosphereAnisotropy_},
            {atmosphereRayleighHeight_, atmosphereMieHeight_, atmosphereSun_,
             atmosphereEnabled_ ? atmosphereRadius : 0.0f},
            {geoFineStrength_ * fineVisibility, geoFineFrequency_, geoFineLacunarity_, geoFinePersistence_},
            {static_cast<float>(geoFineOctaves_), geoFineErosion_,
             std::ldexp(static_cast<float>(gridResolution_) * 0.25f, planetConfig_.max_depth), 0.0f},
            {waterWavelength_, waterNormalStrength_, static_cast<float>(ImGui::GetTime()), waterSpeed_},
            {waterDistance_, waterSpecular_, waterRoughness_, waterWaves_ ? 1.0f : 0.0f},
            {biomeTemperature_, biomeMoisture_, biomeLapse_ * .12f, biomeFrequency_},
            {biomesEnabled_ ? 1.0f : 0.0f, biomeSnowTemperature_, glm::cos(glm::radians(biomeRockSlope_)), biomeBeachWidth_}};
        void* mapped = nullptr;
        check(vkMapMemory(device_, shapeBuffer_.memory, 0, sizeof(shape), 0, &mapped),
              "Mapping des paramètres du relief");
        std::memcpy(mapped, &shape, sizeof(shape));
        vkUnmapMemory(device_, shapeBuffer_.memory);
        environment::Parameters environment{};
        environment.physical = environment::physical(atmosphereRadius, s.worldUnitsPerKm, s.airHeightKm, s.exposure);
        environment.scattering = {s.rayleighHeightKm, s.mieHeightKm, s.multipleScattering, s.ozone};
        environment.clouds = {cloudRendering ? 1.f : 0.f, s.cloudDensity, s.cloudForward, s.cloudShadow};
        environment.cloudQuality = {float(s.cloudSteps), float(s.cloudLightSteps), s.cloudDetail,
                                    float(ImGui::GetTime())};
        environment.orbital = {s.orbitalEnabled && orbitalReady_ && geomorphEnabled_ && geomorphStage_ == 3 ? 1.f : 0.f,
                               s.orbitalStrength, s.orbitalNearKm, s.orbitalFarKm};
        environment.debug = {float(environmentDebug_), float(environmentLayer_), seed_, s.cloudWindMultiplier};
        for (std::size_t i = 0; i < std::size(planet_preset::detail::cloudLayers); ++i) {
            const auto& layer = planet_preset::detail::cloudLayers[i];
            environment.cloudLayers[i] = {s.*layer.base, s.*layer.top, s.*layer.coverage, s.*layer.density};
            environment.cloudMotion[i] = {glm::radians(s.*layer.wind), (s.*layer.speed) / 1000.f,
                                          s.*layer.scale, s.*layer.enabled ? 1.f : 0.f};
        }
        check(vkMapMemory(device_, environmentBuffer_.memory, 0, sizeof(environment), 0, &mapped),
              "Mapping des parametres du ciel");
        std::memcpy(mapped, &environment, sizeof(environment));
        vkUnmapMemory(device_, environmentBuffer_.memory);
    }

    void createDepthImage() {
        for (VkFormat candidate : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D16_UNORM}) {
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physicalDevice_, candidate, &properties);
            if (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
                depthFormat_ = candidate;
                break;
            }
        }
        if (depthFormat_ == VK_FORMAT_UNDEFINED) throw std::runtime_error("Aucun format de profondeur compatible");
        VkImageCreateInfo image{};
        image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image.imageType = VK_IMAGE_TYPE_2D;
        image.extent = {extent_.width, extent_.height, 1};
        image.mipLevels = 1;
        image.arrayLayers = 1;
        image.format = depthFormat_;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateImage(device_, &image, nullptr, &depthImage_), "Création de l'image de profondeur");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, depthImage_, &requirements);
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memory);
        uint32_t type = memory.memoryTypeCount;
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            if ((requirements.memoryTypeBits & (1u << i)) &&
                (memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
                type = i;
                break;
            }
        }
        if (type == memory.memoryTypeCount) throw std::runtime_error("Mémoire de profondeur indisponible");
        VkMemoryAllocateInfo allocation{};
        allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = type;
        check(vkAllocateMemory(device_, &allocation, nullptr, &depthMemory_), "Allocation de la profondeur");
        check(vkBindImageMemory(device_, depthImage_, depthMemory_, 0), "Liaison de la profondeur");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = depthImage_;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = depthFormat_;
        view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(device_, &view, nullptr, &depthView_), "Création de la vue de profondeur");
    }

    void createSwapchain() {
        VkSurfaceCapabilitiesKHR capabilities{};
        check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice_, surface_, &capabilities),
              "Lecture des capacités de la surface");
        uint32_t count = 0;
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &count, nullptr),
              "Lecture des formats de surface");
        if (count == 0) throw std::runtime_error("Aucun format de surface disponible");
        std::vector<VkSurfaceFormatKHR> formats(count);
        check(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &count, formats.data()),
              "Lecture des formats de surface");
        VkSurfaceFormatKHR chosen = formats.front();
        // Certains pilotes laissent l'application choisir librement le format.
        if (formats.size() == 1 && chosen.format == VK_FORMAT_UNDEFINED) {
            chosen.format = VK_FORMAT_B8G8R8A8_SRGB;
        } else {
            for (const auto& format : formats) {
                if (format.format == VK_FORMAT_B8G8R8A8_SRGB &&
                    format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                    chosen = format;
                    break;
                }
            }
        }

        if (capabilities.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
            extent_ = capabilities.currentExtent;
        } else {
            int width = 0, height = 0;
            checkSDL(SDL_GetWindowSizeInPixels(window_, &width, &height), "Lecture de la taille");
            extent_.width = std::clamp(static_cast<uint32_t>(std::max(width, 1)),
                                       capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
            extent_.height = std::clamp(static_cast<uint32_t>(std::max(height, 1)),
                                        capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
        }
        uint32_t imageCount = capabilities.minImageCount + 1;
        if (capabilities.maxImageCount > 0) imageCount = std::min(imageCount, capabilities.maxImageCount);

        VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        for (auto candidate : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
                               VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                               VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
                               VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR}) {
            if (capabilities.supportedCompositeAlpha & candidate) { alpha = candidate; break; }
        }

        VkSwapchainCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        info.surface = surface_;
        info.minImageCount = imageCount;
        info.imageFormat = chosen.format;
        info.imageColorSpace = chosen.colorSpace;
        info.imageExtent = extent_;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        uint32_t indices[] = {*families_.graphics, *families_.present};
        if (indices[0] != indices[1]) {
            info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
            info.queueFamilyIndexCount = 2;
            info.pQueueFamilyIndices = indices;
        } else {
            info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        }
        info.preTransform = capabilities.currentTransform;
        info.compositeAlpha = alpha;
        // FIFO est garanti par Vulkan et limite le rendu à la fréquence de présentation.
        info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        info.clipped = VK_TRUE;
        check(vkCreateSwapchainKHR(device_, &info, nullptr, &swapchain_), "Création de la swapchain");

        check(vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, nullptr),
              "Lecture des images de la swapchain");
        std::vector<VkImage> images(imageCount);
        check(vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, images.data()),
              "Lecture des images de la swapchain");
        imageViews_.reserve(imageCount);
        for (VkImage image : images) {
            VkImageViewCreateInfo view{};
            view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view.image = image;
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.format = chosen.format;
            view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            VkImageView handle = VK_NULL_HANDLE;
            check(vkCreateImageView(device_, &view, nullptr, &handle), "Création d'une image view");
            imageViews_.push_back(handle);
        }

        createDepthImage();
        VkAttachmentDescription attachments[2]{};
        attachments[0].format = chosen.format;
        attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        attachments[1].format = depthFormat_;
        attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depth{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color;
        subpass.pDepthStencilAttachment = &depth;
        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dependency.dstStageMask = dependency.srcStageMask;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo renderPass{};
        renderPass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        renderPass.attachmentCount = 2;
        renderPass.pAttachments = attachments;
        renderPass.subpassCount = 1;
        renderPass.pSubpasses = &subpass;
        renderPass.dependencyCount = 1;
        renderPass.pDependencies = &dependency;
        check(vkCreateRenderPass(device_, &renderPass, nullptr, &renderPass_),
              "Création du render pass");

        framebuffers_.reserve(imageViews_.size());
        renderFinished_.reserve(imageViews_.size());
        for (VkImageView view : imageViews_) {
            VkImageView attachmentsForFramebuffer[] = {view, depthView_};
            VkFramebufferCreateInfo framebuffer{};
            framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer.renderPass = renderPass_;
            framebuffer.attachmentCount = 2;
            framebuffer.pAttachments = attachmentsForFramebuffer;
            framebuffer.width = extent_.width;
            framebuffer.height = extent_.height;
            framebuffer.layers = 1;
            VkFramebuffer handle = VK_NULL_HANDLE;
            check(vkCreateFramebuffer(device_, &framebuffer, nullptr, &handle),
                  "Création d'un framebuffer");
            framebuffers_.push_back(handle);

            // Un sémaphore par image évite de le réutiliser avant la fin
            // de l'attente de présentation associée à cette image.
            VkSemaphoreCreateInfo semaphore{};
            semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            VkSemaphore finished = VK_NULL_HANDLE;
            check(vkCreateSemaphore(device_, &semaphore, nullptr, &finished),
                  "Création d'un sémaphore de présentation");
            renderFinished_.push_back(finished);
        }
        createVolumePass();
        createPipeline();
    }

    void destroySwapchain() {
        if (volumePipeline_) vkDestroyPipeline(device_, volumePipeline_, nullptr);
        volumePipeline_ = VK_NULL_HANDLE;
        destroyVolumeTargets();
        if (volumeRenderPass_) vkDestroyRenderPass(device_, volumeRenderPass_, nullptr);
        volumeRenderPass_ = VK_NULL_HANDLE;
        if (atmospherePipeline_) vkDestroyPipeline(device_, atmospherePipeline_, nullptr);
        atmospherePipeline_ = VK_NULL_HANDLE;
        if (shadowPipeline_) vkDestroyPipeline(device_, shadowPipeline_, nullptr);
        shadowPipeline_ = VK_NULL_HANDLE;
        if (wirePipeline_) vkDestroyPipeline(device_, wirePipeline_, nullptr);
        wirePipeline_ = VK_NULL_HANDLE;
        if (pipeline_) vkDestroyPipeline(device_, pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
        if (pipelineLayout_) vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
        pipelineLayout_ = VK_NULL_HANDLE;
        for (VkSemaphore semaphore : renderFinished_) vkDestroySemaphore(device_, semaphore, nullptr);
        renderFinished_.clear();
        for (VkFramebuffer framebuffer : framebuffers_) vkDestroyFramebuffer(device_, framebuffer, nullptr);
        framebuffers_.clear();
        if (depthView_) vkDestroyImageView(device_, depthView_, nullptr);
        depthView_ = VK_NULL_HANDLE;
        if (depthImage_) vkDestroyImage(device_, depthImage_, nullptr);
        depthImage_ = VK_NULL_HANDLE;
        if (depthMemory_) vkFreeMemory(device_, depthMemory_, nullptr);
        depthMemory_ = VK_NULL_HANDLE;
        depthFormat_ = VK_FORMAT_UNDEFINED;
        if (renderPass_) vkDestroyRenderPass(device_, renderPass_, nullptr);
        renderPass_ = VK_NULL_HANDLE;
        for (VkImageView view : imageViews_) vkDestroyImageView(device_, view, nullptr);
        imageViews_.clear();
        if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }

    void recreateSwapchain() {
        check(vkDeviceWaitIdle(device_), "Attente avant reconstruction de la swapchain");
        if (imguiVulkanInitialized_) {
            ImGui_ImplVulkan_Shutdown();
            imguiVulkanInitialized_ = false;
        }
        destroySwapchain();
        createSwapchain();
        initImGuiVulkan();
        framebufferResized_ = false;
    }

    bool drawFrame() {
        // Une seule image en vol simplifie le squelette ; la fence protège la
        // réutilisation du command buffer et du sémaphore d'acquisition.
        check(vkWaitForFences(device_, 1, &frameFence_, VK_TRUE, UINT64_MAX),
              "Attente de la fence");
        uint32_t imageIndex = 0;
        VkResult result = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX,
                                                 imageAvailable_, VK_NULL_HANDLE, &imageIndex);
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            framebufferResized_ = true;
            return false;
        }
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) check(result, "Acquisition d'image");
        const bool suboptimal = result == VK_SUBOPTIMAL_KHR;

        prepareFrame();
        check(vkResetCommandBuffer(commandBuffer_, 0), "Réinitialisation du command buffer");
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        check(vkBeginCommandBuffer(commandBuffer_, &begin), "Début du command buffer");
        VkClearValue shadowClear{};
        shadowClear.depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo shadowRender{};
        shadowRender.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        shadowRender.renderPass = shadowRenderPass_;
        shadowRender.framebuffer = shadowFramebuffer_;
        shadowRender.renderArea = {{0, 0}, {shadowResolution_, shadowResolution_}};
        shadowRender.clearValueCount = 1;
        shadowRender.pClearValues = &shadowClear;
        vkCmdBeginRenderPass(commandBuffer_, &shadowRender, VK_SUBPASS_CONTENTS_INLINE);
        if (shadows_ && shadowStrength_ > 0.0f && !wireframe_ && shadowInstanceCount_ != 0) {
            VkViewport shadowViewport{0.0f, 0.0f, static_cast<float>(shadowResolution_),
                                      static_cast<float>(shadowResolution_), 0.0f, 1.0f};
            VkRect2D shadowScissor{{0, 0}, {shadowResolution_, shadowResolution_}};
            vkCmdSetViewport(commandBuffer_, 0, 1, &shadowViewport);
            vkCmdSetScissor(commandBuffer_, 0, 1, &shadowScissor);
            vkCmdBindPipeline(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline_);
            const VkDeviceSize shadowOffsets[] = {0, 0};
            VkBuffer shadowBuffers[] = {gridBuffer_.handle, shadowInstanceBuffer_.handle};
            vkCmdBindVertexBuffers(commandBuffer_, 0, 2, shadowBuffers, shadowOffsets);
            vkCmdBindIndexBuffer(commandBuffer_, triangleBuffer_.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdBindDescriptorSets(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                                    0, 1, &shapeDescriptorSet_, 0, nullptr);
            ShaderParameters shadowParameters = shaderParameters_;
            shadowParameters.viewProjection = shadowMatrix_;
            vkCmdPushConstants(commandBuffer_, pipelineLayout_,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                               0, sizeof(shadowParameters), &shadowParameters);
            vkCmdDrawIndexed(commandBuffer_, triangleIndexCount_, shadowInstanceCount_, 0, 0, 0);
        }
        vkCmdEndRenderPass(commandBuffer_);
        VkClearValue volumeClear[2]{};
        volumeClear[1].color = {{1, 1, 1, 0}};
        VkRenderPassBeginInfo volumeRender{};
        volumeRender.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        volumeRender.renderPass = volumeRenderPass_;
        volumeRender.framebuffer = volumeFramebuffer_;
        volumeRender.renderArea = {{0, 0}, volumeExtent_};
        volumeRender.clearValueCount = 2;
        volumeRender.pClearValues = volumeClear;
        vkCmdBeginRenderPass(commandBuffer_, &volumeRender, VK_SUBPASS_CONTENTS_INLINE);
        if (volumeActive_) {
            VkViewport volumeViewport{0, 0, float(volumeExtent_.width), float(volumeExtent_.height), 0, 1};
            VkRect2D volumeScissor{{0, 0}, volumeExtent_};
            vkCmdSetViewport(commandBuffer_, 0, 1, &volumeViewport);
            vkCmdSetScissor(commandBuffer_, 0, 1, &volumeScissor);
            vkCmdBindPipeline(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, volumePipeline_);
            vkCmdBindDescriptorSets(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                                    0, 1, &shapeDescriptorSet_, 0, nullptr);
            vkCmdPushConstants(commandBuffer_, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                               0, sizeof(shaderParameters_), &shaderParameters_);
            vkCmdDraw(commandBuffer_, 3, 1, 0, 0);
        }
        vkCmdEndRenderPass(commandBuffer_);
        VkClearValue clear[2]{};
        clear[0].color = {{0.0f, 0.0f, 0.0f, 1.0f}};
        clear[1].depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo render{};
        render.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        render.renderPass = renderPass_;
        render.framebuffer = framebuffers_[imageIndex];
        render.renderArea = {{0, 0}, extent_};
        render.clearValueCount = 2;
        render.pClearValues = clear;
        vkCmdBeginRenderPass(commandBuffer_, &render, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport viewport{0.0f, 0.0f, static_cast<float>(extent_.width),
                            static_cast<float>(extent_.height), 0.0f, 1.0f};
        VkRect2D scissor{{0, 0}, extent_};
        vkCmdSetViewport(commandBuffer_, 0, 1, &viewport);
        vkCmdSetScissor(commandBuffer_, 0, 1, &scissor);
        vkCmdBindPipeline(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, atmospherePipeline_);
        vkCmdBindDescriptorSets(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                                0, 1, &shapeDescriptorSet_, 0, nullptr);
        vkCmdPushConstants(commandBuffer_, pipelineLayout_,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof(shaderParameters_), &shaderParameters_);
        vkCmdDraw(commandBuffer_, 3, 1, 0, 0);
        vkCmdBindPipeline(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          wireframe_ ? wirePipeline_ : pipeline_);
        const VkDeviceSize offsets[] = {0, 0};
        VkBuffer vertexBuffers[] = {gridBuffer_.handle, instanceBuffer_.handle};
        if (instanceCount_ != 0) {
            vkCmdBindVertexBuffers(commandBuffer_, 0, 2, vertexBuffers, offsets);
            vkCmdBindIndexBuffer(commandBuffer_, wireframe_ ? lineBuffer_.handle : triangleBuffer_.handle,
                                 0, VK_INDEX_TYPE_UINT32);
            vkCmdBindDescriptorSets(commandBuffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_,
                                    0, 1, &shapeDescriptorSet_, 0, nullptr);
            vkCmdPushConstants(commandBuffer_, pipelineLayout_,
                               VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                               0, sizeof(shaderParameters_), &shaderParameters_);
            vkCmdDrawIndexed(commandBuffer_, wireframe_ ? lineIndexCount_ : triangleIndexCount_,
                             instanceCount_, 0, 0, 0);
        }
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), commandBuffer_);
        vkCmdEndRenderPass(commandBuffer_);
        check(vkEndCommandBuffer(commandBuffer_), "Fin du command buffer");

        const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &imageAvailable_;
        submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commandBuffer_;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &renderFinished_[imageIndex];
        check(vkResetFences(device_, 1, &frameFence_), "Réinitialisation de la fence");
        check(vkQueueSubmit(graphicsQueue_, 1, &submit, frameFence_), "Soumission du rendu");

        VkPresentInfoKHR present{};
        present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &renderFinished_[imageIndex];
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain_;
        present.pImageIndices = &imageIndex;
        result = vkQueuePresentKHR(presentQueue_, &present);
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR || suboptimal) {
            if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR &&
                result != VK_ERROR_OUT_OF_DATE_KHR) check(result, "Présentation");
            framebufferResized_ = true;
        } else {
            check(result, "Présentation");
        }
        return result != VK_ERROR_OUT_OF_DATE_KHR;
    }

    bool sdlInitialized_ = false;
    SDL_Window* window_ = nullptr;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    QueueFamilies families_;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue graphicsQueue_ = VK_NULL_HANDLE;
    VkQueue presentQueue_ = VK_NULL_HANDLE;
    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    VkCommandBuffer commandBuffer_ = VK_NULL_HANDLE;
    VkSemaphore imageAvailable_ = VK_NULL_HANDLE;
    VkFence frameFence_ = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkExtent2D extent_{};
    std::vector<VkImageView> imageViews_;
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkFormat depthFormat_ = VK_FORMAT_UNDEFINED;
    VkImage depthImage_ = VK_NULL_HANDLE;
    VkDeviceMemory depthMemory_ = VK_NULL_HANDLE;
    VkImageView depthView_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkPipeline wirePipeline_ = VK_NULL_HANDLE;
    VkPipeline shadowPipeline_ = VK_NULL_HANDLE;
    VkPipeline atmospherePipeline_ = VK_NULL_HANDLE;
    VkRenderPass volumeRenderPass_ = VK_NULL_HANDLE;
    VkFramebuffer volumeFramebuffer_ = VK_NULL_HANDLE;
    VkPipeline volumePipeline_ = VK_NULL_HANDLE;
    VkExtent2D volumeExtent_{};
    Texture volumeRadiance_;
    Texture volumeTransmittance_;
    bool volumeActive_ = false;
    static constexpr uint32_t shadowResolution_ = 2048;
    VkImage shadowImage_ = VK_NULL_HANDLE;
    VkDeviceMemory shadowMemory_ = VK_NULL_HANDLE;
    VkImageView shadowView_ = VK_NULL_HANDLE;
    VkSampler shadowSampler_ = VK_NULL_HANDLE;
    VkRenderPass shadowRenderPass_ = VK_NULL_HANDLE;
    VkFramebuffer shadowFramebuffer_ = VK_NULL_HANDLE;
    VkImage waterImage_ = VK_NULL_HANDLE;
    VkDeviceMemory waterMemory_ = VK_NULL_HANDLE;
    VkImageView waterView_ = VK_NULL_HANDLE;
    VkSampler waterSampler_ = VK_NULL_HANDLE;
    Buffer waterUploadBuffer_;
    VkDescriptorSetLayout shapeDescriptorLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool shapeDescriptorPool_ = VK_NULL_HANDLE;
    VkDescriptorSet shapeDescriptorSet_ = VK_NULL_HANDLE;
    Buffer shapeBuffer_;
    Buffer geomorphBuffer_;
    Buffer environmentBuffer_;
    Texture cloudTexture_;
    Texture orbitalTexture_;
    planet_preset::Settings environmentSettings_;
    int environmentDebug_ = 0;
    int environmentLayer_ = -1;
    bool orbitalReady_ = false;
    bool normalCompute_ = false;
    VkPipeline normalPipeline_ = VK_NULL_HANDLE;
    VkPipelineLayout normalPipelineLayout_ = VK_NULL_HANDLE;
    Buffer gridBuffer_;
    Buffer instanceBuffer_;
    Buffer shadowInstanceBuffer_;
    Buffer triangleBuffer_;
    Buffer lineBuffer_;
    uint32_t instanceCount_ = 0;
    uint32_t shadowInstanceCount_ = 0;
    uint32_t triangleIndexCount_ = 0;
    uint32_t lineIndexCount_ = 0;
    std::vector<terrain::Instance> allInstances_;
    std::vector<terrain::Instance> shadowAllInstances_;
    glm::mat4 shadowMatrix_{1.0f};
    glm::mat4 lastShadowMatrix_{0.0f};
    float lastShadowSkirt_ = 0;
    bool shadowVisibilityBuilt_ = false;
    glm::mat4 lastCullingMatrix_{0.0f};
    double lastCullingRadius_ = 0;
    float lastCullingElevation_ = 0;
    float lastCullingSkirt_ = 0;
    bool frustumCulling_ = true;
    bool lastFrustumCulling_ = false;
    bool visibilityBuilt_ = false;
    std::filesystem::path presetDirectory_;
    std::vector<std::string> presetNames_;
    char presetName_[49] = "planete";
    std::string presetStatus_;
    bool presetListed_ = false;
    bool presetError_ = false;
    bool overwritePreset_ = false;
    ShaderParameters shaderParameters_;
    int gridResolution_ = 12;
    int uploadedGridResolution_ = 0;
    bool wireframe_ = false;
    bool lodColors_ = false;
    float elevation_ = 60.0f;
    float frequency_ = 3.25f;
    float seed_ = 1.37f;
    int octaves_ = 9;
    float lacunarity_ = 2.0f;
    float persistence_ = 0.5f;
    float continentFrequency_ = 1.6f;
    float continentOffset_ = 0.0f;
    float coastFrequency_ = 12.0f;
    float coastStrength_ = 0.12f;
    int coastOctaves_ = 3;
    float oceanDepth_ = 0.65f;
    float detailStrength_ = 0.18f;
    float erosion_ = 1.5f;
    float continentStrength_ = 1.0f;
    float fineFrequency_ = 128.0f;
    float fineStrength_ = 0.035f;
    float finePersistence_ = 0.7f;
    int fineOctaves_ = 4;
    float fineLacunarity_ = 2.0f;
    float mountainFrequency_ = 12.0f;
    float mountainStrength_ = 0.45f;
    float mountainMaskFrequency_ = 2.3f;
    float mountainAbundance_ = (1.0f - 0.05f) / 2.25f;
    float mountainFalloff_ = 0.5f;
    bool geomorphEnabled_ = true;
    int geomorphResolution_ = 3;
    int geomorphStage_ = 3;
    bool geomorphDrainage_ = false;
    bool geomorphProvinces_ = false;
    geomorphology::Settings geomorphSettings_;
    geomorphology::Settings builtGeomorphSettings_;
    geomorphology::Terrain geomorphTerrain_;
    geomorphology::Generator geomorphGenerator_;
    struct GeomorphResult {
        geomorphology::Terrain terrain;
        geomorphology::Settings settings;
        double milliseconds;
        geomorphology::Generator::CacheStats cacheStats;
        std::vector<std::uint64_t> normals;
    };
    std::future<GeomorphResult> geomorphTask_;
    std::stop_source geomorphStop_;
    geomorphology::Settings geomorphTaskSettings_;
    std::optional<geomorphology::Settings> geomorphRequestedSettings_;
    double geomorphRequestTime_ = 0.0;
    geomorphology::Generator::CacheStats geomorphCacheStats_;
    double geomorphMilliseconds_ = 0.0;
    float geoFineStrength_ = .05f;
    float geoFineFrequency_ = 256.0f;
    float geoFineLacunarity_ = 2.0f;
    float geoFinePersistence_ = .5f;
    float geoFineErosion_ = .25f;
    int geoFineOctaves_ = 6;
    int mountainOctaves_ = 3;
    float mountainLacunarity_ = 2.0f;
    float mountainPersistence_ = 0.5f;
    float seaLevel_ = 0.0f;
    bool oceanEnabled_ = true;
    bool waterWaves_ = true;
    float waterWavelength_ = .16f;
    float waterNormalStrength_ = .7f;
    float waterSpeed_ = 1.0f;
    float waterDistance_ = 80.0f;
    float waterSpecular_ = 1.0f;
    float waterRoughness_ = .16f;
    bool biomesEnabled_ = true;
    float biomeTemperature_ = 0.0f;
    float biomeMoisture_ = 0.0f;
    float biomeLapse_ = 50.0f;
    float biomeFrequency_ = 5.0f;
    float biomeSnowTemperature_ = .34f;
    float biomeRockSlope_ = 40.0f;
    float biomeBeachWidth_ = .04f;
    float skirtDepth_ = 100.0f;
    float lightAzimuth_ = 35.0f;
    float lightElevation_ = 40.0f;
    float ambient_ = 0.35f;
    bool atmosphereEnabled_ = true;
    float atmosphereThickness_ = 0.08f;
    float atmosphereRayleigh_ = 1.0f;
    float atmosphereMie_ = 1.0f;
    float atmosphereAnisotropy_ = 0.76f;
    float atmosphereRayleighHeight_ = 0.25f;
    float atmosphereMieHeight_ = 0.1f;
    float atmosphereSun_ = 10.0f;
    bool shadows_ = true;
    float shadowStrength_ = 0.8f;
    float shadowBias_ = .000002f;
    glm::vec3 cameraPosition_{0.0f, 0.0f, 125000.0f};
    float yaw_ = -1.5707963f;
    float pitch_ = 0.0f;
    float speed_ = 3000.0f;
    bool adaptiveSpeed_ = true;
    bool groundCollision_ = true;
    float groundClearance_ = .016f;
    bool looking_ = false;
    planet::Config planetConfig_ = [] {
        planet::Config config;
        config.radius = 50000;
        config.min_depth = 4;
        config.max_depth = 12;
        config.max_leaves = 20000;
        config.split_threshold = 0.25;
        return config;
    }();
    planet::Config builtConfig_{};
    planet::Stats planetStats_{};
    double buildMilliseconds_ = 0;
    std::array<std::size_t, 25> levelCounts_{};
    std::array<float, 120> frameTimes_{};
    std::size_t frameTimeIndex_ = 0;
    bool freezeLod_ = false;
    bool hasPlanet_ = false;
    bool imguiContext_ = false;
    bool imguiSdlInitialized_ = false;
    bool imguiVulkanInitialized_ = false;
    std::vector<VkFramebuffer> framebuffers_;
    std::vector<VkSemaphore> renderFinished_;
    bool framebufferResized_ = false;
};

Options parseOptions(int argc, char** argv) {
    Options options;
    bool hasFrames = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--list-gpus" && !options.listGpus) {
            options.listGpus = true;
        } else if ((arg == "--gpu" && !options.gpu) || (arg == "--frames" && !hasFrames)) {
            if (++i == argc) throw std::runtime_error(std::string(arg) + " attend un nombre");
            const std::string_view value(argv[i]);
            uint64_t number = 0;
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (error != std::errc{} || end != value.data() + value.size() ||
                (arg == "--frames" && number == 0) ||
                (arg == "--gpu" && number > std::numeric_limits<std::size_t>::max())) {
                throw std::runtime_error(std::string(arg) + " attend un entier valide");
            }
            if (arg == "--frames") {
                options.frameLimit = number;
                hasFrames = true;
            } else {
                options.gpu = static_cast<std::size_t>(number);
            }
        } else {
            throw std::runtime_error("Utilisation : vulkan_starter [--gpu index] [--frames nombre_positif] [--list-gpus]");
        }
    }
    if (options.listGpus && (options.gpu || hasFrames)) {
        throw std::runtime_error("--list-gpus ne peut pas être combiné avec --gpu ou --frames");
    }
    return options;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const Options options = parseOptions(argc, argv);
        Application app;
        app.run(options);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Erreur : " << error.what() << '\n';
        return 1;
    }
}
