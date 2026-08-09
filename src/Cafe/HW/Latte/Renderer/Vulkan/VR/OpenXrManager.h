#pragma once

#if ENABLE_OPENXR

#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanAPI.h"

#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <vector>

// Manages the OpenXR runtime connection and the VR mirror of Cemu's TV output.
// Phase 1 ("theater mode"): the finished TV frame is blitted into an XR swapchain
// and composited as a head-locked-space quad layer. No per-game stereo yet.
//
// Lifecycle (all driven by VulkanRenderer):
//   InitInstanceAndSystem()  - before Vulkan init; connects to the runtime
//   CreateVkInstance/GetVulkanPhysicalDevice/CreateVkDevice - Vulkan interop
//     (XR_KHR_vulkan_enable2 requires the runtime to participate in device creation)
//   InitSession()            - after VkDevice exists
//   PollEvents() + BeginFrame()/AcquireImage()/OnFrameSubmitted() - per present
//   Shutdown()               - renderer teardown
class OpenXrManager
{
public:
	static OpenXrManager& Instance();

	// true if the user requested VR (CEMU_VR=1 environment variable for now; settings UI later)
	static bool IsRequested();

	bool InitInstanceAndSystem();
	bool IsRuntimeReady() const { return m_xrInstance != XR_NULL_HANDLE && m_systemId != XR_NULL_SYSTEM_ID; }
	bool IsSessionRunning() const { return m_sessionRunning; }

	// Vulkan interop (only valid after InitInstanceAndSystem succeeded)
	VkResult CreateVkInstance(const VkInstanceCreateInfo& createInfo, VkInstance* outInstance);
	VkPhysicalDevice GetVulkanPhysicalDevice(VkInstance instance);
	VkResult CreateVkDevice(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo& createInfo, VkDevice* outDevice);

	bool InitSession(VkInstance instance, VkPhysicalDevice physicalDevice, VkDevice device, uint32 queueFamilyIndex, uint32 queueIndex);

	void PollEvents();

	// Frame loop. BeginFrame returns true if a frame should be rendered this present.
	bool BeginFrame();
	// Acquires the XR swapchain image to blit into. Only call if BeginFrame returned true.
	VkImage AcquireImage();
	// Call after the command buffer containing the blit was submitted to the queue.
	void OnFrameSubmitted();

	VkExtent2D GetSwapchainExtent() const { return { m_swapchainWidth, m_swapchainHeight }; }

	void Shutdown();

private:
	OpenXrManager() = default;

	bool LoadExtensionFunctions();
	void HandleSessionStateChange(XrSessionState newState);

	XrInstance m_xrInstance = XR_NULL_HANDLE;
	XrSystemId m_systemId = XR_NULL_SYSTEM_ID;
	XrSession m_session = XR_NULL_HANDLE;
	XrSpace m_localSpace = XR_NULL_HANDLE;
	XrSwapchain m_swapchain = XR_NULL_HANDLE;
	std::vector<XrSwapchainImageVulkan2KHR> m_swapchainImages;
	uint32 m_swapchainWidth = 1920;
	uint32 m_swapchainHeight = 1080;

	XrSessionState m_sessionState = XR_SESSION_STATE_UNKNOWN;
	bool m_sessionRunning = false;
	bool m_frameInFlight = false;
	XrTime m_predictedDisplayTime = 0;
	bool m_shouldRenderThisFrame = false;

	// XR_KHR_vulkan_enable2 entry points (must be loaded via xrGetInstanceProcAddr)
	PFN_xrGetVulkanGraphicsRequirements2KHR m_xrGetVulkanGraphicsRequirements2KHR = nullptr;
	PFN_xrCreateVulkanInstanceKHR m_xrCreateVulkanInstanceKHR = nullptr;
	PFN_xrGetVulkanGraphicsDevice2KHR m_xrGetVulkanGraphicsDevice2KHR = nullptr;
	PFN_xrCreateVulkanDeviceKHR m_xrCreateVulkanDeviceKHR = nullptr;
};

#endif // ENABLE_OPENXR
