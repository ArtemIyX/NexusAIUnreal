#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "Utility/UtilityHostFrame.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "NexusUtilityWorldSubsystem.generated.h"

class UNexusUtilityAgentComponent;

namespace Nexus::Utility
{
class FUtilityWorldState;
}

UCLASS()
class NEXUSAI_API UNexusUtilityWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr std::uint32_t TicksPerSecond = 70;
	static constexpr std::uint32_t NearPeriod = 10;
	static constexpr std::uint32_t FarPeriod = 70;

	UNexusUtilityWorldSubsystem();
	~UNexusUtilityWorldSubsystem() override;

	void Initialize(FSubsystemCollectionBase& Collection) override;
	void Deinitialize() override;
	void Tick(float DeltaTime) override;
	[[nodiscard]] TStatId GetStatId() const override;

	// Tuning and reading the decision frame are game-thread only. Off-thread reads return an empty frame.
	void SetDecisionBudget(std::uint32_t AgentsPerTick);
	void SetMeasureDecisionTime(bool bEnabled);
	[[nodiscard]] Nexus::Utility::FUtilityHostFrame GetUtilityFrame() const;

protected:
	[[nodiscard]] bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	friend class UNexusUtilityAgentComponent;

	[[nodiscard]] bool RegisterAgent(UNexusUtilityAgentComponent& Agent);
	void UnregisterAgent(const UNexusUtilityAgentComponent& Agent);
	void RunTick();

	Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityWorldState> State;
};
