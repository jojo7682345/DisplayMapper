#include "renderer.h"
#include "../renderer.h"
#include <AvUtils/avMemory.h>
#include "application.h"
#include "instance.h"
#include "gpu.h"
#include "image.h"
#include "logging.h"
#include "render/drmOutput.h"
#include "render/vulkan/pipeline.h"
#include "util/darray.h"

#include <sys/types.h>
#include <unistd.h>

#include <vulkan/vulkan_core.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

Renderer* renderer;

static inline void* alignPtr(void* ptr, uint64 align){
    uint64 p = (uint64)ptr;
    uint64 aligned = (p + (align - 1)) & ~(align - 1);
    return (void*)aligned;
}

static uint32 toVkVersion(Version version){
	return VK_MAKE_VERSION(version.major, version.minor, version.patch);
}


bool8 rendererStartup(uint64* memoryRequirement, void* statePtr, void* configPtr){
 	*memoryRequirement = sizeof(Renderer) + _Alignof(Renderer);
    if(statePtr==NULL) return true;
    renderer = alignPtr(statePtr, _Alignof(Renderer));
	avMemset(renderer, 0, sizeof(Renderer));
    
    RendererConfig* config = (RendererConfig*)configPtr;
	if(config->framesInFlight < RENDERER_FRAMES_IN_FLIGHT_SINGLE_BUFFER || config->framesInFlight > RENDERER_FRAMES_IN_FLIGHT_TRIPPLE_BUFFERED){
		avError("Invalid number of frames in flight specfified");
		return false;
	}
	renderer->framesInFlight = config->framesInFlight;
	renderer->output = config->output;

	InstanceCreateInfo instanceInfo = {0};
	instanceInfo.applicationName = config->appName;
	instanceInfo.applicationVersion = toVkVersion(config->appVersion);
	instanceInfo.engineName = config->engineName;
	instanceInfo.engineVersion = toVkVersion(config->engineVersion);
	instanceInfo.enableValidation = config->enableValidation;
	const char** extensions = darrayCreate(const char*);

	const char* instanceExtensions[] = {
		VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME,
		VK_KHR_EXTERNAL_SEMAPHORE_CAPABILITIES_EXTENSION_NAME,
		VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME,
	};

	for(uint32 i = 0; i < sizeof(instanceExtensions)/sizeof(const char*); i++){
		darrayPush(extensions, instanceExtensions[i]);
	}

	instanceInfo.extensionCount = darrayLength(extensions);
	instanceInfo.extensions = extensions;
	if(!instanceCreate(&instanceInfo, renderer)){
		avError("Failed to create instance");
		darrayDestroy(extensions);
		return false;
	}
	avInfo("Created Vulkan instance");
	darrayDestroy(extensions);

	const char* deviceExtensions[] = {
		VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME,
		VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
		VK_KHR_BIND_MEMORY_2_EXTENSION_NAME,
		VK_KHR_MAINTENANCE1_EXTENSION_NAME,
		VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME,
		VK_KHR_SAMPLER_YCBCR_CONVERSION_EXTENSION_NAME,
		VK_KHR_IMAGE_FORMAT_LIST_EXTENSION_NAME,
		VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
		VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME,
		VK_EXT_IMAGE_DRM_FORMAT_MODIFIER_EXTENSION_NAME,
		VK_EXT_PHYSICAL_DEVICE_DRM_EXTENSION_NAME,
		VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME,
		VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
		VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME,
		VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME,
		VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME,
	};
	

	GpuRequirements gpuReq = {
		.requirePresentQueue = false,
		.requireGraphicsQueue = true,
		.requireTransferQueue = false,
		.requiredExtensionCount = sizeof(deviceExtensions)/sizeof(const char*),
		.requiredExtensions = deviceExtensions,
		.surface = VK_NULL_HANDLE,
	};
	drmOutputGetDevice(renderer->output, &gpuReq.drmMajor, &gpuReq.drmMinor);
	GpuPreferences gpuPref = {
		.type = GPU_TYPE_ANY,
	};
	if(!querryGpus(renderer, gpuReq, gpuPref)){
		avError("Failed to find suitable GPU's");
		goto cleanup;
	}
	renderer->gpuRequirements = gpuReq;

	avInfo("Picked gpu: %s", renderer->gpu->properties.deviceName);
	//activate main gpu
	if(!gpuActivate(renderer, renderer->gpu)){
		avError("Failed to connect to gpu");
		goto cleanup;
	}

	uint64* modifiers = NULL;
	uint32 modifierCount = 0;

	if (!getCompatibleDrmModifiers(
			drmOutputGetFd(renderer->output),
			drmOutputGetPlaneId(renderer->output),
			renderer->gpu->physical,
			drmOutputGetFormat(renderer->output),
			VK_FORMAT_B8G8R8A8_UNORM,
			&modifiers,
			&modifierCount)) {
		avError("Failed to retrieve compatible DRM modifiers");
		return false;
	}

	uint32 width = 0;
	uint32 height = 0;
	drmOutputGetSize(renderer->output, &width, &height);

	if(!createDrmImages(renderer, 2, width, height, modifiers, modifierCount)){
		avError("Failed to create drm images");
		avFree(modifiers);
		goto cleanup;
	}
	avFree(modifiers);
	
	
	if(!drmAssignFrameBuffer(renderer->output, &renderer->images[0], &renderer->images[1], drmOutputGetFormat(renderer->output))){
		avError("Failed to assign framebuffer");
		goto cleanup;
	}
	avInfo("Assigned framebuffer");
	close(renderer->images[0].fd);

	VkCommandPoolCreateInfo cmdPoolInfo = {0};
	cmdPoolInfo.flags = 0;
	cmdPoolInfo.pNext = NULL;
	cmdPoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	cmdPoolInfo.queueFamilyIndex = renderer->gpu->graphicsFamily;
	
	if(vkCreateCommandPool(renderer->gpu->device, &cmdPoolInfo, NULL, &renderer->commandPool)!=VK_SUCCESS){
		avError("Failed to create command Pool");
		goto cleanup;
	}

	VkDeviceSize size = screenCaptureGetSize(config->capture);

	createBuffer(renderer, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &renderer->stagingBuffer, &renderer->stagingBufferMemory);
    vkMapMemory(renderer->gpu->device, renderer->stagingBufferMemory, 0, size, 0, &renderer->mappedBuffer);

	createImage(width, height, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &renderer->screenImage, &renderer->screenImageMemory);

	VkImageViewCreateInfo imageViewInfo = {0};
	imageViewInfo.image = renderer->screenImage;
	imageViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	imageViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	imageViewInfo.components.a = VK_COMPONENT_SWIZZLE_A;
	imageViewInfo.components.r = VK_COMPONENT_SWIZZLE_R;
	imageViewInfo.components.g = VK_COMPONENT_SWIZZLE_G;
	imageViewInfo.components.b = VK_COMPONENT_SWIZZLE_B;
	imageViewInfo.flags = 0;
	imageViewInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
	imageViewInfo.subresourceRange = (VkImageSubresourceRange){
		.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
		.levelCount = 1,
		.baseArrayLayer = 0,
		.layerCount = 1,
	};
	vkCreateImageView(renderer->gpu->device, &imageViewInfo, NULL, &renderer->screenImageView);
	createPipeline();

	VkSamplerCreateInfo samplerInfo = { 0 };
	samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	samplerInfo.magFilter = VK_FILTER_LINEAR;
	samplerInfo.minFilter = VK_FILTER_LINEAR;
	samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
	samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
	samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
	samplerInfo.anisotropyEnable = VK_FALSE;
	samplerInfo.maxAnisotropy = 1.0f;
	samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
	samplerInfo.unnormalizedCoordinates = VK_FALSE;
	samplerInfo.compareEnable = VK_FALSE;
	samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;
	samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
	samplerInfo.mipLodBias = 0.0f;
	samplerInfo.minLod = 0.0f;
	samplerInfo.maxLod = 0.0f;
	if (vkCreateSampler(renderer->gpu->device, &samplerInfo, nullptr, &renderer->textureSampler) != VK_SUCCESS) {
        avFatal("failed to create texture sampler!");
    }

	VkDescriptorPoolSize poolSize = { 0 };
	poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	poolSize.descriptorCount = 1;

	VkDescriptorPoolCreateInfo poolInfo = {0};
	poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	poolInfo.poolSizeCount = 1;
	poolInfo.pPoolSizes = &poolSize;
	poolInfo.maxSets = 1;
	
	if (vkCreateDescriptorPool(renderer->gpu->device, &poolInfo, nullptr, &renderer->descriptorPool) != VK_SUCCESS) {
		avFatal("failed to create descriptor pool!");
	}

	VkDescriptorSetAllocateInfo allocInfo = { 0 };
	allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	allocInfo.descriptorPool = renderer->descriptorPool;
	allocInfo.descriptorSetCount = 1;
	allocInfo.pSetLayouts = &renderer->descriptorLayout;
	if (vkAllocateDescriptorSets(renderer->gpu->device, &allocInfo, &renderer->descriptorSet) != VK_SUCCESS) {
		avFatal("failed to allocate descriptor sets!");
	}

	VkDescriptorImageInfo imageInfo = {0};
	imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	imageInfo.imageView = renderer->screenImageView;
	imageInfo.sampler = renderer->textureSampler;

	VkWriteDescriptorSet descriptorWrite = {0};
	descriptorWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	descriptorWrite.dstSet = renderer->descriptorSet;
	descriptorWrite.dstBinding = 0;
	descriptorWrite.dstArrayElement = 0;
	descriptorWrite.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	descriptorWrite.descriptorCount = 1;
	descriptorWrite.pImageInfo = &imageInfo;
	vkUpdateDescriptorSets(renderer->gpu->device, 1, &descriptorWrite, 0, nullptr);

	return true;
cleanup:
	rendererShutdown(renderer);

	//TODO: add cleanup of other things
	return false;
}

