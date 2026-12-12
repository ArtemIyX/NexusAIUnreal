#pragma once

#include "Utility/NexusUtilityAgentComponent.h"
#include "Runtime/NexusAIWorldSubsystem.h"

class UWorld;

namespace Nexus::Utility::Tests
{
// Actual engine lifecycle and external-client I/O. Every await is explicitly wall-clock bounded.
class FUtilityWorldFixture
{
public:
	~FUtilityWorldFixture();
	[[nodiscard]] bool Start();
	[[nodiscard]] UNexusUtilityAgentComponent* Spawn(UNexusUtilityProfile& Profile, bool bFar = false)
	{
		return Spawn(&Profile, bFar);
	}
	[[nodiscard]] UNexusUtilityAgentComponent* Spawn(UNexusUtilityProfile* Profile, bool bFar = false);
	[[nodiscard]] bool AwaitRegistered(UNexusUtilityAgentComponent& Agent);
	[[nodiscard]] bool AwaitEvaluation(UNexusUtilityAgentComponent& Agent, std::uint64_t AfterCount,
		std::uint64_t Revision = 0, std::uint32_t Option = 0);
	[[nodiscard]] bool AwaitCapture(UNexusUtilityAgentComponent& Agent);
	[[nodiscard]] bool ArmCaptureOnRevision(UNexusUtilityAgentComponent& Agent);
	void SampleAndPump();
	[[nodiscard]] UNexusAIWorldSubsystem* GetSubsystem() const { return Subsystem; }

private:
	UWorld* World = nullptr;
	UNexusAIWorldSubsystem* Subsystem = nullptr;
	TArray<UNexusUtilityAgentComponent*> Agents;
};
}
