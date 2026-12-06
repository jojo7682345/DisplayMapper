#include "image.h"
#include <AvUtils/avTypes.h>
#include <vulkan/vulkan_core.h>

#include <AvUtils/avMemory.h>
#include "logging.h"
#include "renderer.h"

#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
#include <drm_mode.h>
#include <string.h>
#include <errno.h>

static bool32 getDrmModifiers(
    VkPhysicalDevice physicalDevice,
    VkFormat format,
    VkDrmFormatModifierPropertiesEXT** modifiers,
    uint32* modifierCount
) {
    VkDrmFormatModifierPropertiesListEXT modifierList = {
        .sType = VK_STRUCTURE_TYPE_DRM_FORMAT_MODIFIER_PROPERTIES_LIST_EXT
    };

    VkFormatProperties2 formatProperties = {
        .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2,
        .pNext = &modifierList
    };

    vkGetPhysicalDeviceFormatProperties2(
        physicalDevice,
        format,
        &formatProperties
    );

    if (modifierList.drmFormatModifierCount == 0)
        return false;

    uint32 count = modifierList.drmFormatModifierCount;

    VkDrmFormatModifierPropertiesEXT* properties =
        avAllocate(sizeof(*properties) * count, "");

    if (!properties)
        return false;

    modifierList.pDrmFormatModifierProperties = properties;

    vkGetPhysicalDeviceFormatProperties2(
        physicalDevice,
        format,
        &formatProperties
    );

    *modifiers = properties;
    *modifierCount = modifierList.drmFormatModifierCount;

    return true;
}

static bool32 getPlaneModifiers(
    const void* data,
    size_t length,
    uint32 format,
    uint64** modifiers,
    uint32* modifierCount
) {
    const struct drm_format_modifier_blob* blob = data;

    if (length < sizeof(*blob))
        return false;

    if (blob->version != FORMAT_BLOB_CURRENT)
        return false;

    size_t formatsSize = (size_t)blob->count_formats * sizeof(uint32);
    size_t modifiersSize = (size_t)blob->count_modifiers *
        sizeof(struct drm_format_modifier);

    if (blob->formats_offset > length ||
        formatsSize > length - blob->formats_offset ||
        blob->modifiers_offset > length ||
        modifiersSize > length - blob->modifiers_offset)
        return false;

    const uint32* formats = (const uint32*)((const char*)data + blob->formats_offset);

    const struct drm_format_modifier* entries =
        (const struct drm_format_modifier*)((const char*)data + blob->modifiers_offset);

    uint64* result = avAllocate(
        sizeof(uint64) * blob->count_modifiers,
        ""
    );

    if (!result && blob->count_modifiers)
        return false;

    uint32 count = 0;

    for (uint32 i = 0; i < blob->count_modifiers; i++) {
        const struct drm_format_modifier* entry = &entries[i];

        for (uint32 bit = 0; bit < 64; bit++) {
            if (!(entry->formats & (1ULL << bit)))
                continue;

            uint64 index = (uint64)entry->offset + bit;

            if (index >= blob->count_formats)
                continue;

            if (formats[index] == format) {
                result[count++] = entry->modifier;
                break;
            }
        }
    }

    *modifiers = result;
    *modifierCount = count;

    return true;
}

