#pragma once
#include "renderer.h"

bool32 createDrmImages(
    Renderer* renderer,
    uint32 imageCount,
    uint32 width,
    uint32 height,
    const uint64* drmModifiers,
    uint32 drmModifierCount
);

bool32 getCompatibleDrmModifiers(
    int drmFd,
    uint32 planeId,
    VkPhysicalDevice physicalDevice,
    uint32 drmFormat,
    VkFormat vkFormat,
    uint64** modifiers,
    uint32* modifierCount
) ;

void cleanupDrmImages(Renderer* renderer);

void createImage(uint32_t width, uint32_t height, VkFormat format, VkImageTiling tiling, VkImageUsageFlags usage, VkMemoryPropertyFlags properties, VkImage* image, VkDeviceMemory* imageMemory);
void createBuffer(Renderer* renderer, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties, VkBuffer* buffer, VkDeviceMemory* bufferMemory);

VkCommandBuffer beginSingleTimeCommands();
void transitionImageLayout(VkCommandBuffer commandBuffer, VkImage image, VkFormat format, VkImageLayout oldLayout, VkImageLayout newLayout);
void endSingleTimeCommands(VkCommandBuffer commandBuffer);