#include "Cafe/HW/Latte/Renderer/Vulkan/VR/OpenXrManager.h"

#if ENABLE_OPENXR

#include "Cafe/HW/Latte/Renderer/Vulkan/VR/VRGameProfile.h"
#include "config/CemuConfig.h"
#include "util/helpers/helpers.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace
{
	bool xrCheck(XrResult result, const char* what)
	{
		if (XR_SUCCEEDED(result))
			return true;
		cemuLog_log(LogType::Force, "OpenXR: {} failed ({})", what, (sint32)result);
		return false;
	}
}

OpenXrManager& OpenXrManager::Instance()
{
	static OpenXrManager s_instance;
	return s_instance;
}

bool OpenXrManager::IsRequested()
{
	if (GetConfig().vr_enabled)
		return true;
	const char* env = std::getenv("CEMU_VR");
	return env && env[0] == '1';
}

bool OpenXrManager::InitInstanceAndSystem()
{
	uint32 extensionCount = 0;
	if (!xrCheck(xrEnumerateInstanceExtensionProperties(nullptr, 0, &extensionCount, nullptr), "enumerate extensions"))
		return false;
	std::vector<XrExtensionProperties> extensions(extensionCount, { XR_TYPE_EXTENSION_PROPERTIES });
	xrEnumerateInstanceExtensionProperties(nullptr, extensionCount, &extensionCount, extensions.data());

	bool hasVulkanEnable2 = false;
	for (const auto& ext : extensions)
	{
		if (std::strcmp(ext.extensionName, XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME) == 0)
			hasVulkanEnable2 = true;
	}
	if (!hasVulkanEnable2)
	{
		cemuLog_log(LogType::Force, "OpenXR: runtime does not support {}. VR disabled", XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME);
		return false;
	}

	const char* enabledExtensions[] = { XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME };

	XrInstanceCreateInfo createInfo{ XR_TYPE_INSTANCE_CREATE_INFO };
	std::strncpy(createInfo.applicationInfo.applicationName, "Cemu (CemuVR)", XR_MAX_APPLICATION_NAME_SIZE - 1);
	createInfo.applicationInfo.applicationVersion = 1;
	std::strncpy(createInfo.applicationInfo.engineName, "CemuVR", XR_MAX_ENGINE_NAME_SIZE - 1);
	createInfo.applicationInfo.engineVersion = 1;
	createInfo.applicationInfo.apiVersion = XR_API_VERSION_1_0;
	createInfo.enabledExtensionCount = 1;
	createInfo.enabledExtensionNames = enabledExtensions;

	if (!xrCheck(xrCreateInstance(&createInfo, &m_xrInstance), "xrCreateInstance"))
		return false;

	XrInstanceProperties instanceProps{ XR_TYPE_INSTANCE_PROPERTIES };
	xrGetInstanceProperties(m_xrInstance, &instanceProps);
	cemuLog_log(LogType::Force, "OpenXR: runtime \"{}\" {}.{}.{}", instanceProps.runtimeName,
		XR_VERSION_MAJOR(instanceProps.runtimeVersion), XR_VERSION_MINOR(instanceProps.runtimeVersion), XR_VERSION_PATCH(instanceProps.runtimeVersion));

	XrSystemGetInfo systemInfo{ XR_TYPE_SYSTEM_GET_INFO };
	systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
	if (!xrCheck(xrGetSystem(m_xrInstance, &systemInfo, &m_systemId), "xrGetSystem (is a headset connected?)"))
	{
		xrDestroyInstance(m_xrInstance);
		m_xrInstance = XR_NULL_HANDLE;
		return false;
	}

	XrSystemProperties systemProps{ XR_TYPE_SYSTEM_PROPERTIES };
	xrGetSystemProperties(m_xrInstance, m_systemId, &systemProps);
	cemuLog_log(LogType::Force, "OpenXR: system \"{}\"", systemProps.systemName);

	if (!LoadExtensionFunctions())
		return false;

	// the runtime may require a minimum Vulkan version; log it for diagnostics
	XrGraphicsRequirementsVulkan2KHR graphicsReqs{ XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR };
	if (xrCheck(m_xrGetVulkanGraphicsRequirements2KHR(m_xrInstance, m_systemId, &graphicsReqs), "get Vulkan graphics requirements"))
	{
		cemuLog_log(LogType::Force, "OpenXR: Vulkan requirement min {}.{} max {}.{}",
			XR_VERSION_MAJOR(graphicsReqs.minApiVersionSupported), XR_VERSION_MINOR(graphicsReqs.minApiVersionSupported),
			XR_VERSION_MAJOR(graphicsReqs.maxApiVersionSupported), XR_VERSION_MINOR(graphicsReqs.maxApiVersionSupported));
	}
	return true;
}