bool32 getCompatibleDrmModifiers(
    int drmFd,
    uint32 planeId,
    VkPhysicalDevice physicalDevice,
    uint32 drmFormat,
    VkFormat vkFormat,
    uint64** modifiers,
    uint32* modifierCount
)  {
    *modifiers = NULL;
    *modifierCount = 0;

    // Retrieve plane properties.
    drmModeObjectPropertiesPtr properties =
        drmModeObjectGetProperties(
            drmFd,
            planeId,
            DRM_MODE_OBJECT_PLANE
        );

    if (!properties) {
        avError(
            "drmModeObjectGetProperties failed: %s (errno %i)",
            strerror(errno),
            errno
        );
        return false;
    }

    uint32 blobId = 0;

    // Find IN_FORMATS property.
    for (uint32 i = 0; i < properties->count_props; i++) {
        drmModePropertyPtr property =
            drmModeGetProperty(drmFd, properties->props[i]);

        if (!property)
            continue;

        if (strcmp(property->name, "IN_FORMATS") == 0)
            blobId = (uint32)properties->prop_values[i];

        drmModeFreeProperty(property);

        if (blobId)
            break;
    }

    drmModeFreeObjectProperties(properties);

    if (!blobId)
        return false;

    // Retrieve the format modifier blob.
    drmModePropertyBlobPtr blob =
        drmModeGetPropertyBlob(drmFd, blobId);

    if (!blob)
        return false;

    if (blob->length < sizeof(struct drm_format_modifier_blob)) {
        drmModeFreePropertyBlob(blob);
        return false;
    }

    const struct drm_format_modifier_blob* header = blob->data;
    size_t length = blob->length;

    size_t formatsSize =
        (size_t)header->count_formats * sizeof(uint32);

    size_t drmModifiersSize =
        (size_t)header->count_modifiers *
        sizeof(struct drm_format_modifier);

    // Validate blob offsets and sizes.
    if (header->formats_offset > length ||
        formatsSize > length - header->formats_offset ||
        header->modifiers_offset > length ||
        drmModifiersSize > length - header->modifiers_offset) {
        drmModeFreePropertyBlob(blob);
        return false;
    }

    const uint32* formats =
        (const uint32*)((const uint8*)blob->data +
                        header->formats_offset);

    const struct drm_format_modifier* drmEntries =
        (const struct drm_format_modifier*)
        ((const uint8*)blob->data + header->modifiers_offset);

    // Retrieve Vulkan modifiers.
    VkDrmFormatModifierPropertiesListEXT modifierList = {
        .sType =
            VK_STRUCTURE_TYPE_DRM_FORMAT_MODIFIER_PROPERTIES_LIST_EXT
    };

    VkFormatProperties2 formatProperties = {
        .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2,
        .pNext = &modifierList
    };

    vkGetPhysicalDeviceFormatProperties2(
        physicalDevice,
        vkFormat,
        &formatProperties
    );

    uint32 vulkanModifierCount =
        modifierList.drmFormatModifierCount;

    if (!vulkanModifierCount) {
        drmModeFreePropertyBlob(blob);
        return true;
    }

    VkDrmFormatModifierPropertiesEXT* vulkanModifiers =
        avAllocate(
            sizeof(VkDrmFormatModifierPropertiesEXT) *
                vulkanModifierCount,
            ""
        );

    if (!vulkanModifiers) {
        drmModeFreePropertyBlob(blob);
        return false;
    }

    modifierList.pDrmFormatModifierProperties = vulkanModifiers;

    vkGetPhysicalDeviceFormatProperties2(
        physicalDevice,
        vkFormat,
        &formatProperties
    );

    // Allocate maximum possible intersection size.
    uint64* result = avAllocate(
        sizeof(uint64) * vulkanModifierCount,
        ""
    );

    if (!result) {
        avFree(vulkanModifiers);
        drmModeFreePropertyBlob(blob);
        return false;
    }

    uint32 count = 0;

    // Find modifiers supported by both DRM and Vulkan.
    for (uint32 i = 0; i < vulkanModifierCount; i++) {
        const VkDrmFormatModifierPropertiesEXT* vulkanEntry =
            &vulkanModifiers[i];

        if (!(vulkanEntry->drmFormatModifierTilingFeatures &
              VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT))
            continue;

        bool32 found = false;

        for (uint32 j = 0; j < header->count_modifiers; j++) {
            const struct drm_format_modifier* drmEntry =
                &drmEntries[j];

            for (uint32 bit = 0; bit < 64; bit++) {
                if (!(drmEntry->formats & (1ULL << bit)))
                    continue;

                uint64 formatIndex =
                    (uint64)drmEntry->offset + bit;

                if (formatIndex >= header->count_formats)
                    continue;

                if (formats[formatIndex] != drmFormat)
                    continue;

                if (drmEntry->modifier ==
                    vulkanEntry->drmFormatModifier) {
                    found = true;
                    break;
                }
            }

            if (found)
                break;
        }

        if (!found)
            continue;

        // Check DMA-BUF exportability for this modifier.
        VkPhysicalDeviceExternalImageFormatInfo externalInfo = {
            .sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO,
            .handleType =
                VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT
        };

        VkPhysicalDeviceImageDrmFormatModifierInfoEXT modifierInfo = {
            .sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_DRM_FORMAT_MODIFIER_INFO_EXT,
            .pNext = &externalInfo,
            .drmFormatModifier =
                vulkanEntry->drmFormatModifier,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE
        };

        VkPhysicalDeviceImageFormatInfo2 imageInfo = {
            .sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,
            .pNext = &modifierInfo,
            .format = vkFormat,
            .type = VK_IMAGE_TYPE_2D,
            .tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT,
            .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
        };

        VkExternalImageFormatProperties externalProperties = {
            .sType =
                VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES
        };

        VkImageFormatProperties2 imageProperties = {
            .sType =
                VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2,
            .pNext = &externalProperties
        };

        VkResult status = vkGetPhysicalDeviceImageFormatProperties2(
            physicalDevice,
            &imageInfo,
            &imageProperties
        );

        if (status == VK_ERROR_FORMAT_NOT_SUPPORTED)
            continue;

        if (status != VK_SUCCESS) {
            avError(
                "vkGetPhysicalDeviceImageFormatProperties2 failed: %i",
                status
            );

            avFree(result);
            avFree(vulkanModifiers);
            drmModeFreePropertyBlob(blob);
            return false;
        }

        VkExternalMemoryProperties* memoryProperties =
            &externalProperties.externalMemoryProperties;

        if (!(memoryProperties->externalMemoryFeatures &
              VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT))
            continue;

        result[count++] = vulkanEntry->drmFormatModifier;

    }

    avFree(vulkanModifiers);
    drmModeFreePropertyBlob(blob);

    if (!count) {
        avFree(result);
        return true;
    }

    *modifiers = result;
    *modifierCount = count;

    return true;
}

