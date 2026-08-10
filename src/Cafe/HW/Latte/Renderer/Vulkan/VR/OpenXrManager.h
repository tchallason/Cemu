#pragma once

#if ENABLE_OPENXR

#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanAPI.h"

#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

// Manages the OpenXR runtime connection and the VR mirror of Cemu's TV output.
// Phase 1 ("theater mode"): the finished TV frame is blitted into an XR swapchain
// and composited as a quad layer floating in the user's space. No per-game stereo yet.
//
// Frame pacing: xrWaitFrame blocks until the compositor wants the next frame, which
// would chain the emulator's present rate to the headset refresh if called on the
// render thread. A dedicated wait thread absorbs that block; the render thread's
// BeginFrame() only consumes an already-completed wait and never stalls.
//
// Lifecycle (all driven by VulkanRenderer):
//   InitInstanceAndSystem()  - before Vulkan init; connects to the runtime
//   CreateVkInstance/GetVulkanPhysicalDevice/CreateVkDevice - Vulkan interop
//     (XR_KHR_vulkan_enable2 requires the runtime to participate in device creation)
//   InitSession()            - after VkDevice exists; also starts the wait thread
//   PollEvents() + BeginFrame()/AcquireImage()/OnFrameSubmitted() - per present
//   Shutdown()               - renderer teardown
class OpenXrManager
{
public:
	static OpenXrManager& Instance();

	// true if the user enabled VR (settings checkbox, or CEMU_VR=1 environment variable)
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
	// Non-blocking: returns false when the compositor isn't ready for a new frame yet.
	bool BeginFrame();
	// Acquires the XR swapchain image to blit into. Only call if BeginFrame returned true.
	VkImage AcquireImage();
	// Call after the command buffer containing the blit was submitted to the queue.
	void OnFrameSubmitted();

	// Re-places the virtual screen in front of the user's current gaze (yaw only).
	// Safe to call from any thread; applied on the next rendered frame.
	void RequestRecenter() { m_recenterRequested = true; }

	// Activates the per-game VR profile matching titleId, if one is registered.
	// Called once after InitSession; the profile's OnSessionStarted runs here.
	void ActivateProfileForTitle(uint64 titleId);
	class VRGameProfile* GetActiveProfile() const { return m_activeProfile; }

	struct EyeView
	{
		XrPosef pose;
		XrFovf fov;
	};
	// Locates both stereo eye views in LOCAL space at the current frame's predicted
	// display time. Only valid between BeginFrame and OnFrameSubmitted. Returns
	// false when tracking data isn't available yet.
	bool LocateEyeViews(EyeView outViews[2]);

	// Stereo path: when a frame is stereo (profile renders eye pairs, or the
	// CEMU_VR_STEREO_TEST=1 developer mode), the renderer blits into both eye
	// swapchains and the frame is composited as a projection layer instead of the
	// theater quad. IsStereoFrame is stable between BeginFrame and OnFrameSubmitted.
	bool IsStereoFrame() const { return m_frameIsStereo; }
	VkImage AcquireEyeImage(uint32 eyeIndex);
	// eye views the frame was rendered with; test mode uses the located HMD views
	const EyeView& GetFrameEyeView(uint32 eyeIndex) const { return m_frameEyeViews[eyeIndex]; }
	VkExtent2D GetEyeExtent() const { return { m_eyeWidth, m_eyeHeight }; }

	VkExtent2D GetSwapchainExtent() const { return { m_swapchainWidth, m_swapchainHeight }; }

	void Shutdown();

private:
	OpenXrManager() = default;

	bool LoadExtensionFunctions();
	void HandleSessionStateChange(XrSessionState newState);
	void UpdateScreenPose();
	void FrameWaitThreadLoop();
	void RequestNextFrameWait();

	XrInstance m_xrInstance = XR_NULL_HANDLE;
	XrSystemId m_systemId = XR_NULL_SYSTEM_ID;
	XrSession m_session = XR_NULL_HANDLE;
	XrSpace m_localSpace = XR_NULL_HANDLE;
	XrSpace m_viewSpace = XR_NULL_HANDLE;
	XrSwapchain m_swapchain = XR_NULL_HANDLE;
	std::vector<XrSwapchainImageVulkan2KHR> m_swapchainImages;
	uint32 m_swapchainWidth = 1920;
	uint32 m_swapchainHeight = 1080;

	// stereo eye swapchains (projection layer path)
	XrSwapchain m_eyeSwapchains[2] = { XR_NULL_HANDLE, XR_NULL_HANDLE };
	std::vector<XrSwapchainImageVulkan2KHR> m_eyeImages[2];
	uint32 m_eyeWidth = 0;
	uint32 m_eyeHeight = 0;
	bool m_stereoTestMode = false;
	bool m_frameIsStereo = false;
	bool m_frameQuadAcquired = false;
	bool m_frameEyesAcquired[2] = { false, false };
	EyeView m_frameEyeViews[2] = {};

	XrSessionState m_sessionState = XR_SESSION_STATE_UNKNOWN;
	std::atomic<bool> m_sessionRunning{ false };
	bool m_frameInFlight = false;
	XrTime m_predictedDisplayTime = 0;
	bool m_shouldRenderThisFrame = false;

	// virtual screen placement (LOCAL space)
	XrPosef m_screenPose{ { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, -2.0f } };
	std::atomic<bool> m_recenterRequested{ true };

	class VRGameProfile* m_activeProfile = nullptr;

	// frame-wait thread state
	std::thread m_frameWaitThread;
	std::mutex m_frameMutex;
	std::condition_variable m_frameCv;
	bool m_waitRequested = false;
	bool m_waitResultReady = false;
	XrFrameState m_pendingFrameState{ XR_TYPE_FRAME_STATE };
	std::atomic<bool> m_threadStop{ false };

	// XR_KHR_vulkan_enable2 entry points (must be loaded via xrGetInstanceProcAddr)
	PFN_xrGetVulkanGraphicsRequirements2KHR m_xrGetVulkanGraphicsRequirements2KHR = nullptr;
	PFN_xrCreateVulkanInstanceKHR m_xrCreateVulkanInstanceKHR = nullptr;
	PFN_xrGetVulkanGraphicsDevice2KHR m_xrGetVulkanGraphicsDevice2KHR = nullptr;
	PFN_xrCreateVulkanDeviceKHR m_xrCreateVulkanDeviceKHR = nullptr;
};

#endif // ENABLE_OPENXR
