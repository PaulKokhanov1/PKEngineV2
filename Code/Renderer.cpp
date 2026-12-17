#include "Renderer.h"
#include "VkBootstrap.h"
#include "GLFW/glfw3.h"


// **TODO** disable on Release builds
constexpr bool bUseValidationLayers = true;

void Renderer::initVulkan(GLFWwindow* window, uint32_t swapchainWidth, uint32_t swapchainHeight)
{
	// Create Instance
	
	// Using Builder pattern
	// Vkb auto enables surface extensions, so no need to specify
	vkb::InstanceBuilder builder;
	auto instance_ret = builder
		.set_app_name("Vulkan App")
		.set_engine_name("PKEngineV2")
		.require_api_version(1, 3, 0)
		.request_validation_layers(bUseValidationLayers)
		.use_default_debug_messenger()
		.build();

	if (!instance_ret)
	{
		throw std::runtime_error(std::string("Failed to create Vulkan Instance: ") + instance_ret.error().message());
	}

	vkb::Instance vkb_inst = instance_ret.value();

	mInstance = vkb_inst.instance;
	mDebugMessenger = vkb_inst.debug_messenger;
	
	// Find suitable GPU that vulkan will use 
	
	// Create surface that vulkan will actually present the images to **TODO**
	if (glfwCreateWindowSurface(mInstance, window, nullptr, &mSurface) != VK_SUCCESS) {
		throw std::runtime_error("failed to create window surface");
	}

	// Use Vulkan 1.3 features to allow for dynamic rendering and better sync functions
	VkPhysicalDeviceVulkan13Features features{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
	features.dynamicRendering = true;
	features.synchronization2 = true;

	// Use vulkan 1.2 features to allow for bindless textures and using GPU pointers without binding buffers
	VkPhysicalDeviceVulkan12Features features12{ .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
	features12.bufferDeviceAddress = true;
	features12.descriptorIndexing = true;

	// Find GPU
	vkb::PhysicalDeviceSelector phys_device_selector(vkb_inst);
	auto phys_device_selector_result = phys_device_selector
		.set_minimum_version(1, 3)
		.set_required_features_13(features)
		.set_required_features_12(features12)
		.set_surface(mSurface)
		.select();

	if (!phys_device_selector_result) {

		// If no suitable devices were found, detailed_failure_reasons() will contain a list of reasons why.
		if (phys_device_selector_result.error() == vkb::PhysicalDeviceError::no_suitable_device) {
			const auto& detailed_reasons = phys_device_selector_result.detailed_failure_reasons();
			if (!detailed_reasons.empty()) {
				std::cerr << "GPU Selection failure reasons:\n";
				for (const std::string& reason : detailed_reasons) {
					std::cerr << reason << "\n";
				}
			}
		}

		throw std::runtime_error("Failed to choose physical Device");
	}

	vkb::PhysicalDevice phys_device = phys_device_selector_result.value();

	// Create the logical vulkan device

	vkb::DeviceBuilder device_builder{ phys_device };
	auto dev_ret = device_builder.build().value();

	if (!dev_ret)
	{
		throw std::runtime_error("Failed to create logical device");
	}

	mDevice = dev_ret.device;

	// Store chosen GPU
	mChosenGPU = phys_device.physical_device;

	// Swapchain creation,
	if (swapchainHeight != 0 && swapchainWidth != 0)
	{
		createSwapchain(swapchainWidth, swapchainHeight);
	}

	// Get the queue that we will write commands into
	mGraphicsQueue = dev_ret.get_queue(vkb::QueueType::graphics).value();

	// Get the queue family index needed for command pool creation
	mGraphicsQueueFamily = dev_ret.get_queue_index(vkb::QueueType::graphics).value();

	// Command Pool Creation
	VkCommandPoolCreateInfo ci = {};
	ci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	ci.pNext = nullptr; // Used for extensions or new features w/o having to recreate each struct but rather point to a different struct
	ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	ci.queueFamilyIndex = mGraphicsQueueFamily;

	for (int i = 0; i < FRAME_OVERLAP; ++i)
	{
		// Need to create multiple command pools as each one has its own Command Buffer
		if (vkCreateCommandPool(mDevice, &ci, nullptr, &mFrames[i].mCommandPool) != VK_SUCCESS)
		{
			throw std::runtime_error("Failed to create Command Pool for current frame slot");
		}

		VkCommandBufferAllocateInfo cmdAllocInfo = {};
		cmdAllocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		cmdAllocInfo.pNext = nullptr;
		cmdAllocInfo.commandPool = mFrames[i].mCommandPool;
		cmdAllocInfo.commandBufferCount = 1;
		cmdAllocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;

		if (vkAllocateCommandBuffers(mDevice, &cmdAllocInfo, &mFrames[i].mCommandBuffer) != VK_SUCCESS)
		{
			throw std::runtime_error("Failed to create Command Buffer for current frame slot");
		}

	}


}

void Renderer::initSyncStructs()
{

	for (int i = 0; i < FRAME_OVERLAP; ++i)
	{
		createFence(mFrames[i].mRenderFence, VK_FENCE_CREATE_SIGNALED_BIT);

		createSemaphore(mFrames[i].mSwapchainSemaphore);
		createSemaphore(mFrames[i].mRenderSemaphore);
	}
}

void Renderer::drawFrame()
{

	// First ensure GPU finished work by it having issued the necessary fence
	if (vkWaitForFences(mDevice, 1, &getCurrentFrame().mRenderFence, true, 1000000000) != VK_SUCCESS)
	{
		throw std::runtime_error("Fence was not set by GPU, either TIMEOUT or GPU hang/crash");
	}

	if (vkResetFences(mDevice, 1, &getCurrentFrame().mRenderFence) != VK_SUCCESS)
	{
		throw std::runtime_error("Failed to reset Fences");
	}

	// Request img index
	uint32_t swapchainImgIdx = 0;
	// Pass semaphore because we acquire this image index potentially BEFORE its ready to use, so have to wati on the semaphore to actually
	// starting writing anyhting into it
	VkResult result = vkAcquireNextImageKHR(mDevice, mSwapchain, 1000000000, getCurrentFrame().mSwapchainSemaphore, nullptr, &swapchainImgIdx);
	if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
	{
		throw std::runtime_error("Failed to acquire next swapchain img index");
	}


	// Get command buffer and reset it before using it to record commands
	VkCommandBuffer cmd = getCurrentFrame().mCommandBuffer;

	if (vkResetCommandBuffer(cmd, 0) != VK_SUCCESS)
	{
		throw std::runtime_error("Failed to reset command buffer");
	}

	// The passed flag tells driver that we will NEVER re-submit the command buffer w/o resetting it
	VkCommandBufferBeginInfo cmdBeginInfo = commandBufferBeginInfo(VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);

	// Start recording
	if (vkBeginCommandBuffer(cmd, &cmdBeginInfo) != VK_SUCCESS)
	{
		throw std::runtime_error("Failed to begin cmd buffer recording");
	}

	// transisition img to writeable mode
	transitionImage(cmd, mSwapChainImages[swapchainImgIdx], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);

	// The clear color
	VkClearColorValue clearValue;
	float flash = std::abs(std::sin(mFrameNumber / 120.f));
	clearValue = { {0.0f, 0.0f, flash, 1.0f } };

	VkImageSubresourceRange clearRange = imageSubresourceRange(VK_IMAGE_ASPECT_COLOR_BIT);

	// Clear img
	vkCmdClearColorImage(cmd, mSwapChainImages[swapchainImgIdx], VK_IMAGE_LAYOUT_GENERAL, &clearValue, 1, &clearRange);

	// Now turn img into presentable mode
	transitionImage(cmd, mSwapChainImages[swapchainImgIdx], VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);

	// End recording
	if (vkEndCommandBuffer(cmd) != VK_SUCCESS)
	{
		throw std::runtime_error("Failed to end recording");
	}

	// Prepare submissin to queue
	VkCommandBufferSubmitInfo cmdInfo = commandBufferSubmitInfo(cmd);

	VkSemaphoreSubmitInfo waitInfo = semaphoreSubmitInfo(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT_KHR, getCurrentFrame().mSwapchainSemaphore);
	VkSemaphoreSubmitInfo signalInfo = semaphoreSubmitInfo(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, getCurrentFrame().mRenderSemaphore);

	VkSubmitInfo2 submit = submitInfo(&cmdInfo, &signalInfo, &waitInfo);

	if (vkQueueSubmit2(mGraphicsQueue, 1, &submit, getCurrentFrame().mRenderFence) != VK_SUCCESS)
	{
		throw std::runtime_error("Failed to submit work to command queue");
	}

	// Prepare to present the image to the screen
	VkPresentInfoKHR presentInfo{};
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	presentInfo.pNext = nullptr;
	presentInfo.pSwapchains = &mSwapchain;
	presentInfo.swapchainCount = 1;

	// We cannot present until the GPU drawing has finsihed 
	presentInfo.pWaitSemaphores = &getCurrentFrame().mRenderSemaphore;
	presentInfo.waitSemaphoreCount = 1;

	presentInfo.pImageIndices = &swapchainImgIdx;

	if (vkQueuePresentKHR(mGraphicsQueue, &presentInfo) != VK_SUCCESS)
	{
		throw std::runtime_error("Failed to prepare to present our command queue");
	}

	mFrameNumber++;
}

void Renderer::createSwapchain(uint32_t swapchainWidth, uint32_t swapchainHeight)
{
	// To avoid reusing handle w/o destorying it
	destroySwapchain();

	vkb::SwapchainBuilder swapchain_builder{ mChosenGPU, mDevice, mSurface };

	auto swap_ret = swapchain_builder
		.set_desired_format(VkSurfaceFormatKHR{ .format = VK_FORMAT_B8G8R8A8_UNORM, .colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR })
		.set_desired_present_mode(VK_PRESENT_MODE_FIFO_KHR)
		.set_desired_extent(swapchainWidth, swapchainHeight)
		.build();
	if (!swap_ret)
	{
		throw std::runtime_error("Failed to create swapchain!");
	}

	vkb::Swapchain vkbSwapchain = swap_ret.value();
	mSwapchain = vkbSwapchain.swapchain;
	mSwapchainImgFormat = vkbSwapchain.image_format;
	mSwapchainExtent = vkbSwapchain.extent;

	auto images_ret = vkbSwapchain.get_images();
	if (!images_ret)
	{
		throw std::runtime_error(std::string("Failed to get swapchain images: ") + images_ret.error().message());
	}
	mSwapChainImages = images_ret.value();

	auto views_ret = vkbSwapchain.get_image_views();
	if (!views_ret)
	{
		throw std::runtime_error(std::string("Failed to get swapchain image views: ") + views_ret.error().message());
	}
	mSwapChainImageViews = views_ret.value();


	if (mSwapChainImages.size() != mSwapChainImageViews.size())
	{
		throw std::runtime_error("Swapchain VKImages and VKImageViews are not same size");
	}


}

void Renderer::createFence(VkFence& fence, VkFenceCreateFlags flags)
{
	VkFenceCreateInfo ci{};
	ci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	ci.flags = flags;
	ci.pNext = nullptr;

	if (vkCreateFence(mDevice, &ci, nullptr, &fence) != VK_SUCCESS)
	{
		throw std::runtime_error("Failed to create Fence");
	}
}

void Renderer::createSemaphore(VkSemaphore& semaphore, VkSemaphoreCreateFlags flags)
{
	VkSemaphoreCreateInfo ci{};
	ci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	ci.pNext = nullptr;
	ci.flags = flags;

	if (vkCreateSemaphore(mDevice, &ci, nullptr, &semaphore) != VK_SUCCESS)
	{
		throw std::runtime_error("Failed to create Semaphore");
	}
}

VkSemaphoreSubmitInfo Renderer::semaphoreSubmitInfo(VkPipelineStageFlags2 stageMask, VkSemaphore semaphore)
{
	VkSemaphoreSubmitInfo submitInfo{};
	submitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
	submitInfo.pNext = nullptr;
	submitInfo.semaphore = semaphore;
	submitInfo.stageMask = stageMask;
	submitInfo.deviceIndex = 0;
	submitInfo.value = 1;

	return submitInfo;
}

VkCommandBufferSubmitInfo Renderer::commandBufferSubmitInfo(VkCommandBuffer cmd)
{
	VkCommandBufferSubmitInfo info{};
	info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
	info.pNext = nullptr;
	info.commandBuffer = cmd;
	info.deviceMask = 0;

	return info;
}

VkSubmitInfo2 Renderer::submitInfo(VkCommandBufferSubmitInfo* cmd, VkSemaphoreSubmitInfo* signalSemaphoreInfo,
	VkSemaphoreSubmitInfo* waitSemaphoreInfo)
{
	VkSubmitInfo2 info = {};
	info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
	info.pNext = nullptr;

	// GPU waits for the image that it will draw to to be released
	info.waitSemaphoreInfoCount = waitSemaphoreInfo == nullptr ? 0 : 1;
	info.pWaitSemaphoreInfos = waitSemaphoreInfo;

	// GPU signals when its finished its drawing
	info.signalSemaphoreInfoCount = signalSemaphoreInfo == nullptr ? 0 : 1;
	info.pSignalSemaphoreInfos = signalSemaphoreInfo;

	info.commandBufferInfoCount = 1;
	info.pCommandBufferInfos = cmd;

	return info;
}


VkCommandBufferBeginInfo Renderer::commandBufferBeginInfo(VkCommandBufferUsageFlags flags)
{
	VkCommandBufferBeginInfo ci{};
	ci.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	ci.pNext = nullptr;
	ci.pInheritanceInfo = nullptr;
	ci.flags = flags;
	return ci;
}

void Renderer::transitionImage(VkCommandBuffer cmd, VkImage img, VkImageLayout curLayout, VkImageLayout nextLayout)
{
	VkImageMemoryBarrier2 imgBarrier;
	imgBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
	imgBarrier.pNext = nullptr;

	// Stage mask -> answers where the work occurs (ex: Color attachment)
	// Access mask -> answers what kind of memory was/will be used
	imgBarrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	imgBarrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
	imgBarrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	imgBarrier.dstAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_MEMORY_READ_BIT;

	imgBarrier.oldLayout = curLayout;
	imgBarrier.newLayout = nextLayout;

	VkImageAspectFlags aspectMask = (nextLayout == VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
	imgBarrier.subresourceRange = imageSubresourceRange(aspectMask);
	imgBarrier.image = img;

	VkDependencyInfo ci{};
	ci.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
	ci.pNext = nullptr;

	ci.imageMemoryBarrierCount = 1;
	ci.pImageMemoryBarriers = &imgBarrier;

	vkCmdPipelineBarrier2(cmd, &ci);
}

// Idea here is the we only need to barrier parts of the image.
// For example, only barrier certain mip levels, because there may be a case where we 
// read mip 0 while writing mip 1 (i.e runtime bloom effect), so we'd need seperate barriers
VkImageSubresourceRange Renderer::imageSubresourceRange(VkImageAspectFlags aspectMask)
{
	VkImageSubresourceRange subImg{};
	subImg.aspectMask = aspectMask;
	subImg.baseMipLevel = 0;
	subImg.levelCount = VK_REMAINING_MIP_LEVELS;
	subImg.baseArrayLayer = 0;
	subImg.layerCount = VK_REMAINING_ARRAY_LAYERS;

	return subImg;
}

void Renderer::cleanUp()
{

	// Block VPU until all queue on device have finished all submitted work
	vkDeviceWaitIdle(mDevice);

	for (int i = 0; i < FRAME_OVERLAP; ++i)
	{
		// Destorying parent also destroys command buffers
		vkDestroyCommandPool(mDevice, mFrames[i].mCommandPool, nullptr);

		// Destroy sync objects
		vkDestroyFence(mDevice, mFrames[i].mRenderFence, nullptr);
		vkDestroySemaphore(mDevice, mFrames[i].mRenderSemaphore, nullptr);
		vkDestroySemaphore(mDevice, mFrames[i].mSwapchainSemaphore, nullptr);
	}


	// Destroy Swapchain
	if (mSwapchain != VK_NULL_HANDLE)
	{
		destroySwapchain();
	}

	// Destroy Logical Device
	if (mDevice != VK_NULL_HANDLE)
	{
		vkDestroyDevice(mDevice, nullptr);
	}

	// Destroy Surface
	if (mSurface != VK_NULL_HANDLE)
	{
		vkDestroySurfaceKHR(mInstance, mSurface, nullptr);
	}

	if (mDebugMessenger != VK_NULL_HANDLE)
	{
		vkb::destroy_debug_utils_messenger(mInstance, mDebugMessenger);
	}

	// Must be last thing to destroy
	if (mInstance != VK_NULL_HANDLE)
	{
		vkDestroyInstance(mInstance, nullptr);
	}
}

void Renderer::destroySwapchain()
{
	// Deletes VKimages
	vkDestroySwapchainKHR(mDevice, mSwapchain, nullptr);

	// Manually delete VKImageViews
	for (int i = 0; i < mSwapChainImageViews.size(); ++i)
	{
		vkDestroyImageView(mDevice, mSwapChainImageViews[i], nullptr);
	}

}
