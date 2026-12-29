module;

#include "gfc/contracts.hpp"

// Designated initialisers for Vulkan structures (aggregates instead of constructors).
#define VULKAN_HPP_NO_CONSTRUCTORS
#include <vulkan/vulkan_raii.hpp>

/// The Vulkan renderer (GUI-007): instance, device, swapchain and the per-frame command buffer, with
/// Vulkan 1.3 dynamic rendering. Every Vulkan object is owned by a vk::raii handle, so nothing is
/// destroyed by hand. Satisfies gfc::ui::RenderBackend.
export module gfc.ui.vulkan;

import std;
import gfc.core;
import gfc.ui;

export namespace gfc::ui::vulkan {

/// Creates the window surface for an instance (supplied by the platform backend).
using SurfaceFactory = std::function<VkSurfaceKHR(VkInstance instance)>;

/// Options of the renderer.
struct RendererSpec
{
    std::string application_name{ "GenericFlowCreator" }; ///< Reported to the driver.
    bool validation{};                                    ///< Enable the Khronos validation layer if installed.
    bool vsync{ true };                                   ///< Wait for the display refresh (FIFO) instead of mailbox.
};

/// The raw handles a UI toolkit needs to render with this renderer (e.g. Dear ImGui's Vulkan backend).
struct NativeHandles
{
    VkInstance instance{};              ///< Instance.
    VkPhysicalDevice physical_device{}; ///< Physical device.
    VkDevice device{};                  ///< Logical device.
    std::uint32_t queue_family{};       ///< Graphics and present queue family.
    VkQueue queue{};                    ///< Graphics and present queue.
    VkFormat color_format{};            ///< Format of the swapchain images.
    std::uint32_t min_image_count{};    ///< Smallest swapchain image count.
    std::uint32_t image_count{};        ///< Actual swapchain image count.
    std::uint32_t api_version{};        ///< Vulkan API version of the instance.
};

/// Everything that is lost with a graphics device: instance, surface, device, swapchain and the per-frame objects.
/// Renderer replaces it as a whole.
class Graphics
{
public:
    static constexpr std::uint32_t API_VERSION = VK_API_VERSION_1_3; ///< Needed for dynamic rendering.
    static constexpr std::size_t FRAMES_IN_FLIGHT = 2;               ///< Frames the CPU may record ahead.
    static constexpr std::uint32_t DOUBLE_BUFFERING = 2;             ///< Images shown and drawn at the same time.

    /// @brief Creates instance, device and swapchain.
    /// @param[in] extensions      the instance extensions the platform needs for presenting.
    /// @param[in] create_surface  creates the window surface.
    /// @param[in] framebuffer     the current framebuffer size; empty for a minimised window, which gets its
    ///                            swapchain with the first frame.
    /// @param[in] spec            options.
    /// @throws vk::SystemError or std::runtime_error if no suitable device exists.
    Graphics(std::span<const char * const> extensions,
             const SurfaceFactory & create_surface,
             Extent framebuffer,
             const RendererSpec & spec) :
        _spec(spec),
        _instance(createInstance(_context, extensions, spec)),
        _surface(_instance, create_surface(*_instance)),
        _physical_device(pickPhysicalDevice(_instance, _surface)),
        _queue_family(findQueueFamily(_physical_device, _surface).value()),
        _device(createDevice(_physical_device, _queue_family)),
        _queue(_device, _queue_family, 0)
    {
        _frames.reserve(FRAMES_IN_FLIGHT);
        for (std::size_t index = 0; index < FRAMES_IN_FLIGHT; ++index)
        {
            vk::raii::CommandPool pool{ _device,
                                        {
                                            .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
                                            .queueFamilyIndex = _queue_family,
                                        } };
            vk::raii::CommandBuffers buffers{
                _device,
                { .commandPool = *pool, .level = vk::CommandBufferLevel::ePrimary, .commandBufferCount = 1 }
            };
            _frames.push_back({
                .pool = std::move(pool),
                .commands = std::move(buffers.front()),
                .image_available = vk::raii::Semaphore{ _device, vk::SemaphoreCreateInfo{} },
                .in_flight = vk::raii::Fence{ _device, { .flags = vk::FenceCreateFlagBits::eSignaled } },
            });
        }
        static_cast<void>(readSurface());
        if (!framebuffer.empty())
        {
            recreateSwapchain(framebuffer);
        }
        log::info("Vulkan renderer on '{}' ({} swapchain images)", deviceName(), _image_count);
    }

