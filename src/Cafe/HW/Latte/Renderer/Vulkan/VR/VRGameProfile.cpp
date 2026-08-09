#include "Cafe/HW/Latte/Renderer/Vulkan/VR/VRGameProfile.h"

#if ENABLE_OPENXR

void VRProfile_RegisterWindWakerHD();
void VRProfile_RegisterMarioKart8();

VRProfileRegistry& VRProfileRegistry::Instance()
{
	static VRProfileRegistry s_instance;
	static bool s_registered = false;
	if (!s_registered)
	{
		s_registered = true;
		VRProfile_RegisterWindWakerHD();
		VRProfile_RegisterMarioKart8();
	}
	return s_instance;
}

void VRProfileRegistry::Register(VRGameProfile* profile)
{
	m_profiles.push_back(profile);
}

VRGameProfile* VRProfileRegistry::FindForTitle(uint64 titleId) const
{
	for (VRGameProfile* profile : m_profiles)
	{
		for (uint64 id : profile->GetTitleIds())
		{
			if (id == titleId)
				return profile;
		}
	}
	return nullptr;
}

#endif // ENABLE_OPENXR
