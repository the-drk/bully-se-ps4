// Asset-free capability/transfer probe, not the game renderer. All entry points
// come through the PS4 kit, never a desktop libvulkan loader.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "ps4_vk_wsi.h"
#include "ps4_kit_diag.h"
#include "gpu/vulkan/bindings.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <vector>
#include <sys/stat.h>
#include "present.h"
#include "ps4/exit_ps4.h"
#include <thread>

PS4_DIAG_DATA_DIR("/data/mw3-ps4");
namespace
{
    FILE* file;
    int failures = 0;
    void Log(const char* fmt, ...)
    {
        char text[512];
        va_list args;
        va_start(args, fmt);
        vsnprintf(text, sizeof text, fmt, args);
        va_end(args);
        if (file) { fprintf(file, "%s\n", text); fflush(file); }
        ps4_boot_trace(text);
    }
    bool Check(bool ok, const char* text)
    {
        Log("%s %s", ok ? "PASS" : "FAIL", text);
        if (!ok) ++failures;
        return ok;
    }
}

int main()
{
    std::thread([] {
        // Independent of Vulkan waits; a driver call can hang before its
        // advertised fence timeout is reached.
        for (unsigned n = 0; n < 600; ++n) sceKernelUsleep(100000);
        ps4_boot_trace("Vulkan probe watchdog: shell close after 60 seconds");
        ps4_kit_exit(2);
    }).detach();
    mkdir("/data/mw3-ps4", 0777);
    file = fopen("/data/mw3-ps4/vulkan-test.log", "w");
    Log("mw3 ps4 vulkan test 2 (fenced transfer and VideoOut colour presentation; no game assets)");
    const auto get = ps4kit::vk_get_instance_proc_addr_fn();
    if (!Check(get != nullptr, "kit Vulkan loader")) return 1;
#define GLOBAL(name) auto name = reinterpret_cast<PFN_##name>(get(VK_NULL_HANDLE, #name)); if (!Check(name != nullptr, #name)) return 1
    GLOBAL(vkCreateInstance);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "MW3 Vulkan Probe";
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    const char* instanceExtensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME};
    ci.enabledExtensionCount = 2;
    ci.ppEnabledExtensionNames = instanceExtensions;
    VkInstance instance = VK_NULL_HANDLE;
    VkResult result = vkCreateInstance(&ci, nullptr, &instance);
    Log("vkCreateInstance = %d", result);
    if (!Check(result == VK_SUCCESS, "create Vulkan 1.2 instance")) return 1;
