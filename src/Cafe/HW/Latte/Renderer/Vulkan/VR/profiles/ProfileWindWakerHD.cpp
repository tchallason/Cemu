#include "Cafe/HW/Latte/Renderer/Vulkan/VR/VRGameProfile.h"

#if ENABLE_OPENXR

#include "Cafe/HW/Latte/Renderer/Vulkan/VR/OpenXrManager.h"
#include "Cafe/OS/common/OSCommon.h"

// The Legend of Zelda: The Wind Waker HD — VR profile skeleton.
//
// Roadmap (BetterVR-style, camera-first):
//  1. Graphic-pack ASM patches insert calls to the HLE hooks registered below at
//     the game's camera/projection update sites (reverse engineering pending).
//  2. hook_WWHD_GetRenderCamera feeds the HMD pose (OpenXrManager::LocateEyeViews)
//     into the game's view matrix each frame for head tracking.
//  3. Double-render per eye for true stereo (Phase 3, needs stereo swapchain).
class ProfileWindWakerHD final : public VRGameProfile
{
public:
	std::string_view GetName() const override { return "The Wind Waker HD"; }

	std::span<const uint64> GetTitleIds() const override
	{
		// EUR, USA, JPN
		static constexpr uint64 ids[] = { 0x0005000010143600, 0x0005000010143500, 0x0005000010143400 };
		return ids;
	}

	void OnSessionStarted() override
	{
		// HLE entry points the (future) WindWakerHD_BetterVR graphic pack will call.
		// Registering them is harmless while no pack references them.
		osLib_addFunction("coreinit", "hook_WWHD_UpdateCamera", &HookUpdateCamera);
	}

private:
	static void HookUpdateCamera(PPCInterpreter_t* hCPU)
	{
		// r3 will carry a pointer to the game's camera struct once the graphic-pack
		// patch exists; until then this is never called.
		osLib_returnFromFunction(hCPU, 0);
	}
};

void VRProfile_RegisterWindWakerHD()
{
	static ProfileWindWakerHD s_profile;
	VRProfileRegistry::Instance().Register(&s_profile);
}

#endif // ENABLE_OPENXR