bool OpenXrManager::LoadExtensionFunctions()
{
	auto load = [&](const char* name, auto& fn) {
		XrResult r = xrGetInstanceProcAddr(m_xrInstance, name, reinterpret_cast<PFN_xrVoidFunction*>(&fn));
		return xrCheck(r, name);
	};
	return load("xrGetVulkanGraphicsRequirements2KHR", m_xrGetVulkanGraphicsRequirements2KHR)
		&& load("xrCreateVulkanInstanceKHR", m_xrCreateVulkanInstanceKHR)
		&& load("xrGetVulkanGraphicsDevice2KHR", m_xrGetVulkanGraphicsDevice2KHR)
		&& load("xrCreateVulkanDeviceKHR", m_xrCreateVulkanDeviceKHR);
}

VkResult OpenXrManager::CreateVkInstance(const VkInstanceCreateInfo& createInfo, VkInstance* outInstance)
{
	XrVulkanInstanceCreateInfoKHR xrCreateInfo{ XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR };
	xrCreateInfo.systemId = m_systemId;
	xrCreateInfo.pfnGetInstanceProcAddr = vkGetInstanceProcAddr;
	xrCreateInfo.vulkanCreateInfo = &createInfo;

	VkResult vkResult = VK_ERROR_INITIALIZATION_FAILED;
	if (!xrCheck(m_xrCreateVulkanInstanceKHR(m_xrInstance, &xrCreateInfo, outInstance, &vkResult), "xrCreateVulkanInstanceKHR"))
		return VK_ERROR_INITIALIZATION_FAILED;
	return vkResult;
}

VkPhysicalDevice OpenXrManager::GetVulkanPhysicalDevice(VkInstance instance)
{
	XrVulkanGraphicsDeviceGetInfoKHR getInfo{ XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR };
	getInfo.systemId = m_systemId;
	getInfo.vulkanInstance = instance;

	VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
	if (!xrCheck(m_xrGetVulkanGraphicsDevice2KHR(m_xrInstance, &getInfo, &physicalDevice), "xrGetVulkanGraphicsDevice2KHR"))
		return VK_NULL_HANDLE;
	return physicalDevice;
}

VkResult OpenXrManager::CreateVkDevice(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo& createInfo, VkDevice* outDevice)
{
	XrVulkanDeviceCreateInfoKHR xrCreateInfo{ XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR };
	xrCreateInfo.systemId = m_systemId;
	xrCreateInfo.pfnGetInstanceProcAddr = vkGetInstanceProcAddr;
	xrCreateInfo.vulkanPhysicalDevice = physicalDevice;
	xrCreateInfo.vulkanCreateInfo = &createInfo;

	VkResult vkResult = VK_ERROR_INITIALIZATION_FAILED;
	if (!xrCheck(m_xrCreateVulkanDeviceKHR(m_xrInstance, &xrCreateInfo, outDevice, &vkResult), "xrCreateVulkanDeviceKHR"))
		return VK_ERROR_INITIALIZATION_FAILED;
	return vkResult;
}

