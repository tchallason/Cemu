#include "Cafe/HW/Latte/Renderer/Vulkan/VR/VRGameProfile.h"

#if ENABLE_OPENXR

#include "Cafe/HW/Latte/Renderer/Vulkan/VR/OpenXrManager.h"
#include "Cafe/OS/common/OSCommon.h"

// Mario Kart 8 — VR profile skeleton. Same camera-first roadmap as Wind Waker HD;
// MK8's fixed chase camera makes it a good stereo candidate (comfortable, cockpit
// style) once the camera hook sites are found.
class ProfileMarioKart8 final : public VRGameProfile
{
public:
	std::string_view GetName() const override { return "Mario Kart 8"; }

	std::span<const uint64> GetTitleIds() const override
	{
		// EUR, USA, JPN
		static constexpr uint64 ids[] = { 0x000500001010ED00, 0x000500001010EC00, 0x000500001010EB00 };
		return ids;
	}

	void OnSessionStarted() override
	{
		osLib_addFunction("coreinit", "hook_MK8_UpdateCamera", &HookUpdateCamera);
	}

private:
	static void HookUpdateCamera(PPCInterpreter_t* hCPU)
	{
		osLib_returnFromFunction(hCPU, 0);
	}
};

void VRProfile_RegisterMarioKart8()
{
	static ProfileMarioKart8 s_profile;
	VRProfileRegistry::Instance().Register(&s_profile);
}

#endif // ENABLE_OPENXR
