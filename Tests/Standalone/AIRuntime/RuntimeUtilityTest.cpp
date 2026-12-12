#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeExecutionSession.h"
#include "RuntimeInstanceState.h"
#include "../Utility/UtilityProfileFixture.h"
#include "../AITransport/TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <string_view>

namespace Nexus::AIRuntime::Tests
{
#define REQUIRE(Expression) do { if (!(Expression)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression); return false; } } while (false)
struct FRuntimeAgentTestAccess
{
	static void SetBusy(FRuntimeInstance& Instance, bool bBusy) noexcept
	{
		if (bBusy) { static_cast<void>(Instance.Operation.test_and_set()); }
		else { Instance.Operation.clear(); }
	}
	static void SetEligibility(FRuntimeInstance& Instance, FAgentHandle Handle, std::uint64_t Value) noexcept
	{
		Instance.State->Utility->Slots[Handle.Slot].EligibilityCount = Value;
	}
	static void ExhaustOrdinal(FRuntimeInstance& Instance) noexcept { Instance.State->NextAgentOrdinal = UINT64_MAX; }
	static void ExhaustEpoch(FRuntimeInstance& Instance) noexcept { Instance.DirectoryEpoch = UINT64_MAX; }
	static void ExhaustSlot(FRuntimeInstance& Instance, FAgentRegistrationResult& Registration) noexcept
	{
		auto& Slot = Instance.State->Agents[Registration.Handle.Slot];
		Slot.Generation = UINT64_MAX;
		Registration.Handle.Generation = UINT64_MAX;
	}
};
using Utility::FUtilityRuntimeProfile;
using Utility::FUtilityRuntimeProfileLease;
using Utility::Tests::FUtilityProfileFixture;
constexpr FAgentSourceKey Source{41, 2, 3};
constexpr std::array<Utility::FUtilityFactSample, 2> Body{{{11, Utility::EUtilityFactType::Float32, Utility::EUtilityFactSource::OwnBody, 0.25},
	{14, Utility::EUtilityFactType::Bool, Utility::EUtilityFactSource::OwnBody, 0.0}}};
FRuntimeConfig Config(bool bEnabled = true) noexcept
{
	FRuntimeConfig Result;
	Result.MaxAgents = 4;
	Result.MaxStages = 4;
	Result.MaxStageDependencies = 4;
	Result.Utility.bEnabled = bEnabled;
	Result.Utility.HistoryPerAgent = 128;
	return Result;
}
bool Profile(FUtilityRuntimeProfileLease& Out, std::uint64_t Revision = 1)
{
	FUtilityProfileFixture Fixture;
	Fixture.Settings.Id = static_cast<std::uint32_t>(10 + Revision);
	return !FUtilityRuntimeProfile::Cook(Fixture.Definition(), Out);
}
bool Step(FRuntimeInstance& Instance, FRuntimeOwner Owner, std::uint64_t Count = 1)
{
	FRuntimeAdvanceResult Result;
	while (Count != 0)
	{
		const auto Batch = (std::min)(Count, std::uint64_t{8});
		if (Instance.StepTicks(Owner, Batch, Result) != ERuntimeStatus::Ready || Result.FirstFailure != ERuntimeStatus::Ready) { return false; }
		Count -= Batch;
	}
	return true;
}
bool Add(FRuntimeInstance& Instance, FRuntimeOwner Owner, const FUtilityRuntimeProfileLease& Lease, std::uint64_t Id,
	FAgentRegistrationResult& Out, bool bFar = false)
{
	return !Instance.RegisterUtilityAgent(Owner, {Source, Id}, {Lease, {}, bFar}, Out)
		&& !Instance.SetUtilityFacts(Owner, Out.Handle, Body);
}
bool Directory()
{
	FRuntimeInstance Instance;
	auto Settings = Config(false);
	Settings.MaxAgents = 2;
	FRuntimeOwner Owner;
	REQUIRE(Instance.Prepare(Settings) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult A, B, C;
	REQUIRE(Instance.RegisterAgent(Owner, {Source, 10}, A) == ERuntimeStatus::Ready && A.Key.Incarnation == 1);
	B = A;
	REQUIRE(Instance.RegisterAgent(Owner, {Source, 10}, B) == ERuntimeStatus::DuplicateAgent && B == A);
	REQUIRE(Instance.RegisterAgent(Owner, {{41, 2, 4}, 10}, B) == ERuntimeStatus::Ready && B.Key.Incarnation == 2);
	C = A;
	REQUIRE(Instance.RegisterAgent(Owner, {Source, 11}, C) == ERuntimeStatus::AgentCapacity && C == A);
	REQUIRE(Instance.RemoveAgent(Owner, A.Handle) == ERuntimeStatus::Ready);
	REQUIRE(Instance.RegisterAgent(Owner, {Source, 10}, C) == ERuntimeStatus::Ready && C.Key.Incarnation == 3 && C.Handle != A.Handle);
	FAgentLogicalKey Key = B.Key;
	REQUIRE(Instance.ReadAgent(Owner, A.Handle, Key) == ERuntimeStatus::StaleAgent && Key == B.Key);
	FAgentHandle Resolved = A.Handle;
	REQUIRE(Instance.ResolveAgent(Owner, C.Key, Resolved) == ERuntimeStatus::Ready && Resolved == C.Handle);
	FRuntimeInstance Foreign;
	FRuntimeOwner Other;
	REQUIRE(Foreign.Prepare(Settings) == ERuntimeStatus::Ready && Foreign.Start(Other) == ERuntimeStatus::Ready);
	REQUIRE(Foreign.ReadAgent(Other, C.Handle, Key) == ERuntimeStatus::StaleAgent);
	REQUIRE(Instance.Stop() == ERuntimeStatus::Ready && Instance.ReadAgent(Owner, C.Handle, Key) == ERuntimeStatus::Ready);
	REQUIRE(Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.ReadAgent(Owner, C.Handle, Key) == ERuntimeStatus::Ready);
	REQUIRE(Instance.Stop() == ERuntimeStatus::Ready && Instance.Prepare(Settings) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	REQUIRE(Instance.ReadAgent(Owner, C.Handle, Key) == ERuntimeStatus::StaleAgent);
	REQUIRE(Instance.RegisterAgent(Owner, {Source, 10}, A) == ERuntimeStatus::Ready && A.Key.Incarnation == 4);
	REQUIRE(Instance.Stop() == ERuntimeStatus::Ready && Instance.Reset() == ERuntimeStatus::Ready
		&& Instance.Prepare(Settings) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	REQUIRE(Instance.RegisterAgent(Owner, {Source, 10}, B) == ERuntimeStatus::Ready && B.Key.Incarnation == 5);
	FRuntimeAgentTestAccess::ExhaustSlot(Instance, B);
	REQUIRE(Instance.RemoveAgent(Owner, B.Handle) == ERuntimeStatus::Ready);
	REQUIRE(Instance.RegisterAgent(Owner, {Source, 10}, C) == ERuntimeStatus::Ready && C.Handle != B.Handle);
	FRuntimeAgentTestAccess::ExhaustOrdinal(Instance);
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Instance.RegisterAgent(Owner, {Source, 12}, A) == ERuntimeStatus::GenerationExhausted);
	REQUIRE(Instance.Stop() == ERuntimeStatus::Ready);
	FRuntimeAgentTestAccess::ExhaustEpoch(Instance);
	REQUIRE(Instance.Prepare(Settings) == ERuntimeStatus::GenerationExhausted);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
bool Cadence()
{
	FUtilityRuntimeProfileLease Lease;
	REQUIRE(Profile(Lease));
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult Near, Far;
	REQUIRE(Add(Instance, Owner, Lease, 10, Near) && Add(Instance, Owner, Lease, 20, Far, true));
	AITransport::Tests::AllocationProbe::Begin();
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	bool bGood = true;
	for (std::uint64_t Tick = 1; Tick <= 700; ++Tick)
	{
		bGood &= Step(Instance, Owner);
		FUtilityServiceAgentObservation A, B;
		bGood &= Instance.ReadUtilityObservation(Owner, Near.Handle, A) == ERuntimeStatus::Ready;
		bGood &= Instance.ReadUtilityObservation(Owner, Far.Handle, B) == ERuntimeStatus::Ready;
		const std::uint64_t NearCount = 1 + (Tick >= 4 ? (Tick - 4) / 10 + 1 : 0);
		const std::uint64_t FarCount = 1 + (Tick >= 32 ? (Tick - 32) / 70 + 1 : 0);
		bGood &= A.Agent.EvaluationCount == NearCount && B.Agent.EvaluationCount == FarCount;
		bGood &= A.Agent.Choice.Identity.Option == 75 && B.Agent.Choice.Identity.Option == 75;
	}
	const auto Heap = AITransport::Tests::AllocationProbe::End();
	REQUIRE(bGood && Heap == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	std::array<FUtilityDecisionRecord, 128> History;
	std::size_t Count = 0;
	REQUIRE(Instance.CopyUtilityHistory(Owner, Near.Handle, History, Count) == ERuntimeStatus::Ready && Count == 71);
	REQUIRE(History[0].Observation.LastEvaluation == 1 && History[1].Observation.LastEvaluation == 4
		&& History[70].Observation.LastEvaluation == 694);
	FUtilityDecisionRecord Sentinel;
	Sentinel.Key.Id = 999;
	Count = 999;
	REQUIRE(Instance.CopyUtilityHistory(Owner, Near.Handle, std::span{&Sentinel, 1}, Count) == ERuntimeStatus::CapacityExceeded
		&& Count == 999 && Sentinel.Key.Id == 999);
	return true;
}
bool WakeBudget()
{
	FUtilityRuntimeProfileLease Lease;
	REQUIRE(Profile(Lease));
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult A, B;
	REQUIRE(Add(Instance, Owner, Lease, 10, A) && Add(Instance, Owner, Lease, 20, B, true) && Step(Instance, Owner));
	REQUIRE(!Instance.SetUtilityBudget(Owner, 0) && !Instance.WakeUtilityAgent(Owner, A.Handle));
	REQUIRE(Step(Instance, Owner, 3));
	FUtilityServiceAgentObservation Observation;
	REQUIRE(Instance.ReadUtilityObservation(Owner, A.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.EvaluationCount == 1 && Observation.DeferralCount == 3);
	REQUIRE(!Instance.SetUtilityBudget(Owner, 1) && Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, A.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.EvaluationCount == 2 && Observation.Agent.LastEvaluation == 5
		&& Observation.Agent.FirstEligible == 2 && Observation.Agent.LastWakeDelay == 3 && Observation.Agent.bLastEvaluationWoke);
	REQUIRE(!Instance.CompleteUtilityOption(Owner, A.Handle) && Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, A.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.EvaluationCount == 3 && Observation.Agent.LastEvaluation == 6);
	REQUIRE(Instance.RemoveAgent(Owner, A.Handle) == ERuntimeStatus::Ready);
	REQUIRE(Add(Instance, Owner, Lease, 30, A) && A.Key.Incarnation == 3 && Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, A.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.EvaluationCount == 1 && Observation.Agent.LastEvaluation == 7);
	return true;
}
bool Profiles()
{
	FUtilityRuntimeProfileLease First, Second, Unsupported;
	REQUIRE(Profile(First) && Profile(Second, 2));
	FUtilityProfileFixture Fixture;
	Fixture.Settings.Id = 13;
	Fixture.Options[0].HfsmStateId = 999;
	REQUIRE(!FUtilityRuntimeProfile::Cook(Fixture.Definition(), Unsupported));
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult Agent;
	REQUIRE(Add(Instance, Owner, First, 10, Agent) && Step(Instance, Owner));
	REQUIRE(!Instance.SetUtilityPreferredProfile(Owner, Agent.Handle, Second) && Step(Instance, Owner));
	FUtilityServiceAgentObservation Observation;
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.ActiveRevision == Second->GetCooked().GetRevision() && Observation.Agent.Choice.Revision == Second->GetCooked().GetRevision());
	REQUIRE(!Instance.SetUtilityPreferredProfile(Owner, Agent.Handle, Unsupported) && Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.ActiveRevision == Second->GetCooked().GetRevision() && Observation.PreferredRevision == Unsupported->GetCooked().GetRevision() && Observation.Agent.Choice.Identity.Option == 75);
	REQUIRE(Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready);
	const auto Prior = Observation.Agent.EvaluationCount;
	REQUIRE(Step(Instance, Owner, 1));
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready && Observation.Agent.EvaluationCount == Prior);
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	auto BadBody = Body;
	BadBody[0].Id = 999;
	REQUIRE(Instance.SetUtilityFacts(Owner, Agent.Handle, BadBody).Status == ERuntimeStatus::UtilityFailure);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}

class FGraphStage final : public IRuntimeStage
{
public:
	explicit FGraphStage(bool bRead = false) noexcept : bReads(bRead) {}
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	FStagePublication Seen;
	std::uint64_t Calls = 0;
private:
	void ResetForInstance() noexcept override { Calls = 0; Seen = {}; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		++Calls;
		if (bReads)
		{
			FStageReadView Read;
			const auto Status = Context.Read(UtilityStageId, Read);
			if (Status != ERuntimeStatus::Ready) { return Status; }
			Seen = Read.Publication;
			if (Read.Bytes.size() != UtilityFrameBytes) { return ERuntimeStatus::InvalidConfiguration; }
		}
		return ERuntimeStatus::Ready;
	}
	bool bReads;
};
bool Graph()
{
	const auto Producer = RuntimeSupport::TryMakeShared<FGraphStage>();
	const auto Consumer = RuntimeSupport::TryMakeShared<FGraphStage>(true);
	const std::array<FStageRegistration, 2> Stages{{{{30, 0, 1, 1, INT32_MAX, EStageWorkClass::Emergency}, Consumer},
		{{20, 0, 1, 1, INT32_MAX, EStageWorkClass::Emergency}, Producer}}};
	const std::array<FStageEdge, 2> Edges{{{20, UtilityStageId}, {UtilityStageId, 30}}};
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	auto Settings = Config();
	Settings.StageBudget = 2;
	REQUIRE(Instance.Prepare(Settings, Stages, Edges) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	REQUIRE(Step(Instance, Owner) && Producer->Calls == 1 && Consumer->Calls == 1 && Consumer->Seen.Tick == 1 && Consumer->Seen.Revision == 1);
	REQUIRE(Instance.SetStageBudget(Owner, 0) == ERuntimeStatus::Ready && Step(Instance, Owner, 3));
	FStageObservation Builtin;
	REQUIRE(Instance.ReadStageObservation(Owner, UtilityStageId, Builtin) == ERuntimeStatus::Ready
		&& Builtin.ExecutionCount == 4 && Builtin.Publication.Tick == 4 && Producer->Calls == 1 && Consumer->Calls == 1);
	REQUIRE(Instance.SetStageBudget(Owner, UINT32_MAX) == ERuntimeStatus::CapacityExceeded);
	REQUIRE(Instance.SetStageBudget(Owner, 1) == ERuntimeStatus::Ready && Step(Instance, Owner));
	REQUIRE(Instance.ReadStageObservation(Owner, UtilityStageId, Builtin) == ERuntimeStatus::Ready && Builtin.ExecutionCount == 5);
	REQUIRE(Instance.Stop() == ERuntimeStatus::Ready);
	auto Collision = Stages;
	Collision[0].Definition.Id = UtilityStageId;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Instance.Prepare(Settings, Collision) == ERuntimeStatus::InvalidConfiguration);
	Collision[0].Stage.reset();
	Collision[0].Definition.Id = 30;
	REQUIRE(Instance.Prepare(Settings, Collision) == ERuntimeStatus::InvalidConfiguration);
	Settings.MaxStages = 2;
	REQUIRE(Instance.Prepare(Settings, Stages) == ERuntimeStatus::CapacityExceeded);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
bool Capacity()
{
	auto Settings = Config();
	FRuntimeCapacity Measured;
	REQUIRE(FRuntimeInstance::Measure(Settings, Measured) == ERuntimeStatus::Ready && Measured.UtilityBytes > 0);
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	Settings.MaxReservedBytes = Measured.ReservedBytes - 1;
	auto Sentinel = Measured;
	REQUIRE(FRuntimeInstance::Measure(Settings, Sentinel) == ERuntimeStatus::CapacityExceeded && Sentinel == Measured);
	Settings.MaxReservedBytes = Measured.ReservedBytes;
	REQUIRE(FRuntimeInstance::Measure(Settings, Sentinel) == ERuntimeStatus::Ready && Sentinel == Measured);
	Settings.Utility.HistoryPerAgent = UINT32_MAX;
	REQUIRE(FRuntimeInstance::Measure(Settings, Sentinel) == ERuntimeStatus::InvalidConfiguration);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	Settings = Config();
	Settings.MaxAgents = 0;
	FRuntimeInstance Empty;
	REQUIRE(Empty.Prepare(Settings) == ERuntimeStatus::Ready);
	Settings = Config(false);
	REQUIRE(FRuntimeInstance::Measure(Settings, Sentinel) == ERuntimeStatus::Ready && Sentinel.UtilityBytes == 0);
	FRuntimeInstance Instance;
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready);
	const auto Start = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready);
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Start;
	FUtilityRuntimeProfileLease Lease;
	REQUIRE(Profile(Lease));
	for (std::size_t Index = 0; Index < Attempts; ++Index)
	{
		FRuntimeOwner Owner;
		REQUIRE(Instance.Start(Owner) == ERuntimeStatus::Ready);
		FAgentRegistrationResult Agent;
		REQUIRE(Add(Instance, Owner, Lease, 10, Agent) && Step(Instance, Owner));
		REQUIRE(Instance.Stop() == ERuntimeStatus::Ready);
		FRuntimeObservation Prior, After;
		REQUIRE(Instance.TryObserve(Prior) == ERuntimeStatus::Ready);
		{
			RuntimeSupport::FAllocationFailureScope Failure(Index);
			REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::AllocationFailure);
		}
		REQUIRE(Instance.TryObserve(After) == ERuntimeStatus::Ready && Prior == After);
		FUtilityServiceAgentObservation Observation;
		REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready && Observation.Agent.EvaluationCount == 1);
		REQUIRE(Instance.RemoveAgent(Owner, Agent.Handle) == ERuntimeStatus::StaleOwner);
		REQUIRE(Instance.Start(Owner) == ERuntimeStatus::Ready && Instance.RemoveAgent(Owner, Agent.Handle) == ERuntimeStatus::Ready
			&& Instance.Stop() == ERuntimeStatus::Ready);
	}
	return true;
}
bool Targets()
{
	FUtilityProfileFixture Fixture;
	Fixture.Facts[0].Source = Utility::EUtilityFactSource::SanitizedTarget;
	Fixture.Options[0].Target = Utility::EUtilityTargetBinding::SanitizedTarget;
	FUtilityRuntimeProfileLease Lease;
	REQUIRE(!FUtilityRuntimeProfile::Cook(Fixture.Definition(), Lease));
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult Agent;
	REQUIRE(!Instance.RegisterUtilityAgent(Owner, {Source, 10}, {Lease}, Agent));
	REQUIRE(!Instance.SetUtilityFacts(Owner, Agent.Handle, std::span{Body}.subspan(1)) && Step(Instance, Owner));
	FUtilityServiceAgentObservation Observation;
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready && Observation.Agent.Choice.Identity.Option == 99);
	const std::array<Utility::FUtilityFactSample, 1> Fact{{{11, Utility::EUtilityFactType::Float32, Utility::EUtilityFactSource::SanitizedTarget, 0.25}}};
	std::array<Utility::FUtilityTargetSample, 6> Targets;
	for (std::size_t Index = 0; Index < Targets.size(); ++Index)
	{
		Targets[Index] = {{static_cast<std::uint32_t>(6 - Index), 1}, 3, 0.5F, Fact};
	}
	REQUIRE(!Instance.SetUtilityTargets(Owner, Agent.Handle, 1, Targets) && Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.Choice.Identity.Target == (Utility::FUtilityTargetKey{1, 1}));
	REQUIRE(Instance.SetUtilityTargets(Owner, Agent.Handle, 1, {}).Status == ERuntimeStatus::UtilityFailure);
	REQUIRE(!Instance.WakeUtilityAgent(Owner, Agent.Handle) && Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.Choice.Identity.Target.Subject == 1 && Observation.Agent.LastEvaluation == 3);
	REQUIRE(Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.Choice.Identity.Option == 99 && Observation.Agent.LastEvaluation == 4);
	Targets[0].Key = {1, 2};
	REQUIRE(!Instance.SetUtilityTargets(Owner, Agent.Handle, 2, std::span{Targets}.first(1)));
	Targets[0].Key.Generation = 1;
	REQUIRE(Instance.SetUtilityTargets(Owner, Agent.Handle, 3, std::span{Targets}.first(1)).Status == ERuntimeStatus::UtilityFailure);
	REQUIRE(!Instance.SetUtilityTargets(Owner, Agent.Handle, 3, {}) && Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.Choice.Identity.Target.Subject == 0);
	return true;
}
bool HotTransitions()
{
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	FUtilityRuntimeProfileLease First, Second;
	REQUIRE(Profile(First) && Profile(Second, 2));
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult Agent;
	AITransport::Tests::AllocationProbe::Begin();
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	bool bGood = true;
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		bGood &= Add(Instance, Owner, First, 10, Agent);
		bGood &= Step(Instance, Owner);
		bGood &= !Instance.SetUtilityPreferredProfile(Owner, Agent.Handle, Second);
		bGood &= !Instance.SetUtilityFacts(Owner, Agent.Handle, Body);
		bGood &= Step(Instance, Owner);
		bGood &= Instance.RemoveAgent(Owner, Agent.Handle) == ERuntimeStatus::Ready;
		bGood &= Add(Instance, Owner, Second, 10, Agent);
		bGood &= Step(Instance, Owner);
		bGood &= !Instance.SetUtilityFar(Owner, Agent.Handle, true);
	}
	const auto Heap = AITransport::Tests::AllocationProbe::End();
	REQUIRE(bGood && Heap == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FUtilityServiceAgentObservation Observation;
	REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready
		&& Observation.Agent.EvaluationCount == 1 && Observation.ActiveRevision == Second->GetCooked().GetRevision() && Observation.bFar);
	return true;
}
bool ManualParity()
{
	FUtilityRuntimeProfileLease Lease;
	REQUIRE(Profile(Lease));
	Utility::FUtilityAgentKernel Kernel;
	Utility::FUtilityRuntimeEvaluator Evaluator{};
	REQUIRE(!Kernel.Prepare(Lease) && !Kernel.SetFacts(*Lease, Body, true));
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult Agent;
	REQUIRE(Add(Instance, Owner, Lease, 10, Agent));
	for (std::uint64_t Tick = 1; Tick <= 70; ++Tick)
	{
		REQUIRE(Step(Instance, Owner));
		if (Tick != 1 && (Tick < 4 || (Tick - 4) % 10 != 0)) { continue; }
		Utility::FUtilityRuntimeResult Result;
		REQUIRE(!Kernel.Evaluate(Evaluator, Lease, Tick, 1 ^ Tick, Tick, Tick == 1, Result));
		FUtilityServiceAgentObservation Observation;
		REQUIRE(Instance.ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready);
		const FUtilityDecisionRecord Expected{Agent.Key, Kernel.ReadObservation(), Result.Evaluation.Status,
			Result.Evaluation.Selection ? Result.Evaluation.Selection->AdjustedScore : 0.0};
		std::array<FUtilityDecisionRecord, 128> History;
		std::size_t Count = 0;
		REQUIRE(Instance.CopyUtilityHistory(Owner, Agent.Handle, History, Count) == ERuntimeStatus::Ready && Count != 0);
		std::array<std::byte, UtilityDecisionBytes> A, B;
		std::size_t Written = 0;
		REQUIRE(EncodeUtilityDecision(Expected, A, Written) == ERuntimeStatus::Ready
			&& EncodeUtilityDecision(History[Count - 1], B, Written) == ERuntimeStatus::Ready && A == B);
	}
	return true;
}
bool RegistrationRollback()
{
	FUtilityRuntimeProfileLease Lease;
	REQUIRE(Profile(Lease));
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult Output;
	const auto Saved = Output;
	const std::uint32_t InvalidBinding = 99;
	REQUIRE(Instance.RegisterUtilityAgent(Owner, {Source, 10}, {Lease, std::span{&InvalidBinding, 1}}, Output).Status == ERuntimeStatus::UtilityFailure
		&& Output == Saved);
	REQUIRE(!Instance.RegisterUtilityAgent(Owner, {Source, 10}, {Lease}, Output) && Output.Key.Incarnation == 1);
	REQUIRE(Instance.RegisterUtilityAgent(Owner, {Source, 10}, {Lease}, Output).Status == ERuntimeStatus::DuplicateAgent);
	REQUIRE(Instance.Stop() == ERuntimeStatus::Ready);
	REQUIRE(Instance.WakeUtilityAgent(Owner, Output.Handle).Status == ERuntimeStatus::StaleOwner);
	FUtilityServiceAgentObservation Observation;
	REQUIRE(Instance.ReadUtilityObservation(Owner, Output.Handle, Observation) == ERuntimeStatus::Ready);
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	REQUIRE(Instance.ReadUtilityObservation(Owner, Output.Handle, Observation) == ERuntimeStatus::StaleAgent);
	return true;
}
bool Ownership()
{
	FUtilityRuntimeProfileLease Lease;
	REQUIRE(Profile(Lease));
	const auto Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	REQUIRE(Instance);
	FRuntimeOwner Owner;
	REQUIRE(Instance->Prepare(Config()) == ERuntimeStatus::Ready && Instance->Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult Agent;
	REQUIRE(Add(*Instance, Owner, Lease, 10, Agent) && Step(*Instance, Owner));
	FUtilityServiceAgentObservation Observation;
	Observation.Key.Id = 999;
	std::array<FUtilityDecisionRecord, 2> History;
	History[0].Key.Id = 999;
	std::size_t Count = 999;
	FRuntimeAgentTestAccess::SetBusy(*Instance, true);
	const bool bBusy = Instance->ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Busy
		&& Instance->CopyUtilityHistory(Owner, Agent.Handle, History, Count) == ERuntimeStatus::Busy
		&& Instance->SetUtilityFacts(Owner, Agent.Handle, Body).Status == ERuntimeStatus::Busy;
	FRuntimeAgentTestAccess::SetBusy(*Instance, false);
	REQUIRE(bBusy && Observation.Key.Id == 999 && History[0].Key.Id == 999 && Count == 999);
	REQUIRE(Instance->Pause(Owner) == ERuntimeStatus::Ready
		&& Instance->ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::Ready);
	FRuntimeExecutionSession Session;
	REQUIRE(FRuntimeExecutionSession::Claim(Instance, Owner, Session) == ERuntimeStatus::Ready);
	Observation.Key.Id = 999;
	REQUIRE(Instance->SetUtilityFacts(Owner, Agent.Handle, Body).Status == ERuntimeStatus::StaleOwner
		&& Instance->ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::StaleOwner && Observation.Key.Id == 999);
	REQUIRE(Session.Resume() == ERuntimeStatus::Ready);
	FRuntimeAdvanceResult Advanced;
	REQUIRE(Session.Advance(1.0 / 70.0, Advanced) == ERuntimeStatus::Ready && Advanced.EndTick == 2);
	REQUIRE(Session.Stop() == ERuntimeStatus::Ready);
	std::array<std::byte, UtilityFrameBytes> Bytes;
	FStagePublication Publication;
	REQUIRE(Session.CopyStagePublication(UtilityStageId, Bytes, Publication) == ERuntimeStatus::Ready && Publication.Tick == 2);
	REQUIRE(Session.Release() == ERuntimeStatus::Ready);
	REQUIRE(Instance->ReadUtilityObservation(Owner, Agent.Handle, Observation) == ERuntimeStatus::StaleOwner);
	REQUIRE(Instance->Reset() == ERuntimeStatus::Ready);
	return true;
}
bool AgentFailure()
{
	FUtilityRuntimeProfileLease Lease;
	REQUIRE(Profile(Lease));
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	REQUIRE(Instance.Prepare(Config()) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready);
	FAgentRegistrationResult A, B;
	REQUIRE(Add(Instance, Owner, Lease, 10, A) && Add(Instance, Owner, Lease, 20, B));
	FRuntimeAgentTestAccess::SetEligibility(Instance, A.Handle, UINT64_MAX);
	FRuntimeAdvanceResult Advanced;
	REQUIRE(Instance.StepTicks(Owner, 1, Advanced) == ERuntimeStatus::Ready && Advanced.StageFailures == 1
		&& Advanced.FirstFailure == ERuntimeStatus::UtilityFailure);
	FUtilityServiceAgentObservation AO, BO;
	REQUIRE(Instance.ReadUtilityObservation(Owner, A.Handle, AO) == ERuntimeStatus::Ready
		&& Instance.ReadUtilityObservation(Owner, B.Handle, BO) == ERuntimeStatus::Ready
		&& AO.Agent.EvaluationCount == 0 && AO.LastError.Status == Utility::EUtilityProfileStatus::CountLimit
		&& BO.Agent.EvaluationCount == 1);
	FRuntimeObservation Frame;
	REQUIRE(Instance.TryObserve(Frame) == ERuntimeStatus::Ready && Frame.Utility.Failures == 1 && Frame.Utility.Evaluated == 1);
	FStageObservation Stage;
	REQUIRE(Instance.ReadStageObservation(Owner, UtilityStageId, Stage) == ERuntimeStatus::Ready
		&& Stage.FailureCount == 1 && Stage.Publication.Revision == 0 && Stage.bWakePending);
	FRuntimeAgentTestAccess::SetEligibility(Instance, A.Handle, 0);
	REQUIRE(Step(Instance, Owner));
	REQUIRE(Instance.ReadUtilityObservation(Owner, A.Handle, AO) == ERuntimeStatus::Ready
		&& AO.Agent.EvaluationCount == 1 && AO.Agent.FirstEligible == 1 && AO.Agent.LastWakeDelay == 1);
	return true;
}
bool Canonical()
{
	FUtilityRuntimeProfileLease Lease;
	REQUIRE(Profile(Lease));
	FRuntimeInstance A, B;
	FRuntimeOwner AO, BO;
	auto Settings = Config();
	Settings.RateNumerator = 35;
	REQUIRE(A.Prepare(Settings) == ERuntimeStatus::Ready && B.Prepare(Settings) == ERuntimeStatus::Ready
		&& A.Start(AO) == ERuntimeStatus::Ready && B.Start(BO) == ERuntimeStatus::Ready);
	FAgentRegistrationResult AR, BR;
	REQUIRE(Add(A, AO, Lease, 10, AR) && Add(B, BO, Lease, 10, BR) && AR.Handle != BR.Handle && AR.Key == BR.Key);
	REQUIRE(Step(A, AO, 70));
	for (std::uint32_t Index = 0; Index < 70; ++Index) { REQUIRE(Step(B, BO)); }
	std::array<FUtilityDecisionRecord, 128> AH, BH;
	std::size_t AC = 0, BC = 0;
	REQUIRE(A.CopyUtilityHistory(AO, AR.Handle, AH, AC) == ERuntimeStatus::Ready
		&& B.CopyUtilityHistory(BO, BR.Handle, BH, BC) == ERuntimeStatus::Ready && AC == 8 && BC == AC);
	std::array<std::byte, UtilityDecisionBytes> AB, BB;
	for (std::size_t Index = 0; Index < AC; ++Index)
	{
		std::size_t AW = 0, BW = 0;
		REQUIRE(EncodeUtilityDecision(AH[Index], AB, AW) == ERuntimeStatus::Ready && AW == UtilityDecisionBytes
			&& EncodeUtilityDecision(BH[Index], BB, BW) == ERuntimeStatus::Ready && AB == BB);
	}
	BB.fill(std::byte{99});
	const auto Saved = BB;
	std::size_t Written = 999;
	REQUIRE(EncodeUtilityDecision(AH[0], std::span{BB}.first(UtilityDecisionBytes - 1), Written) == ERuntimeStatus::CapacityExceeded
		&& BB == Saved && Written == 999);
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; }
	const std::string_view Case = Argv[1];
	const bool Result = Case == "directory" ? Directory() : Case == "cadence" ? Cadence() : Case == "wake" ? WakeBudget()
		: Case == "targets" ? Targets() : Case == "hot" ? HotTransitions() : Case == "parity" ? ManualParity()
		: Case == "ownership" ? Ownership() : Case == "agentfailure" ? AgentFailure() : Case == "registration" ? RegistrationRollback() : Case == "profiles" ? Profiles() : Case == "graph" ? Graph() : Case == "capacity" ? Capacity() : Case == "canonical" ? Canonical() : false;
	return Result ? 0 : 1;
}
