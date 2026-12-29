#include <vulkan/vk_layer.h>
#include <vulkan/vulkan.h>

// A Vulkan layer that lets graphics devices fail as in a crash of the driver, for the test of the node editor on a
// virtual display (GUI-013, tools/smoke_test_gui.sh). A layer sits between a program and its driver; the Vulkan
// loader loads it if VK_INSTANCE_LAYERS names it. This one passes everything on until a device has shown some
// frames, and then answers like the driver of a lost device. It is part of the tests only and never shipped.
//
// The names and signatures of the functions are given by Vulkan. They lack its macros for calling conventions, which
// mean nothing on Linux, the only system this layer is for. A test controls the layer with environment variables:
//   GFC_LAYER_LOSSES    how many devices are lost, one after the other (default: 0)
//   GFC_LAYER_SURFACE   set: not the device is lost but the surface of the window, which shows itself when presenting
//   GFC_LAYER_REFUSALS  after a loss, how many times no new device can be created (default: 0)
import std;

namespace {

constexpr int GOOD_FRAMES = 2; ///< Frames that a device draws before it is lost.

/// @brief Reads a number from the environment.
/// @param[in] name  the variable.
/// @return the number; 0 if the variable is missing or no number.
[[nodiscard]] int numberOf(const char * name)
{
    const char * const text = std::getenv(name); // NOLINT(concurrency-mt-unsafe): nobody changes the environment
    int number = 0;
    if (text != nullptr)
    {
        const std::string_view digits{ text };
        std::from_chars(std::to_address(digits.begin()), std::to_address(digits.end()), number);
    }
    return number;
}

/// What the layer knows. Vulkan gives its functions no context, so there is one instance (see state()).
struct State
{
    PFN_vkGetInstanceProcAddr instance_functions{};     ///< Finds the functions below this layer, by instance.
    PFN_vkGetDeviceProcAddr device_functions{};         ///< Finds the functions below this layer, by device.
    VkInstance instance{};                              ///< The latest instance.
    std::map<VkQueue, VkDevice> devices;                ///< The device of each queue.
    std::set<VkDevice> lost;                            ///< The lost devices.
    int frames{};                                       ///< Frames of the latest device.
    int losses{ numberOf("GFC_LAYER_LOSSES") };         ///< Losses still to come.
    int refusals{ numberOf("GFC_LAYER_REFUSALS") };     ///< Refused devices still to come after a loss.
    bool surface{ numberOf("GFC_LAYER_SURFACE") != 0 }; ///< Lose the surface instead of the device.
};

/// @brief The state of the layer. The program calls Vulkan from one thread, so it needs no lock.
/// @return the only instance.
[[nodiscard]] State & state()
{
    static State s_instance;
    return s_instance;
}

/// @brief Gives a function pointer of Vulkan its real type; Vulkan returns all of them with the same one.
/// @tparam Function  the real type.
/// @param[in] function  the function pointer.
/// @return the same pointer.
template<typename Function>
[[nodiscard]] Function as(PFN_vkVoidFunction function) noexcept
{
    return reinterpret_cast<Function>(function); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): Vulkan's way
}

/// @brief Reads an entry of an extension chain. The loader passes the chain as const, but expects every layer to
/// change its entry.
/// @tparam Info  the entry type.
/// @param[in] entry  the entry.
/// @return the same entry, writable.
template<typename Info>
[[nodiscard]] Info & writable(const void * entry) noexcept
{
    void * const address = const_cast<void *>(entry); // NOLINT(cppcoreguidelines-pro-type-const-cast): see above
    return *static_cast<Info *>(address);
}

/// @brief Takes the entry of this layer from the list in which the loader names the functions of the next layer.
/// @tparam Info  the entry type: VkLayerInstanceCreateInfo or VkLayerDeviceCreateInfo.
/// @param[in] chain  the extension chain of the create info.
/// @param[in] type   the structure type of the entry.
/// @return the functions of the next layer; the list then starts with the entry of the next layer.
template<typename Info>
[[nodiscard]] auto takeLink(const void * chain, VkStructureType type)
{
    while (writable<Info>(chain).sType != type || writable<Info>(chain).function != VK_LAYER_LINK_INFO)
    {
        chain = writable<Info>(chain).pNext;
    }
    auto & links = writable<Info>(chain).u.pLayerInfo; // NOLINT(cppcoreguidelines-pro-type-union-access): given by Vulkan
    const auto link = *links;
    links = link.pNext;
    return link;
}

/// @brief Counts a frame of a device, and loses it if it is time to.
/// @param[in] device  the device.
/// @return true if the device is lost.
[[nodiscard]] bool losesNow(VkDevice device)
{
    if (state().losses > 0 && ++state().frames > GOOD_FRAMES)
    {
        --state().losses;
        state().lost.insert(device);
    }
    return state().lost.contains(device);
}

/// @brief Creates the instance with the next layer.
/// @param[in]  info       what to create.
/// @param[in]  allocator  the allocator.
/// @param[out] instance   the instance.
/// @return the result of the next layer.
VkResult createInstance(const VkInstanceCreateInfo * info, const VkAllocationCallbacks * allocator, VkInstance * instance)
{
    const auto link = takeLink<VkLayerInstanceCreateInfo>(info->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO);
    state().instance_functions = link.pfnNextGetInstanceProcAddr;
    const auto create = as<PFN_vkCreateInstance>(state().instance_functions(nullptr, "vkCreateInstance"));
    const VkResult result = create(info, allocator, instance);
    state().instance = *instance;
    return result;
}