void rendererCopyCapturedImage(ScreenCapture capture){
	void* src = screenCaptureGetBuffer(capture);
	avMemcpy(renderer->mappedBuffer, src, screenCaptureGetSize(capture));
}

void rendererTransferCapturedImage(Mat4 projection){

	VkCommandBuffer cmdBuffer = beginSingleTimeCommands();

	VkBufferImageCopy region = {0};
	region.bufferOffset = 0;
	region.bufferRowLength = 0;
	region.bufferImageHeight = 0;

	region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.mipLevel = 0;
	region.imageSubresource.baseArrayLayer = 0;
	region.imageSubresource.layerCount = 1;

	region.imageOffset = (VkOffset3D){0, 0, 0};
	region.imageExtent = (VkExtent3D){
		renderer->images[0].width,
		renderer->images[0].height,
		1
	};
	transitionImageLayout(cmdBuffer, renderer->screenImage, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	vkCmdCopyBufferToImage(cmdBuffer, renderer->stagingBuffer, renderer->screenImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
	transitionImageLayout(cmdBuffer, renderer->screenImage, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	
	
	VkRenderingAttachmentInfo colorAttachment = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
		.imageView = renderer->images[renderer->imageIndex].view,
		.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
		.storeOp = VK_ATTACHMENT_STORE_OP_STORE
	};

	VkRenderingInfo rendering = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
		.renderArea = {{0, 0}, {renderer->images[0].width, renderer->images[0].height}},
		.layerCount = 1,
		.colorAttachmentCount = 1,
		.pColorAttachments = &colorAttachment
	};

	vkCmdBeginRendering(cmdBuffer, &rendering);
	vkCmdBindPipeline(cmdBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->pipeline);
	// Bind descriptors, vertex buffers, etc.
	PipelinePushConstants pc = {
		.projection = projection,
		.width = renderer->images[0].width,
		.height = renderer->images[0].height,
	};
	vkCmdPushConstants(cmdBuffer, renderer->pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PipelinePushConstants), &pc);

	vkCmdBindDescriptorSets(cmdBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, renderer->pipelineLayout, 0, 1, &renderer->descriptorSet, 0, nullptr);
	vkCmdDraw(cmdBuffer, 6, 1, 0, 0);
	
	vkCmdEndRendering(cmdBuffer);
	
	
	endSingleTimeCommands(cmdBuffer);
	vkDeviceWaitIdle(renderer->gpu->device);

}