    Graphics(const Graphics &) = delete ("GPU objects have one owner");
    Graphics(Graphics &&) = delete ("created in place by the renderer and never moved");
    Graphics & operator=(const Graphics &) = delete ("GPU objects have one owner");
    Graphics & operator=(Graphics &&) = delete ("created in place by the renderer and never moved");

    /// @brief Waits until the GPU is idle, then releases everything (in reverse member order).
    ~Graphics()
    {
        waitIdle();
    }

    /// @brief Starts a frame: acquires a swapchain image and begins rendering into it with a clear.
    /// @param[in] framebuffer  the current framebuffer size.
    /// @param[in] clear        the clear colour.
    /// @return false if nothing can be drawn now (minimised window or the swapchain is being recreated).
    [[nodiscard]] bool beginFrame(Extent framebuffer, Color clear)
    {
        if (framebuffer.empty())
        {
            return false;
        }
        if (_swapchain_stale || std::cmp_not_equal(framebuffer.width, _extent.width)
            || std::cmp_not_equal(framebuffer.height, _extent.height))
        {
            recreateSwapchain(framebuffer);
        }
        if (!acquireImage())
        {
            return false;
        }
        startRecording(clear);
        return true;
    }

    /// @brief Ends the frame: submits the recorded commands and presents the image.
    void endFrame() GFC_PRE(_recording)
    {
        Frame & frame = _frames.at(_frame_index);
        frame.commands.endRendering();
        transition(frame.commands, vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::ePresentSrcKHR);
        frame.commands.end();
        submitFrame();
        present();
        _recording = false;
        _frame_index = (_frame_index + 1) % FRAMES_IN_FLIGHT; // the frame slots are used round-robin
    }

    /// @brief Submits the recorded commands of the current frame slot: they wait for the acquired image and
    /// signal that rendering finished.
    void submitFrame()
    {
        const auto & frame = _frames.at(_frame_index);
        const vk::SemaphoreSubmitInfo wait{
            .semaphore = *frame.image_available,
            .stageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        };
        const vk::CommandBufferSubmitInfo commands{ .commandBuffer = *frame.commands };
        const vk::SemaphoreSubmitInfo signal{
            .semaphore = *_render_finished.at(_image_index),
            .stageMask = vk::PipelineStageFlagBits2::eAllCommands,
        };
        _queue.submit2(
            vk::SubmitInfo2{
                .waitSemaphoreInfoCount = 1,
                .pWaitSemaphoreInfos = &wait,
                .commandBufferInfoCount = 1,
                .pCommandBufferInfos = &commands,
                .signalSemaphoreInfoCount = 1,
                .pSignalSemaphoreInfos = &signal,
            },
            *frame.in_flight);
    }

    /// @brief Presents the rendered image once rendering finished; marks the swapchain for recreation if
    /// it no longer fits the window.
    void present()
    {
        const vk::Semaphore finished = *_render_finished.at(_image_index);
        const vk::SwapchainKHR swapchain = *_swapchain;
        try
        {
            const vk::Result result = _queue.presentKHR({
                .waitSemaphoreCount = 1,
                .pWaitSemaphores = &finished,
                .swapchainCount = 1,
                .pSwapchains = &swapchain,
                .pImageIndices = &_image_index,
            });
            _swapchain_stale = _swapchain_stale || result == vk::Result::eSuboptimalKHR;
        }
        catch (const vk::OutOfDateKHRError &)
        {
            _swapchain_stale = true;
        }
    }

    /// @brief Waits until the GPU has finished all submitted work. Destructors call it, so it reports no error: a
    /// lost device finishes nothing any more, and its objects may be destroyed at once.
    void waitIdle() noexcept
    {
        static_cast<void>(_device.getDispatcher()->vkDeviceWaitIdle(*_device)); // vk::raii would throw
    }

    /// @brief The command buffer of the frame being recorded.
    /// @return the command buffer; valid between beginFrame and endFrame.
    [[nodiscard]] VkCommandBuffer commandBuffer() const GFC_PRE(_recording)
    {
        return *_frames.at(_frame_index).commands;
    }