/// @brief Creates a device with the next layer, or refuses to after a loss.
/// @param[in]  gpu        the GPU.
/// @param[in]  info       what to create.
/// @param[in]  allocator  the allocator.
/// @param[out] device     the device.
/// @return the result of the next layer, or an error.
VkResult createDevice(VkPhysicalDevice gpu, const VkDeviceCreateInfo * info, const VkAllocationCallbacks * allocator, VkDevice * device)
{
    if (!state().lost.empty() && state().refusals > 0)
    {
        --state().refusals;
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    const auto link = takeLink<VkLayerDeviceCreateInfo>(info->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO);
    state().device_functions = link.pfnNextGetDeviceProcAddr;
    const auto create = as<PFN_vkCreateDevice>(link.pfnNextGetInstanceProcAddr(state().instance, "vkCreateDevice"));
    const VkResult result = create(gpu, info, allocator, device);
    state().lost.erase(*device); // the driver may use the address of a lost device again
    state().frames = 0;
    return result;
}

/// @brief Hands out a queue and remembers its device.
/// @param[in]  device  the device.
/// @param[in]  family  the queue family.
/// @param[in]  index   the index in the family.
/// @param[out] queue   the queue.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): given by Vulkan
void getDeviceQueue(VkDevice device, std::uint32_t family, std::uint32_t index, VkQueue * queue)
{
    as<PFN_vkGetDeviceQueue>(state().device_functions(device, "vkGetDeviceQueue"))(device, family, index, queue);
    state().devices.insert_or_assign(*queue, device);
}

/// @brief Submits the commands of a frame, unless the device is lost.
/// @param[in] queue    the queue.
/// @param[in] count    the number of submits.
/// @param[in] submits  the commands.
/// @param[in] fence    signalled at the end.
/// @return the result of the next layer, or that the device is lost.
VkResult queueSubmit2(VkQueue queue, std::uint32_t count, const VkSubmitInfo2 * submits, VkFence fence)
{
    VkDevice device = state().devices.at(queue);
    if (!state().surface && losesNow(device))
    {
        return VK_ERROR_DEVICE_LOST;
    }
    return as<PFN_vkQueueSubmit2>(state().device_functions(device, "vkQueueSubmit2"))(queue, count, submits, fence);
}

/// @brief Presents an image, unless the surface is lost.
/// @param[in] queue  the queue.
/// @param[in] info   the image.
/// @return the result of the next layer, or that the surface is lost.
VkResult queuePresent(VkQueue queue, const VkPresentInfoKHR * info)
{
    VkDevice device = state().devices.at(queue);
    if (state().surface && losesNow(device))
    {
        return VK_ERROR_SURFACE_LOST_KHR;
    }
    return as<PFN_vkQueuePresentKHR>(state().device_functions(device, "vkQueuePresentKHR"))(queue, info);
}

/// @brief Waits for the device. The driver below still works, so it finishes its work also for a lost device.
/// @param[in] device  the device.
/// @return the result of the next layer, or that the device is lost.
VkResult deviceWaitIdle(VkDevice device)
{
    const VkResult result = as<PFN_vkDeviceWaitIdle>(state().device_functions(device, "vkDeviceWaitIdle"))(device);
    return !state().surface && state().lost.contains(device) ? VK_ERROR_DEVICE_LOST : result;
}

/// @brief Gives a function the type that Vulkan returns all functions with.
/// @tparam Function  the function type.
/// @param[in] function  the function.
/// @return the same pointer.
template<typename Function>
[[nodiscard]] PFN_vkVoidFunction erase(Function * function) noexcept
{
    return reinterpret_cast<PFN_vkVoidFunction>(function); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): see as()
}

} // namespace

// The two functions the loader looks up in the library.
extern "C"
{
    PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice device, const char * name);
    PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char * name);
}

namespace {

/// @brief Finds a function that this layer replaces.
/// @param[in] name  the name of the function.
/// @return the function; nullptr if the layer does not replace it.
[[nodiscard]] PFN_vkVoidFunction replacement(std::string_view name)
{
    static const std::map<std::string_view, PFN_vkVoidFunction> s_FUNCTIONS{
        { "vkCreateInstance", erase(createInstance) },         { "vkCreateDevice", erase(createDevice) },
        { "vkGetDeviceQueue", erase(getDeviceQueue) },         { "vkQueueSubmit2", erase(queueSubmit2) },
        { "vkQueuePresentKHR", erase(queuePresent) },          { "vkDeviceWaitIdle", erase(deviceWaitIdle) },
        { "vkGetDeviceProcAddr", erase(vkGetDeviceProcAddr) }, { "vkGetInstanceProcAddr", erase(vkGetInstanceProcAddr) },
    };
    const auto found = s_FUNCTIONS.find(name);
    return found != s_FUNCTIONS.end() ? found->second : nullptr;
}

} // namespace

/// @brief Finds a function of a device.
/// @param[in] device  the device.
/// @param[in] name    the name of the function.
/// @return the function of this layer, else the one of the next layer.
PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice device, const char * name)
{
    PFN_vkVoidFunction own = replacement(name);
    return own != nullptr ? own : state().device_functions(device, name);
}

/// @brief Finds a function of an instance.
/// @param[in] instance  the instance.
/// @param[in] name      the name of the function.
/// @return the function of this layer, else the one of the next layer.
PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char * name)
{
    PFN_vkVoidFunction own = replacement(name);
    return own != nullptr ? own : state().instance_functions(instance, name);
}
