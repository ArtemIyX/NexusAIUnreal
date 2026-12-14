#pragma once

#include "Beliefs/Beliefs.h"
#include "Perception/Beliefs/BeliefCaptureStatus.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "HAL/Platform.h"

namespace Nexus::Perception
{
class FBeliefHostStorage;
struct FBeliefAcousticKey;
struct FBeliefAcousticSample;
struct FBeliefHostCounters;
struct FBeliefHostFrame;
struct FBeliefHostSettings;

// Game-thread bridge for one authorized audience. The perception scheduler owns it for the world and binding lifetime.
class NEXUSAI_API FNexusBeliefsHost final
{
public:
	FNexusBeliefsHost() noexcept;
	~FNexusBeliefsHost();
	FNexusBeliefsHost(const FNexusBeliefsHost&) = delete;
	FNexusBeliefsHost& operator=(const FNexusBeliefsHost&) = delete;

	[[nodiscard]] Beliefs::EBeliefStatus Prepare(const FBeliefHostSettings& Settings) noexcept;
	// Call on successful Hearing reception. Copying localization here keeps it independent of later actor pose.
	[[nodiscard]] EBeliefCaptureStatus CaptureHeardSound(const FBeliefAcousticSample& Sample) noexcept;
	[[nodiscard]] bool CancelHearing(const FBeliefAcousticKey& Key) noexcept;
	// Call after Vision publishes final observations and Attention releases cognition. The bridge borrows both spans.
	[[nodiscard]] Beliefs::EBeliefStatus Update(const FBeliefHostFrame& Frame) noexcept;

	[[nodiscard]] const Beliefs::FBeliefs& GetBeliefs() const noexcept { return Runtime; }
	[[nodiscard]] FBeliefHostCounters GetCounters() const noexcept;

private:
	Beliefs::FBeliefs Runtime;
	RuntimeSupport::TUnique<FBeliefHostStorage> Storage;
};
}