    /// @brief The raw handles for a UI toolkit.
    /// @return instance, device, queue and swapchain properties.
    [[nodiscard]] NativeHandles handles() const
    {
        return {
            .instance = *_instance,
            .physical_device = *_physical_device,
            .device = *_device,
            .queue_family = _queue_family,
            .queue = *_queue,
            .color_format = static_cast<VkFormat>(_format.format),
            .min_image_count = _min_image_count,
            .image_count = _image_count,
            .api_version = API_VERSION,
        };
    }

    /// @brief The name of the GPU.
    /// @return the device name reported by the driver.
    [[nodiscard]] std::string deviceName() const
    {
        return std::string{ _physical_device.getProperties().deviceName.data() };
    }

private:
    /// Per-frame objects.
    struct Frame
    {
        vk::raii::CommandPool pool;          ///< Command pool of the frame.
        vk::raii::CommandBuffer commands;    ///< Command buffer of the frame.
        vk::raii::Semaphore image_available; ///< Signalled when the swapchain image can be drawn.
        vk::raii::Fence in_flight;           ///< Signalled when the GPU finished the frame.
    };

    /// @brief Waits for the current frame slot and acquires the next swapchain image.
    /// @return false if the swapchain is out of date (it is recreated with the next frame).
    [[nodiscard]] bool acquireImage()
    {
        Frame & frame = _frames.at(_frame_index);
        static_cast<void>(_device.waitForFences(*frame.in_flight, vk::True, std::numeric_limits<std::uint64_t>::max()));
        try
        {
            const auto [result, image] = _swapchain.acquireNextImage(std::numeric_limits<std::uint64_t>::max(), *frame.image_available);
            _swapchain_stale = result == vk::Result::eSuboptimalKHR;
            _image_index = image;
        }
        catch (const vk::OutOfDateKHRError &)
        {
            _swapchain_stale = true;
            return false;
        }
        _device.resetFences(*frame.in_flight); // only now: an early return must leave the fence signalled
        return true;
    }

    /// @brief Begins the command buffer and dynamic rendering into the acquired image, cleared to a colour.
    /// @param[in] clear  the clear colour.
    void startRecording(Color clear)
    {
        const vk::raii::CommandBuffer & commands = _frames.at(_frame_index).commands;
        commands.reset();
        commands.begin({ .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit });
        transition(commands, vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal);
        constexpr float OPAQUE = 1.0F;
        const std::array channels{
            Color::normalized(clear.r),
            Color::normalized(clear.g),
            Color::normalized(clear.b),
            OPAQUE,
        };
        const vk::ClearColorValue clear_colour{ .float32 = channels };
        const vk::RenderingAttachmentInfo attachment{
            .imageView = *_image_views.at(_image_index),
            .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
            .loadOp = vk::AttachmentLoadOp::eClear,
            .storeOp = vk::AttachmentStoreOp::eStore,
            .clearValue = { .color = clear_colour },
        };
        commands.beginRendering({
            .renderArea = { .offset = {}, .extent = _extent },
            .layerCount = 1,
            .colorAttachmentCount = 1,
            .pColorAttachments = &attachment,
        });
        _recording = true;
    }

    /// @brief Creates the instance with the platform's extensions and, if requested, validation.
    /// @param[in] context     the loader context.
    /// @param[in] extensions  the instance extensions.
    /// @param[in] spec        options.
    /// @return the instance.
    [[nodiscard]] static vk::raii::Instance
        createInstance(const vk::raii::Context & context, std::span<const char * const> extensions, const RendererSpec & spec)
    {
        constexpr const char * VALIDATION_LAYER = "VK_LAYER_KHRONOS_validation";
        std::vector<const char *> layers;
        if (spec.validation)
        {
            const auto available = context.enumerateInstanceLayerProperties();
            const auto is_validation_layer = [](const vk::LayerProperties & layer)
            {
                return std::string_view{ layer.layerName.data() } == VALIDATION_LAYER;
            };
            if (std::ranges::any_of(available, is_validation_layer))
            {
                layers.push_back(VALIDATION_LAYER);
                log::info("Vulkan validation layer enabled");
            }
            else
            {
                log::warn("Vulkan validation requested, but {} is not installed", VALIDATION_LAYER);
            }
        }
        // Drivers that offer only a part of Vulkan, such as MoltenVK on macOS, are hidden unless asked for.
        std::vector<const char *> enabled{ std::from_range, extensions };
        const bool portability = offers(context.enumerateInstanceExtensionProperties(), vk::KHRPortabilityEnumerationExtensionName);
        if (portability)
        {
            enabled.push_back(vk::KHRPortabilityEnumerationExtensionName);
        }
        const vk::ApplicationInfo application{
            .pApplicationName = spec.application_name.c_str(),
            .applicationVersion = 1,
            .pEngineName = "gfc.ui",
            .engineVersion = 1,
            .apiVersion = API_VERSION,
        };
        return { context,
                 {
                     .flags = portability ? vk::InstanceCreateFlagBits::eEnumeratePortabilityKHR : vk::InstanceCreateFlags{},
                     .pApplicationInfo = &application,
                     .enabledLayerCount = static_cast<std::uint32_t>(layers.size()),
                     .ppEnabledLayerNames = layers.data(),
                     .enabledExtensionCount = static_cast<std::uint32_t>(enabled.size()),
                     .ppEnabledExtensionNames = enabled.data(),
                 } };
    }