static uint32 findMemoryType(
    VkPhysicalDevice physicalDevice,
    uint32 typeFilter,
    VkMemoryPropertyFlags properties
) {
    VkPhysicalDeviceMemoryProperties memProperties;

    vkGetPhysicalDeviceMemoryProperties(
        physicalDevice,
        &memProperties
    );

    for (uint32 i = 0; i < memProperties.memoryTypeCount; i++) {
        if ((typeFilter & (1u << i)) &&
            (memProperties.memoryTypes[i].propertyFlags & properties) == properties) {
            return i;
        }
    }

    avError("Failed to find suitable memory type!");
    return UINT32_MAX;
}

void createBuffer(Renderer* renderer, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties, VkBuffer* buffer, VkDeviceMemory* bufferMemory) {
    VkBufferCreateInfo bufferInfo = { 0 };
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (vkCreateBuffer(renderer->gpu->device, &bufferInfo, nullptr, buffer) != VK_SUCCESS) {
        avFatal("failed to create buffer!");
    }

    VkMemoryRequirements memRequirements;
    vkGetBufferMemoryRequirements(renderer->gpu->device, *buffer, &memRequirements);

    VkMemoryAllocateInfo allocInfo = {0};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memRequirements.size;
    allocInfo.memoryTypeIndex = findMemoryType(renderer->gpu->physical, memRequirements.memoryTypeBits, properties);

    if (vkAllocateMemory(renderer->gpu->device, &allocInfo, nullptr, bufferMemory) != VK_SUCCESS) {
        avFatal("failed to allocate buffer memory!");
    }

    vkBindBufferMemory(renderer->gpu->device, *buffer, *bufferMemory, 0);
}

