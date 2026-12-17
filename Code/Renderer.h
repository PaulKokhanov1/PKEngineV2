#pragma once
#include <iostream>
#include <vector>
#include <vulkan/vulkan.h>

// Note cant forward declare VkSurfaceKHR since its a typedef
// Meaning its type can change depending on builds

struct GLFWwindow;

constexpr uint32_t FRAME_OVERLAP = 2;

struct FrameData
{
	VkCommandPool mCommandPool;
	VkCommandBuffer mCommandBuffer;

	// Synchronization structures
	VkSemaphore mSwapchainSemaphore, mRenderSemaphore;	// GPU -> GPU comm
	VkFence mRenderFence;	// GPU -> CPU comm
};

// Will be responsible for Vulkan Initiailization, swapchain creation, frame recording and submission, and cleanup
class Renderer
{
public:
	Renderer() = default;
	~Renderer() = default;

	void initVulkan(GLFWwindow* window, uint32_t swapchainWidth, uint32_t swapchainHeight);
	void initSyncStructs();

	void drawFrame();

	void createSwapchain(uint32_t swapchainWidth, uint32_t swapchainHeight);

	// Initializes Create info and creates the object
	void createFence(VkFence& fence, VkFenceCreateFlags flags = 0);
	void createSemaphore(VkSemaphore& semaphore, VkSemaphoreCreateFlags flags = 0);

	// Command Buffer Initilization function
	VkCommandBufferBeginInfo commandBufferBeginInfo(VkCommandBufferUsageFlags flags = 0);

	// Support functions
	void transitionImage(VkCommandBuffer cmd, VkImage img, VkImageLayout curLayout, VkImageLayout nextLayout);
	VkImageSubresourceRange imageSubresourceRange(VkImageAspectFlags aspectMask);

	// Command issuing helper functions
	VkSemaphoreSubmitInfo semaphoreSubmitInfo(VkPipelineStageFlags2 stageMask, VkSemaphore semaphore);
	VkCommandBufferSubmitInfo commandBufferSubmitInfo(VkCommandBuffer cmd);
	VkSubmitInfo2 submitInfo(VkCommandBufferSubmitInfo* cmd, VkSemaphoreSubmitInfo* signalSemaphoreInfo, VkSemaphoreSubmitInfo* waitSemaphoreInfo);

	void cleanUp();
	void destroySwapchain();


private:

	// No need for a unique ptr as this is already a handle
	VkInstance mInstance = VK_NULL_HANDLE;
	// To print out the validation layers information
	VkDebugUtilsMessengerEXT mDebugMessenger = VK_NULL_HANDLE;

	// KHR surface so that vulkan know which window to present to
	VkSurfaceKHR mSurface = VK_NULL_HANDLE;

	// Logical Device
	VkDevice mDevice = VK_NULL_HANDLE;

	// Physical GPU that was chosen, just a handle to one GPU
	// as the driver reports it
	VkPhysicalDevice mChosenGPU = VK_NULL_HANDLE;

	// Swapchain & related variables
	VkSwapchainKHR mSwapchain = VK_NULL_HANDLE;
	VkFormat mSwapchainImgFormat;	// Needed to keep what we render into in sync w/ pipelines rendering info
	VkExtent2D mSwapchainExtent;	// Helps for dealing w/ window resize

	std::vector<VkImage>       mSwapChainImages{};
	std::vector<VkImageView>   mSwapChainImageViews{};

	// Queue that we submit commands to
	VkQueue mGraphicsQueue;
	// Queue Family index for graphics
	uint32_t mGraphicsQueueFamily;

	// Use two frames to allow for double buffering, each w/ its own CommandPool and CommandBuffer
	FrameData mFrames[FRAME_OVERLAP] = {};
	uint32_t mFrameNumber = 0;
	FrameData& getCurrentFrame()
	{
		return mFrames[mFrameNumber % FRAME_OVERLAP];
	}
};

