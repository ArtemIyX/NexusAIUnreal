#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"
#include "Misc/AutomationTest.h"

#include <array>
#include <optional>
#include <span>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Scheduler::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSchedulerInitializationTest, "NexusAI.Scheduler.Contracts.Initialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSchedulerInitializationTest::RunTest(const FString&)
{
	using EStatus = ESchedulerStatus;
	constexpr FSchedulerSliceId FirstSlice = 0;
	constexpr FSchedulerSliceId SecondSlice = 8;
	constexpr FSchedulerTick BasePeriod = 2;
	constexpr FSchedulerTick SlowPeriod = 3;
	constexpr FSchedulerLevel LevelCount = 2;
	std::array<FSchedulerSliceDefinition, 2> Slices{
		{{FirstSlice, BasePeriod, false, {{true, BasePeriod}, {false, SlowPeriod}}},
			{SecondSlice, BasePeriod, true, {{true, BasePeriod}, {true, SlowPeriod}}}}};
	FSchedulerConfig Config{Slices, 2};
	Config.Degradation.LevelCount = LevelCount;

	FScheduler Scheduler;
	Config.MaxRequests = FSchedulerLimits::MaxRequests + 1;
	bool bHasPassed =
		TestTrue(TEXT("Excess request limit rejects"), Scheduler.Initialize(Config) == EStatus::InvalidLimit);
	Config.MaxRequests = 2;
	std::array<FSchedulerSliceDefinition, FSchedulerLimits::MaxSlices + 1> ExcessSlices{};
	FSchedulerConfig ExcessConfig = Config;
	ExcessConfig.Slices = ExcessSlices;
	bHasPassed &=
		TestTrue(TEXT("Excess slice count rejects"), Scheduler.Initialize(ExcessConfig) == EStatus::InvalidLimit);

	FSchedulerConfig InvalidDegradation = Config;
	InvalidDegradation.Degradation.LevelCount = FSchedulerLimits::MaxLevels + 1;
	bHasPassed &= TestTrue(TEXT("Unsupported degradation level count rejects"),
		Scheduler.Initialize(InvalidDegradation) == EStatus::InvalidDegradation);
	InvalidDegradation = Config;
	InvalidDegradation.Degradation.ExitPermille = InvalidDegradation.Degradation.EnterPermille;
	bHasPassed &= TestTrue(TEXT("Equal pressure thresholds reject"),
		Scheduler.Initialize(InvalidDegradation) == EStatus::InvalidDegradation);
	InvalidDegradation = Config;
	InvalidDegradation.Degradation.EnterPermille = FSchedulerDegradationConfig::PermilleScale + 1;
	bHasPassed &= TestTrue(TEXT("Entry threshold above 1000 permille rejects"),
		Scheduler.Initialize(InvalidDegradation) == EStatus::InvalidDegradation);
	InvalidDegradation = Config;
	InvalidDegradation.Degradation.RecoveryTicks = 0;
	bHasPassed &= TestTrue(TEXT("Zero required recovery ticks reject"),
		Scheduler.Initialize(InvalidDegradation) == EStatus::InvalidDegradation);

	Slices[0].BasePeriodTicks = 0;
	bHasPassed &= TestTrue(TEXT("Zero base period rejects"), Scheduler.Initialize(Config) == EStatus::InvalidSlice);
	Slices[0].BasePeriodTicks = BasePeriod;
	Slices[0].OptionalPolicies.pop_back();
	bHasPassed &=
		TestTrue(TEXT("Wrong policy row count rejects"), Scheduler.Initialize(Config) == EStatus::InvalidSlicePolicy);
	Slices[0].OptionalPolicies.push_back({false, 0});
	bHasPassed &= TestTrue(TEXT("Disabled policies still require positive periods"),
		Scheduler.Initialize(Config) == EStatus::InvalidSlicePolicy);
	Slices[0].OptionalPolicies.back().PeriodTicks = SlowPeriod;
	Slices[0].OptionalPolicies.front().bIsEnabled = false;
	bHasPassed &=
		TestTrue(TEXT("Step zero requires enabled work"), Scheduler.Initialize(Config) == EStatus::InvalidSlicePolicy);
	Slices[0].OptionalPolicies.front() = {true, SlowPeriod};
	bHasPassed &= TestTrue(
		TEXT("Step zero requires the base period"), Scheduler.Initialize(Config) == EStatus::InvalidSlicePolicy);
	Slices[0].OptionalPolicies.front().PeriodTicks = BasePeriod;
	Slices[1].SliceId = FirstSlice;
	bHasPassed &= TestTrue(TEXT("Duplicate slice rejects without initialization"),
		Scheduler.Initialize(Config) == EStatus::DuplicateSlice && !Scheduler.IsInitialized());
	Slices[1].SliceId = SecondSlice;
	bHasPassed &= TestTrue(TEXT("Valid configuration initializes"), Scheduler.Initialize(Config) == EStatus::Success
																		&& Scheduler.IsInitialized()
																		&& Scheduler.ReadState() == FSchedulerState{});

	const std::array<FSchedulerSliceBudget, 2> Budgets{{{FirstSlice, 0}, {SecondSlice, 0}}};
	std::array<FSchedulerSliceSummary, 2> Summaries{};
	FSchedulerTickInput Input{0, {}, {0, Budgets}, std::nullopt};
	const FSchedulerTickOutput Output{{}, Summaries};
	bHasPassed &= TestTrue(TEXT("The published configuration can commit an empty tick"),
		Scheduler.PlanTick(Input, Output).Status == EStatus::Success && Scheduler.ReadState().LastSuccessfulTick == 0);

	const FSchedulerState Committed = Scheduler.ReadState();
	Slices[0].SliceId = SecondSlice;
	bHasPassed &= TestTrue(TEXT("Failed reinitialization retains the published configuration and tick state"),
		Scheduler.Initialize(Config) == EStatus::DuplicateSlice && Scheduler.IsInitialized()
			&& Scheduler.ReadState() == Committed);
	++Input.Tick;
	bHasPassed &=
		TestTrue(TEXT("Original budgets still validate"), Scheduler.PlanTick(Input, Output).Status == EStatus::Success);
	bHasPassed &= TestTrue(TEXT("Successful initialization replaces configuration and clears tick history"),
		Scheduler.Initialize({}) == EStatus::Success && Scheduler.ReadState() == FSchedulerState{}
			&& Scheduler.PlanTick({}, {}).Status == EStatus::Success);
	return bHasPassed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSchedulerTickValidationTest, "NexusAI.Scheduler.Contracts.TickValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSchedulerTickValidationTest::RunTest(const FString&)
{
	using EStatus = ESchedulerStatus;
	constexpr FSchedulerSliceId FirstSlice = 1;
	constexpr FSchedulerSliceId SecondSlice = 2;
	constexpr FSchedulerSliceId UnknownSlice = 9;
	constexpr FSchedulerWorkId FirstWork = 10;
	constexpr FSchedulerWorkId SecondWork = 20;
	constexpr FSchedulerCount RequestLimit = 2;
	const std::array<FSchedulerSliceDefinition, 2> Slices{
		{{FirstSlice, 1, false, {{true, 1}}}, {SecondSlice, 1, false, {{true, 1}}}}};
	std::array<FSchedulerSliceBudget, 2> Budgets{{{FirstSlice, 0}, {SecondSlice, 0}}};
	const FSchedulerRequest ValidFirst{FirstWork, 0, FirstSlice, ESchedulerWorkClass::Normal, 0, 1, 1,
		ESchedulerDispatchKind::ExplicitEvent, std::nullopt};
	const FSchedulerRequest ValidSecond{SecondWork, 0, SecondSlice, ESchedulerWorkClass::Engaged, 0, 1, 1,
		ESchedulerDispatchKind::ExplicitEvent, FSchedulerTick{0}};
	std::array<FSchedulerRequest, RequestLimit + 1> Requests{ValidFirst, ValidSecond, ValidSecond};
	const std::array<FSchedulerDecision, RequestLimit> DecisionSentinels{
		{{31, ESchedulerDisposition::Run, {}, 3}, {32, ESchedulerDisposition::BudgetDeferred, 1, 4}}};
	const std::array<FSchedulerSliceSummary, 2> SummarySentinels{{{3, 5, 6}, {4, 7, 8}}};
	std::array<FSchedulerDecision, RequestLimit> Decisions = DecisionSentinels;
	std::array<FSchedulerSliceSummary, 2> Summaries = SummarySentinels;
	const FSchedulerTickOutput Output{Decisions, Summaries};
	FSchedulerTickInput Input{0, std::span{Requests}.first(RequestLimit), {0, Budgets}, std::nullopt};

	FScheduler Scheduler;
	bool bHasPassed = TestTrue(TEXT("Planning before initialization rejects"),
		Scheduler.PlanTick(Input, Output).Status == EStatus::Uninitialized);
	if (!TestTrue(
			TEXT("Valid configuration initializes"), Scheduler.Initialize({Slices, RequestLimit}) == EStatus::Success))
	{
		return false;
	}
	Input.Requests = Requests;
	bHasPassed &= TestTrue(
		TEXT("Excess requests reject"), Scheduler.PlanTick(Input, Output).Status == EStatus::RequestLimitExceeded);
	Input.Requests = std::span{Requests}.first(RequestLimit);
	bHasPassed &= TestTrue(TEXT("Short decisions reject"),
		Scheduler.PlanTick(Input, {{}, Summaries}).Status == EStatus::InsufficientOutput);
	bHasPassed &= TestTrue(TEXT("Short summaries reject"),
		Scheduler.PlanTick(Input, {Decisions, {}}).Status == EStatus::InsufficientOutput);

	Input.Pressure = FSchedulerPressure{1, 0};
	bHasPassed &= TestTrue(
		TEXT("Zero pressure capacity rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidPressure);
	Input.Pressure.reset();
	Input.Budget.SliceBudgets = std::span{Budgets}.first(1);
	bHasPassed &=
		TestTrue(TEXT("Missing budget rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidBudgets);
	Input.Budget.SliceBudgets = Budgets;
	Budgets[1].SliceId = UnknownSlice;
	bHasPassed &= TestTrue(
		TEXT("Unknown budget slice rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidBudgets);
	Budgets[1].SliceId = FirstSlice;
	bHasPassed &= TestTrue(
		TEXT("Duplicate slice budget rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidBudgets);
	Budgets[1].SliceId = SecondSlice;

	Requests[1].SliceId = UnknownSlice;
	bHasPassed &= TestTrue(
		TEXT("Unknown slice on request rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::UnknownSlice);
	Requests[1].SliceId = SecondSlice;
	Requests[1].WorkId = FirstWork;
	bHasPassed &= TestTrue(
		TEXT("Duplicate work ID rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::DuplicateWorkId);
	Requests[1].WorkId = 0;
	bHasPassed &=
		TestTrue(TEXT("Zero work ID rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidRequest);
	Requests[1] = ValidSecond;
	Requests[1].WorkClass = static_cast<ESchedulerWorkClass>(255);
	bHasPassed &=
		TestTrue(TEXT("Invalid class rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidRequest);
	Requests[1] = ValidSecond;
	Requests[1].DispatchKind = static_cast<ESchedulerDispatchKind>(255);
	bHasPassed &=
		TestTrue(TEXT("Invalid dispatch rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidRequest);
	Requests[1] = ValidSecond;
	Requests[1].GlobalCost = 0;
	bHasPassed &=
		TestTrue(TEXT("Zero global cost rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidRequest);
	Requests[1] = ValidSecond;
	Requests[1].SliceCost = 0;
	bHasPassed &=
		TestTrue(TEXT("Zero slice cost rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidRequest);
	Requests[1] = ValidSecond;
	Requests[1].FirstEligibleTick = 1;
	bHasPassed &= TestTrue(
		TEXT("Future backlog tick rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidRequest);
	bHasPassed &= TestTrue(TEXT("Every rejection leaves both output spans and state untouched"),
		Decisions == DecisionSentinels && Summaries == SummarySentinels && Scheduler.ReadState() == FSchedulerState{});
	return bHasPassed;
}
}

#endif