bool32 createDrmImages(
    Renderer* renderer,
    uint32 imageCount,
    uint32 width,
    uint32 height,
    const uint64* drmModifiers,
    uint32 drmModifierCount
) {
    if (!renderer || !imageCount || !drmModifiers || !drmModifierCount)
        return false;

    renderer->images = avAllocate(
        sizeof(DrmImage) * imageCount,
        ""
    );

    if (!renderer->images)
        return false;

    avMemset(renderer->images, 0, sizeof(DrmImage) * imageCount);

    for (uint32 i = 0; i < imageCount; i++)
        renderer->images[i].fd = -1;

    renderer->imageCount = 0;

    for (uint32 i = 0; i < imageCount; i++) {
        DrmImage* drmImage = &renderer->images[i];

        VkExternalMemoryImageCreateInfo externalInfo = {
            .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
            .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT
        };

        VkImageDrmFormatModifierListCreateInfoEXT modifierInfo = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_LIST_CREATE_INFO_EXT,
            .drmFormatModifierCount = drmModifierCount,
            .pDrmFormatModifiers = drmModifiers,
            .pNext = &externalInfo
        };

        VkImageCreateInfo imageInfo = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .pNext = &modifierInfo,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_B8G8R8A8_UNORM,
            .extent = { width, height, 1 },
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT,
            .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
        };

        VkResult result = vkCreateImage(
            renderer->gpu->device,
            &imageInfo,
            NULL,
            &drmImage->image
        );

        if (result != VK_SUCCESS) {
            avError("Failed to create Vulkan image");
            goto failure;
        }

        VkMemoryDedicatedRequirements dedicatedRequirements = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS
        };

        VkMemoryRequirements2 requirements = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,
            .pNext = &dedicatedRequirements
        };

        VkImageMemoryRequirementsInfo2 requirementsInfo = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,
            .image = drmImage->image,
        };

        vkGetImageMemoryRequirements2(
            renderer->gpu->device,
            &requirementsInfo,
            &requirements
        );

        uint32 memoryType = findMemoryType(
            renderer->gpu->physical,
            requirements.memoryRequirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        );

        if (memoryType == UINT32_MAX)
            goto failure;

        VkExportMemoryAllocateInfo exportInfo = {
            .sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO,
            .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT
        };

        VkMemoryDedicatedAllocateInfo dedicatedInfo = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
            .pNext = &exportInfo,
            .image = drmImage->image
        };

        VkMemoryAllocateInfo allocInfo = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .pNext = &dedicatedInfo,
            .allocationSize = requirements.memoryRequirements.size,
            .memoryTypeIndex = memoryType
        };

        result = vkAllocateMemory(
            renderer->gpu->device,
            &allocInfo,
            NULL,
            &drmImage->memory
        );

        if (result != VK_SUCCESS) {
            avError("Failed to allocate image memory");
            goto failure;
        }

        result = vkBindImageMemory(
            renderer->gpu->device,
            drmImage->image,
            drmImage->memory,
            0
        );

        if (result != VK_SUCCESS) {
            avError("Failed to bind image memory");
            goto failure;
        }

        VkMemoryGetFdInfoKHR fdInfo = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR,
            .memory = drmImage->memory,
            .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT
        };

        result = renderer->gpu->getMemoryFd(
            renderer->gpu->device,
            &fdInfo,
            &drmImage->fd
        );

        if (result != VK_SUCCESS) {
            avError("Failed to export image DMA-BUF");
            goto failure;
        }

        VkImageDrmFormatModifierPropertiesEXT modifierProperties = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_PROPERTIES_EXT
        };

        result = renderer->gpu->getImageDrmFormatModifierProperties(
            renderer->gpu->device,
            drmImage->image,
            &modifierProperties
        );

        if (result != VK_SUCCESS) {
            avError("Failed to retrieve image DRM modifier");
            goto failure;
        }

        drmImage->modifier = modifierProperties.drmFormatModifier;
        drmImage->format = imageInfo.format;
        drmImage->width = width;
        drmImage->height = height;

        VkImageSubresource subresource = {
            .aspectMask = VK_IMAGE_ASPECT_MEMORY_PLANE_0_BIT_EXT,
            .mipLevel = 0,
            .arrayLayer = 0,
        };

        VkSubresourceLayout layout;

        vkGetImageSubresourceLayout(
            renderer->gpu->device,
            drmImage->image,
            &subresource,
            &layout
        );

        drmImage->offset = layout.offset;
        drmImage->pitch = layout.rowPitch;


        VkImageViewCreateInfo imageViewInfo = {0};
        imageViewInfo.image = renderer->images[i].image;
        imageViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        imageViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        imageViewInfo.components.a = VK_COMPONENT_SWIZZLE_A;
        imageViewInfo.components.r = VK_COMPONENT_SWIZZLE_R;
        imageViewInfo.components.g = VK_COMPONENT_SWIZZLE_G;
        imageViewInfo.components.b = VK_COMPONENT_SWIZZLE_B;
        imageViewInfo.flags = 0;
        imageViewInfo.format = renderer->images[i].format;
        imageViewInfo.subresourceRange = (VkImageSubresourceRange){
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        };
        vkCreateImageView(renderer->gpu->device, &imageViewInfo, NULL, &renderer->images[i].view);

        renderer->imageCount++;
    }

    return true;