    /// @brief Looks for an extension.
    /// @param[in] available  the extensions of the loader or of a GPU.
    /// @param[in] name       the name of the extension.
    /// @return true if the extension is available.
    [[nodiscard]] static bool offers(const std::vector<vk::ExtensionProperties> & available, std::string_view name)
    {
        const auto has_name = [name](const vk::ExtensionProperties & extension)
        {
            return std::string_view{ extension.extensionName.data() } == name;
        };
        return std::ranges::any_of(available, has_name);
    }

    /// @brief Finds a queue family that can draw and present to the surface.
    /// @param[in] device   the physical device.
    /// @param[in] surface  the surface.
    /// @return the family index, or std::nullopt.
    [[nodiscard]] static std::optional<std::uint32_t> findQueueFamily(const vk::raii::PhysicalDevice & device,
                                                                      const vk::raii::SurfaceKHR & surface)
    {
        for (const auto & [index, family] : std::views::enumerate(device.getQueueFamilyProperties()))
        {
            const auto family_index = static_cast<std::uint32_t>(index);
            if ((family.queueFlags & vk::QueueFlagBits::eGraphics) && device.getSurfaceSupportKHR(family_index, *surface) == vk::True)
            {
                return family_index;
            }
        }
        return std::nullopt;
    }

    /// @brief Tells whether a GPU can create swapchains.
    /// @param[in] device  the GPU.
    /// @return true if it offers VK_KHR_swapchain.
    [[nodiscard]] static bool supportsSwapchain(const vk::raii::PhysicalDevice & device)
    {
        return offers(device.enumerateDeviceExtensionProperties(), vk::KHRSwapchainExtensionName);
    }

    /// @brief Tells whether a GPU has everything the renderer needs.
    /// @param[in] device   the GPU.
    /// @param[in] surface  the window surface.
    /// @return true for Vulkan 1.3 with dynamic rendering, synchronization2, swapchains and a present queue.
    [[nodiscard]] static bool isSuitable(const vk::raii::PhysicalDevice & device, const vk::raii::SurfaceKHR & surface)
    {
        const auto features = device.getFeatures2<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan13Features>();
        const auto & vulkan13 = features.get<vk::PhysicalDeviceVulkan13Features>();
        return device.getProperties().apiVersion >= API_VERSION && vulkan13.dynamicRendering == vk::True
               && vulkan13.synchronization2 == vk::True && supportsSwapchain(device) && findQueueFamily(device, surface).has_value();
    }

    /// How well a GPU suits the renderer, from worst to best; ratings compare in this order.
    enum class GpuRating : std::uint8_t
    {
        UNSUITABLE, ///< Lacks Vulkan 1.3 features, a swapchain or a queue that presents to the window.
        OTHER,      ///< Virtual GPUs and software renderers (e.g. llvmpipe): the last resort.
        INTEGRATED, ///< Shares memory with the CPU.
        DISCRETE,   ///< A dedicated GPU: the fastest.
    };

