#pragma once

#include "ScriptedVisionRayPort.h"
#include "Vision/Vision.h"
#include "Vision/Data/Structs/VisionFrame.h"
#include "Vision/Data/Structs/VisionProfile.h"
#include "Vision/Data/Structs/VisionTransition.h"
#include "Vision/Data/Structs/VisionCounters.h"

namespace Nexus::Vision::Tests
{
class FVisionFixture
{
public:
	FVisionFixture(std::size_t ObserverCount, std::size_t TargetCount);
	~FVisionFixture();
	[[nodiscard]] bool Prepare(std::size_t AdapterCapacity = 0);
	[[nodiscard]] EVisionStatus Tick(FVisionTimeUs AtUs, FVisionTiming* Timing = nullptr) noexcept;
	[[nodiscard]] static bool Require(bool bIsTrue, const char* Message);
	[[nodiscard]] static FVisionProfile MakeProfile(std::size_t Observers, std::size_t Targets) noexcept;

	FVision Vision;
	FScriptedVisionRayPort Port;
	FVisionProfile Profile;
	std::vector<FVisionObserver> Observers;
	std::vector<FVisionTarget> Targets;
	std::vector<FVisionCandidateRef> References;
	FVisionFrameId Frame = 0;
};
}