bool OpenXrManager::InitSession(VkInstance instance, VkPhysicalDevice physicalDevice, VkDevice device, uint32 queueFamilyIndex, uint32 queueIndex)
{
	XrGraphicsBindingVulkan2KHR graphicsBinding{ XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR };
	graphicsBinding.instance = instance;
	graphicsBinding.physicalDevice = physicalDevice;
	graphicsBinding.device = device;
	graphicsBinding.queueFamilyIndex = queueFamilyIndex;
	graphicsBinding.queueIndex = queueIndex;

	XrSessionCreateInfo sessionCreateInfo{ XR_TYPE_SESSION_CREATE_INFO };
	sessionCreateInfo.next = &graphicsBinding;
	sessionCreateInfo.systemId = m_systemId;
	if (!xrCheck(xrCreateSession(m_xrInstance, &sessionCreateInfo, &m_session), "xrCreateSession"))
		return false;

	XrReferenceSpaceCreateInfo spaceCreateInfo{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
	spaceCreateInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
	spaceCreateInfo.poseInReferenceSpace.orientation.w = 1.0f;
	if (!xrCheck(xrCreateReferenceSpace(m_session, &spaceCreateInfo, &m_localSpace), "xrCreateReferenceSpace (LOCAL)"))
		return false;

	spaceCreateInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
	if (!xrCheck(xrCreateReferenceSpace(m_session, &spaceCreateInfo, &m_viewSpace), "xrCreateReferenceSpace (VIEW)"))
		return false;

	// theater-mode swapchain matches the Wii U TV output resolution
	uint32 formatCount = 0;
	xrEnumerateSwapchainFormats(m_session, 0, &formatCount, nullptr);
	std::vector<int64_t> formats(formatCount);
	xrEnumerateSwapchainFormats(m_session, formatCount, &formatCount, formats.data());

	int64_t chosenFormat = 0;
	for (int64_t candidate : { (int64_t)VK_FORMAT_R8G8B8A8_SRGB, (int64_t)VK_FORMAT_B8G8R8A8_SRGB, (int64_t)VK_FORMAT_R8G8B8A8_UNORM, (int64_t)VK_FORMAT_B8G8R8A8_UNORM })
	{
		if (std::find(formats.begin(), formats.end(), candidate) != formats.end())
		{
			chosenFormat = candidate;
			break;
		}
	}
	if (chosenFormat == 0)
	{
		cemuLog_log(LogType::Force, "OpenXR: no compatible swapchain format offered by runtime");
		return false;
	}

	XrSwapchainCreateInfo swapchainCreateInfo{ XR_TYPE_SWAPCHAIN_CREATE_INFO };
	swapchainCreateInfo.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
	swapchainCreateInfo.format = chosenFormat;
	swapchainCreateInfo.sampleCount = 1;
	swapchainCreateInfo.width = m_swapchainWidth;
	swapchainCreateInfo.height = m_swapchainHeight;
	swapchainCreateInfo.faceCount = 1;
	swapchainCreateInfo.arraySize = 1;
	swapchainCreateInfo.mipCount = 1;
	if (!xrCheck(xrCreateSwapchain(m_session, &swapchainCreateInfo, &m_swapchain), "xrCreateSwapchain"))
		return false;

	uint32 imageCount = 0;
	xrEnumerateSwapchainImages(m_swapchain, 0, &imageCount, nullptr);
	m_swapchainImages.resize(imageCount, { XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR });
	if (!xrCheck(xrEnumerateSwapchainImages(m_swapchain, imageCount, &imageCount, reinterpret_cast<XrSwapchainImageBaseHeader*>(m_swapchainImages.data())), "xrEnumerateSwapchainImages"))
		return false;

	m_threadStop = false;
	m_frameWaitThread = std::thread(&OpenXrManager::FrameWaitThreadLoop, this);

	cemuLog_log(LogType::Force, "OpenXR: session created ({}x{}, {} swapchain images)", m_swapchainWidth, m_swapchainHeight, imageCount);
	return true;
}

void OpenXrManager::PollEvents()
{
	XrEventDataBuffer event{ XR_TYPE_EVENT_DATA_BUFFER };
	while (xrPollEvent(m_xrInstance, &event) == XR_SUCCESS)
	{
		switch (event.type)
		{
		case XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED:
		{
			const auto& stateEvent = *reinterpret_cast<XrEventDataSessionStateChanged*>(&event);
			HandleSessionStateChange(stateEvent.state);
			break;
		}
		case XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING:
			cemuLog_log(LogType::Force, "OpenXR: instance loss pending, shutting down VR");
			Shutdown();
			return;
		default:
			break;
		}
		event = { XR_TYPE_EVENT_DATA_BUFFER };
	}
}

void OpenXrManager::HandleSessionStateChange(XrSessionState newState)
{
	m_sessionState = newState;
	switch (newState)
	{
	case XR_SESSION_STATE_READY:
	{
		XrSessionBeginInfo beginInfo{ XR_TYPE_SESSION_BEGIN_INFO };
		beginInfo.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
		if (xrCheck(xrBeginSession(m_session, &beginInfo), "xrBeginSession"))
		{
			m_sessionRunning = true;
			RequestNextFrameWait();
		}
		break;
	}
	case XR_SESSION_STATE_FOCUSED:
		m_recenterRequested = true;
		break;
	case XR_SESSION_STATE_STOPPING:
	{
		m_sessionRunning = false;
		// consume an unused wait slot so the frame loop is balanced before ending
		std::unique_lock lock(m_frameMutex);
		if (m_waitResultReady)
		{
			m_waitResultReady = false;
			XrFrameBeginInfo beginInfo{ XR_TYPE_FRAME_BEGIN_INFO };
			xrBeginFrame(m_session, &beginInfo);
			XrFrameEndInfo endInfo{ XR_TYPE_FRAME_END_INFO };
			endInfo.displayTime = m_pendingFrameState.predictedDisplayTime;
			endInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
			xrEndFrame(m_session, &endInfo);
		}
		lock.unlock();
		xrEndSession(m_session);
		break;
	}
	case XR_SESSION_STATE_EXITING:
	case XR_SESSION_STATE_LOSS_PENDING:
		m_sessionRunning = false;
		break;
	default:
		break;
	}
}

void OpenXrManager::FrameWaitThreadLoop()
{
	SetThreadName("OpenXrFrameWait");
	while (true)
	{
		{
			std::unique_lock lock(m_frameMutex);
			m_frameCv.wait(lock, [&] { return m_threadStop || m_waitRequested; });
			if (m_threadStop)
				return;
			m_waitRequested = false;
		}

		XrFrameWaitInfo waitInfo{ XR_TYPE_FRAME_WAIT_INFO };
		XrFrameState frameState{ XR_TYPE_FRAME_STATE };
		XrResult r = xrWaitFrame(m_session, &waitInfo, &frameState);

		std::unique_lock lock(m_frameMutex);
		if (XR_SUCCEEDED(r))
		{
			m_pendingFrameState = frameState;
			m_waitResultReady = true;
		}
		else if (r == XR_ERROR_SESSION_NOT_RUNNING)
		{
			// session ended between request and wait; drop the slot
		}
		else
		{
			cemuLog_log(LogType::Force, "OpenXR: xrWaitFrame failed ({}), pausing VR output", (sint32)r);
		}
	}
}

void OpenXrManager::RequestNextFrameWait()
{
	{
		std::scoped_lock lock(m_frameMutex);
		m_waitRequested = true;
	}
	m_frameCv.notify_one();
}

bool OpenXrManager::BeginFrame()
{
	if (!m_sessionRunning || m_frameInFlight)
		return false;

	{
		std::scoped_lock lock(m_frameMutex);
		if (!m_waitResultReady)
			return false;
		m_waitResultReady = false;
		m_predictedDisplayTime = m_pendingFrameState.predictedDisplayTime;
		m_shouldRenderThisFrame = m_pendingFrameState.shouldRender == XR_TRUE;
	}

	XrFrameBeginInfo beginInfo{ XR_TYPE_FRAME_BEGIN_INFO };
	if (!xrCheck(xrBeginFrame(m_session, &beginInfo), "xrBeginFrame"))
	{
		RequestNextFrameWait();
		return false;
	}

	m_frameInFlight = true;
	if (m_shouldRenderThisFrame)
	{
		if (m_recenterRequested.exchange(false))
			UpdateScreenPose();
		if (m_activeProfile)
			m_activeProfile->OnPresent();
	}
	return m_shouldRenderThisFrame;
}

void OpenXrManager::ActivateProfileForTitle(uint64 titleId)
{
	m_activeProfile = VRProfileRegistry::Instance().FindForTitle(titleId);
	if (m_activeProfile)
	{
		cemuLog_log(LogType::Force, "OpenXR: activating VR game profile \"{}\" for title {:016x}", m_activeProfile->GetName(), titleId);
		m_activeProfile->OnSessionStarted();
	}
	else
	{
		cemuLog_log(LogType::Force, "OpenXR: no VR game profile for title {:016x}, using theater mode", titleId);
	}
}

bool OpenXrManager::LocateEyeViews(EyeView outViews[2])
{
	XrViewLocateInfo locateInfo{ XR_TYPE_VIEW_LOCATE_INFO };
	locateInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
	locateInfo.displayTime = m_predictedDisplayTime;
	locateInfo.space = m_localSpace;

	XrViewState viewState{ XR_TYPE_VIEW_STATE };
	XrView views[2] = { { XR_TYPE_VIEW }, { XR_TYPE_VIEW } };
	uint32 viewCount = 0;
	if (XR_FAILED(xrLocateViews(m_session, &locateInfo, &viewState, 2, &viewCount, views)))
		return false;
	constexpr XrViewStateFlags required = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
	if (viewCount != 2 || (viewState.viewStateFlags & required) != required)
		return false;

	for (int i = 0; i < 2; i++)
	{
		outViews[i].pose = views[i].pose;
		outViews[i].fov = views[i].fov;
	}
	return true;
}

void OpenXrManager::UpdateScreenPose()
{
	XrSpaceLocation location{ XR_TYPE_SPACE_LOCATION };
	if (XR_FAILED(xrLocateSpace(m_viewSpace, m_localSpace, m_predictedDisplayTime, &location)))
		return;
	constexpr XrSpaceLocationFlags required = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT;
	if ((location.locationFlags & required) != required)
	{
		m_recenterRequested = true; // tracking not up yet, retry next frame
		return;
	}

	// place the screen along the head's forward direction projected onto the horizontal
	// plane, keeping it upright (yaw only) so the image never tilts with the head
	const XrQuaternionf& q = location.pose.orientation;
	const float fwdX = 2.0f * (q.x * q.z + q.w * q.y) * -1.0f;
	const float fwdZ = (1.0f - 2.0f * (q.x * q.x + q.y * q.y)) * -1.0f;
	float len = std::sqrt(fwdX * fwdX + fwdZ * fwdZ);
	float nx = 0.0f, nz = -1.0f;
	if (len > 0.001f)
	{
		nx = fwdX / len;
		nz = fwdZ / len;
	}

	const float distance = GetConfig().vr_screen_distance;
	const float yaw = std::atan2(-nx, -nz);
	m_screenPose.position.x = location.pose.position.x + nx * distance;
	m_screenPose.position.y = location.pose.position.y;
	m_screenPose.position.z = location.pose.position.z + nz * distance;
	m_screenPose.orientation = { 0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f) };
}

