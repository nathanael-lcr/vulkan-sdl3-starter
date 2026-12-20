#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include "gpu_selection.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <optional>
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
        // initialize() peut échouer à n'importe quelle étape : chaque handle
        // est initialisé à null et libéré uniquement s'il a été créé.
        if (device_ != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(device_);
            destroySwapchain();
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
        while (running) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_EVENT_QUIT ||
                    (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)) {
                    running = false;
                } else if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                           event.type == SDL_EVENT_WINDOW_RESTORED) {
                    framebufferResized_ = true;
                }
            }
            if (!running) break;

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
        window_ = SDL_CreateWindow("Vulkan + SDL3", 1280, 720,
                                   SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
        checkSDL(window_ != nullptr, "Création de la fenêtre");
        createInstance();
        checkSDL(SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_),
                 "Création de la surface Vulkan");
        selectPhysicalDevice(options.gpu, options.listGpus);
        if (options.listGpus) return;
        createDevice();
        createCommandsAndSync();
        createSwapchain();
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
            const bool compatible = families.complete() && supportsSwapchain(devices[i]);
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

        // Un render pass suffit pour effacer et présenter, sans pipeline ni shader.
        VkAttachmentDescription attachment{};
        attachment.format = chosen.format;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color;
        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo renderPass{};
        renderPass.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        renderPass.attachmentCount = 1;
        renderPass.pAttachments = &attachment;
        renderPass.subpassCount = 1;
        renderPass.pSubpasses = &subpass;
        renderPass.dependencyCount = 1;
        renderPass.pDependencies = &dependency;
        check(vkCreateRenderPass(device_, &renderPass, nullptr, &renderPass_),
              "Création du render pass");

        framebuffers_.reserve(imageViews_.size());
        renderFinished_.reserve(imageViews_.size());
        for (VkImageView view : imageViews_) {
            VkFramebufferCreateInfo framebuffer{};
            framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebuffer.renderPass = renderPass_;
            framebuffer.attachmentCount = 1;
            framebuffer.pAttachments = &view;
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
    }

    void destroySwapchain() {
        for (VkSemaphore semaphore : renderFinished_) vkDestroySemaphore(device_, semaphore, nullptr);
        renderFinished_.clear();
        for (VkFramebuffer framebuffer : framebuffers_) vkDestroyFramebuffer(device_, framebuffer, nullptr);
        framebuffers_.clear();
        if (renderPass_) vkDestroyRenderPass(device_, renderPass_, nullptr);
        renderPass_ = VK_NULL_HANDLE;
        for (VkImageView view : imageViews_) vkDestroyImageView(device_, view, nullptr);
        imageViews_.clear();
        if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }

    void recreateSwapchain() {
        check(vkDeviceWaitIdle(device_), "Attente avant reconstruction de la swapchain");
        destroySwapchain();
        createSwapchain();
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

        check(vkResetCommandBuffer(commandBuffer_, 0), "Réinitialisation du command buffer");
        VkCommandBufferBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        check(vkBeginCommandBuffer(commandBuffer_, &begin), "Début du command buffer");
        VkClearValue clear{};
        clear.color = {{0.04f, 0.05f, 0.08f, 1.0f}};
        VkRenderPassBeginInfo render{};
        render.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        render.renderPass = renderPass_;
        render.framebuffer = framebuffers_[imageIndex];
        render.renderArea = {{0, 0}, extent_};
        render.clearValueCount = 1;
        render.pClearValues = &clear;
        vkCmdBeginRenderPass(commandBuffer_, &render, VK_SUBPASS_CONTENTS_INLINE);
        // Ajouter ici les commandes de dessin après avoir créé un pipeline.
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
