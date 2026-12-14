#pragma once

#include "Utility/NexusUtilityProfile.h"
#include "AIRuntime/RuntimeInstance.h"
#include "UObject/StrongObjectPtr.h"

#include <memory>
#include <vector>

namespace Nexus::Utility::Tests
{
class FUtilityManualFixture;

// Test-side asset extraction feeds the same portable service used by execution hosts.
class FUtilityManualAgent
{
public:
	[[nodiscard]] FUtilityProfileError SetOwnBodyFacts(std::span<const FUtilityFactSample> Samples, bool bWake = false);
	[[nodiscard]] FUtilityProfileError PublishTargets(std::uint64_t Sequence, std::span<const FUtilityTargetSample> Targets);
	void WakeUtility();
	void CompleteUtilityOption();
	[[nodiscard]] FUtilityAgentObservation GetUtilityObservation() const;
	[[nodiscard]] bool Remove();

private:
	friend class FUtilityManualFixture;
	void RefreshProfile();
	FUtilityManualFixture* Fixture = nullptr;
	TStrongObjectPtr<UNexusUtilityProfile> Asset;
	FUtilityRuntimeProfileLease Submitted;
	AIRuntime::FAgentRegistrationResult Registration;
	bool bRemoved = false;
};

class FUtilityManualFixture
{
public:
	static constexpr FUtilityTick NearPeriod = 10;
	static constexpr FUtilityTick FarPeriod = 70;
	~FUtilityManualFixture();
	[[nodiscard]] bool Start();
	[[nodiscard]] FUtilityManualAgent* Spawn(UNexusUtilityProfile& Profile, bool bFar = false);
	void Step(int32 Count = 1);
	[[nodiscard]] FUtilityManualFixture& Host() { return *this; }
	void SetDecisionBudget(std::uint32_t Budget);
	[[nodiscard]] AIRuntime::FUtilityServiceFrame GetUtilityFrame() const;

private:
	friend class FUtilityManualAgent;
	AIRuntime::FRuntimeInstance Instance;
	AIRuntime::FRuntimeOwner Owner;
	std::vector<std::unique_ptr<FUtilityManualAgent>> Agents;
};
}