#define INSTANCE(name) auto name = reinterpret_cast<PFN_##name>(get(instance, #name)); if (!Check(name != nullptr, #name)) return 1
    INSTANCE(vkDestroyInstance);
    INSTANCE(vkEnumeratePhysicalDevices);
    INSTANCE(vkGetPhysicalDeviceProperties);
    INSTANCE(vkGetPhysicalDeviceFeatures2);
    INSTANCE(vkGetPhysicalDeviceMemoryProperties);
    INSTANCE(vkGetPhysicalDeviceQueueFamilyProperties);
    INSTANCE(vkEnumerateDeviceExtensionProperties);
    INSTANCE(vkCreateDevice);
    INSTANCE(vkGetDeviceProcAddr);
    uint32_t count = 0;
    if (!Check(vkEnumeratePhysicalDevices(instance, &count, nullptr) == VK_SUCCESS && count, "physical device count")) return 1;
    std::vector<VkPhysicalDevice> devices(count);
    if (!Check(vkEnumeratePhysicalDevices(instance, &count, devices.data()) == VK_SUCCESS, "enumerate devices")) return 1;
    const auto physical = devices[0];
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physical, &props);
    Log("device: %s, Vulkan %u.%u.%u", props.deviceName, VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion));
    VkPhysicalDeviceDescriptorIndexingFeatures indexing{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    features.pNext = &indexing;
    vkGetPhysicalDeviceFeatures2(physical, &features);
    const auto& f = features.features;
    Check(f.robustBufferAccess, "robust buffer access (safe vertex fetch)");
    Log("features: BC=%u anisotropy=%u preciseOcclusion=%u independentBlend=%u", f.textureCompressionBC, f.samplerAnisotropy, f.occlusionQueryPrecise, f.independentBlend);
    Log("indexing: runtimeArray=%u partiallyBound=%u sampledUpdateAfterBind=%u nonuniformSampled=%u",
        indexing.runtimeDescriptorArray, indexing.descriptorBindingPartiallyBound,
        indexing.descriptorBindingSampledImageUpdateAfterBind, indexing.shaderSampledImageArrayNonUniformIndexing);
    Log("limits: boundSets=%u storageRange=%u sampledPerStage=%u samplersPerStage=%u samplerAllocations=%u",
        props.limits.maxBoundDescriptorSets, props.limits.maxStorageBufferRange,
        props.limits.maxPerStageDescriptorSampledImages, props.limits.maxPerStageDescriptorSamplers, props.limits.maxSamplerAllocationCount);
    Log("renderer layout targets: images=%u samplers=%u (capability report, not layout validation)", vk::bindings::kImageCount, vk::bindings::kSamplerCount);
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, extensions.data());
    for (const char* name : {"VK_EXT_graphics_pipeline_library", "VK_KHR_dynamic_rendering", "VK_EXT_extended_dynamic_state", "VK_EXT_pipeline_creation_cache_control", "VK_EXT_non_seamless_cube_map", "VK_KHR_push_descriptor"})
    {
        bool found = false;
        for (const auto& ext : extensions) found |= std::strcmp(ext.extensionName, name) == 0;
        Log("extension %s: %s", name, found ? "yes" : "no (optional/fallback)");
    }
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
    uint32_t family = UINT32_MAX;
    for (uint32_t i = 0; i < count; ++i)
        if (families[i].queueCount && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) { family = i; break; }
    if (!Check(family != UINT32_MAX, "graphics queue family")) return 1;
    const float priority = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = family; qi.queueCount = 1; qi.pQueuePriorities = &priority;
    VkPhysicalDeviceFeatures enabled{};
    enabled.robustBufferAccess = f.robustBufferAccess;
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    di.queueCreateInfoCount = 1; di.pQueueCreateInfos = &qi; di.pEnabledFeatures = &enabled;
    const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    di.enabledExtensionCount = 1; di.ppEnabledExtensionNames = deviceExtensions;
    VkDevice device;
    if (!Check(vkCreateDevice(physical, &di, nullptr, &device) == VK_SUCCESS, "create probe device")) return 1;
