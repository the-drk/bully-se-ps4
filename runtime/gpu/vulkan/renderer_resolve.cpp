// Resolves: EDRAM copied out to a texture the title reads back, or the
// finished frame copied out for the window.
#include "renderer_state.h"
#include "display_table.h"
#include "host_read.h"
#include "presenter.h"
#include "texture_cache.h"
#include "texture_formats.h"
#include "../texture.h"
#include "../../guest.h"
#include "../../kernel/physical.h"
#include "../../frame_rate.h"
#include "../../log.h"
#include "../../report.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(BULLY_TITLE)
#include "../../bully_trace.h"
#endif

#ifdef MW2_HAVE_VULKAN

namespace vk::renderer::detail
{
#if defined(BULLY_TITLE)
    // 0 = original behaviour, 1 = colour, 2 = depth, 3 = both.
    static uint32_t ResolveHistoryMode()
    {
        static const uint32_t mode = uint32_t(env::Number("BULLY_RESOLVE_HISTORY", 1)) & 3u;
        return mode;
    }

    static bool ResetTiledHistory(bool depth, bool tiled, bool first)
    {
        return tiled && first && (ResolveHistoryMode() & (depth ? 2u : 1u));
    }

    static void ClearTiledHistory(Resolved& into, uint32_t destination)
    {
        const VkImageAspectFlags aspects = into.depth ? kDepthAspects : VK_IMAGE_ASPECT_COLOR_BIT;
        const bool hadContents = into.writtenFrame != UINT64_MAX;
        const VkImage image = into.image;
        const VkImageSubresourceRange range{ aspects, 0, 1, 0, 1 };
        RecordBarrier(image, aspects,
                      hadContents ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      hadContents ? VK_ACCESS_SHADER_READ_BIT : 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                      ReadStages(), VK_PIPELINE_STAGE_TRANSFER_BIT);
        if (into.depth)
        {
            const VkClearDepthStencilValue value{ 0.0f, 0 };
            Record([=](VkCommandBuffer command) {
                vkCmdClearDepthStencilImage(command, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
            });
        }
        else
        {
            const VkClearColorValue value{};
            Record([=](VkCommandBuffer command) {
                vkCmdClearColorImage(command, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
            });
        }
        // Restore the layout expected by the existing resolve path. Order
        // the clear before the subsequent tile transfer writes.
        RecordBarrier(image, aspects, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, ReadStages() | VK_PIPELINE_STAGE_TRANSFER_BIT);
        static uint32_t logged[2]{};
        if (logged[into.depth ? 1 : 0]++ < 8)
            LOGI("resolve-history mode=%u %s reset f=%llu dst=%08X prior=%llu %ux%u",
                 ResolveHistoryMode(), into.depth ? "depth" : "colour",
                 (unsigned long long)g.frames, destination,
                 (unsigned long long)into.writtenFrame, into.width, into.height);
    }
#endif

    // A resolve is a copy in the command stream and nothing more, so it does
    // not end the submission: a frame is submitted once, when it is presented.
    // Ending one at every resolve spent a frame slot on each -- six a frame --
    // so the three slots held half a frame between them, and the CPU waited for
    // the GPU to draw the world while the GPU waited for the CPU to record the
    // next one. Only a slot whose arena share is half used goes early, so the
    // rest of the frame has room.
    bool SubmitIfFilling()
    {
        return g.arenaUsed <= g.arenaSlotBytes / 2 || Submit();
    }

    // The copy this frame's resolves write and this frame's draws read. The
    // first resolve of a frame moves on to the next one; the rest of the frame
    // -- the second shadow cascade, the draws that sample it -- get that same
    // one back.
    Resolved& ResolveCopyFor(uint32_t destination, bool depth, VkFormat format)
    {
        const uint32_t baseKey = ResolveKey(destination, depth);
        const size_t had = g.resolvedLatest.size();
        const uint32_t page = (destination >> 12) & ((1u << 17) - 1);
        g.resolvedPages[page >> 6] |= 1ull << (page & 63);
        ResolveRing& ring = g.resolvedTo[ResolveRingKey(destination, depth, uint32_t(format))];
        g.resolvedLatest[baseKey] = &ring;
        // The first copy at this address: a fetch from there is no longer
        // answered by the texture cache (TexturesFor).
        if (g.resolvedLatest.size() != had) g.resolveDestinations++;
        if (ring.frame != g.frames)
        {
            ring.frame = g.frames;
            ring.newest = (ring.newest + 1) % kFrameSlots;
        }
        return ring.copies[ring.newest];
    }

    // The copies a fetch reads: the depth's for a fetch of a depth format
    // (24_8 and 24_8_FLOAT), the colour's for any other, and whichever
    // there is where the address has only one.
    ResolveRing* ResolvedAt(const gpu::TextureFetch& fetch)
    {
        const bool depth = fetch.Format() == 22 || fetch.Format() == 23;
        auto found = g.resolvedLatest.find(ResolveKey(fetch.BaseAddress(), depth));
        if (found == g.resolvedLatest.end()) found = g.resolvedLatest.find(ResolveKey(fetch.BaseAddress(), !depth));
        return found == g.resolvedLatest.end() ? nullptr : found->second;
    }

    void DestroyResolveVolume(Resolved& resolved)
    {
        if (resolved.volumeView) vkDestroyImageView(g.device, resolved.volumeView, nullptr);
        if (resolved.volume) vkDestroyImage(g.device, resolved.volume, nullptr);
        if (resolved.volumeMemory) vkFreeMemory(g.device, resolved.volumeMemory, nullptr);
        resolved.volumeView = VK_NULL_HANDLE;
        resolved.volume = VK_NULL_HANDLE;
        resolved.volumeMemory = VK_NULL_HANDLE;
        resolved.volumeDepth = 0;
    }

    // `scale` is the surface's the copy comes out of: a copy is as many times
    // the title's size as that surface. `attachment`: a multisampled depth
    // surface is resolved into it (Resolved::attachmentView).
    bool MakeResolveImage(Resolved& into, uint32_t width, uint32_t height, uint32_t scale,
                          VkFormat format, bool depth = false, bool exact = false, bool attachment = false)
    {
        // Grow only within a frame: the second shadow cascade lands inside the
        // surface the first one made, and must not throw the first away.
        //
        // But the first resolve of a frame into this copy (`exact`) sizes it to
        // the surface exactly. The fetch normalises its coordinates over the
        // image, so an image wider than the surface stretches what it holds.
        const bool fits = (exact && !depth) ? into.width == width && into.height == height
                                            : into.width >= width && into.height >= height;
        const bool same = into.image && into.format == format && into.depth == depth && into.scale == scale &&
                          (into.attachmentView || !attachment);
        if (same && fits) return true;
        if ((!exact && same) ||
            (depth && into.image && into.format == format && into.depth == depth && into.scale == scale))
        {
            width = std::max(width, into.width);
            height = std::max(height, into.height);
        }
        // Rare -- a resolve destination that has to grow -- and both a submitted
        // slot and the buffer being recorded may still name the image being
        // replaced.
        if (into.image)
        {
            LOGI("renderer: %s resolve destination %ux%u (x%u, fmt=%d) replaced by %ux%u (fmt=%d)%s",
                depth ? "depth" : "colour", into.width, into.height, into.scale, int(into.format),
                width, height, int(format), exact ? " (exact)" : "");
            RetireBeforeDestroy(depth ? "a depth resolve destination" : "a colour resolve destination");
        }
        // The texture cache's set holds these views. Its own check -- the view
        // behind an id changed -- misses a replacement that gets the old handle
        // back, and an entry on the freed image is a texture read of unbacked
        // memory: the TCP page faults that hung the GPU in play and under capture.
        if (into.image) vk::textures::ForgetViews();
        if (into.view) vkDestroyImageView(g.device, into.view, nullptr);
        if (into.gammaView) vkDestroyImageView(g.device, into.gammaView, nullptr);
        if (into.attachmentView) vkDestroyImageView(g.device, into.attachmentView, nullptr);
        DestroyResolveVolume(into);
        if (into.image) vkDestroyImage(g.device, into.image, nullptr);
        if (into.memory) vkFreeMemory(g.device, into.memory, nullptr);
        into = Resolved{};
        g.resolveImagesMade++;

        VkImageCreateInfo info{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = { width * scale, height * scale, 1 };
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                     VK_IMAGE_USAGE_SAMPLED_BIT;
        if (attachment) info.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        // Two views of one image, so the format has to be allowed to differ from
        // the one the image was made with. The list is what lets a driver keep
        // the compression it would otherwise give up for a mutable image.
        const VkFormat srgb = depth ? VK_FORMAT_UNDEFINED
                                    : VkFormat(vk::formats::SrgbFormatFor(format));
        const VkFormat both[2] = { format, srgb };
        VkImageFormatListCreateInfo list{ VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO };
        list.viewFormatCount = 2;
        list.pViewFormats = both;
        if (srgb != VK_FORMAT_UNDEFINED)
        {
            info.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
            info.pNext = &list;
        }
        if (vkCreateImage(g.device, &info, nullptr, &into.image) != VK_SUCCESS) return false;

        VkMemoryRequirements needs{};
        vkGetImageMemoryRequirements(g.device, into.image, &needs);
        const uint32_t type = FindMemory(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (type == UINT32_MAX) return false;
        VkMemoryAllocateInfo allocate{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex = type;
        if (vkAllocateMemory(g.device, &allocate, nullptr, &into.memory) != VK_SUCCESS) return false;
        vkBindImageMemory(g.device, into.image, into.memory, 0);

        VkImageViewCreateInfo view{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        view.image = into.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        // Depth only: a view carrying stencil as well cannot be sampled.
        view.subresourceRange = { VkImageAspectFlags(depth ? VK_IMAGE_ASPECT_DEPTH_BIT
                                                           : VK_IMAGE_ASPECT_COLOR_BIT),
                                  0, 1, 0, 1 };
        if (vkCreateImageView(g.device, &view, nullptr, &into.view) != VK_SUCCESS) return false;
        if (attachment)
        {
            view.subresourceRange.aspectMask = kDepthAspects;
            if (vkCreateImageView(g.device, &view, nullptr, &into.attachmentView) != VK_SUCCESS) return false;
        }
        if (srgb != VK_FORMAT_UNDEFINED)
        {
            view.format = srgb;
            if (vkCreateImageView(g.device, &view, nullptr, &into.gammaView) != VK_SUCCESS)
                into.gammaView = VK_NULL_HANDLE;
        }
        into.format = format;
        into.width = width;
        into.height = height;
        into.scale = scale;
        into.depth = depth;
        LOGI("renderer: %ux%u image for a %s resolve destination", width * scale,
             height * scale,
             depth ? "depth" : "colour");
        return true;
    }
}

namespace vk::renderer::detail
{
    // Black Ops III grades the frame through a colour table 32 texels each
    // way, a volume. It draws the table every frame into a surface 32 wide
    // and 1,024 tall, resolves that and fetches the copy as a tiled volume:
    // the rows of the surface are not the volume's slices one under the
    // other, they are the volume's memory read as a tiled 2D texture's (the
    // table it draws from is stored so). A 2D copy bound where the shader
    // declares a volume gave the fallback, black, and the grading is the
    // frame's last step: the whole world was black behind the interface.
    //
    // So a copy a fetch has named a volume is also written into a volume:
    // block by block, each from where the two tilings put it in the surface.
    // A block is 16 texels by 8, within which both tilings keep texels side
    // by side (the plan checks the far corner of each, and gives up on a
    // shape where that is not so).
    struct VolumePlan
    {
        VolumeShape shape;
        uint32_t surfaceWidth = 0, surfaceHeight = 0, pitch = 0, bytesLog2 = 0, scale = 0;
        bool possible = false;
        std::vector<VkImageCopy> regions;
    };
    std::unordered_map<uint32_t, VolumePlan> g_volumePlans;

    const VolumePlan& PlanVolume(uint32_t destination, const VolumeShape& shape, uint32_t surfaceWidth,
                                 uint32_t surfaceHeight, uint32_t pitch, uint32_t bytesLog2, uint32_t scale)
    {
        constexpr uint32_t kAcross = 16, kDown = 8;
        VolumePlan& plan = g_volumePlans[destination];
        if (plan.shape == shape && plan.surfaceWidth == surfaceWidth && plan.surfaceHeight == surfaceHeight &&
            plan.pitch == pitch && plan.bytesLog2 == bytesLog2 && plan.scale == scale)
            return plan;
        plan = VolumePlan{ shape, surfaceWidth, surfaceHeight, pitch, bytesLog2, scale, false, {} };
        if (shape.width % kAcross || shape.height % kDown || surfaceWidth % kAcross || surfaceHeight % kDown ||
            uint64_t(shape.width) * shape.height * shape.depth > uint64_t(surfaceWidth) * surfaceHeight)
            return plan;
        const uint32_t pitch2D = (pitch + 31) & ~31u;
        std::unordered_map<int64_t, VkOffset2D> surfaceBlocks;
        for (uint32_t y = 0; y < surfaceHeight; y += kDown)
            for (uint32_t x = 0; x < surfaceWidth; x += kAcross)
                surfaceBlocks[gpu::TiledOffset2D(int32_t(x), int32_t(y), pitch2D, bytesLog2)] =
                    { int32_t(x), int32_t(y) };
        const uint32_t pitch3D = (shape.width + 31) & ~31u, height3D = (shape.height + 31) & ~31u;
        for (uint32_t z = 0; z < shape.depth; z++)
            for (uint32_t y = 0; y < shape.height; y += kDown)
                for (uint32_t x = 0; x < shape.width; x += kAcross)
                {
                    const auto from = surfaceBlocks.find(
                        gpu::TiledOffset3D(int32_t(x), int32_t(y), int32_t(z), pitch3D, height3D, bytesLog2));
                    if (from == surfaceBlocks.end()) return plan;
                    const VkOffset2D at = from->second;
                    if (gpu::TiledOffset3D(int32_t(x + kAcross - 1), int32_t(y + kDown - 1), int32_t(z), pitch3D,
                                           height3D, bytesLog2) !=
                        gpu::TiledOffset2D(at.x + int32_t(kAcross) - 1, at.y + int32_t(kDown) - 1, pitch2D,
                                           bytesLog2))
                        return plan;
                    VkImageCopy copy{};
                    copy.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
                    copy.srcOffset = Scaled(at.x, at.y, 0, scale);
                    copy.dstSubresource = copy.srcSubresource;
                    copy.dstOffset = Scaled(int32_t(x), int32_t(y), int32_t(z), scale);
                    copy.extent = { kAcross * scale, kDown * scale, 1 };
                    plan.regions.push_back(copy);
                }
        // Blocks that lie side by side in the surface and in the volume are
        // one copy: the table is copied every frame, and a mobile chip takes
        // each region of a copy as a pass of its own.
        const auto joins = [](const VkImageCopy& a, const VkImageCopy& b, bool across)
        {
            if (a.dstOffset.z != b.dstOffset.z) return false;
            if (across)
                return a.dstOffset.y == b.dstOffset.y && a.srcOffset.y == b.srcOffset.y &&
                       a.extent.height == b.extent.height &&
                       a.dstOffset.x + int32_t(a.extent.width) == b.dstOffset.x &&
                       a.srcOffset.x + int32_t(a.extent.width) == b.srcOffset.x;
            return a.dstOffset.x == b.dstOffset.x && a.srcOffset.x == b.srcOffset.x &&
                   a.extent.width == b.extent.width &&
                   a.dstOffset.y + int32_t(a.extent.height) == b.dstOffset.y &&
                   a.srcOffset.y + int32_t(a.extent.height) == b.srcOffset.y;
        };
        for (const bool across : { true, false })
            for (size_t a = 0; a < plan.regions.size(); a++)
                for (size_t b = 0; b < plan.regions.size();)
                {
                    if (a == b || !joins(plan.regions[a], plan.regions[b], across)) { b++; continue; }
                    if (across) plan.regions[a].extent.width += plan.regions[b].extent.width;
                    else plan.regions[a].extent.height += plan.regions[b].extent.height;
                    plan.regions.erase(plan.regions.begin() + ptrdiff_t(b));
                    if (b < a) a--;
                    // The block just joined may have a neighbour passed over before.
                    b = 0;
                }
        LOGI("renderer: the %ux%ux%u volume at %08X is copied out of its %ux%u surface in %zu pieces", shape.width,
             shape.height, shape.depth, destination, surfaceWidth, surfaceHeight, plan.regions.size());
        plan.possible = true;
        return plan;
    }

    bool MakeResolveVolume(Resolved& into, const VolumeShape& shape)
    {
        if (into.volume && into.volumeDepth == shape.depth) return true;
        // Made once for each copy, and again only with the copy itself
        // (MakeResolveImage, which has waited for the GPU by then).
        VkImageCreateInfo info{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        info.imageType = VK_IMAGE_TYPE_3D;
        info.format = into.format;
        info.extent = { shape.width * into.scale, shape.height * into.scale, shape.depth };
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkMemoryRequirements needs{};
        VkMemoryAllocateInfo allocate{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        VkImageViewCreateInfo view{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        view.viewType = VK_IMAGE_VIEW_TYPE_3D;
        view.format = into.format;
        view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        const auto made = [&] {
            if (vkCreateImage(g.device, &info, nullptr, &into.volume) != VK_SUCCESS) return false;
            vkGetImageMemoryRequirements(g.device, into.volume, &needs);
            allocate.allocationSize = needs.size;
            allocate.memoryTypeIndex = FindMemory(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            if (allocate.memoryTypeIndex == UINT32_MAX ||
                vkAllocateMemory(g.device, &allocate, nullptr, &into.volumeMemory) != VK_SUCCESS ||
                vkBindImageMemory(g.device, into.volume, into.volumeMemory, 0) != VK_SUCCESS)
                return false;
            view.image = into.volume;
            return vkCreateImageView(g.device, &view, nullptr, &into.volumeView) == VK_SUCCESS;
        };
        if (!made()) { DestroyResolveVolume(into); return false; }
        into.volumeDepth = shape.depth;
        LOGI("renderer: %ux%ux%u volume for a colour resolve destination the title fetches as one",
             info.extent.width, info.extent.height, info.extent.depth);
        return true;
    }

    // With `into` just written and readable by shaders, and left so.
    void FillResolveVolume(Resolved& into, uint32_t destination, uint32_t pitch, uint32_t bytesLog2)
    {
        const auto shape = g.fetchedVolume.find(destination);
        if (shape == g.fetchedVolume.end()) return;
        const VolumePlan& plan = PlanVolume(destination, shape->second, into.width, into.height, pitch,
                                            bytesLog2, into.scale);
        if (!plan.possible)
        {
            static bool said = false;
            if (!std::exchange(said, true))
                LOGW("renderer: the texture at %08X is fetched as a %ux%ux%u volume, which the %ux%u surface"
                     " resolved there cannot be read as", destination, shape->second.width,
                     shape->second.height, shape->second.depth, into.width, into.height);
            return;
        }
        if (!MakeResolveVolume(into, shape->second)) return;
        RecordBarrier(into.image, VK_IMAGE_ASPECT_COLOR_BIT,
                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                      ReadStages(), VK_PIPELINE_STAGE_TRANSFER_BIT);
        // After the draws that sampled the volume's last contents.
        RecordBarrier(into.volume, VK_IMAGE_ASPECT_COLOR_BIT,
                      VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      0, VK_ACCESS_TRANSFER_WRITE_BIT, ReadStages(), VK_PIPELINE_STAGE_TRANSFER_BIT);
        const VkImage from = into.image, volume = into.volume;
        // The plan is kept for the destination and outlives the recording.
        const std::vector<VkImageCopy>* regions = &plan.regions;
        Record([=](VkCommandBuffer command) {
            vkCmdCopyImage(command, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           volume, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(regions->size()),
                           regions->data());
        });
        RecordBarrier(into.volume, VK_IMAGE_ASPECT_COLOR_BIT,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, ReadStages());
        RecordBarrier(into.image, VK_IMAGE_ASPECT_COLOR_BIT,
                      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, ReadStages());
    }
}

#ifdef AW_TITLE
namespace vk::renderer::detail
{
    // Advanced Warfare's exposure is worked out by the processor: each frame
    // the scene's luminance is drawn down to 16x16 texels of one float,
    // resolved, and the title reads the texture's memory for the next frame's
    // exposure. A resolve here fills a Vulkan image and guest memory keeps its
    // zeroes, a scene the title takes for pitch dark and opens the exposure
    // all the way for. So that one resolve, and no other (the frame's are
    // megabytes), is also copied into a buffer the host can read and written
    // to the destination once the GPU has finished the submission it went
    // out in. Nothing waits for it: the title gets the luminance a frame or
    // two late (the report says how late), which an adaptation spread over
    // many frames does not show.
    //
    // Under MW2_SCALE the surface is that many times wider and taller, and
    // the title still reads 16x16: each of its texels is written as the mean
    // of the texels drawn for it. Without it a match at 2x is the same
    // white wash.
    constexpr uint32_t kLuminanceFormat = 36;       // k_32_FLOAT
    constexpr uint32_t kLuminanceTexels = 1024;     // the most one copy holds, in the title's texels
    constexpr uint32_t kLuminanceCopies = 16;       // two a frame, a few frames in flight

    struct LuminanceCopy
    {
        uint32_t destination = 0, pitch = 0, x = 0, y = 0, width = 0, height = 0, endian = 0;
        uint32_t scale = 1;         // how many times wider and taller the copy is than the title's rectangle
        uint32_t place = 0;         // which of the buffer's kLuminanceCopies
        uint32_t slot = 0;
        uint64_t serial = 0, frame = 0;
    };
    std::vector<LuminanceCopy> g_luminanceCopies;

    // One copy's room in the buffer: the title's texels at the renderer's scale.
    size_t LuminancePlaceBytes() { return size_t(kLuminanceTexels) * g.scale * g.scale * 4; }

    bool MakeLuminanceBack()
    {
        if (g.luminanceBack) return g.luminanceBackMapped != nullptr;
        const VkDeviceSize bytes = VkDeviceSize(kLuminanceCopies) * LuminancePlaceBytes();
        VkBufferCreateInfo info{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
        info.size = bytes;
        info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (vkCreateBuffer(g.device, &info, nullptr, &g.luminanceBack) != VK_SUCCESS) return false;
        VkMemoryRequirements needs{};
        vkGetBufferMemoryRequirements(g.device, g.luminanceBack, &needs);
        const VkMemoryPropertyFlags visible = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        uint32_t type = FindMemory(needs.memoryTypeBits, visible | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        if (type == UINT32_MAX) type = FindMemory(needs.memoryTypeBits, visible);
        VkMemoryAllocateInfo allocate{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        allocate.allocationSize = needs.size;
        allocate.memoryTypeIndex = type;
        void* mapped = nullptr;
        if (type == UINT32_MAX ||
            vkAllocateMemory(g.device, &allocate, nullptr, &g.luminanceBackMemory) != VK_SUCCESS ||
            vkBindBufferMemory(g.device, g.luminanceBack, g.luminanceBackMemory, 0) != VK_SUCCESS ||
            vkMapMemory(g.device, g.luminanceBackMemory, 0, bytes, 0, &mapped) != VK_SUCCESS)
        {
            LOGW("renderer: no buffer to read the scene's luminance back into; the exposure stays open");
            return false;
        }
        g.luminanceBackMapped = static_cast<const uint8_t*>(mapped);
        return true;
    }

    // Writes the copies the GPU has finished where their resolves were sent.
    // The texture is tiled, as every resolve destination is, and its dwords
    // are in the order the destination asked for.
    void DeliverLuminance()
    {
        size_t kept = 0;
        for (const LuminanceCopy& copy : g_luminanceCopies)
        {
            if (!SubmissionFinished(copy.slot, copy.serial)) { g_luminanceCopies[kept++] = copy; continue; }
            uint8_t* texture = guest::Base() + kernel::FromPhysical(copy.destination);
            const uint8_t* from = g.luminanceBackMapped + size_t(copy.place) * LuminancePlaceBytes();
            const size_t row = size_t(copy.width) * copy.scale;
            // What the title is given, said now and then: an exposure that is
            // wrong on one driver shows here as a luminance unlike another's.
            float lo = 1e30f, hi = -1e30f, total = 0.0f;
            uint32_t notNumbers = 0;
            for (uint32_t y = 0; y < copy.height; y++)
                for (uint32_t x = 0; x < copy.width; x++)
                {
                    float sum = 0.0f;
                    for (uint32_t v = 0; v < copy.scale; v++)
                        for (uint32_t u = 0; u < copy.scale; u++)
                        {
                            float drawn;
                            std::memcpy(&drawn, from + ((size_t(y) * copy.scale + v) * row + x * copy.scale + u) * 4, 4);
                            sum += drawn;
                        }
                    const float mean = sum / float(copy.scale * copy.scale);
                    uint32_t texel;
                    std::memcpy(&texel, &mean, 4);
                    // By its bits: fast-math builds may take x != x as false.
                    if ((texel & 0x7F800000u) == 0x7F800000u && (texel & 0x007FFFFFu)) notNumbers++;
                    else { lo = std::min(lo, mean); hi = std::max(hi, mean); total += mean; }
                    switch (copy.endian)
                    {
                    case 1: texel = ((texel & 0x00FF00FFu) << 8) | ((texel >> 8) & 0x00FF00FFu); break;
                    case 2: texel = __builtin_bswap32(texel); break;
                    case 3: texel = (texel << 16) | (texel >> 16); break;
                    default: break;
                    }
                    std::memcpy(texture + gpu::TiledOffset2D(int32_t(copy.x + x), int32_t(copy.y + y),
                                                             copy.pitch, 2), &texel, 4);
                }
            if (!g.luminanceWrites)
                LOGI("renderer: the scene's luminance (%ux%u floats) is written back to %08X for the title's"
                     " exposure", copy.width, copy.height, copy.destination);
            if (g.luminanceWrites % 3600 == 0)
            {
                const uint32_t texels = copy.width * copy.height;
                LOGI("renderer: the scene's luminance as written back (write %llu): mean %.4f, %.4f..%.4f,"
                     " %u of %u texels not a number", (unsigned long long)g.luminanceWrites,
                     texels > notNumbers ? double(total) / double(texels - notNumbers) : 0.0,
                     hi >= lo ? double(lo) : 0.0, hi >= lo ? double(hi) : 0.0, notNumbers, texels);
            }
            g.luminanceWrites++;
            g.luminanceFramesLate += g.frames - copy.frame;
        }
        g_luminanceCopies.resize(kept);
    }

    // Called with `image` readable (TRANSFER_SRC_OPTIMAL), in the resolve's
    // own copy; the rectangle is in the title's texels and `scale` is the
    // surface's. A copy with no place free in the buffer is left out: the
    // title keeps the luminance it last got.
    void ReadLuminanceBack(VkImage image, const gpu::RegisterFile& r, uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height, uint32_t scale)
    {
        const gpu::CopyDestInfo info{ r[gpu::RB_COPY_DEST_INFO] };
        const gpu::CopyDestPitch pitch{ r[gpu::RB_COPY_DEST_PITCH] };
        if (info.Format() != kLuminanceFormat || width * height > kLuminanceTexels || scale > g.scale ||
            !MakeLuminanceBack())
            return;
        uint32_t place = 0;
        const auto taken = [&](const LuminanceCopy& copy) { return copy.place == place; };
        while (place < kLuminanceCopies &&
               std::any_of(g_luminanceCopies.begin(), g_luminanceCopies.end(), taken))
            place++;
        if (place == kLuminanceCopies) return;
        VkBufferImageCopy region{};
        region.bufferOffset = VkDeviceSize(place) * LuminancePlaceBytes();
        region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        region.imageOffset = Scaled(int32_t(x), int32_t(y), 0, scale);
        region.imageExtent = { width * scale, height * scale, 1 };
        const VkBuffer buffer = g.luminanceBack;
        // The processor reads the copy once the fence has signalled, which
        // makes it visible to the processor only with this barrier (host_read.h).
        const VkBufferMemoryBarrier toHost =
            vk::host_read::AfterTransfer(buffer, region.bufferOffset, LuminancePlaceBytes());
        Record([=](VkCommandBuffer command) {
            vkCmdCopyImageToBuffer(command, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
            vkCmdPipelineBarrier(command, vk::host_read::kFrom, vk::host_read::kTo, 0, 0, nullptr, 1, &toHost,
                                 0, nullptr);
        });
        g_luminanceCopies.push_back({ r[gpu::RB_COPY_DEST_BASE] & ~0xFFFu, pitch.Pitch(), x, y, width, height,
                                      info.Endian(), scale, place, g.slot, g.submissionSerial + 1, g.frames });
    }
}
#endif

using namespace vk::renderer::detail;

#if defined(BULLY_TITLE)
namespace
{
    // 0: original post processing, 1: restore scene before HUD, 2: raw scene.
    uint32_t SceneView()
    {
        static const uint32_t mode = [] {
            uint32_t selected = 1;
#ifdef MW3_PS4_BOOT
            if (auto* file = std::fopen("/data/bully-se-ps4/scene-view.txt", "r"))
            {
                const int digit = std::fgetc(file);
                std::fclose(file);
                if (digit >= '0' && digit <= '2') selected = uint32_t(digit - '0');
            }
#endif
            LOGI("scene-view: mode=%u", selected);
            return selected;
        }();
        return mode;
    }

    Resolved* CurrentScene()
    {
        if (!g.composite.Ready(g.frames)) return nullptr;
        const auto found = g.resolvedLatest.find(ResolveKey(g.composite.scene, false));
        if (found == g.resolvedLatest.end()) return nullptr;
        ResolveRing& ring = *found->second;
        Resolved& scene = ring.copies[ring.newest];
        if (!scene.image || scene.writtenFrame != g.frames || scene.width != 1280 ||
            scene.height != 720 || scene.from.pitch != 640 || scene.from.samples != 2) return nullptr;
        return &scene;
    }

    // Replace the composite before its resolve so both the next texture
    // read and later draws into the attachment see the same scene.
    void RestoreScene(Target& target)
    {
        const Resolved* scene = CurrentScene();
        if (!scene || scene->format != target.format || scene->scale != target.scale ||
            target.samples != VK_SAMPLE_COUNT_1_BIT || target.width < 1280 || target.height < 720) return;
        const VkImage src = scene->image, dst = target.image;
        constexpr auto colour = VK_IMAGE_ASPECT_COLOR_BIT;
        constexpr auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
        RecordBarrier(src, colour, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                      ReadStages() | transfer, transfer);
        RecordBarrier(dst, colour, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      kColourAccess, VK_ACCESS_TRANSFER_WRITE_BIT, kColourStages, transfer);
        VkImageCopy copy{};
        copy.srcSubresource = copy.dstSubresource = { colour, 0, 0, 1 };
        copy.extent = { 1280 * target.scale, 720 * target.scale, 1 };
        Record([=](VkCommandBuffer command) {
            vkCmdCopyImage(command, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        });
        RecordBarrier(src, colour, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT, transfer, ReadStages());
        RecordBarrier(dst, colour, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT, kColourAccess | VK_ACCESS_TRANSFER_READ_BIT,
                      transfer, kColourStages | transfer);
        static bool logged = false;
        if (!logged)
        {
            LOGI("scene-view: restored before HUD f=%llu scene=%08X front=%08X",
                 (unsigned long long)g.frames, g.composite.scene, g.composite.front);
            logged = true;
        }
    }

    uint64_t g_traceStartFrame = UINT64_MAX;
    uint32_t g_traceLines = 0;

    bool FrameTraceOn(uint64_t frame, bool trigger)
    {
        if (g_traceStartFrame == UINT64_MAX && trigger) g_traceStartFrame = frame;
        if (g_traceStartFrame == UINT64_MAX || frame > g_traceStartFrame + 11 || g_traceLines >= 250)
            return false;
        ++g_traceLines;
        return true;
    }

    // Draws made into each quarter of the tiled frame, for the loading-screen
    // flicker: a line whenever the pattern changes.
    uint64_t g_tileDraws[4]{};
    bully::TileDiag g_tileDiagByQuad[4]{};
    uint64_t g_tileSeen = 0, g_tileFrame = UINT64_MAX;

    void NoteTile(uint64_t frame, uint32_t quarter, uint64_t drawsSoFar, const bully::TileDiag& diag)
    {
        if (frame != g_tileFrame)
        {
            g_tileFrame = frame;
            g_tileSeen = 0;
            for (auto& d : g_tileDraws) d = 0;
            for (auto& td : g_tileDiagByQuad) td = {};
        }
        g_tileDraws[quarter] = drawsSoFar - g_tileSeen;
        g_tileDiagByQuad[quarter] = diag;
        g_tileSeen = drawsSoFar;
    }

    void ReportTiles(uint64_t frame)
    {
        if (frame != g_tileFrame) return;
        if (frame >= 920 && !bully::Pm4DumpDone())
        {
            if (!bully::g_pm4DumpedQuarter && g_tileDraws[0] > 0 &&
                g_tileDraws[1] == 0 && g_tileDraws[2] == 0 && g_tileDraws[3] == 0)
            {
                bully::g_pm4DumpedQuarter = true;
                bully::DumpPm4PredEvents("quarter", frame);
            }
            else if (!bully::g_pm4DumpedMulti && g_tileDraws[0] > 0 &&
                     (g_tileDraws[1] > 0 || g_tileDraws[2] > 0 || g_tileDraws[3] > 0))
            {
                bully::g_pm4DumpedMulti = true;
                bully::DumpPm4PredEvents("multi", frame);
            }
        }
        static uint64_t last[4] = { ~0ull, ~0ull, ~0ull, ~0ull };
        static uint32_t lines = 0;
        bool same = true;
        for (int i = 0; i < 4; ++i) same = same && last[i] == g_tileDraws[i];
        if (same || lines >= 400) return;
        ++lines;
        for (int i = 0; i < 4; ++i) last[i] = g_tileDraws[i];
        bully::Trace("tiles f=%llu draws TL=%llu TR=%llu BL=%llu BR=%llu", (unsigned long long)frame,
                     (unsigned long long)last[0], (unsigned long long)last[1],
                     (unsigned long long)last[2], (unsigned long long)last[3]);
        const auto& a = g_tileDiagByQuad[0];
        const auto& b = g_tileDiagByQuad[1];
        const auto& c = g_tileDiagByQuad[2];
        const auto& d = g_tileDiagByQuad[3];
        bully::Trace("tinfo f=%llu TL(dp=%u/%u/%u pr=%u ps=%u dps=%u bm=%llX bs=%llX) TR(dp=%u/%u/%u pr=%u ps=%u dps=%u bm=%llX bs=%llX) BL(dp=%u/%u/%u pr=%u ps=%u dps=%u) BR(dp=%u/%u/%u pr=%u ps=%u dps=%u)",
                     (unsigned long long)frame,
                     a.drawPkts, a.drawColour, a.drawOther, a.predRun, a.predSkip, a.drawPredSkip,
                     (unsigned long long)a.binMask, (unsigned long long)a.binSelect,
                     b.drawPkts, b.drawColour, b.drawOther, b.predRun, b.predSkip, b.drawPredSkip,
                     (unsigned long long)b.binMask, (unsigned long long)b.binSelect,
                     c.drawPkts, c.drawColour, c.drawOther, c.predRun, c.predSkip, c.drawPredSkip,
                     d.drawPkts, d.drawColour, d.drawOther, d.predRun, d.predSkip, d.drawPredSkip);
    }
}
#endif

void vk::renderer::Resolve(const gpu::RegisterFile& r)
{
    Stopwatch watch(g.resolveNanoseconds);
    if (!g.device) return;
#ifdef AW_TITLE
    DeliverLuminance();
#endif
    g.resolveEpoch++;
    const gpu::CopyControl control{ r[gpu::RB_COPY_CONTROL] };
    // Resolve reads the raw destination rectangle before PA_SC_WINDOW_OFFSET;
    // predicated tiling shifts RB_COPY_DEST_BASE by the macro-tile offset while
    // keeping PA_SC_WINDOW_SCISSOR in full-surface coordinates.
    const gpu::ScissorCorner rawTL{ r[gpu::PA_SC_WINDOW_SCISSOR_TL] };
    const gpu::ScissorCorner rawBR{ r[gpu::PA_SC_WINDOW_SCISSOR_BR] };
    VkRect2D rect{};
    rect.offset = { int32_t(rawTL.X()), int32_t(rawTL.Y()) };
    rect.extent = { rawBR.X() > rawTL.X() ? rawBR.X() - rawTL.X() : 0u,
                    rawBR.Y() > rawTL.Y() ? rawBR.Y() - rawTL.Y() : 0u };
    const uint32_t winReg = r[gpu::PA_SC_WINDOW_OFFSET];
    const int32_t winOffX = gpu::WindowOffsetX(winReg);
    const int32_t winOffY = gpu::WindowOffsetY(winReg);
    const bool winOffEnabled = (rawTL.value & 0x80000000u) == 0;
    const auto tiledSrcOffset = [&](uint32_t srcW, uint32_t srcH, bool tiled) -> VkOffset2D {
        if (!tiled) return rect.offset;
        int32_t sx = rect.offset.x + (winOffEnabled ? winOffX : 0);
        int32_t sy = rect.offset.y + (winOffEnabled ? winOffY : 0);
        if (sx < 0 || uint32_t(sx) >= srcW) sx = 0;
        if (sy < 0 || uint32_t(sy) >= srcH) sy = 0;
        return { sx, sy };
    };
    const uint32_t destination = r[gpu::RB_COPY_DEST_BASE] & ~0xFFFu;
    const gpu::SurfaceInfo surface{ r[gpu::RB_SURFACE_INFO] };
    const gpu::ColorInfo colour{ r[gpu::RB_COLOR_INFO] };
    // The title reads the scene's depth back as an ordinary texture: a soft
    // particle fades where it meets geometry, and one that cannot find the depth
    // does not fade at all. Skipping this resolve is why the sprites are opaque
    // and the frame sits under a white wash.
    if (control.FromDepth())
    {
        const gpu::DepthInfo depthInfo{ r[gpu::RB_DEPTH_INFO] };
        Target* from = FindTarget(DepthKey(depthInfo.BaseTile(), uint32_t(g.depthFormat),
                                           surface.MsaaSamples(),
                                           PassScale(r[gpu::RB_DEPTH_INFO], surface.MsaaSamples())));
        if (!from) { Skip("resolve of a depth surface never drawn into"); SubmitIfFilling(); return; }
        if (!g.recording && !BeginFrame()) { Skip("no command buffer"); return; }
        g.resolves++;
        EndPass();
        PassTimesMark("at a depth resolve's start");

        // The sun shadow map is one 1024x2048 surface holding two cascades, and
        // the title fills it with two resolves: the first to the surface's base,
        // the second to its lower half, four megabytes on, describing itself as
        // a surface of its own. The world's shaders then bind the whole thing,
        // at the first address, as one texture. Keeping an image per resolve
        // address gave that fetch the first cascade alone, stretched over the
        // lookup for both -- every shadow the near cascade casts landed twice as
        // far down the atlas as it should, and the far cascade was never read.
        // So a resolve that lands inside a surface an earlier resolve this frame
        // started is copied into that surface's image, at the row it lands on.
        const gpu::CopyDestPitch destPitch{ r[gpu::RB_COPY_DEST_PITCH] };
        const gpu::CopyDestInfo destInfo{ r[gpu::RB_COPY_DEST_INFO] };
        const uint32_t texelBytes = std::max(1u, gpu::TextureFormatOf(destInfo.Format()).bitsPerBlock / 8);
        const uint32_t rowBytes = destPitch.Pitch() * texelBytes;
        const uint32_t destX = uint32_t(rect.offset.x);
        const uint32_t tileByteOffset = uint32_t(rect.offset.y) * rowBytes +
                                        (destX / 32u) * 1024u * texelBytes;
        const uint32_t surfPitch = destPitch.Pitch() ? std::min(destPitch.Pitch(), 4096u)
                                                     : destX + rect.extent.width;
        const bool tiled = from->width < surfPitch &&
                           (destX % 32u) == 0 && (uint32_t(rect.offset.y) % 32u) == 0 &&
                           rowBytes && tileByteOffset <= destination;
        const VkOffset2D srcAt = tiledSrcOffset(from->width, from->height, tiled);
        uint32_t surfaceBase = tiled ? ((destination - tileByteOffset) & ~0xFFFu) : destination, row = 0;
        if (!tiled)
        {
            for (const auto& [base, known] : g.resolveSurfaces)
                if (known.frame == g.frames && base < destination &&
                    destination - base < known.bytes && known.rowBytes == rowBytes && rowBytes &&
                    (destination - base) % rowBytes == 0)
                {
                    surfaceBase = base;
                    row = (destination - base) / rowBytes;
                    break;
                }
            if (surfaceBase == destination && rowBytes)
                g.resolveSurfaces[destination] = { rowBytes * std::min(destPitch.Height(), 8192u),
                                                   rowBytes, g.frames };
        }

        // A rectangle taller than the surface goes on into the surface that
        // lies after it in EDRAM, where there is one. Black Ops III's two
        // shadow maps are 1,024 rows each, one after the other, and one
        // resolve 2,048 rows tall copies both out as the one texture the
        // world's shaders read; a surface here is an image, and the copy
        // held the first map alone, the second half of it empty.
        // `rows` is how many rows of EDRAM, from the first surface's first,
        // lie before the surface asked for.
        const uint32_t bottom = uint32_t(srcAt.y) + rect.extent.height;
        const uint32_t tilesAcross = ((surface.Pitch() << (surface.MsaaSamples() == 2 ? 1 : 0)) + 79) / 80;
        const auto after = [&](uint32_t rows) -> Target* {
            if (tiled || rows >= bottom || srcAt.y) return nullptr;
            const uint32_t tile = depthInfo.BaseTile() +
                                  ((rows << (surface.MsaaSamples() ? 1 : 0)) + 15) / 16 * tilesAcross;
            Target* const next = FindTarget(DepthKey(tile, uint32_t(g.depthFormat), surface.MsaaSamples(),
                                                     from->scale));
            return next && next->scale == from->scale && next->samples == from->samples ? next : nullptr;
        };
        // Rows the surface lacks and no other holds are the surface's own,
        // which a draw with no scissor then grows to.
        if (!after(from->height)) from->rowsRead = std::max(from->rowsRead, bottom);
        // What of its own rows it has been read to, as a colour surface's is kept.
        from->rowsRead = std::max(from->rowsRead, std::min(bottom, from->height));

        uint32_t width = std::min(rect.extent.width, from->width > uint32_t(srcAt.x) ? from->width - uint32_t(srcAt.x) : 0u);
        uint32_t height = std::min(rect.extent.height, from->height > uint32_t(srcAt.y) ? from->height - uint32_t(srcAt.y) : 0u);

        // A resolve lands where its rectangle sits: one that starts 16 rows down
        // the EDRAM surface starts 16 rows down the texture too, as Xenia's
        // copy_dest_coordinate_info has it. The shadow cascades are resolved
        // from the draw scissor rounded down to 8, which moves with the camera;
        // writing them at row 0 moved every shadow the atlas casts by that many
        // texels, and by a different amount as the view turned.
        const uint32_t destY = row + uint32_t(rect.offset.y);

        Resolved& into = ResolveCopyFor(surfaceBase, true, from->format);
        // Sized for the whole surface, so the lower half has somewhere to go.
        const uint32_t imageWidth = std::max(destX + width, std::min(destPitch.Pitch(), 4096u));
        const uint32_t imageHeight = std::max(destY + height,
                                              std::min(destPitch.Height(), 4096u));
        const bool firstThisFrame = into.writtenFrame != g.frames;
        // A multisampled surface is resolved straight into the copy, which a
        // rendering instance's resolve can do only where the rectangle sits
        // in the surface: at its first row (the scene's depth, every frame).
        // The copy has to be an attachment for it, and one that is not is
        // made again only at the frame's first resolve into it: later, that
        // would lose what the frame's earlier resolves put there. A copy
        // landing further down, or into such an image, goes through the
        // surface's twin.
        const bool direct = !tiled && from->samples != VK_SAMPLE_COUNT_1_BIT && row == 0 &&
                            srcAt.x == int32_t(destX) && srcAt.y == int32_t(destY) &&
                            (firstThisFrame || into.attachmentView);
        if (!destination || !width || !height ||
            !MakeResolveImage(into, imageWidth, imageHeight, from->scale, from->format, true, firstThisFrame,
                              direct))
        {
#if defined(BULLY_TITLE)
            static uint32_t s_dskip = 0;
            if (s_dskip++ < 4)
                LOGW("resolve-diag depth skip: dst=%08X base=%08X rect=(%d,%d %ux%u) srcAt=(%d,%d) win=%08X src=%ux%u surf=%ux%u wh=%ux%u tiled=%d direct=%d",
                     destination, surfaceBase, rect.offset.x, rect.offset.y, rect.extent.width, rect.extent.height,
                     srcAt.x, srcAt.y, winReg, from->width, from->height, destPitch.Pitch(), destPitch.Height(),
                     width, height, tiled ? 1 : 0, direct ? 1 : 0);
#endif
            Skip("depth resolve destination image");
            SubmitIfFilling();
            return;
        }
#if defined(BULLY_TITLE)
        if (FrameTraceOn(g.frames, false))
            bully::Trace("ft d f=%llu dst=%08X->%08X src=(%d,%d) da=(%u,%u) %ux%u sw=%ux%u p=%u win=%08X tl=%08X br=%08X clr=%u t=%d first=%d wf=%llu",
                         (unsigned long long)g.frames, destination, surfaceBase, srcAt.x, srcAt.y, destX, destY,
                         width, height, from->width, from->height, destPitch.Pitch(), winReg, rawTL.value, rawBR.value,
                         control.ClearsDepth() ? 1u : 0u, tiled ? 1 : 0, firstThisFrame ? 1 : 0,
                         (unsigned long long)into.writtenFrame);
        if (tiled)
        {
            static uint32_t s_dtileMask = 0;
            static constexpr const char* kQuad[4] = { "TL", "TR", "BL", "BR" };
            const uint32_t idx = (destX > 0 ? 1u : 0u) | (destY > 0 ? 2u : 0u);
            const uint32_t bit = 1u << idx;
            if ((s_dtileMask & bit) == 0)
            {
                s_dtileMask |= bit;
                LOGI("resolve-diag depth %s: dst=%08X->%08X srcAt=(%d,%d) dstAt=(%u,%u) %ux%u win=%08X tl=%08X src=%ux%u surf=%ux%u",
                     kQuad[idx], destination, surfaceBase, srcAt.x, srcAt.y, destX, destY, width, height,
                     winReg, rawTL.value, from->width, from->height, imageWidth, imageHeight);
            }
        }
#endif
        if (!from->depthWrites && into.writtenFrame == g.frames)
        {
#if defined(BULLY_TITLE)
            static bool logged = false;
            if (!logged)
            {
                logged = true;
                LOGK("resolve-diag skipped dummy depth overwrite dst=%08X srcTile=%u (%ux%u %ux) draws=%llu",
                     surfaceBase, depthInfo.BaseTile(), from->width, from->height, unsigned(from->samples),
                     (unsigned long long)from->draws);
            }
#endif
            // Suppressing the copy must still honour the guest's source clears.
            ClearAfterResolve(r, control);
            Skip("dummy depth resolve overwrite");
            SubmitIfFilling();
            return;
        }
#if defined(BULLY_TITLE)
        // Bully's post passes resolve their own, empty, depth surfaces to the
        // address the tiled scene's depth is at. Copied, they leave zeros there
        // for the next frame's shaders to read. The clears the resolve asks for
        // still happen.
        if (into.tiledSceneFrame == g.frames && into.tiledSceneTile != depthInfo.BaseTile())
        {
            static uint32_t logged = 0;
            if (logged < 8)
            {
                logged++;
                LOGK("resolve-diag kept scene depth at %08X: srcTile=%u (%ux%u) command=%u clears=%u",
                     surfaceBase, depthInfo.BaseTile(), from->width, from->height, control.Command(),
                     control.ClearsDepth() ? 1u : 0u);
            }
            ClearAfterResolve(r, control);
            if (!SubmitIfFilling()) Skip("frame submission failed");
            return;
        }
        if (tiled && (destX > 0 || destY > 0))
        {
            into.tiledSceneFrame = g.frames;
            into.tiledSceneTile = depthInfo.BaseTile();
        }
#endif
        width = std::min(width, into.width > destX ? into.width - destX : 0u);
        height = std::min(height, into.height > destY ? into.height - destY : 0u);
        bool keep = into.writtenFrame == g.frames || (tiled && into.writtenFrame != UINT64_MAX);
#if defined(BULLY_TITLE)
        if (ResetTiledHistory(true, tiled, firstThisFrame))
        {
            ClearTiledHistory(into, surfaceBase);
            keep = true;
        }
#endif
        into.writtenFrame = g.frames;
        // The second cascade keeps the first: it comes out of the layout the
        // first left it in rather than out of UNDEFINED, which may discard.
        const VkImageLayout before = keep ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;

        // What a copy out of one surface is, where the copy is not the
        // surface's own resolve attachment: `rows` of `source` from `at`, to
        // row `toY` of the copy, which is left for the shaders to read.
        const auto copyOut = [&](Target& source, VkOffset2D at, uint32_t toY, uint32_t across, uint32_t rows,
                                 VkImageLayout layout) {
            VkImage fromImage = BeginReadingDepth(source, at, across, rows);
            if (!fromImage) return false;
            // Layouts change for both aspects together.
            RecordBarrier(into.image, kDepthAspects, layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          0, VK_ACCESS_TRANSFER_WRITE_BIT, ReadStages(), VK_PIPELINE_STAGE_TRANSFER_BIT);

            // A copy rather than a blit: depth cannot be filtered on the way
            // through, and a plain copy asks nothing of the format beyond being
            // transferable. Of the depth alone: the copy is sampled through a
            // depth-only view, so its stencil is never read. The scene's
            // depth drawn smaller is stretched as its colour is, unfiltered.
            const VkImage intoImage = into.image;
            if (DrawnSmaller(source))
            {
                const VkImageBlit blit = SceneBlit(source, VK_IMAGE_ASPECT_DEPTH_BIT, at,
                                                   { int32_t(destX), int32_t(toY) }, across, rows);
                Record([=](VkCommandBuffer command) {
                    vkCmdBlitImage(command, fromImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                   intoImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
                });
            }
            else
            {
                VkImageCopy copy{};
                copy.srcSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 };
                copy.srcOffset = Scaled(at.x, at.y, 0, source.scale);
                copy.dstSubresource = copy.srcSubresource;
                copy.dstOffset = Scaled(int32_t(destX), int32_t(toY), 0, source.scale);
                copy.extent = { across * source.scale, rows * source.scale, 1 };
                Record([=](VkCommandBuffer command) {
                    vkCmdCopyImage(command, fromImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                   intoImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
                });
            }

            RecordBarrier(into.image, kDepthAspects,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT, ReadStages());
            EndReadingDepth(source);
            return true;
        };

        if (direct)
            ResolveDepthInto(*from, srcAt, width, height, into.image, into.attachmentView, before,
                             ReadStages(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_READ_BIT,
                             ReadStages());
        else if (!copyOut(*from, srcAt, destY, width, height, before))
        {
            Skip("depth resolve of a multisampled surface");
            SubmitIfFilling();
            return;
        }
        // The rows past the surface's last are those of the surface after it
        // in EDRAM, each copied out to where the rectangle puts it.
        for (uint32_t rows = from->height; Target* const part = after(rows); rows += part->height)
        {
            const uint32_t partRows = std::min({ part->height, bottom - rows,
                                                 into.height > row + rows ? into.height - (row + rows) : 0u });
            const uint32_t partWidth = std::min(width, part->width > uint32_t(srcAt.x)
                                                           ? part->width - uint32_t(srcAt.x) : 0u);
            if (!partRows || !partWidth ||
                !copyOut(*part, { srcAt.x, 0 }, row + rows, partWidth, partRows,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL))
                break;
        }
        PassTimesMark("depth resolve %ux%u %ux", width * from->scale, height * from->scale, unsigned(from->samples));
        g.depthResolves++;
        if (DumpingResolves())
            DumpResolve(into, surfaceBase, { depthInfo.BaseTile(), surface.Pitch(), 0, surface.MsaaSamples(), true, 0 });
        ClearAfterResolve(r, control);
        PassTimesMark("clears after a resolve");
        const bool partialTile = tiled && (destX + width < into.width || destY + height < into.height);
        if (!partialTile && !SubmitIfFilling()) Skip("frame submission failed");
        return;
    }

    // The registers name the surface, and the last pass recorded is not always
    // it: the world's is resolved after a later pass has bound its own.
    TargetKey sourceKey{ colour.BaseTile(), surface.Pitch(),
                         uint32_t(ColourFormatFor(colour.Format())),
                         surface.MsaaSamples(), false,
                         PassScale(r[gpu::RB_DEPTH_INFO], surface.MsaaSamples()) };
    Target* source = FindTarget(sourceKey);
    // A surface drawn with one sample a pixel and resolved as a multisampled
    // one is copied out at half its size: the resolve's average of a pixel's
    // samples is then of neighbouring pixels (4x halves the columns and the
    // rows, 2x the rows). Black Ops halves its pictures so: the graded scene
    // (1040x608 at tile 1554, resolved as 4x of pitch 520 into 512x304) for
    // the blur a hit or a flashbang lays over the screen, and every frame
    // the half-size surface its glow starts from. A target here is an image
    // per sample count, so such a resolve found none, was skipped, and the
    // blur was of a texture nothing had written: black over the whole
    // screen at a first hit, fading as the blur did.
    uint32_t across = 1, down = 1;   // the surface's pixels to one of the copy's
    if (!source && surface.MsaaSamples())
    {
        TargetKey single = sourceKey;
        single.samples = 0;
        single.pitch = surface.Pitch() << (surface.MsaaSamples() == 2 ? 1 : 0);
        single.scale = PassScale(r[gpu::RB_DEPTH_INFO], 0);
        Target* const drawn = FindTarget(single);
        if (drawn && Stretches(drawn->format, false))
        {
            source = drawn;
            sourceKey = single;
            across = surface.MsaaSamples() == 2 ? 2 : 1;
            down = 2;
        }
    }
    if (!source) { Skip("resolve of a surface never drawn into"); SubmitIfFilling(); return; }

    // A resolve can arrive with nothing recording -- the one before it may have
    // submitted a full arena share. Its surface is still there.
    if (!g.recording && !BeginFrame()) { Skip("no command buffer"); return; }
    g.resolves++;

    EndPass();
    PassTimesMark("at a colour resolve's start");

    // The image is the destination surface RB_COPY_DEST_PITCH describes, not
    // the rectangle, and the rectangle lands at its own offset in it -- as
    // the depth resolve above does. The depth of field resolves a 256x152
    // rectangle, rounded up to 8 rows, into a 256x150 surface and fetches
    // 256x150; an image the size of the rectangle put two rows of whatever
    // the target held below the picture, the fetch's v = 1 reached them, and
    // their alpha of 1 -- the blur weight -- spread up through every blur
    // pass into a dark bar along the bottom of the screen when aiming down
    // the sights.
    const gpu::CopyDestPitch destPitch{ r[gpu::RB_COPY_DEST_PITCH] };
    const gpu::CopyDestInfo destInfo{ r[gpu::RB_COPY_DEST_INFO] };
    const uint32_t texelBytes = std::max(1u, gpu::TextureFormatOf(destInfo.Format()).bitsPerBlock / 8);
    const uint32_t rowBytes = destPitch.Pitch() * texelBytes;
    const uint32_t destX = uint32_t(rect.offset.x);
    const uint32_t destY = uint32_t(rect.offset.y);
    uint32_t surfaceWidth = destPitch.Pitch() ? std::min(destPitch.Pitch(), 4096u)
                                              : destX + rect.extent.width;
    const uint32_t srcWidth = source->width / across;
    const uint32_t srcHeight = source->height / down;
    const uint32_t tileByteOffset = destY * rowBytes + (destX / 32u) * 1024u * texelBytes;
    const bool tiled = srcWidth < surfaceWidth && (destX % 32u) == 0 && (destY % 32u) == 0 &&
                       rowBytes && tileByteOffset <= destination;
    const uint32_t destBase = tiled ? ((destination - tileByteOffset) & ~0xFFFu) : destination;
    const VkOffset2D srcAt = tiledSrcOffset(srcWidth, srcHeight, tiled);
    source->rowsRead = std::max(source->rowsRead, (uint32_t(srcAt.y) + rect.extent.height) * down);
    if (auto fetched = g.fetchedWidth.find(destBase);
        fetched != g.fetchedWidth.end() && fetched->second > destX && fetched->second < surfaceWidth)
        surfaceWidth = fetched->second;
    const uint32_t surfaceHeight = destPitch.Height() ? std::min(destPitch.Height(), 4096u)
                                                      : destY + rect.extent.height;
    const auto room = [](uint32_t size, uint32_t at) { return size > at ? size - at : 0u; };
    const uint32_t width = std::min({ rect.extent.width, room(surfaceWidth, destX),
                                      room(srcWidth, uint32_t(srcAt.x)) });
    const uint32_t height = std::min({ rect.extent.height, room(surfaceHeight, destY),
                                       room(srcHeight, uint32_t(srcAt.y)) });
    Resolved& into = ResolveCopyFor(destBase, false, source->format);
    const bool firstThisFrame = into.writtenFrame != g.frames;
    if (!destination || !width || !height ||
        !MakeResolveImage(into, surfaceWidth, surfaceHeight, source->scale, source->format, false,
                          firstThisFrame))
    {
#if defined(BULLY_TITLE)
        static uint32_t s_cskip = 0;
        if (s_cskip++ < 4)
            LOGW("resolve-diag colour skip: dst=%08X base=%08X rect=(%d,%d %ux%u) srcAt=(%d,%d) win=%08X src=%ux%u surf=%ux%u wh=%ux%u tiled=%d",
                 destination, destBase, rect.offset.x, rect.offset.y, rect.extent.width, rect.extent.height,
                 srcAt.x, srcAt.y, winReg, source->width, source->height, surfaceWidth, surfaceHeight,
                 width, height, tiled ? 1 : 0);
#endif
        Skip("resolve destination image");
        SubmitIfFilling();
        return;
    }
#if defined(BULLY_TITLE)
    if (!tiled && sourceKey.baseTile == 0 && sourceKey.samples == 0 && sourceKey.pitch == 1280 &&
        !destX && !destY && !srcAt.x && !srcAt.y && width == 1280 && height == 720 &&
        g.composite.BeforeHud(g.frames, destBase, source->colourDrawsThisFrame) && SceneView() == 1)
        RestoreScene(*source);
#endif
    bool keepPrior = !firstThisFrame || (tiled && into.writtenFrame != UINT64_MAX);
#if defined(BULLY_TITLE)
    if (ResetTiledHistory(false, tiled, firstThisFrame))
    {
        ClearTiledHistory(into, destBase);
        keepPrior = true;
    }
#endif
#if defined(BULLY_TITLE)
    const bully::TileDiag tileDiag = tiled ? bully::TakeTileDiag() : bully::TileDiag{};
    if (FrameTraceOn(g.frames, tiled && firstThisFrame && source->colourDrawsThisFrame >= 250))
    {
        auto ringIt = g.resolvedLatest.find(ResolveKey(destBase, false));
        const uint32_t newest = ringIt != g.resolvedLatest.end() ? ringIt->second->newest : 99u;
        bully::Trace("ft c f=%llu dst=%08X->%08X src=(%d,%d) da=(%u,%u) %ux%u sw=%ux%u(x%u/%u) s=%u cd=%llu p=%u win=%08X tl=%08X br=%08X clr=%u zclr=%u ztile=%u t=%d first=%d kp=%d n=%u wf=%llu dp=%u/%u/%u pr=%u ps=%u dps=%u bm=%llX bs=%llX sm=%llX ss=%llX",
                     (unsigned long long)g.frames, destination, destBase, srcAt.x, srcAt.y, destX, destY,
                     width, height, source->width, source->height, across, down, unsigned(source->samples),
                     (unsigned long long)source->colourDrawsThisFrame, destPitch.Pitch(), winReg,
                     rawTL.value, rawBR.value, control.ClearsColor() ? 1u : 0u, control.ClearsDepth() ? 1u : 0u,
                     gpu::DepthInfo{ r[gpu::RB_DEPTH_INFO] }.BaseTile(), tiled ? 1 : 0, firstThisFrame ? 1 : 0,
                     keepPrior ? 1 : 0, newest, (unsigned long long)into.writtenFrame,
                     tileDiag.drawPkts, tileDiag.drawColour, tileDiag.drawOther,
                     tileDiag.predRun, tileDiag.predSkip, tileDiag.drawPredSkip,
                     (unsigned long long)tileDiag.binMask, (unsigned long long)tileDiag.binSelect,
                     (unsigned long long)tileDiag.skipMask, (unsigned long long)tileDiag.skipSelect);
    }
    if (tiled)
    {
        static uint32_t s_ctileMask = 0;
        static constexpr const char* kQuad[4] = { "TL", "TR", "BL", "BR" };
        const uint32_t idx = (destX > 0 ? 1u : 0u) | (destY > 0 ? 2u : 0u);
        const uint32_t bit = 1u << idx;
        if ((s_ctileMask & bit) == 0)
        {
            s_ctileMask |= bit;
            LOGI("resolve-diag colour %s: dst=%08X->%08X srcAt=(%d,%d) dstAt=(%u,%u) %ux%u win=%08X tl=%08X src=%ux%u (x%u/%u) surf=%ux%u first=%d",
                 kQuad[idx], destination, destBase, srcAt.x, srcAt.y, destX, destY, width, height,
                 winReg, rawTL.value, source->width, source->height, across, down, surfaceWidth, surfaceHeight,
                 firstThisFrame ? 1 : 0);
        }
    }
#endif
#if defined(BULLY_TITLE)
    if (tiled)
        NoteTile(g.frames, (destX > 0 ? 1u : 0u) | (destY > 0 ? 2u : 0u), source->colourDrawsThisFrame, tileDiag);
#endif
    into.writtenFrame = g.frames;
    into.from = sourceKey;
    // After the draws that sampled this copy's last contents; keep earlier
    // predicated tiles resolved into the same image.
    const VkImageLayout before = keepPrior ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                           : VK_IMAGE_LAYOUT_UNDEFINED;
    RecordBarrier(into.image, VK_IMAGE_ASPECT_COLOR_BIT,
                  before, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                  0, VK_ACCESS_TRANSFER_WRITE_BIT, ReadStages(), VK_PIPELINE_STAGE_TRANSFER_BIT);
    // The copy is of the surface's format and the rectangle lands where it
    // sits, so a multisampled surface is resolved straight into it, and a
    // single-sampled one copied.
    [[maybe_unused]] bool copied = true;
    const VkOffset2D dstAt{ int32_t(destX), int32_t(destY) };
    if (source->samples != VK_SAMPLE_COUNT_1_BIT && srcAt.x == dstAt.x && srcAt.y == dstAt.y)
        ResolveColourIntoAt(*source, srcAt, dstAt, width, height, into.image);
    else if (source->samples != VK_SAMPLE_COUNT_1_BIT)
    {
        const VkImage sourceImage = BeginReadingColour(*source, srcAt, width, height);
        if (sourceImage)
        {
            const VkImage intoImage = into.image;
            VkImageCopy copy{};
            copy.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
            copy.srcOffset = Scaled(srcAt.x, srcAt.y, 0, source->scale);
            copy.dstSubresource = copy.srcSubresource;
            copy.dstOffset = Scaled(dstAt.x, dstAt.y, 0, source->scale);
            copy.extent = { width * source->scale, height * source->scale, 1 };
            Record([=](VkCommandBuffer command) {
                vkCmdCopyImage(command, sourceImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               intoImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            });
            EndReadingColour(*source);
        }
        else copied = false;
    }
    else
    {
        const VkImage sourceImage = BeginReadingColour(*source, srcAt, width, height);
        const VkImage intoImage = into.image;
        if (across * down > 1)
        {
            // Halved (above): the surface's part this frame drew when it is
            // drawn smaller, as below.
            const VkOffset2D from{ int32_t(srcAt.x * int32_t(across)), int32_t(srcAt.y * int32_t(down)) };
            VkImageBlit blit{};
            if (DrawnSmaller(*source))
                blit = SceneBlit(*source, VK_IMAGE_ASPECT_COLOR_BIT, from, dstAt, width * across, height * down);
            else
            {
                blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
                blit.srcOffsets[0] = Scaled(from.x, from.y, 0, source->scale);
                blit.srcOffsets[1] = Scaled(from.x + int32_t(width * across), from.y + int32_t(height * down), 1,
                                            source->scale);
                blit.dstSubresource = blit.srcSubresource;
                blit.dstOffsets[0] = Scaled(dstAt.x, dstAt.y, 0, source->scale);
            }
            blit.dstOffsets[1] = Scaled(dstAt.x + int32_t(width), dstAt.y + int32_t(height), 1, source->scale);
            // One sample of each pixel is one pixel of each group.
            const VkFilter filter = control.SampleSelect() >= 4 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
            Record([=](VkCommandBuffer command) {
                vkCmdBlitImage(command, sourceImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               intoImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, filter);
            });
        }
        else if (DrawnSmaller(*source))
        {
            // The part of the scene this frame drew, over the rectangle the
            // title names (renderer_scene.cpp).
            const VkImageBlit blit = SceneBlit(*source, VK_IMAGE_ASPECT_COLOR_BIT, srcAt, dstAt, width, height);
            Record([=](VkCommandBuffer command) {
                vkCmdBlitImage(command, sourceImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               intoImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            });
        }
        else
        {
            VkImageCopy copy{};
            copy.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
            copy.srcOffset = Scaled(srcAt.x, srcAt.y, 0, source->scale);
            copy.dstSubresource = copy.srcSubresource;
            copy.dstOffset = Scaled(dstAt.x, dstAt.y, 0, source->scale);
            copy.extent = { width * source->scale, height * source->scale, 1 };
            Record([=](VkCommandBuffer command) {
                vkCmdCopyImage(command, sourceImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               intoImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            });
        }
#ifdef AW_TITLE
        if (source->format == VK_FORMAT_R32_SFLOAT)
            ReadLuminanceBack(sourceImage, r, uint32_t(srcAt.x), uint32_t(srcAt.y), width, height, source->scale);
#endif
        EndReadingColour(*source);
    }
    RecordBarrier(into.image, VK_IMAGE_ASPECT_COLOR_BIT,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                  VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT, ReadStages());
#if defined(BULLY_TITLE)
    if (copied && tiled && sourceKey.samples == 2 && sourceKey.pitch == 640 && sourceKey.baseTile == 0 &&
        source->colourDrawsThisFrame >= 32 && surfaceWidth == 1280 && surfaceHeight == 720)
        g.composite.Tile(g.frames, destBase, destX, destY, width, height);
#endif
    if (!g.fetchedVolume.empty())
    {
        FillResolveVolume(into, destBase, destPitch.Pitch(), uint32_t(std::countr_zero(texelBytes)));
    }
    PassTimesMark("colour resolve %ux%u %ux", width * source->scale, height * source->scale, unsigned(source->samples));
    if (DumpingResolves()) DumpResolve(into, destBase, sourceKey);
    ClearAfterResolve(r, control);
    PassTimesMark("clears after a resolve");
    const bool partialTile = tiled && (destX + width < into.width || destY + height < into.height);
    if (!partialTile && !SubmitIfFilling()) Skip("frame submission failed");
}

#ifdef COD4_TITLE
namespace
{
    void (*g_deliverCounts)(uint32_t tag, uint64_t samples) = nullptr;

    // Hands over the occlusion counts the GPU has finished; whether one it
    // has been given is still to come.
    bool DeliverCounts()
    {
        vk::renderer::CollectOcclusionQueries(g_deliverCounts);
        for (const State::PendingQuery& query : g.pendingQueries)
            if (query.serial <= g.submissionSerial) return true;
        return false;
    }
}
#endif

// The frame is whatever the title swaps to: the front buffer the swap packet
// names, which a resolve filled like any other destination. A resolve the size
// of the display is not the frame for being that size -- the title keeps the
// screen in one for the next frame's blur, before the interface is drawn.
void vk::renderer::Swap(uint32_t frontBuffer, [[maybe_unused]] void (*deliver)(uint32_t tag, uint64_t samples))
{
    if (!g.device) return;
    auto found = g.resolvedLatest.find(frontBuffer & ~0xFFFu);
    if (found == g.resolvedLatest.end()) return;
    Resolved* selected = &found->second->copies[found->second->newest];
#if defined(BULLY_TITLE)
    if (SceneView() == 2 && selected->width == 1280 && selected->height == 720)
    {
        if (Resolved* raw = CurrentScene())
        {
            selected = raw;
            static bool logged = false;
            if (!logged)
            {
                LOGI("scene-view: presenting raw scene f=%llu scene=%08X",
                     (unsigned long long)g.frames, g.composite.scene);
                logged = true;
            }
        }
    }
#endif
    Resolved& frame = *selected;
    if (!frame.image || frame.depth) return;
#if defined(BULLY_TITLE)
    ReportTiles(g.frames);
    bully::ResetPm4PredEvents();
    if (FrameTraceOn(g.frames, false))
    {
        const ResolveRing& ring = *found->second;
        bully::Trace("ft swap f=%llu front=%08X %ux%u wf=%llu newest=%u c=[%llu,%llu,%llu]",
                     (unsigned long long)g.frames, frontBuffer & ~0xFFFu, frame.width, frame.height,
                     (unsigned long long)frame.writtenFrame, ring.newest,
                     (unsigned long long)ring.copies[0].writtenFrame,
                     (unsigned long long)ring.copies[1].writtenFrame,
                     (unsigned long long)ring.copies[2].writtenFrame);
    }
#endif
    if (!g.recording && !BeginFrame()) return;
    EndPass();
    if (Target* source = FindTarget(frame.from)) source->presented++;

    // Copying the frame into an image of its own, rather than handing the
    // resolve's to the window thread, keeps the next frame from overwriting it.
    const uint32_t index = g.presentIndex;
    VkImage present = g.present[index];
    // Paced by the display (frame_rate.h), this frame is not finished until
    // the window has taken the one before it: the window takes one a blank,
    // so the renderer, and the title behind it, run at the display's rate
    // with one frame waiting at most. The image's own last frame is older
    // and was taken before that one.
    if (frame_rate::Mode() == frame_rate::kByDisplay)
    {
        report::Timed waited(report::kDisplayWait);
        const uint64_t before = g.presentSerial[(index + kPresentImages - 1) % kPresentImages];
#ifdef COD4_TITLE
        // Call of Duty 4's back end waits awake for an earlier frame's
        // occlusion count of the sun (sub_82108830: GetData and Sleep(0)
        // until it is there), and the count is handed over on this thread,
        // which is here for most of a frame at 120: the back end ran a core
        // at 90% doing nothing, and could not start on the next frame before
        // this one was shown. So the counts are handed over during the wait.
        // Modern Warfare 2 and 3 were measured without, and are left so.
        g_deliverCounts = deliver;
        vk::WaitForDisplay(before, DeliverCounts() ? DeliverCounts : nullptr);
#else
        vk::WaitForDisplay(before);
#endif
    }
    // At the console's half rate, and at its third, the window is what paces
    // the title as well:
    // it holds each frame for two blanks, and the title, asked for D3D's
    // interval of two, still made its frames faster than that (31 in some
    // seconds), so the renderer ran the three frames ahead that its present
    // images let it and every frame reached the screen 158 ms after it was
    // finished (a Retroid Pocket Flip 2, Modern Warfare 2 and Call of Duty
    // 4). The frame waits for the one before it here too, one waiting at
    // most.
    else if (frame_rate::ConsoleBlanks() >= 2)
    {
        report::Timed waited(report::kDisplayWait);
        vk::WaitUntilTaken(g.presentSerial[(index + kPresentImages - 1) % kPresentImages]);
    }
    else vk::WaitUntilTaken(g.presentSerial[index]);

    // Drawn through the display's colour table in one rendering instance
    // where the chip draws by tiles (State::frameDrawn), once the title has
    // filled the table; else copied, and the table applied to the copy.
    if (g.frameDrawn && vk::display::Draw(frame.view, present, g.presentWidth, g.presentHeight))
    {
        PassTimesMark("the frame drawn through the colour table %ux%u", g.presentWidth, g.presentHeight);
        FinishFrame(present);
        return;
    }

    RecordBarrier(frame.image, VK_IMAGE_ASPECT_COLOR_BIT,
                  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                  VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                  ReadStages(), VK_PIPELINE_STAGE_TRANSFER_BIT);
    // After the window's copy out of it, and the dumps' and the display
    // table's work on it, the last time round.
    RecordBarrier(present, VK_IMAGE_ASPECT_COLOR_BIT,
                  VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                  0, VK_ACCESS_TRANSFER_WRITE_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT);

    VkImageBlit blit{};
    blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    blit.srcOffsets[1] = Scaled(int32_t(frame.width), int32_t(frame.height), 1, frame.scale);
    blit.dstSubresource = blit.srcSubresource;
    blit.dstOffsets[1] = { int32_t(g.presentWidth), int32_t(g.presentHeight), 1 };
    const VkImage frameImage = frame.image;
    Record([=](VkCommandBuffer command) {
        vkCmdBlitImage(command, frameImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       present, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    });
    RecordBarrier(frame.image, VK_IMAGE_ASPECT_COLOR_BIT,
                  VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                  VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT, ReadStages());

    // What a television is handed has been through the display's colour table,
    // so what the window and the frame dumps show has to be too.
    vk::display::Apply(present, g.presentWidth, g.presentHeight,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

    RecordBarrier(present, VK_IMAGE_ASPECT_COLOR_BIT,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                  VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    FinishFrame(present);
}

#endif  // MW2_HAVE_VULKAN