    /// @brief Rates a GPU: discrete before integrated before everything else.
    /// @param[in] device   the GPU.
    /// @param[in] surface  the window surface.
    /// @return the rating; UNSUITABLE if the GPU cannot run the renderer.
    [[nodiscard]] static GpuRating rate(const vk::raii::PhysicalDevice & device, const vk::raii::SurfaceKHR & surface)
    {
        if (!isSuitable(device, surface))
        {
            return GpuRating::UNSUITABLE;
        }
        switch (device.getProperties().deviceType)
        {
        case vk::PhysicalDeviceType::eDiscreteGpu:
            return GpuRating::DISCRETE;
        case vk::PhysicalDeviceType::eIntegratedGpu:
            return GpuRating::INTEGRATED;
        case vk::PhysicalDeviceType::eVirtualGpu:
        case vk::PhysicalDeviceType::eCpu:
        case vk::PhysicalDeviceType::eOther:
            return GpuRating::OTHER;
        }
        return GpuRating::OTHER; // device types added by later Vulkan versions
    }

    /// @brief Picks the best GPU with Vulkan 1.3, dynamic rendering, a swapchain and a suitable queue.
    /// @param[in] instance  the instance.
    /// @param[in] surface   the window surface.
    /// @return the physical device with the best GpuRating.
    /// @throws std::runtime_error if no device is suitable.
    [[nodiscard]] static vk::raii::PhysicalDevice pickPhysicalDevice(const vk::raii::Instance & instance,
                                                                     const vk::raii::SurfaceKHR & surface)
    {
        vk::raii::PhysicalDevices devices{ instance };
        const auto rating = [&surface](const vk::raii::PhysicalDevice & device)
        {
            return rate(device, surface);
        };
        const auto best = std::ranges::max_element(devices, {}, rating);
        if (best == devices.end() || rating(*best) == GpuRating::UNSUITABLE)
        {
            throw std::runtime_error{ "no graphics device supports Vulkan 1.3 with dynamic rendering for this window: "
                                      "update the graphics driver" };
        }
        return std::move(*best);
    }

    /// @brief Creates the logical device with dynamic rendering and synchronization2.
    /// @param[in] physical_device  the GPU.
    /// @param[in] queue_family     the queue family.
    /// @return the device.
    [[nodiscard]] static vk::raii::Device createDevice(const vk::raii::PhysicalDevice & physical_device, std::uint32_t queue_family)
    {
        const float priority = 1.0F;
        const vk::DeviceQueueCreateInfo queue{ .queueFamilyIndex = queue_family, .queueCount = 1, .pQueuePriorities = &priority };
        const vk::StructureChain<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan13Features> features{
            vk::PhysicalDeviceFeatures2{},
            vk::PhysicalDeviceVulkan13Features{ .synchronization2 = vk::True, .dynamicRendering = vk::True },
        };
        std::vector<const char *> extensions{ vk::KHRSwapchainExtensionName };
        // A driver that offers only a part of Vulkan has this extension, and then it must be enabled.
        constexpr const char * PORTABILITY_SUBSET = "VK_KHR_portability_subset"; // its constant is in vulkan_beta.h
        if (offers(physical_device.enumerateDeviceExtensionProperties(), PORTABILITY_SUBSET))
        {
            extensions.push_back(PORTABILITY_SUBSET);
        }
        return { physical_device,
                 {
                     .pNext = &features.get<vk::PhysicalDeviceFeatures2>(),
                     .queueCreateInfoCount = 1,
                     .pQueueCreateInfos = &queue,
                     .enabledExtensionCount = static_cast<std::uint32_t>(extensions.size()),
                     .ppEnabledExtensionNames = extensions.data(),
                 } };
    }

    /// @brief Chooses the swapchain format: 8-bit UNORM, because Dear ImGui's and the palette's colours are
    /// already sRGB-encoded (an SRGB format would brighten them a second time).
    /// @return the surface format.
    [[nodiscard]] vk::SurfaceFormatKHR chooseFormat() const
    {
        const auto formats = _physical_device.getSurfaceFormatsKHR(*_surface);
        const auto is_preferred = [](const vk::SurfaceFormatKHR & format)
        {
            const bool eight_bit_rgba = format.format == vk::Format::eB8G8R8A8Unorm || format.format == vk::Format::eR8G8B8A8Unorm;
            return eight_bit_rgba && format.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear;
        };
        const auto preferred = std::ranges::find_if(formats, is_preferred);
        return preferred != formats.end() ? *preferred : formats.at(0);
    }

