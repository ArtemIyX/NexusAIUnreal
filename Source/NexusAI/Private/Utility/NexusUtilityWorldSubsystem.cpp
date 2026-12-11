#include "Utility/NexusUtilityWorldSubsystem.h"

#include "UtilityWorldState.h"
#include "HAL/PlatformTime.h"

#include <limits>

DEFINE_LOG_CATEGORY_STATIC(LogNexusUtilityWorld, Log, All);

UNexusUtilityWorldSubsystem::UNexusUtilityWorldSubsystem() = default;
UNexusUtilityWorldSubsystem::~UNexusUtilityWorldSubsystem() = default;

void UNexusUtilityWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	State = Nexus::RuntimeSupport::TryMakeShared<Nexus::Utility::FUtilityWorldState>();
	if (!State || !State->Prepare())
	{
		UE_LOG(LogNexusUtilityWorld, Error, TEXT("Cannot initialize the Utility world decision scheduler"));
		State.reset();
	}
}

void UNexusUtilityWorldSubsystem::Deinitialize()
{
	State.reset();
	Super::Deinitialize();
}

bool UNexusUtilityWorldSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::GamePreview;
}

TStatId UNexusUtilityWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UNexusUtilityWorldSubsystem, STATGROUP_Tickables);
}

void UNexusUtilityWorldSubsystem::Tick(float DeltaTime)
{
	if (!IsInGameThread() || !State || !FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0F)
	{
		return;
	}
	Super::Tick(DeltaTime);
	constexpr double Step = 1.0 / TicksPerSecond;
	constexpr int32 MaxCatchup = 8;
	State->TimeRemaining = FMath::Min(State->TimeRemaining + DeltaTime, MaxCatchup * Step);
	while (State->TimeRemaining >= Step)
	{
		State->TimeRemaining -= Step;
		RunTick();
	}
}

bool UNexusUtilityWorldSubsystem::RegisterAgent(UNexusUtilityAgentComponent& Agent)
{
	using namespace Nexus::Utility;
	if (!State || State->Agents.Num() >= FUtilityWorldState::MaxAgents
		|| State->NextAgent == std::numeric_limits<std::uint64_t>::max())
	{
		return false;
	}
	for (const FUtilityWorldAgent& Slot : State->Agents)
	{
		if (Slot.Component == &Agent)
		{
			return false;
		}
	}
	State->Agents.Add({&Agent, State->NextAgent++});
	return true;
}

void UNexusUtilityWorldSubsystem::UnregisterAgent(const UNexusUtilityAgentComponent& Agent)
{
	if (!State)
	{
		return;
	}
	for (int32 Index = 0; Index < State->Agents.Num(); ++Index)
	{
		if (State->Agents[Index].Component == &Agent)
		{
			State->Agents.RemoveAt(Index, 1, EAllowShrinking::No);
			return;
		}
	}
}

void UNexusUtilityWorldSubsystem::SetDecisionBudget(std::uint32_t AgentsPerTick)
{
	if (IsInGameThread() && State)
	{
		State->Budget = FMath::Min(AgentsPerTick, static_cast<std::uint32_t>(Nexus::Utility::FUtilityWorldState::MaxAgents));
	}
}

void UNexusUtilityWorldSubsystem::SetMeasureDecisionTime(bool bEnabled)
{
	if (IsInGameThread() && State)
	{
		State->bMeasure = bEnabled;
	}
}

Nexus::Utility::FUtilityHostFrame UNexusUtilityWorldSubsystem::GetUtilityFrame() const
{
	return IsInGameThread() && State ? State->Frame : Nexus::Utility::FUtilityHostFrame{};
}
