#include "RuntimeStageFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <cstdio>
#include <limits>
#include <string_view>

namespace Nexus::AIRuntime::Tests
{
[[nodiscard]] bool Check(bool bPasses, const char* Message) noexcept
{
	if (!bPasses)
	{
		std::fprintf(stderr, "FAILED: %s\n", Message);
	}
	return bPasses;
}

[[nodiscard]] bool GraphValidation() noexcept
{
	const auto First = RuntimeSupport::TryMakeShared<FTransformStage>();
	const auto Second = RuntimeSupport::TryMakeShared<FTransformStage>();
	std::array<FStageRegistration, 2> Stages{{Registration(10, First), Registration(20, Second)}};
	FRuntimeInstance Instance;
	const FRuntimeConfig Config = StageConfig();
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	Stages[1].Definition.Id = 10;
	if (!Check(Instance.Prepare(Config, Stages) == ERuntimeStatus::InvalidConfiguration, "duplicate stage IDs reject"))
	{
		return false;
	}
	Stages[1] = Registration(20, First);
	if (!Check(Instance.Prepare(Config, Stages) == ERuntimeStatus::OwnerConflict, "same mutable stage object cannot attach twice"))
	{
		return false;
	}
	Stages[1] = Registration(20, Second);
	const std::array<FStageEdge, 2> Cycle{{{10, 20}, {20, 10}}};
	const std::array<FStageEdge, 2> Duplicate{{{10, 20}, {10, 20}}};
	const FStageEdge Unknown{99, 20};
	const FStageEdge Self{10, 10};
	if (!Check(Instance.Prepare(Config, Stages, Cycle) == ERuntimeStatus::InvalidConfiguration
		&& Instance.Prepare(Config, Stages, Duplicate) == ERuntimeStatus::InvalidConfiguration
		&& Instance.Prepare(Config, Stages, std::span{&Unknown, 1}) == ERuntimeStatus::InvalidConfiguration
		&& Instance.Prepare(Config, Stages, std::span{&Self, 1}) == ERuntimeStatus::InvalidConfiguration,
		"same-tick cycles, duplicate edges, unknown endpoints and self cycles reject before allocation")
		|| !Check(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "invalid graphs allocate no storage"))
	{
		return false;
	}
	FRuntimeConfig TooMany = Config;
	TooMany.MaxStages = 257;
	FRuntimeConfig Overflow = Config;
	Overflow.MaxStageOutputBytes = std::numeric_limits<std::uint64_t>::max();
	FRuntimeConfig NoEdges = Config;
	NoEdges.MaxStageDependencies = 0;
	return Check(Instance.Prepare(TooMany, Stages) == ERuntimeStatus::CapacityExceeded
		&& Instance.Prepare(Overflow, Stages) == ERuntimeStatus::CapacityExceeded
		&& Instance.Prepare(NoEdges, Stages, std::span{Cycle}.first(1)) == ERuntimeStatus::CapacityExceeded,
		"configured graph/output limits reject before allocation")
		&& Check(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "capacity failures allocate no storage");
}

[[nodiscard]] bool FeedbackAndOrder() noexcept
{
	FRuntimeInstance Forward;
	FRuntimeInstance Reverse;
	const auto A = RuntimeSupport::TryMakeShared<FTransformStage>(20);
	const auto B = RuntimeSupport::TryMakeShared<FTransformStage>(10);
	const auto C = RuntimeSupport::TryMakeShared<FTransformStage>(20);
	const auto D = RuntimeSupport::TryMakeShared<FTransformStage>(10);
	const std::array<FStageRegistration, 2> First{{Registration(10, A), Registration(20, B)}};
	const std::array<FStageRegistration, 2> Second{{Registration(20, D), Registration(10, C)}};
	const std::array<FStageEdge, 2> Edges{{{10, 20}, {20, 10, EStageVisibility::PriorTickFeedback}}};
	FRuntimeOwner Owner;
	FRuntimeOwner Other;
	if (!Check(Forward.Prepare(StageConfig(), First, Edges) == ERuntimeStatus::Ready
		&& Reverse.Prepare(StageConfig(), Second, Edges) == ERuntimeStatus::Ready
		&& Forward.Start(Owner) == ERuntimeStatus::Ready && Reverse.Start(Other) == ERuntimeStatus::Ready,
		"mixed feedback cycle prepares independent canonical graphs"))
	{
		return false;
	}
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (std::uint64_t Tick = 1; Tick <= 3; ++Tick)
	{
		FRuntimeAdvanceResult Result;
		if (!Check(Forward.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready && Result.FirstFailure == ERuntimeStatus::Ready
			&& Reverse.StepTicks(Other, 1, Result) == ERuntimeStatus::Ready && Result.FirstFailure == ERuntimeStatus::Ready,
			"both mixed graphs execute real transforming stages"))
		{
			return false;
		}
		for (std::uint64_t Id : std::array<std::uint64_t, 2>{{10, 20}})
		{
			FStageValue Value;
			FStageValue OtherValue;
			FStagePublication Publication;
			FStagePublication OtherPublication;
			if (!Check(ReadValue(Forward, Owner, Id, Value, Publication) && ReadValue(Reverse, Other, Id, OtherValue, OtherPublication)
				&& Value == OtherValue && Publication == OtherPublication && Publication.Revision == Tick,
				"reversed registration produces exact canonical fields and revisions")
				|| !Check(Id == 10 ? Value.Value == Tick * 2 - 1 && Value.SourceRevision == Tick - 1 && Value.Age == 1
					: Value.Value == Tick * 2 && Value.SourceRevision == Tick && Value.Age == 0,
					"feedback reads tick-entry publication while same-tick dependency reads committed output"))
			{
				return false;
			}
		}
	}
	return Check(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "complete graph steps and bounded reads allocate no storage");
}

[[nodiscard]] bool FeedbackProducerFirst() noexcept
{
	const auto Producer = RuntimeSupport::TryMakeShared<FTransformStage>();
	const auto Consumer = RuntimeSupport::TryMakeShared<FTransformStage>(10);
	const std::array<FStageRegistration, 2> Stages{{Registration(20, Consumer), Registration(10, Producer)}};
	const FStageEdge Feedback{10, 20, EStageVisibility::PriorTickFeedback};
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	if (!Check(Instance.Prepare(StageConfig(), Stages, std::span{&Feedback, 1}) == ERuntimeStatus::Ready
		&& Instance.Start(Owner) == ERuntimeStatus::Ready, "feedback-only graph orders its producer first by stable ID"))
	{
		return false;
	}
	for (std::uint64_t Tick = 1; Tick <= 3; ++Tick)
	{
		FRuntimeAdvanceResult Result;
		FStageValue ProducerValue;
		FStageValue ConsumerValue;
		FStagePublication ProducerPublication;
		FStagePublication ConsumerPublication;
		if (!Check(Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready && Result.StageFailures == 0
			&& Result.SchedulerFailures == 0 && ReadValue(Instance, Owner, 10, ProducerValue, ProducerPublication)
			&& ProducerValue.Value == Tick && ProducerPublication.Revision == Tick && ProducerPublication.Tick == Tick,
			"producer commits its new bytes and revision before feedback consumer executes")
			|| !Check(ReadValue(Instance, Owner, 20, ConsumerValue, ConsumerPublication)
				&& ConsumerValue == FStageValue{Tick, Tick - 1, Tick - 1, 1, 70, 1}
				&& ConsumerPublication.Revision == Tick && ConsumerPublication.Tick == Tick,
				"feedback consumer reads tick-entry bytes, revision, publication tick and age after producer commits"))
		{
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool CadenceAtRate(std::uint32_t Rate, std::uint64_t NearPeriod, std::uint64_t FarPeriod,
	std::uint64_t TotalTicks) noexcept
{
	FRuntimeConfig Config = StageConfig();
	Config.RateNumerator = Rate;
	const auto Near = RuntimeSupport::TryMakeShared<FTransformStage>();
	const auto Far = RuntimeSupport::TryMakeShared<FTransformStage>();
	const std::array<FStageRegistration, 2> Stages{{Registration(100, Near, NearPeriod, 1), Registration(200, Far, FarPeriod, 2)}};
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	if (!Check(Instance.Prepare(Config, Stages) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready,
		"cadence instance prepares owned real stages"))
	{
		return false;
	}
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	std::array<std::uint64_t, 2> Expected{};
	for (std::uint64_t Tick = 1; Tick <= TotalTicks; ++Tick)
	{
		FRuntimeAdvanceResult Result;
		if (!Check(Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready && Result.StageFailures == 0
			&& Result.SchedulerFailures == 0, "every logical cadence tick advances"))
		{
			return false;
		}
		for (std::size_t Index = 0; Index < Stages.size(); ++Index)
		{
			const std::uint64_t Period = Index == 0 ? NearPeriod : FarPeriod;
			const std::uint64_t Phase = Index == 0 ? 4 : 32;
			Expected[Index] += Tick == 1 || Tick % Period == Phase % Period ? 1 : 0;
			FStageObservation Observation;
			if (!Check(Instance.ReadStageObservation(Owner, Stages[Index].Definition.Id, Observation) == ERuntimeStatus::Ready
				&& Observation.EligibilityCount == Expected[Index] && Observation.ExecutionCount == Expected[Index]
				&& Observation.Publication.Revision == Expected[Index] && Observation.DeferralCount == 0,
				"salted near/far eligibility and actual output revisions match exact fixed phases"))
			{
				return false;
			}
		}
	}
	return Check(Expected[0] == 71 && Expected[1] == 11, "full configured interval has expected near/far eligibility")
		&& Check(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before, "cadence hot path performs zero RuntimeSupport allocations");
}

[[nodiscard]] bool BudgetAndAge() noexcept
{
	FRuntimeConfig Config = StageConfig();
	Config.StageBudget = 3;
	const auto Producer = RuntimeSupport::TryMakeShared<FTransformStage>();
	const auto Consumer = RuntimeSupport::TryMakeShared<FTransformStage>(10);
	const std::array<FStageRegistration, 2> Stages{{Registration(10, Producer, 1000, 0, 2), Registration(20, Consumer, 1000, 0, 1, 10)}};
	const FStageEdge Edge{10, 20};
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	FRuntimeAdvanceResult Result;
	if (!Check(Instance.Prepare(Config, Stages, std::span{&Edge, 1}) == ERuntimeStatus::Ready
		&& Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready,
		"both dependency stages initially fit budget")
		|| !Check(Instance.SetStageBudget(Owner, 1) == ERuntimeStatus::Ready && Instance.WakeStage(Owner, 10) == ERuntimeStatus::Ready
			&& Instance.WakeStage(Owner, 20) == ERuntimeStatus::Ready && Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready,
			"scheduler can defer producer while admitting consumer"))
	{
		return false;
	}
	FStageValue Value;
	FStagePublication Publication;
	FStageObservation Observation;
	if (!Check(ReadValue(Instance, Owner, 20, Value, Publication) && Value.SourceRevision == 1 && Value.SourceTick == 1 && Value.Age == 1,
		"deferred producer exposes its prior revision and explicit age")
		|| !Check(Instance.ReadStageObservation(Owner, 10, Observation) == ERuntimeStatus::Ready
			&& Observation.ExecutionCount == 1 && Observation.EligibilityCount == 2 && Observation.DeferralCount == 1
			&& Observation.bWakePending && Observation.FirstEligibleTick == 2, "budget deferral retains wake and backlog"))
	{
		return false;
	}
	if (!Check(Instance.SetStageBudget(Owner, 0) == ERuntimeStatus::Ready && Instance.StepTicks(Owner, 2, Result) == ERuntimeStatus::Ready
		&& Instance.SetStageBudget(Owner, 3) == ERuntimeStatus::Ready && Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready,
		"zero budget preserves pending work until capacity returns"))
	{
		return false;
	}
	return Check(Instance.ReadStageObservation(Owner, 10, Observation) == ERuntimeStatus::Ready
		&& Observation.ExecutionCount == 2 && Observation.DeferralCount == 3 && !Observation.bWakePending
		&& Observation.FirstEligibleTick == 0 && Observation.Publication.Tick == 5, "overdue wake executes after three deferred ticks");
}

[[nodiscard]] bool FailureRollback() noexcept
{
	for (ETransformMode Mode : std::array<ETransformMode, 2>{{ETransformMode::FailSecondTick, ETransformMode::OversizeSecondTick}})
	{
		const auto First = RuntimeSupport::TryMakeShared<FTransformStage>(0, Mode);
		const auto Other = RuntimeSupport::TryMakeShared<FTransformStage>();
		const std::array<FStageRegistration, 2> Stages{{Registration(10, First, 1000), Registration(20, Other)}};
		FRuntimeInstance Instance;
		FRuntimeOwner Owner;
		FRuntimeAdvanceResult Result;
		if (!Check(Instance.Prepare(StageConfig(), Stages) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready
			&& Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready && Instance.WakeStage(Owner, 10) == ERuntimeStatus::Ready
			&& Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready && Result.StageFailures == 1
			&& Result.FirstFailure == (Mode == ETransformMode::FailSecondTick ? ERuntimeStatus::InvalidTransition : ERuntimeStatus::CapacityExceeded),
			"failed stage or full publication reports an explicit failure while clock advances"))
		{
			return false;
		}
		FStageValue Value;
		FStagePublication Publication;
		FStageObservation Observation;
		if (!Check(ReadValue(Instance, Owner, 10, Value, Publication) && Value.Value == 1 && Publication.Revision == 1 && Publication.Tick == 1,
			"failure after tentative Publish preserves prior publication")
			|| !Check(ReadValue(Instance, Owner, 20, Value, Publication) && Value.Value == 2 && Publication.Revision == 2,
				"unrelated transforming stage progresses during failure")
			|| !Check(Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready && Result.StageFailures == 0
				&& ReadValue(Instance, Owner, 10, Value, Publication) && Value.Value == 2 && Publication.Revision == 2 && Publication.Tick == 3,
				"failed stage backlog retries outside its cadence")
			|| !Check(Instance.ReadStageObservation(Owner, 10, Observation) == ERuntimeStatus::Ready
				&& Observation.ExecutionCount == 2 && Observation.EligibilityCount == 3 && Observation.FailureCount == 1
				&& !Observation.bWakePending, "failure counters distinguish eligibility from successful execution"))
		{
			return false;
		}
		std::array<std::byte, StageValueBytes - 1> TooSmall;
		TooSmall.fill(std::byte{77});
		const auto Untouched = TooSmall;
		const FStagePublication Sentinel{99, 98, 97};
		Publication = Sentinel;
		if (!Check(Instance.CopyStagePublication(Owner, 10, TooSmall, Publication) == ERuntimeStatus::CapacityExceeded
			&& TooSmall == Untouched && Publication == Sentinel, "insufficient copy output preserves all caller storage"))
		{
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool TieAndWideIds() noexcept
{
	const std::uint64_t High = std::numeric_limits<std::uint64_t>::max();
	const auto A = RuntimeSupport::TryMakeShared<FTransformStage>();
	const auto B = RuntimeSupport::TryMakeShared<FTransformStage>();
	const std::array<FStageRegistration, 2> Stages{{Registration(High, B, 1000), Registration(1, A, 1000)}};
	FRuntimeConfig Config = StageConfig();
	Config.StageBudget = 1;
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	FRuntimeAdvanceResult Result;
	FStageObservation Low;
	FStageObservation Upper;
	if (!Check(Instance.Prepare(Config, Stages) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready
		&& Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready
		&& Instance.ReadStageObservation(Owner, 1, Low) == ERuntimeStatus::Ready && Low.ExecutionCount == 1
		&& Instance.ReadStageObservation(Owner, High, Upper) == ERuntimeStatus::Ready && Upper.ExecutionCount == 0
		&& Upper.DeferralCount == 1, "equal-priority full-width work IDs tie by stable ID independent of registration")
		|| !Check(Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready
			&& Instance.ReadStageObservation(Owner, High, Upper) == ERuntimeStatus::Ready && Upper.ExecutionCount == 1,
			"sparse maximum-ID backlog runs on next available tick"))
	{
		return false;
	}
	const auto C = RuntimeSupport::TryMakeShared<FTransformStage>();
	const auto D = RuntimeSupport::TryMakeShared<FTransformStage>();
	const std::array<FStageRegistration, 2> PriorityStages{{Registration(1, C, 1000), Registration(High, D, 1000, 0, 1, 10)}};
	FRuntimeInstance Priority;
	FRuntimeOwner PriorityOwner;
	return Check(Priority.Prepare(Config, PriorityStages) == ERuntimeStatus::Ready && Priority.Start(PriorityOwner) == ERuntimeStatus::Ready
		&& Priority.StepTicks(PriorityOwner, 1, Result) == ERuntimeStatus::Ready
		&& Priority.ReadStageObservation(PriorityOwner, High, Upper) == ERuntimeStatus::Ready && Upper.ExecutionCount == 1,
		"declared priority changes admission before stable-ID tie breaking");
}

[[nodiscard]] bool MissingReadsAndClaims() noexcept
{
	for (std::uint64_t Source : std::array<std::uint64_t, 2>{{10, 99}})
	{
		const auto A = RuntimeSupport::TryMakeShared<FTransformStage>();
		const auto B = RuntimeSupport::TryMakeShared<FTransformStage>(Source);
		const std::array<FStageRegistration, 2> Stages{{Registration(10, A), Registration(20, B)}};
		FRuntimeInstance Instance;
		FRuntimeOwner Owner;
		FRuntimeAdvanceResult Result;
		FStageObservation Observation;
		const ERuntimeStatus Expected = Source == 10 ? ERuntimeStatus::InvalidConfiguration : ERuntimeStatus::UnknownStage;
		if (!Check(Instance.Prepare(StageConfig(), Stages) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready
			&& Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready && Result.StageFailures == 1 && Result.FirstFailure == Expected
			&& Instance.ReadStageObservation(Owner, 20, Observation) == ERuntimeStatus::Ready
			&& Observation.LastStatus == Expected && Observation.Publication.Revision == 0,
			"context rejects undeclared and unknown producer reads with explicit stage failure"))
		{
			return false;
		}
	}
	const auto Available = RuntimeSupport::TryMakeShared<FTransformStage>();
	const auto Claimed = RuntimeSupport::TryMakeShared<FTransformStage>();
	const std::array<FStageRegistration, 1> ForeignStages{{Registration(20, Claimed)}};
	const std::array<FStageRegistration, 2> CandidateStages{{Registration(10, Available), Registration(20, Claimed)}};
	const std::array<FStageRegistration, 1> AvailableStages{{Registration(10, Available)}};
	FRuntimeInstance Foreign;
	FRuntimeInstance Candidate;
	FRuntimeInstance Witness;
	FRuntimeOwner Owner;
	FRuntimeAdvanceResult Result;
	FStageValue Value;
	FStagePublication Publication;
	return Check(Foreign.Prepare(StageConfig(), ForeignStages) == ERuntimeStatus::Ready && Foreign.Start(Owner) == ERuntimeStatus::Ready
		&& Foreign.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready && Foreign.Stop() == ERuntimeStatus::Ready
		&& Candidate.Prepare(StageConfig(), CandidateStages) == ERuntimeStatus::OwnerConflict
		&& Witness.Prepare(StageConfig(), AvailableStages) == ERuntimeStatus::Ready,
		"late foreign claim conflict releases earlier tentative candidate claims")
		&& Check(Foreign.Start(Owner) == ERuntimeStatus::Ready && Foreign.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready
			&& ReadValue(Foreign, Owner, 20, Value, Publication) && Value.Value == 2,
			"rejected foreign candidate never resets already-owned mutable stage state");
}

[[nodiscard]] bool OwnershipAndFaults() noexcept
{
	const auto Stage = RuntimeSupport::TryMakeShared<FTransformStage>();
	const auto Extra = RuntimeSupport::TryMakeShared<FTransformStage>(10);
	const std::array<FStageRegistration, 1> Initial{{Registration(10, Stage)}};
	const std::array<FStageRegistration, 2> Replacement{{Registration(10, Stage), Registration(20, Extra)}};
	const FStageEdge Edge{10, 20};
	FRuntimeConfig Config = StageConfig();
	FRuntimeInstance Instance;
	FRuntimeInstance Foreign;
	FRuntimeOwner Owner;
	FRuntimeAdvanceResult Result;
	if (!Check(Instance.Prepare(Config, Initial) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready
		&& Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready && Instance.Stop() == ERuntimeStatus::Ready
		&& Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready
		&& Instance.Stop() == ERuntimeStatus::Ready, "stop/start preserves mutable stage state")
		|| !Check(Foreign.Prepare(Config, Initial) == ERuntimeStatus::OwnerConflict, "stage cannot be reused by a foreign instance"))
	{
		return false;
	}
	FRuntimeCapacity Measured;
	if (!Check(FRuntimeInstance::Measure(Config, Measured, Replacement, std::span{&Edge, 1}) == ERuntimeStatus::Ready
		&& Measured.RetainedStageBytes == Stage->RetainedBytes() + Extra->RetainedBytes(), "capacity accounts for stage objects and owned buffers"))
	{
		return false;
	}
	const auto MeasureA = RuntimeSupport::TryMakeShared<FTransformStage>();
	const auto MeasureB = RuntimeSupport::TryMakeShared<FTransformStage>(10);
	const std::array<FStageRegistration, 2> MeasurementStages{{Registration(10, MeasureA), Registration(20, MeasureB)}};
	FRuntimeInstance Measurement;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(Measurement.Prepare(Config, MeasurementStages, std::span{&Edge, 1}) == ERuntimeStatus::Ready,
		"full stage graph allocation measurement prepares"))
	{
		return false;
	}
	const std::size_t Count = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		FRuntimeObservation Prior;
		FRuntimeObservation Current;
		if (!Check(Instance.TryObserve(Prior) == ERuntimeStatus::Ready, "observe prior stopped graph"))
		{
			return false;
		}
		ERuntimeStatus Status;
		{
			const RuntimeSupport::FAllocationFailureScope Failure(Index);
			Status = Instance.Prepare(Config, Replacement, std::span{&Edge, 1});
		}
		FStageValue Value;
		FStagePublication Publication;
		if (!Check(Status == ERuntimeStatus::AllocationFailure && Instance.TryObserve(Current) == ERuntimeStatus::Ready && Current == Prior,
			"every preparation allocation failure preserves active graph and clock")
			|| !Check(Instance.Start(Owner) == ERuntimeStatus::Ready && ReadValue(Instance, Owner, 10, Value, Publication)
				&& Value.Value == 2 && Publication.Revision == 2 && Instance.Stop() == ERuntimeStatus::Ready,
				"failed preparation never resets old stage state or drops publication"))
		{
			return false;
		}
	}
	Config.MaxReservedBytes = Measured.ReservedBytes - 1;
	const std::size_t LimitBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (!Check(Instance.Prepare(Config, Replacement, std::span{&Edge, 1}) == ERuntimeStatus::CapacityExceeded
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == LimitBefore, "full graph byte budget rejects before allocation"))
	{
		return false;
	}
	Config.MaxReservedBytes = Measured.ReservedBytes;
	if (!Check(Instance.Prepare(Config, Replacement, std::span{&Edge, 1}) == ERuntimeStatus::Ready
		&& Foreign.Prepare(Config, Initial) == ERuntimeStatus::OwnerConflict
		&& Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.StepTicks(Owner, 1, Result) == ERuntimeStatus::Ready,
		"exact byte budget permits claim transfer without old-state unclaiming replacement"))
	{
		return false;
	}
	FStageValue Value;
	FStagePublication Publication;
	if (!Check(ReadValue(Instance, Owner, 10, Value, Publication) && Value.Value == 1 && Publication.Revision == 1
		&& Publication.Tick == 1 && Instance.Stop() == ERuntimeStatus::Ready && Instance.Reset() == ERuntimeStatus::Ready
		&& Foreign.Prepare(StageConfig(), Initial) == ERuntimeStatus::Ready, "committed reprepare resets stage state and reset releases ownership"))
	{
		return false;
	}
	return true;
}
}

int main(int ArgumentCount, char** Arguments)
{
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Selected = ArgumentCount == 2 ? Arguments[1] : "all";
	bool bPassed = true;
	if (Selected == "graph" || Selected == "all")
	{
		bPassed &= GraphValidation();
	}
	if (Selected == "feedback" || Selected == "all")
	{
		bPassed &= FeedbackAndOrder();
	}
	if (Selected == "feedbackfirst" || Selected == "all")
	{
		bPassed &= FeedbackProducerFirst();
	}
	if (Selected == "cadence" || Selected == "all")
	{
		bPassed &= CadenceAtRate(70, 10, 70, 700) && CadenceAtRate(35, 5, 35, 350);
	}
	if (Selected == "budget" || Selected == "all")
	{
		bPassed &= BudgetAndAge();
	}
	if (Selected == "failure" || Selected == "all")
	{
		bPassed &= FailureRollback();
	}
	if (Selected == "ownership" || Selected == "all")
	{
		bPassed &= OwnershipAndFaults();
	}
	if (Selected == "ties" || Selected == "all")
	{
		bPassed &= TieAndWideIds();
	}
	if (Selected == "claims" || Selected == "all")
	{
		bPassed &= MissingReadsAndClaims();
	}
	if (Selected != "all" && Selected != "graph" && Selected != "feedback" && Selected != "feedbackfirst" && Selected != "cadence"
		&& Selected != "budget" && Selected != "failure" && Selected != "ownership" && Selected != "ties" && Selected != "claims")
	{
		return 2;
	}
	return bPassed ? 0 : 1;
}