    /// @brief Chooses the present mode: FIFO (vsync, always available) or mailbox if vsync is off.
    /// @return the present mode.
    [[nodiscard]] vk::PresentModeKHR choosePresentMode() const
    {
        const bool mailbox =
            !_spec.vsync && std::ranges::contains(_physical_device.getSurfacePresentModesKHR(*_surface), vk::PresentModeKHR::eMailbox);
        return mailbox ? vk::PresentModeKHR::eMailbox : vk::PresentModeKHR::eFifo;
    }

    /// @brief Chooses the image size: the surface's size, or the framebuffer size within the surface limits.
    /// @param[in] capabilities  the surface capabilities.
    /// @param[in] framebuffer   the framebuffer size.
    /// @return the image extent.
    [[nodiscard]] static vk::Extent2D chooseExtent(const vk::SurfaceCapabilitiesKHR & capabilities, Extent framebuffer)
    {
        // A current width of UINT32_MAX means "the swapchain decides" (e.g. Wayland); then the framebuffer size
        // is used, clamped to what the surface supports. Otherwise the surface's size must be used as it is.
        if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max())
        {
            return capabilities.currentExtent;
        }
        return {
            .width = std::clamp(static_cast<std::uint32_t>(framebuffer.width),
                                capabilities.minImageExtent.width,
                                capabilities.maxImageExtent.width),
            .height = std::clamp(static_cast<std::uint32_t>(framebuffer.height),
                                 capabilities.minImageExtent.height,
                                 capabilities.maxImageExtent.height),
        };
    }

    /// @brief Chooses the image count: one more than the minimum, so the CPU rarely waits for the display.
    /// @param[in] capabilities  the surface capabilities.
    /// @return the image count.
    [[nodiscard]] static std::uint32_t chooseImageCount(const vk::SurfaceCapabilitiesKHR & capabilities) noexcept
    {
        // Triple buffering: at least double buffering plus one spare image, within the surface's limits
        // (a maximum of 0 means "no limit").
        const std::uint32_t wanted = std::max(capabilities.minImageCount, DOUBLE_BUFFERING) + 1;
        return capabilities.maxImageCount > 0 ? std::min(wanted, capabilities.maxImageCount) : wanted;
    }

    /// @brief Reads what the surface offers, and chooses the format and the number of the images.
    /// @return the surface capabilities.
    [[nodiscard]] vk::SurfaceCapabilitiesKHR readSurface()
    {
        const vk::SurfaceCapabilitiesKHR capabilities = _physical_device.getSurfaceCapabilitiesKHR(*_surface);
        _format = chooseFormat();
        _min_image_count = std::max(capabilities.minImageCount, DOUBLE_BUFFERING);
        _image_count = chooseImageCount(capabilities);
        return capabilities;
    }

    /// @brief (Re)creates the swapchain, its image views and the per-image semaphores.
    /// @param[in] framebuffer  the framebuffer size.
    void recreateSwapchain(Extent framebuffer)
    {
        _device.waitIdle();
        const vk::SurfaceCapabilitiesKHR capabilities = readSurface();
        _extent = chooseExtent(capabilities, framebuffer);
        vk::raii::SwapchainKHR next{ _device,
                                     {
                                         .surface = *_surface,
                                         .minImageCount = _image_count,
                                         .imageFormat = _format.format,
                                         .imageColorSpace = _format.colorSpace,
                                         .imageExtent = _extent,
                                         .imageArrayLayers = 1,
                                         .imageUsage = vk::ImageUsageFlagBits::eColorAttachment,
                                         .imageSharingMode = vk::SharingMode::eExclusive,
                                         .preTransform = capabilities.currentTransform,
                                         .compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque,
                                         .presentMode = choosePresentMode(),
                                         .clipped = vk::True,
                                         .oldSwapchain = *_swapchain,
                                     } };
        // Views of the old images go before the old swapchain, which owns those images.
        _image_views.clear();
        _render_finished.clear();
        _swapchain = std::move(next);
        createImageResources();
        _swapchain_stale = false;
    }