#define DEVICE(name) auto name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name)); if (!Check(name != nullptr, #name)) return 1
    DEVICE(vkDestroyDevice); DEVICE(vkGetDeviceQueue); DEVICE(vkCreateBuffer); DEVICE(vkDestroyBuffer);
    DEVICE(vkGetBufferMemoryRequirements); DEVICE(vkAllocateMemory); DEVICE(vkFreeMemory);
    DEVICE(vkBindBufferMemory); DEVICE(vkMapMemory); DEVICE(vkUnmapMemory);
    DEVICE(vkCreateCommandPool); DEVICE(vkDestroyCommandPool); DEVICE(vkAllocateCommandBuffers);
    DEVICE(vkBeginCommandBuffer); DEVICE(vkEndCommandBuffer); DEVICE(vkCmdCopyBuffer); DEVICE(vkCmdPipelineBarrier);
    DEVICE(vkCreateFence); DEVICE(vkDestroyFence); DEVICE(vkQueueSubmit); DEVICE(vkWaitForFences);
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    constexpr VkDeviceSize bytes = 65536;
    VkBuffer buffers[2]{};
    VkDeviceMemory allocations[2]{};
    void* mapped[2]{};
    for (int i = 0; i < 2; ++i)
    {
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = bytes; bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (!Check(vkCreateBuffer(device, &bi, nullptr, &buffers[i]) == VK_SUCCESS, "create transfer buffer")) return 1;
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device, buffers[i], &req);
        uint32_t type = UINT32_MAX;
        const auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        for (uint32_t t = 0; t < memory.memoryTypeCount; ++t)
            if ((req.memoryTypeBits & (1u << t)) && (memory.memoryTypes[t].propertyFlags & flags) == flags) { type = t; break; }
        if (!Check(type != UINT32_MAX, "host-visible coherent memory type")) return 1;
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; ai.allocationSize = req.size; ai.memoryTypeIndex = type;
        if (!Check(vkAllocateMemory(device, &ai, nullptr, &allocations[i]) == VK_SUCCESS &&
                   vkBindBufferMemory(device, buffers[i], allocations[i], 0) == VK_SUCCESS &&
                   vkMapMemory(device, allocations[i], 0, bytes, 0, &mapped[i]) == VK_SUCCESS, "allocate bind and map transfer memory")) return 1;
    }
    auto* source = static_cast<uint32_t*>(mapped[0]);
    auto* dest = static_cast<uint32_t*>(mapped[1]);
    for (uint32_t i = 0; i < bytes / 4; ++i) { source[i] = i * 2654435761u ^ 0xA55A1234u; dest[i] = 0; }
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; pi.queueFamilyIndex = family;
    VkCommandPool pool;
    if (!Check(vkCreateCommandPool(device, &pi, nullptr, &pool) == VK_SUCCESS, "command pool")) return 1;
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; ca.commandPool = pool; ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ca.commandBufferCount = 1;
    VkCommandBuffer cmd;
    if (!Check(vkAllocateCommandBuffers(device, &ca, &cmd) == VK_SUCCESS, "command buffer")) return 1;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    if (!Check(vkBeginCommandBuffer(cmd, &begin) == VK_SUCCESS, "begin transfer")) return 1;
    VkBufferCopy copy{0, 0, bytes}; vkCmdCopyBuffer(cmd, buffers[0], buffers[1], 1, &copy);
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER}; barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
    if (!Check(vkEndCommandBuffer(cmd) == VK_SUCCESS, "end transfer")) return 1;
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; VkFence fence;
    if (!Check(vkCreateFence(device, &fi, nullptr, &fence) == VK_SUCCESS, "create real GPU fence")) return 1;
    VkQueue queue; vkGetDeviceQueue(device, family, 0, &queue);
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO}; submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd;
    if (!Check(vkQueueSubmit(queue, 1, &submit, fence) == VK_SUCCESS, "submit GPU buffer copy")) return 1;
    result = vkWaitForFences(device, 1, &fence, VK_TRUE, 5000000000ull);
    Log("fence wait = %d", result);
    // Do not free resources which a timed-out GPU may still be using.
    if (!Check(result == VK_SUCCESS, "GPU fence completes within 5 seconds")) return 1;
    Check(std::memcmp(source, dest, bytes) == 0, "64 KiB GPU upload/copy/readback matches every byte");
    // A failure may leave submitted work live. Let the shell end the process
    // rather than tearing down resources a GPU could still be using.
    if (!Check(PresentColours(get, instance, physical, device, family, queue, Log),
               "VideoOut colour presentation and observed flip")) return 1;
    vkDestroyFence(device, fence, nullptr); vkDestroyCommandPool(device, pool, nullptr);
    for (int i = 0; i < 2; ++i) { vkUnmapMemory(device, allocations[i]); vkDestroyBuffer(device, buffers[i], nullptr); vkFreeMemory(device, allocations[i], nullptr); }
    vkDestroyDevice(device, nullptr); vkDestroyInstance(instance, nullptr);
    Log("== %s: %d check(s) failed", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
