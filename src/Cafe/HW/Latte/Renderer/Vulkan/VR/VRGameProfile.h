#pragma once

#if ENABLE_OPENXR

#include <span>
#include <string_view>
#include <vector>

// Per-game VR enhancement profile, modeled on BotW-BetterVR's architecture but
// running in-process: a profile registers HLE hooks (called from graphic-pack ASM
// patches inside the game's PPC code) and drives camera/stereo/input behavior
// through OpenXrManager. Games without a profile get the universal theater mode.
//
// Lifecycle: matched by title ID when a game boots with VR active, then
// OnSessionStarted() runs once on the render thread after the OpenXR session
// exists (register HLE hooks here), and OnPresent() runs every presented frame.
class VRGameProfile
{
public:
	virtual ~VRGameProfile() = default;

	virtual std::string_view GetName() const = 0;
	virtual std::span<const uint64> GetTitleIds() const = 0;

	virtual void OnSessionStarted() {}
	virtual void OnPresent() {}

	// true once the profile renders its own stereo eye pair; the theater quad is
	// skipped for such frames (Phase 3 — no profile does this yet)
	virtual bool UsesStereoRendering() const { return false; }
};

class VRProfileRegistry
{
public:
	static VRProfileRegistry& Instance();

	void Register(VRGameProfile* profile);
	VRGameProfile* FindForTitle(uint64 titleId) const;

private:
	std::vector<VRGameProfile*> m_profiles;
};

#endif // ENABLE_OPENXR