    /// @brief Creates one image view and one "render finished" semaphore per swapchain image.
    void createImageResources()
    {
        _images = _swapchain.getImages();
        _image_count = static_cast<std::uint32_t>(_images.size());
        for (const vk::Image image : _images)
        {
            _image_views.emplace_back(
                _device,
                vk::ImageViewCreateInfo{
                    .image = image,
                    .viewType = vk::ImageViewType::e2D,
                    .format = _format.format,
                    .subresourceRange = { .aspectMask = vk::ImageAspectFlagBits::eColor, .levelCount = 1, .layerCount = 1 },
                });
            _render_finished.emplace_back(_device, vk::SemaphoreCreateInfo{});
        }
    }

    /// @brief Records a layout transition of the current swapchain image.
    /// @param[in,out] commands  the command buffer.
    /// @param[in]     from      the old layout.
    /// @param[in]     to        the new layout.
    void transition(const vk::raii::CommandBuffer & commands, vk::ImageLayout from, vk::ImageLayout to) const
    {
        const bool to_attachment = to == vk::ImageLayout::eColorAttachmentOptimal;
        const vk::ImageMemoryBarrier2 barrier{
            .srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput, // acquire waits at this stage, so start here too
            .srcAccessMask = to_attachment ? vk::AccessFlagBits2::eNone : vk::AccessFlagBits2::eColorAttachmentWrite,
            .dstStageMask = to_attachment ? vk::PipelineStageFlagBits2::eColorAttachmentOutput : vk::PipelineStageFlagBits2::eBottomOfPipe,
            .dstAccessMask = to_attachment ? vk::AccessFlagBits2::eColorAttachmentWrite : vk::AccessFlagBits2::eNone,
            .oldLayout = from,
            .newLayout = to,
            .image = _images.at(_image_index),
            .subresourceRange = { .aspectMask = vk::ImageAspectFlagBits::eColor, .levelCount = 1, .layerCount = 1 },
        };
        commands.pipelineBarrier2({ .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier });
    }

    RendererSpec _spec;                                ///< Options.
    vk::raii::Context _context;                        ///< Loader entry points.
    vk::raii::Instance _instance;                      ///< Instance.
    vk::raii::SurfaceKHR _surface;                     ///< Window surface.
    vk::raii::PhysicalDevice _physical_device;         ///< GPU.
    std::uint32_t _queue_family;                       ///< Graphics and present queue family.
    vk::raii::Device _device;                          ///< Logical device.
    vk::raii::Queue _queue;                            ///< Graphics and present queue.
    std::vector<Frame> _frames;                        ///< Per-frame objects.
    vk::raii::SwapchainKHR _swapchain{ nullptr };      ///< Swapchain.
    std::vector<vk::Image> _images;                    ///< Swapchain images (owned by the swapchain).
    std::vector<vk::raii::ImageView> _image_views;     ///< One view per image.
    std::vector<vk::raii::Semaphore> _render_finished; ///< One per image: signalled when drawing finished.
    vk::SurfaceFormatKHR _format{};                    ///< Format of the images.
    vk::Extent2D _extent{};                            ///< Size of the images.
    std::uint32_t _min_image_count{ 2 };               ///< Smallest image count of the surface.
    std::uint32_t _image_count{ 2 };                   ///< Number of images.
    std::size_t _frame_index{};                        ///< Index of the current frame.
    std::uint32_t _image_index{};                      ///< Index of the acquired image.
    bool _swapchain_stale{ true };                     ///< The swapchain must be recreated.
    bool _recording{};                                 ///< Between beginFrame and endFrame.
};

/// Renders frames into the window's swapchain, and replaces its graphics device after a loss (GUI-013).
class Renderer
{
public:
    /// @brief Creates instance, device and swapchain.
    /// @param[in] extensions      the instance extensions the platform needs for presenting.
    /// @param[in] create_surface  creates the window surface; also called by restore().
    /// @param[in] framebuffer     the current framebuffer size.
    /// @param[in] spec            options.
    /// @throws vk::SystemError or std::runtime_error if no suitable device exists.
    Renderer(std::span<const char * const> extensions, SurfaceFactory create_surface, Extent framebuffer, RendererSpec spec) :
        _extensions(std::from_range, extensions),
        _create_surface(std::move(create_surface)),
        _spec(std::move(spec))
    {
        createGraphics(framebuffer);
    }

    Renderer(const Renderer &) = delete ("the renderer owns GPU objects");
    Renderer(Renderer &&) = delete ("the UI backend refers to the renderer and needs a fixed address");
    Renderer & operator=(const Renderer &) = delete ("the renderer owns GPU objects");
    Renderer & operator=(Renderer &&) = delete ("the UI backend refers to the renderer and needs a fixed address");