bool8 rendererPresent(){
	uint32 connectorId = drmOutputGetConnectorId(renderer->output);
	return drmModeSetCrtc(
			drmOutputGetFd(renderer->output),
			drmOutputGetCrtcId(renderer->output),
			drmOutputGetFramebufferId(renderer->output),
			0,
			0,
			&connectorId,
			1,
			(drmModeModeInfoPtr) drmOutputGetMode(renderer->output)
		) == 0;
}

static bool32 flipComplete = false;
static void pageFlipHandler(
    int fd,
    unsigned int sequence,
    unsigned int tv_sec,
    unsigned int tv_usec,
    void* userData
) {
    flipComplete = true;
}

bool8 rendererSwap(){
	vkDeviceWaitIdle(renderer->gpu->device);
	uint32 ids[] = {drmOutputGetFramebufferId(renderer->output), drmOutputGetBackBufferId(renderer->output)};

	drmModePageFlip(
		drmOutputGetFd(renderer->output),
		drmOutputGetCrtcId(renderer->output),
		ids[renderer->imageIndex],
		DRM_MODE_PAGE_FLIP_EVENT,
		NULL
	);
	renderer->imageIndex = (renderer->imageIndex + 1) % 2;

	drmEventContext eventContext = {
		.version = DRM_EVENT_CONTEXT_VERSION,
		.page_flip_handler = pageFlipHandler,
	};

	flipComplete = false;

	while (!flipComplete) {
		drmHandleEvent(drmOutputGetFd(renderer->output), &eventContext);
	}
	return true;
}

