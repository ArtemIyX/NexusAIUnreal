#pragma once

#include "Utility/NexusUtilityAgentComponent.h"
#include "Utility/NexusUtilityWorldSubsystem.h"

class UWorld;

namespace Nexus::Utility::Tests
{
class FUtilityWorldFixture
{
public:
	~FUtilityWorldFixture();
	[[nodiscard]] bool Start();
	[[nodiscard]] UNexusUtilityAgentComponent* Spawn(UNexusUtilityProfile& Profile, bool bUseFar = false)
	{
		return Spawn(&Profile, bUseFar);
	}
	[[nodiscard]] UNexusUtilityAgentComponent* Spawn(UNexusUtilityProfile* Profile, bool bUseFar = false);
	void Step(int32 Count = 1);

	[[nodiscard]] UNexusUtilityWorldSubsystem& Host() const { return *Subsystem; }

private:
	UWorld* World = nullptr;
	UNexusUtilityWorldSubsystem* Subsystem = nullptr;
};
}
