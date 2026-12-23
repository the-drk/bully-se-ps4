#pragma once

// Deliberately independent of game code. One queue and one fenced command
// buffer: the kit strips binary semaphores, so never assume they order work.
extern "C" int sceKernelUsleep(unsigned int);

template<class Logger>
bool PresentColours(PFN_vkGetInstanceProcAddr get, VkInstance instance,
                    VkPhysicalDevice physical, VkDevice device, uint32_t family,
                    VkQueue queue, Logger log)
{
#define P_INSTANCE(name) auto name = reinterpret_cast<PFN_##name>(get(instance, #name)); if (!name) { log("missing %s", #name); return false; }
#define P_DEVICE(name) auto name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name)); if (!name) { log("missing %s", #name); return false; }
    P_INSTANCE(vkGetDeviceProcAddr);
    P_INSTANCE(vkCreateHeadlessSurfaceEXT); P_INSTANCE(vkDestroySurfaceKHR);
    P_INSTANCE(vkGetPhysicalDeviceSurfaceSupportKHR); P_INSTANCE(vkGetPhysicalDeviceSurfaceCapabilitiesKHR);
    P_INSTANCE(vkGetPhysicalDeviceSurfaceFormatsKHR);
    P_DEVICE(vkCreateSwapchainKHR); P_DEVICE(vkDestroySwapchainKHR); P_DEVICE(vkGetSwapchainImagesKHR);
    P_DEVICE(vkAcquireNextImageKHR); P_DEVICE(vkQueuePresentKHR);
    P_DEVICE(vkCreateCommandPool); P_DEVICE(vkDestroyCommandPool); P_DEVICE(vkAllocateCommandBuffers);
    P_DEVICE(vkResetCommandBuffer); P_DEVICE(vkBeginCommandBuffer); P_DEVICE(vkEndCommandBuffer);
    P_DEVICE(vkCmdPipelineBarrier); P_DEVICE(vkCmdClearColorImage);
    P_DEVICE(vkCreateFence); P_DEVICE(vkDestroyFence); P_DEVICE(vkResetFences);
    P_DEVICE(vkWaitForFences); P_DEVICE(vkQueueSubmit); P_DEVICE(vkDeviceWaitIdle);
#undef P_INSTANCE
#undef P_DEVICE
    const auto ok = [&](VkResult result, const char* what) {
        if (result == VK_SUCCESS) return true;
        log("%s = %d", what, int(result)); return false;
    };
    if (!ps4kit::video_out_open()) { log("VideoOut open failed"); return false; }
    VkHeadlessSurfaceCreateInfoEXT surfaceInfo{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (!ok(vkCreateHeadlessSurfaceEXT(instance, &surfaceInfo, nullptr, &surface), "create headless VideoOut surface")) return false;
    VkBool32 supported = VK_FALSE;
    if (!ok(vkGetPhysicalDeviceSurfaceSupportKHR(physical, family, surface, &supported), "surface support") || !supported) return false;
    VkSurfaceCapabilitiesKHR caps{};
    if (!ok(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps), "surface capabilities")) return false;
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) { log("surface lacks transfer destination usage"); return false; }
    uint32_t count = 0;
    if (!ok(vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &count, nullptr), "surface format count") || !count) return false;
    std::vector<VkSurfaceFormatKHR> formats(count);
    if (!ok(vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &count, formats.data()), "surface formats")) return false;
    VkSurfaceFormatKHR format{};
    bool found = false;
    for (const auto& f : formats)
        if (f.format == VK_FORMAT_R8G8B8A8_UNORM || f.format == VK_FORMAT_B8G8R8A8_UNORM) { format = f; found = true; break; }
    if (!found) { log("no kit-supported UNORM surface format"); return false; }
    VkSwapchainCreateInfoKHR sc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sc.surface = surface;
    sc.minImageCount = caps.minImageCount > 3 ? caps.minImageCount : 3;
    if (caps.maxImageCount && sc.minImageCount > caps.maxImageCount) sc.minImageCount = caps.maxImageCount;
    sc.imageFormat = format.format; sc.imageColorSpace = format.colorSpace;
    sc.imageExtent = caps.currentExtent;
    if (sc.imageExtent.width == UINT32_MAX) sc.imageExtent = {ps4kit::kScreenWidth, ps4kit::kScreenHeight};
    sc.imageArrayLayers = 1; sc.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sc.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE; sc.preTransform = caps.currentTransform;
    sc.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & sc.compositeAlpha)) {
        log("surface lacks opaque composite alpha"); return false;
    }
    sc.presentMode = VK_PRESENT_MODE_FIFO_KHR; sc.clipped = VK_TRUE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    if (!ok(vkCreateSwapchainKHR(device, &sc, nullptr, &swapchain), "create swapchain")) return false;
    if (!ok(vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr), "swapchain image count") || !count) return false;
    std::vector<VkImage> images(count);
    if (!ok(vkGetSwapchainImagesKHR(device, swapchain, &count, images.data()), "swapchain images")) return false;
    log("VideoOut swapchain: %ux%u format=%d images=%u; red, green, blue for about 2 seconds each",
        sc.imageExtent.width, sc.imageExtent.height, int(format.format), count);
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.queueFamilyIndex = family; pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool = VK_NULL_HANDLE;
    if (!ok(vkCreateCommandPool(device, &pi, nullptr, &pool), "presentation command pool")) return false;
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool = pool; ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ca.commandBufferCount = 1;
    VkCommandBuffer cmd;
    if (!ok(vkAllocateCommandBuffers(device, &ca, &cmd), "presentation command buffer")) return false;
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence;
    if (!ok(vkCreateFence(device, &fi, nullptr, &fence), "presentation fence")) return false;
    const uint64_t before = ps4kit::flip_count();
    // 360 FIFO frames, not an assertion of six wall-clock seconds.
    for (uint32_t frame = 0; frame < 360; ++frame) {
        uint32_t index = 0;
        if (!ok(vkAcquireNextImageKHR(device, swapchain, 2000000000ull, VK_NULL_HANDLE, fence, &index), "acquire image")) return false;
        if (index >= images.size()) return false;
        if (!ok(vkWaitForFences(device, 1, &fence, VK_TRUE, 2000000000ull), "acquire fence") ||
            !ok(vkResetFences(device, 1, &fence), "reset acquire fence") ||
            !ok(vkResetCommandBuffer(cmd, 0), "reset commands")) return false;
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (!ok(vkBeginCommandBuffer(cmd, &begin), "begin colour frame")) return false;
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = images[index]; barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        VkClearColorValue colour{}; colour.float32[(frame / 120) % 3] = 1; colour.float32[3] = 1;
        vkCmdClearColorImage(cmd, images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &colour, 1, &barrier.subresourceRange);
        barrier.oldLayout = barrier.newLayout; barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; barrier.dstAccessMask = 0;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        if (!ok(vkEndCommandBuffer(cmd), "end colour frame")) return false;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO}; submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd;
        if (!ok(vkQueueSubmit(queue, 1, &submit, fence), "submit colour frame")) return false;
        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.swapchainCount = 1; present.pSwapchains = &swapchain; present.pImageIndices = &index;
        if (!ok(vkQueuePresentKHR(queue, &present), "present colour frame") ||
            !ok(vkWaitForFences(device, 1, &fence, VK_TRUE, 5000000000ull), "colour GPU fence") ||
            !ok(vkResetFences(device, 1, &fence), "reset colour fence")) return false;
        if (frame % 120 == 0) log("colour phase %u submitted", frame / 120);
    }
    ps4kit::FlipInfo flip{};
    bool shown = false;
    for (unsigned n = 0; n < 100; ++n) {
        if (ps4kit::flip_info(&flip) && flip.shown > 0 && uint64_t(flip.shown) > before) { shown = true; break; }
        sceKernelUsleep(10000);
    }
    log("VideoOut submitted=%llu shown=%lld pending=%d gpu_pending=%d (not pixel correctness)",
        (unsigned long long)flip.submitted, (long long)flip.shown, flip.pending, flip.gpu_pending);
    if (!shown) return false;
    if (!ok(vkDeviceWaitIdle(device), "presentation device idle")) return false;
    vkDestroyFence(device, fence, nullptr); vkDestroyCommandPool(device, pool, nullptr);
    vkDestroySwapchainKHR(device, swapchain, nullptr); vkDestroySurfaceKHR(instance, surface, nullptr);
    return true;
}