VkImage OpenXrManager::AcquireImage()
{
	XrSwapchainImageAcquireInfo acquireInfo{ XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
	uint32 imageIndex = 0;
	if (!xrCheck(xrAcquireSwapchainImage(m_swapchain, &acquireInfo, &imageIndex), "xrAcquireSwapchainImage"))
		return VK_NULL_HANDLE;

	XrSwapchainImageWaitInfo waitInfo{ XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
	waitInfo.timeout = XR_INFINITE_DURATION;
	if (!xrCheck(xrWaitSwapchainImage(m_swapchain, &waitInfo), "xrWaitSwapchainImage"))
		return VK_NULL_HANDLE;

	return m_swapchainImages[imageIndex].image;
}

void OpenXrManager::OnFrameSubmitted()
{
	if (!m_frameInFlight)
		return;
	m_frameInFlight = false;

	XrCompositionLayerQuad quadLayer{ XR_TYPE_COMPOSITION_LAYER_QUAD };
	const XrCompositionLayerBaseHeader* layers[] = { reinterpret_cast<XrCompositionLayerBaseHeader*>(&quadLayer) };

	XrFrameEndInfo endInfo{ XR_TYPE_FRAME_END_INFO };
	endInfo.displayTime = m_predictedDisplayTime;
	endInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;

	if (m_shouldRenderThisFrame)
	{
		XrSwapchainImageReleaseInfo releaseInfo{ XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
		xrReleaseSwapchainImage(m_swapchain, &releaseInfo);

		const float screenWidth = GetConfig().vr_screen_width;
		quadLayer.space = m_localSpace;
		quadLayer.layerFlags = 0;
		quadLayer.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
		quadLayer.subImage.swapchain = m_swapchain;
		quadLayer.subImage.imageRect = { { 0, 0 }, { (sint32)m_swapchainWidth, (sint32)m_swapchainHeight } };
		quadLayer.pose = m_screenPose;
		quadLayer.size = { screenWidth, screenWidth * (float)m_swapchainHeight / (float)m_swapchainWidth };

		endInfo.layerCount = 1;
		endInfo.layers = layers;
	}

	xrCheck(xrEndFrame(m_session, &endInfo), "xrEndFrame");

	if (m_sessionRunning)
		RequestNextFrameWait();
}

void OpenXrManager::Shutdown()
{
	m_sessionRunning = false;

	if (m_frameWaitThread.joinable())
	{
		// balance an unconsumed wait so the loop invariant holds, then stop the thread.
		// a thread currently blocked inside xrWaitFrame returns within one frame period
		// because the previous xrBeginFrame was already called.
		{
			std::scoped_lock lock(m_frameMutex);
			if (m_waitResultReady)
			{
				m_waitResultReady = false;
				XrFrameBeginInfo beginInfo{ XR_TYPE_FRAME_BEGIN_INFO };
				if (XR_SUCCEEDED(xrBeginFrame(m_session, &beginInfo)))
				{
					XrFrameEndInfo endInfo{ XR_TYPE_FRAME_END_INFO };
					endInfo.displayTime = m_pendingFrameState.predictedDisplayTime;
					endInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
					xrEndFrame(m_session, &endInfo);
				}
			}
			m_threadStop = true;
		}
		m_frameCv.notify_one();
		m_frameWaitThread.join();
	}

	if (m_swapchain != XR_NULL_HANDLE)
	{
		xrDestroySwapchain(m_swapchain);
		m_swapchain = XR_NULL_HANDLE;
	}
	if (m_viewSpace != XR_NULL_HANDLE)
	{
		xrDestroySpace(m_viewSpace);
		m_viewSpace = XR_NULL_HANDLE;
	}
	if (m_localSpace != XR_NULL_HANDLE)
	{
		xrDestroySpace(m_localSpace);
		m_localSpace = XR_NULL_HANDLE;
	}
	if (m_session != XR_NULL_HANDLE)
	{
		xrDestroySession(m_session);
		m_session = XR_NULL_HANDLE;
	}
	if (m_xrInstance != XR_NULL_HANDLE)
	{
		xrDestroyInstance(m_xrInstance);
		m_xrInstance = XR_NULL_HANDLE;
	}
	m_frameInFlight = false;
	m_waitResultReady = false;
	m_waitRequested = false;
	m_activeProfile = nullptr;
}

#endif // ENABLE_OPENXR