failure:
    cleanupDrmImages(renderer);
    return false;
}
void cleanupDrmImages(Renderer* renderer) {
    if (!renderer || !renderer->images)
        return;

    for (uint32 i = 0; i < renderer->imageCount; i++) {
        DrmImage* image = &renderer->images[i];

        if (image->fd >= 0)
            close(image->fd);

        if (image->image)
            vkDestroyImage(renderer->gpu->device, image->image, NULL);
        if(image->view){
            vkDestroyImageView(renderer->gpu->device, image->view, NULL);
        }
        if (image->memory)
            vkFreeMemory(renderer->gpu->device, image->memory, NULL);
    }

    avFree(renderer->images);
    renderer->images = NULL;
    renderer->imageCount = 0;
}


VkCommandBuffer beginSingleTimeCommands() {
    VkCommandBufferAllocateInfo allocInfo = { 0 };
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandPool = renderer->commandPool;
    allocInfo.commandBufferCount = 1;

    VkCommandBuffer commandBuffer;
    vkAllocateCommandBuffers(renderer->gpu->device, &allocInfo, &commandBuffer);

    VkCommandBufferBeginInfo beginInfo = { 0 };
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    vkBeginCommandBuffer(commandBuffer, &beginInfo);

    return commandBuffer;
}

void endSingleTimeCommands(VkCommandBuffer commandBuffer) {
    vkEndCommandBuffer(commandBuffer);

    VkSubmitInfo submitInfo = { 0 };
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;

    vkQueueSubmit(renderer->gpu->graphicsQueue, 1, &submitInfo, VK_NULL_HANDLE);
    vkQueueWaitIdle(renderer->gpu->graphicsQueue);

    vkFreeCommandBuffers(renderer->gpu->device, renderer->commandPool, 1, &commandBuffer);
}

void transitionImageLayout(VkCommandBuffer commandBuffer, VkImage image, VkFormat format, VkImageLayout oldLayout, VkImageLayout newLayout) {
    VkImageMemoryBarrier barrier = { 0 };
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;
    VkPipelineStageFlags sourceStage;
    VkPipelineStageFlags destinationStage;

    if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

        sourceStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        destinationStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    } else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_GENERAL) {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;

        sourceStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        destinationStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    } else if(oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL){
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

        sourceStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        destinationStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    } else {
        avFatal("unsupported layout transition!");
    }

    vkCmdPipelineBarrier(
        commandBuffer,
        sourceStage, destinationStage,
        0,
        0, nullptr,
        0, nullptr,
        1, &barrier
    );
}

void rendererClearImage(float r, float g, float b){
    VkCommandBuffer cmdBuffer = beginSingleTimeCommands();
    VkClearColorValue colour = {
        .float32 = { b, g, r, 1.0f }
    };
    VkImageSubresourceRange range = {
        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
        .baseArrayLayer = 0,
        .baseMipLevel = 0,
        .layerCount = 1,
        .levelCount = 1,
    };
    transitionImageLayout(cmdBuffer, renderer->images[0].image, renderer->images[0].format, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdClearColorImage(cmdBuffer, renderer->images[0].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &colour, 1, &range);
    transitionImageLayout(cmdBuffer, renderer->images[0].image, renderer->images[0].format, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL);
    endSingleTimeCommands(cmdBuffer);
    vkDeviceWaitIdle(renderer->gpu->device);
}

void createImage(uint32_t width, uint32_t height, VkFormat format, VkImageTiling tiling, VkImageUsageFlags usage, VkMemoryPropertyFlags properties, VkImage* image, VkDeviceMemory* imageMemory) {
    VkImageCreateInfo imageInfo = { 0 };
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.extent.width = width;
    imageInfo.extent.height = height;
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.format = format;
    imageInfo.tiling = tiling;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    imageInfo.usage = usage;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (vkCreateImage(renderer->gpu->device, &imageInfo, nullptr, image) != VK_SUCCESS) {
        avFatal("failed to create image!");
    }

    VkMemoryRequirements memRequirements;
    vkGetImageMemoryRequirements(renderer->gpu->device, *image, &memRequirements);

    VkMemoryAllocateInfo allocInfo ={ 0 };
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memRequirements.size;
    allocInfo.memoryTypeIndex = findMemoryType(renderer->gpu->physical, memRequirements.memoryTypeBits, properties);

    if (vkAllocateMemory(renderer->gpu->device, &allocInfo, nullptr, imageMemory) != VK_SUCCESS) {
        avFatal("failed to allocate image memory!");
    }

    vkBindImageMemory(renderer->gpu->device, *image, *imageMemory, 0);
}