    /// @brief Waits until the GPU is idle, then releases everything.
    ~Renderer() = default;

    // --- RenderBackend ------------------------------------------------------------------------

    /// @brief Starts a frame: acquires a swapchain image and begins rendering into it with a clear.
    /// @param[in] framebuffer  the current framebuffer size.
    /// @param[in] clear        the clear colour.
    /// @return false if nothing can be drawn now (minimised window, the swapchain is being recreated, or the
    /// graphics device is lost).
    [[nodiscard]] bool beginFrame(Extent framebuffer, Color clear)
    {
        try
        {
            return !_lost && _graphics->beginFrame(framebuffer, clear);
        }
        catch (const vk::SystemError & error)
        {
            markLost(error);
            return false;
        }
    }

    /// @brief Ends the frame: submits the recorded commands and presents the image.
    /// @pre beginFrame returned true.
    void endFrame() GFC_PRE(!lost())
    {
        try
        {
            _graphics->endFrame();
        }
        catch (const vk::SystemError & error)
        {
            markLost(error);
        }
    }

    /// @brief Waits until the GPU has finished all submitted work; does nothing without a graphics device.
    void waitIdle() noexcept
    {
        if (_graphics.has_value())
        {
            _graphics->waitIdle();
        }
    }

    /// @brief Tells whether the driver reported an error while drawing. Every such error counts as a lost device,
    /// because the remedy is the same: to create everything anew.
    /// @return true until restore() succeeds.
    [[nodiscard]] bool lost() const noexcept
    {
        return _lost;
    }

    /// @brief Replaces everything from the instance to the swapchain. The graphics device is chosen anew, because the
    /// old one may be gone, e.g. an external one. Whoever used the handles must have released its objects before.
    /// @param[in] framebuffer  the current framebuffer size.
    /// @return an empty value, or why there is no graphics device now.
    [[nodiscard]] std::expected<void, std::string> restore(Extent framebuffer)
    {
        _lost = true;
        try
        {
            _graphics.reset(); // first: a window can have only one surface
            createGraphics(framebuffer);
        }
        catch (const std::runtime_error & error) // also vk::SystemError
        {
            return std::unexpected{ std::string{ error.what() } };
        }
        _lost = false;
        return {};
    }

    // --- For the UI backend -------------------------------------------------------------------

    /// @brief The command buffer of the frame being recorded.
    /// @return the command buffer; valid between beginFrame and endFrame.
    [[nodiscard]] VkCommandBuffer commandBuffer() const GFC_PRE(!lost())
    {
        return _graphics->commandBuffer();
    }

    /// @brief The raw handles for a UI toolkit; restore() replaces them.
    /// @return instance, device, queue and swapchain properties.
    [[nodiscard]] NativeHandles handles() const GFC_PRE(!lost())
    {
        return _graphics->handles();
    }

    /// @brief The name of the GPU.
    /// @return the device name reported by the driver.
    [[nodiscard]] std::string deviceName() const GFC_PRE(!lost())
    {
        return _graphics->deviceName();
    }

private:
    /// @brief Creates everything from the instance to the swapchain.
    /// @param[in] framebuffer  the current framebuffer size.
    /// @throws vk::SystemError or std::runtime_error if no suitable device exists.
    void createGraphics(Extent framebuffer)
    {
        const std::vector<const char *> names{ std::from_range, _extensions | std::views::transform(&std::string::c_str) };
        _graphics.emplace(names, _create_surface, framebuffer, _spec);
    }

    /// @brief Remembers an error of the driver.
    /// @param[in] error  the error.
    void markLost(const vk::SystemError & error)
    {
        log::error("the graphics driver failed: {}", error.what());
        _lost = true;
    }

    std::vector<std::string> _extensions; ///< Instance extensions the platform needs.
    SurfaceFactory _create_surface;       ///< Creates the window surface.
    RendererSpec _spec;                   ///< Options.
    std::optional<Graphics> _graphics;    ///< The GPU objects; empty after a failed restore().
    bool _lost{};                         ///< The GPU objects are unusable or missing.
};

static_assert(RenderBackend<Renderer>);

} // namespace gfc::ui::vulkan