void rendererShutdown(void* state){
	(void) state;
	if(renderer->pipelineLayout) vkDestroyPipelineLayout(renderer->gpu->device, renderer->pipelineLayout, NULL);
	if(renderer->pipeline) vkDestroyPipeline(renderer->gpu->device, renderer->pipeline, NULL);
	if(renderer->commandPool) vkDestroyCommandPool(renderer->gpu->device, renderer->commandPool, NULL);
	if(renderer->descriptorPool) vkDestroyDescriptorPool(renderer->gpu->device, renderer->descriptorPool, NULL);
	if(renderer->descriptorLayout) vkDestroyDescriptorSetLayout(renderer->gpu->device, renderer->descriptorLayout, NULL);
	if(renderer->stagingBuffer) {
		vkUnmapMemory(renderer->gpu->device, renderer->stagingBufferMemory);
		vkDestroyBuffer(renderer->gpu->device, renderer->stagingBuffer, NULL);
		vkFreeMemory(renderer->gpu->device, renderer->stagingBufferMemory, NULL); 
	}
	if(renderer->textureSampler)vkDestroySampler(renderer->gpu->device, renderer->textureSampler, NULL);
	if(renderer->screenImage){
		vkDestroyImage(renderer->gpu->device, renderer->screenImage, NULL);
		vkFreeMemory(renderer->gpu->device, renderer->screenImageMemory, NULL);
		vkDestroyImageView(renderer->gpu->device, renderer->screenImageView, NULL);
	}
	drmReleaseFrameBuffers(renderer->output);
	cleanupDrmImages(renderer);
	cleanupGpus(renderer);
	instanceDestroy(renderer);
}