#pragma once
#include <vulkan/vulkan.h>
#include <logging.h>
#include <vulkan/vulkan_core.h>

typedef struct Instance {
	VkInstance handle;
	VkDebugUtilsMessengerEXT debugMessenger;
} Instance;

typedef struct GpuFeatures {
	VkPhysicalDeviceFeatures vulkan10;
	// can be expanded later if required
} GpuFeatures;

typedef struct GpuRequirements {
	GpuFeatures requiredFeatures;

	const char* const* requiredExtensions;
	uint32 requiredExtensionCount;
	


	bool32 requireGraphicsQueue;
	bool32 requirePresentQueue;
	bool32 requireComputeQueue;
	bool32 requireTransferQueue;

	VkSurfaceKHR surface;
	uint32 drmMajor;
	uint32 drmMinor;

}GpuRequirements;

typedef struct Gpu {
	VkPhysicalDevice physical;
	VkDevice device;

	VkPhysicalDeviceProperties properties;
	VkPhysicalDeviceFeatures features;
	VkPhysicalDeviceMemoryProperties memory;

	PFN_vkGetMemoryFdKHR getMemoryFd;
    PFN_vkGetImageDrmFormatModifierPropertiesEXT getImageDrmFormatModifierProperties;

	uint32 graphicsFamily;
	uint32 computeFamily;
	uint32 transferFamily;
	uint32 presentFamily;

	VkQueue graphicsQueue;
	VkQueue computeQueue;
	VkQueue transferQueue;
	VkQueue presentQueue;

	VkCommandPool mainCommandPool;
} Gpu;

typedef struct DrmImage {
	int fd;
	VkFormat format;
	uint32 width;
	uint32 height;
	
	VkImage image;
	VkImageView view;
	VkDeviceMemory memory;

	uint64 modifier;
	VkDeviceSize offset;
	VkDeviceSize pitch;
} DrmImage;

typedef struct Renderer {
	Instance instance;

	uint32 framesInFlight;

	uint32 deviceCount;	
	Gpu* devices; // additional devices for presenting
	Gpu* gpu; // main gpu (for rendering)
	GpuRequirements gpuRequirements; // stored for lazily activating gpu's



	VkCommandPool commandPool;

	uint32 imageCount;
	DrmImage* images;
	struct DrmOutput* output;

	VkBuffer stagingBuffer;
	VkDeviceMemory stagingBufferMemory;
	void* mappedBuffer;

	VkImage screenImage;
	VkDeviceMemory screenImageMemory;
	VkImageView screenImageView;
	VkSampler textureSampler;

	VkDescriptorPool descriptorPool;

	VkPipeline pipeline;
	VkPipelineLayout pipelineLayout;
	VkDescriptorSetLayout descriptorLayout;
	VkDescriptorSet descriptorSet;

	uint32 imageIndex;
} Renderer;

extern Renderer* renderer;