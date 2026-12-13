#include "RuntimeCognitionFixture.h"
#include "AIRuntime/RuntimeInstance.h"
#include "Attention/Attention.h"
#include "Attention/AttentionProfileLease.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Enums/AttentionStatus.h"
#include "AIRuntime/RuntimeAttentionProtocol.h"
#include "AIRuntime/RuntimeBeliefsProtocol.h"
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeVisionProtocol.h"
#include "AIRuntime/RuntimeWorker.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace AITransport;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)
FRuntimeConfig CognitionConfig()
{
	FRuntimeConfig Config; Config.MaxAgents = 0; Config.MaxStages = 4; Config.MaxStageDependencies = 3; Config.StageBudget = 0;
	Config.MaxStageOutputBytes = 262144; Config.MaxReservedBytes = 128ULL * 1024 * 1024;
	Config.Admission.MaxStreams = 3; Config.Admission.MaxPendingPerStream = 8; Config.Admission.IntakePerStream = 8;
	Config.Admission.StageAdmissionsPerStream = 8; Config.Admission.MaxSnapshotBytes = 65536; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	Config.Admission.TraceRecordsPerStream = 32; Config.Admission.MaxReplayRecords = 96;
	Config.Stimulus.bEnabled = true; Config.Stimulus.CategoryCount = 1; Config.Stimulus.Categories[0] = {7, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
	Config.Hearing.bEnabled = true; Config.Hearing.CategoryCount = 1; Config.Hearing.Categories[0] = {2, Hearing::EHearingBand::Low, 1000, 0, 0};
	Config.Hearing.PathPolicy = EHearingPathPolicy::Flat;
	Config.Attention.bEnabled = true; Config.Beliefs.bEnabled = true;
	Config.Attention.MaxSources = Config.Beliefs.MaxSources = 2;
	Config.Attention.MaxAudiences = Config.Beliefs.MaxAudiences = 2;
	Config.Attention.MaxAudiencesPerSource = Config.Beliefs.MaxAudiencesPerSource = 1;
	Config.Attention.InputPerAudience = 8; Config.Attention.ReflexPerAudience = 4; Config.Attention.CognitivePerAudience = 4; Config.Attention.RetainedCuesPerAudience = 8;
	std::array<Attention::FAttentionCategory, 1> Categories; Categories[0].Id = 2;
	Attention::FAttentionProfile Profile; Profile.Categories = Categories; Profile.ReflexLatency = {10000, 10000}; Profile.CognitiveLatency = {40000, 40000};
	if (Attention::FAttention::PrepareProfile(Profile, Config.Attention.Profile) != Attention::EAttentionStatus::Ok) { std::fprintf(stderr, "Cognition profile preparation failed\n"); }
	return Config;
}
bool CognitionStep(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t Count = 1)
{
	FRuntimeAdvanceResult Result; return Runtime.StepTicks(Owner, Count, Result) == ERuntimeStatus::Ready && Result.FirstFailure == ERuntimeStatus::Ready && Result.Steps == Count;
}
class FCognitionCounterStage final : public IRuntimeStage
{
public:
	std::uint64_t Calls = 0;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override { Calls = 0; }
	ERuntimeStatus Execute(FStageContext&) noexcept override { ++Calls; return ERuntimeStatus::Ready; }
};
bool CognitionBuiltins()
{
	auto Config = CognitionConfig(); Config.MaxStages = 8; Config.MaxStageDependencies = 8; Config.MaxAgents = 1;
	Config.MaxReservedBytes = 512ULL * 1024 * 1024;
	Config.Utility.bEnabled = true; Config.Spatial.bEnabled = true; Config.Vision.bEnabled = true;
	auto Custom = RuntimeSupport::TryMakeShared<FCognitionCounterStage>(); REQUIRE(Custom);
	const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Custom};
	FRuntimeInstance Runtime; FRuntimeOwner Owner;
	const auto Prepared = Runtime.Prepare(Config, std::span{&Registration, 1});
	if (Prepared != ERuntimeStatus::Ready) { std::fprintf(stderr, "All7 Prepare status=%u\n", unsigned(Prepared)); }
	REQUIRE(Prepared == ERuntimeStatus::Ready); REQUIRE(Runtime.Start(Owner) == ERuntimeStatus::Ready); REQUIRE(CognitionStep(Runtime, Owner));
	for (const auto Id : {UtilityStageId, SpatialStageId, StimulusStageId, HearingStageId, VisionStageId, AttentionStageId, BeliefsStageId})
	{
		FStageObservation Observation; REQUIRE(Runtime.ReadStageObservation(Owner, Id, Observation) == ERuntimeStatus::Ready && Observation.ExecutionCount == 1);
	}
	REQUIRE(Custom->Calls == 0 && Runtime.SetStageBudget(Owner, UINT32_MAX - 6) == ERuntimeStatus::CapacityExceeded
		&& Runtime.SetStageBudget(Owner, 1) == ERuntimeStatus::Ready && CognitionStep(Runtime, Owner) && Custom->Calls == 1);
	FRuntimeObservation Actual; REQUIRE(Runtime.TryObserve(Actual) == ERuntimeStatus::Ready);
	std::printf("All7 measured Reserved=%llu Cognition=%llu ConfigBytes=%zu\n", static_cast<unsigned long long>(Actual.Capacity.ReservedBytes), static_cast<unsigned long long>(Actual.Capacity.CognitionBytes), sizeof(FRuntimeConfig));
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready);
	const FStageRegistration CycleRegistration{{80, 0, 1, 1, 0, EStageWorkClass::Normal}, Custom};
	const std::array<FStageEdge, 2> CycleEdges{{{AttentionStageId, 80, EStageVisibility::SameTick}, {80, VisionStageId, EStageVisibility::SameTick}}};
	FRuntimeCapacity Sentinel; Sentinel.ReservedBytes = 987; FRuntimeObservation Before, After;
	REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeInstance::Measure(Config, Sentinel, std::span{&CycleRegistration, 1}, CycleEdges) == ERuntimeStatus::InvalidConfiguration
		&& Sentinel.ReservedBytes == 987 && Runtime.Prepare(Config, std::span{&CycleRegistration, 1}, CycleEdges) == ERuntimeStatus::InvalidConfiguration
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	Config.Beliefs.bEnabled = false;
	REQUIRE(FRuntimeInstance::Measure(Config, Sentinel, std::span{&CycleRegistration, 1}, CycleEdges) == ERuntimeStatus::Ready);
	return true;
}
bool CognitionVisionFence();
bool CognitionConfiguration()
{
	static_assert(sizeof(FRuntimeConfig) < 32768);
	REQUIRE(CognitionBuiltins()); const auto Original = CognitionConfig(); auto Config = Original; FRuntimeCapacity Capacity;
	REQUIRE(FRuntimeInstance::Measure(Config, Capacity) == ERuntimeStatus::Ready && Capacity.CognitionBytes && !Capacity.BeliefNavigationBytes);
	Config.MaxReservedBytes = Capacity.ReservedBytes; FRuntimeCapacity Sentinel;
	REQUIRE(FRuntimeInstance::Measure(Config, Sentinel) == ERuntimeStatus::Ready && Capacity == Sentinel);
	--Config.MaxReservedBytes; Sentinel.ReservedBytes = 987;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeInstance::Measure(Config, Sentinel) == ERuntimeStatus::CapacityExceeded && Sentinel.ReservedBytes == 987);
	for (unsigned Case = 0; Case < 9; ++Case)
	{
		auto Invalid = Original;
		switch (Case)
		{
			case 0: Invalid.MaxStageOutputBytes = 262143; break;
			case 1: Invalid.MaxStages = 3; break;
			case 2: Invalid.MaxStageDependencies = 2; break;
			case 3: Invalid.Attention.MaxAudiences = 3; break;
			case 4: Invalid.Attention.HearingInputReceptions = 1; break;
			case 5: Invalid.Attention.HearingInputGroups = 1; break;
			case 6: Invalid.Attention.HearingInputSources = 1; break;
			case 7: Invalid.Beliefs.HearingPolicy = EBeliefHearingPolicy::Immediate; break;
			case 8: Invalid.Attention.bEnabled = false; break;
		}
		Sentinel.ReservedBytes = 987;
		REQUIRE(FRuntimeInstance::Measure(Invalid, Sentinel) != ERuntimeStatus::Ready && Sentinel.ReservedBytes == 987);
	}
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	FRuntimeConfig Disabled; FRuntimeCapacity EmptyCapacity, ProfileCapacity;
	REQUIRE(FRuntimeInstance::Measure(Disabled, EmptyCapacity) == ERuntimeStatus::Ready && EmptyCapacity.CognitionBytes == 0);
	Disabled.Attention.Profile = Original.Attention.Profile;
	REQUIRE(FRuntimeInstance::Measure(Disabled, ProfileCapacity) == ERuntimeStatus::Ready
		&& ProfileCapacity.CognitionBytes == Disabled.Attention.Profile.GetPreparedStorageBytes()
		&& ProfileCapacity.ReservedBytes == EmptyCapacity.ReservedBytes + ProfileCapacity.CognitionBytes
		&& ProfileCapacity.RetainedStageBytes == EmptyCapacity.RetainedStageBytes && ProfileCapacity.StageBytes == EmptyCapacity.StageBytes);
	std::uint64_t EmptyAllocations = 0;
	{
		FRuntimeInstance Empty; const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Empty.Prepare({}) == ERuntimeStatus::Ready); EmptyAllocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}
	{
		FRuntimeInstance Prepared; const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		Disabled.MaxReservedBytes = ProfileCapacity.ReservedBytes;
		REQUIRE(Prepared.Prepare(Disabled) == ERuntimeStatus::Ready && RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before == EmptyAllocations);
		FRuntimeObservation Old, After; REQUIRE(Prepared.TryObserve(Old) == ERuntimeStatus::Ready);
		--Disabled.MaxReservedBytes; const auto RejectedBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Prepared.Prepare(Disabled) == ERuntimeStatus::CapacityExceeded && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == RejectedBefore
			&& Prepared.TryObserve(After) == ERuntimeStatus::Ready && Old == After);
	}
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		{
			FCognitionPort Client; FRuntimeAttentionReply Registered;
			REQUIRE(Runtime.Prepare(Original) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready && Client.Prepare(Runtime, Owner, 10)
				&& Client.Send(CognitionRegister({}, 77, 1), 1) && CognitionStep(Runtime, Owner) && Client.Receive(Registered)
				&& Registered.Disposition == ECognitionDisposition::Ready && Registered.Audience.Incarnation == 1 && Runtime.Stop() == ERuntimeStatus::Ready);
		}
		auto WithoutCognition = Original; WithoutCognition.Attention.bEnabled = WithoutCognition.Beliefs.bEnabled = false;
		FPerceptionReplaySetup Setup; FAdmissionControlRecord Control;
		REQUIRE(Runtime.Prepare(WithoutCognition) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready
			&& Runtime.ReadPerceptionReplaySetup(Owner, Setup) == ERuntimeStatus::Ready && Setup.Cognition.NextAudience == 2
			&& Runtime.TryExtractAdmissionControl(Owner, Control) == ERuntimeStatus::Ready && Control.Kind == EAdmissionControlKind::Stop && Control.Tick == 0
			&& Runtime.Prepare(WithoutCognition) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FRuntimeObservation Before, After; REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		auto Decreasing = Setup; Decreasing.Cognition.NextAudience = 1;
		const auto BeforeInvalid = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Runtime.PreparePerceptionReplay(Owner, Decreasing, {}, std::span{&Control, 1}) == ERuntimeStatus::InvalidReplay
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeInvalid && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After
			&& Runtime.PreparePerceptionReplay(Owner, Setup, {}, std::span{&Control, 1}) == ERuntimeStatus::Ready
			&& Runtime.Prepare(Original) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FCognitionPort Client; FRuntimeAttentionReply Registered;
		REQUIRE(Client.Prepare(Runtime, Owner, 10) && Client.Send(CognitionRegister({}, 77, 1), 1) && CognitionStep(Runtime, Owner) && Client.Receive(Registered)
			&& Registered.Disposition == ECognitionDisposition::Ready && Registered.Audience.Incarnation == 2 && Runtime.Stop() == ERuntimeStatus::Ready);
	}
	for (unsigned Case = 0; Case < 7; ++Case)
	{
		auto Independent = Original;
		Independent.Attention.bEnabled = Independent.Beliefs.bEnabled = Independent.Hearing.bEnabled = Independent.Stimulus.bEnabled = false;
		switch (Case)
		{
			case 0: Independent.Attention.bEnabled = true; break;
			case 1: Independent.Beliefs.bEnabled = true; break;
			case 2: Independent.BeliefNavigation.bEnabled = true; break;
			case 3: Independent.Stimulus.bEnabled = true; break;
			case 4: Independent.Stimulus.bEnabled = Independent.Hearing.bEnabled = true; break;
			case 5: Independent.Vision.bEnabled = true; break;
			case 6: Independent.Foliage.bEnabled = true; break;
		}
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeObservation Before, After;
		REQUIRE(Runtime.Prepare(Independent) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& CognitionStep(Runtime, Owner) && Runtime.Stop() == ERuntimeStatus::Ready && Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		const auto PriorOwner = Owner; const auto BeforeRestart = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Runtime.Start(Owner) == ERuntimeStatus::InvalidTransition && Owner == PriorOwner
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeRestart && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After
			&& Runtime.Prepare(Independent) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready && CognitionStep(Runtime, Owner) && Runtime.Stop() == ERuntimeStatus::Ready);
	}
	for (bool WithProfile : {false, true})
	{
		FRuntimeConfig Restartable;
		if (WithProfile) { Restartable.Attention.Profile = Original.Attention.Profile; }
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Restartable) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& CognitionStep(Runtime, Owner) && Runtime.Stop() == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& CognitionStep(Runtime, Owner) && Runtime.Stop() == ERuntimeStatus::Ready);
	}
	return CognitionVisionFence();
}
bool CognitionNavigationLease(std::uint64_t Id, std::uint64_t Revision, Beliefs::FBeliefNavigationLease& Out, double Height = 0)
{
	std::array<Beliefs::FBeliefNavigationCell, 2> Cells;
	Cells[0].State = Cells[1].State = Beliefs::EBeliefNavigationCellState::Walkable;
	Cells[0].PositionM = {0, 0, Height}; Cells[1].PositionM = {1.5, 0, Height};
	Cells[0].Count = Cells[1].Count = 1; Cells[0].Neighbours[0] = 1; Cells[1].Neighbours[0] = 0;
	const Beliefs::FBeliefNavigationInput Input{{Id, Revision}, 2, 1, 0, 0, 1.5, Cells};
	return Beliefs::FBeliefNavigationSnapshot::Prepare(Input, {}, Out) == Beliefs::EBeliefStatus::Ok;
}
bool CognitionNavigation()
{
	Beliefs::FBeliefNavigationLease A, Duplicate, Conflict, Other, Next;
	REQUIRE(CognitionNavigationLease(1, 1, A) && CognitionNavigationLease(1, 1, Duplicate) && CognitionNavigationLease(1, 1, Conflict, 1)
		&& CognitionNavigationLease(2, 1, Other) && CognitionNavigationLease(1, 2, Next));
	FRuntimeConfig Config; Config.BeliefNavigation.bEnabled = true; Config.BeliefNavigation.MaxRetainedBytes = A->GetRetainedBytes();
	FRuntimeInstance Runtime; FRuntimeOwner Owner; FBeliefNavigationPublisher Publisher;
	REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Runtime.AcquireBeliefNavigationPublisher(Owner, Publisher) == ERuntimeStatus::Ready);
	Beliefs::FBeliefNavigationKey Key{99, 99};
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Publisher.TryPublish(A, Key) == EBeliefNavigationPublicationStatus::Ready && Key == A->GetKey()
		&& Publisher.TryPublish(Duplicate, Key) == EBeliefNavigationPublicationStatus::Ready);
	Key = {99, 99};
	REQUIRE(Publisher.TryPublish(Conflict, Key) == EBeliefNavigationPublicationStatus::IdentityConflict && Key == Beliefs::FBeliefNavigationKey{99, 99}
		&& Publisher.TryPublish(Other, Key) == EBeliefNavigationPublicationStatus::IdentityConflict && Publisher.TryPublish(Next, Key) == EBeliefNavigationPublicationStatus::ByteCapacity
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready && Publisher.TryPublish(A, Key) == EBeliefNavigationPublicationStatus::Closed
		&& Runtime.Prepare(Config) == ERuntimeStatus::Busy);
	Publisher = FBeliefNavigationPublisher{}; REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready);
	Beliefs::FBeliefNavLocation Location; REQUIRE(A->Project({0, 0, 0}, 1, Location) == Beliefs::EBeliefNavigationStatus::Available);
	std::thread Release([Lease = std::move(A)]() mutable { Lease.reset(); }); Release.join();
	for (unsigned Case = 0; Case < 3; ++Case)
	{
		auto Limited = Config; Limited.BeliefNavigation.MaxRetainedBytes = 2 * 1024 * 1024;
		if (Case == 0) { Limited.BeliefNavigation.SnapshotLimits.MaxCells = 1; }
		if (Case == 1) { Limited.BeliefNavigation.SnapshotLimits.MaxCanonicalBytes = Duplicate->GetCanonicalBytes().size() - 1; }
		if (Case == 2) { Limited.BeliefNavigation.SnapshotLimits.MaxColdPeakBytes = Duplicate->GetRetainedBytes() + Duplicate->GetStats().ColdScratchBytes - 1; }
		FRuntimeInstance LimitedRuntime; FRuntimeOwner LimitedOwner; FBeliefNavigationPublisher LimitedPublisher;
		REQUIRE(LimitedRuntime.Prepare(Limited) == ERuntimeStatus::Ready && LimitedRuntime.Start(LimitedOwner) == ERuntimeStatus::Ready
			&& LimitedRuntime.AcquireBeliefNavigationPublisher(LimitedOwner, LimitedPublisher) == ERuntimeStatus::Ready
			&& LimitedPublisher.TryPublish(Duplicate, Key) == EBeliefNavigationPublicationStatus::ByteCapacity);
	}
	return true;
}
bool CognitionFaults()
{
	auto Config = CognitionConfig(); Config.BeliefNavigation.bEnabled = true; std::uint64_t Sites = 0;
	{
		FRuntimeInstance Runtime; const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready); Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	}
	REQUIRE(Sites);
	for (std::uint64_t Index = 0; Index < Sites; ++Index)
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeObservation Before, After;
		REQUIRE(Runtime.Prepare({}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready
			&& Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::AllocationFailure && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	}
	return true;
}
struct FCognitionRecordedFrame
{
	std::array<std::array<std::byte, 65536>, 4> Perception;
	std::array<std::byte, 262144> Beliefs;
	std::array<FStagePublication, 5> Publications;
	std::span<std::byte> Buffer(std::size_t Index) noexcept { return Index == 4 ? std::span<std::byte>{Beliefs} : std::span<std::byte>{Perception[Index]}; }
	std::span<const std::byte> Bytes(std::size_t Index) const noexcept { return Index == 4 ? std::span<const std::byte>{Beliefs}.first(Publications[Index].ByteCount) : std::span<const std::byte>{Perception[Index]}.first(Publications[Index].ByteCount); }
};
class FCognitionRecorder final : public IRuntimeStage
{
public:
	std::array<FCognitionRecordedFrame, 14> Frames;
	std::size_t Count = 0;
	std::uint64_t RetainedBytes() const noexcept override { return RuntimeSupport::SharedAllocationSize<FCognitionRecorder>(); }
	void ResetForInstance() noexcept override { Count = 0; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Count == Frames.size()) { return ERuntimeStatus::CapacityExceeded; }
		const std::array<std::uint64_t, 5> Stages{StimulusStageId, HearingStageId, VisionStageId, AttentionStageId, BeliefsStageId};
		for (std::size_t Index = 0; Index < Stages.size(); ++Index)
		{
			FStageReadView Read; auto Buffer = Frames[Count].Buffer(Index);
			if (Context.Read(Stages[Index], Read) != ERuntimeStatus::Ready || Read.Publication.Tick != Context.Tick() || Read.Bytes.size() > Buffer.size()) { return ERuntimeStatus::InvalidTransition; }
			Frames[Count].Publications[Index] = Read.Publication; std::copy(Read.Bytes.begin(), Read.Bytes.end(), Buffer.begin());
		}
		++Count; return ERuntimeStatus::Ready;
	}
};
struct FCognitionRecordedInput
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, 4096> Request, Reply;
	std::array<std::byte, 65536> Input, Snapshot;
	FAdmissionTraceBuffers Buffers() noexcept { return {Request, Input, Reply, Snapshot}; }
	FAdmissionReplayRecord View() const noexcept { return {Record, std::span{Request}.first(Record.RequestBytes), std::span{Input}.first(Record.InputSnapshotBytes), std::span{Reply}.first(Record.ReplyBytes), std::span{Snapshot}.first(Record.ReplySnapshotBytes)}; }
};
struct FCognitionReplayCapture
{
	FPerceptionReplaySetup Setup;
	RuntimeSupport::TShared<FCognitionRecorder> Expected;
	std::array<FCognitionRecordedInput, 48> Trace;
	std::array<FAdmissionReplayRecord, 48> Inputs;
	std::array<FAdmissionControlRecord, 8> Controls;
	std::array<FVisionReplayDispatch, 8> Dispatches;
	std::array<std::array<std::byte, 32768>, 8> DispatchBytes;
	std::array<FPerceptionReplayNavigation, 3> Navigation;
	std::array<std::array<std::byte, 65536>, 3> NavigationBytes;
	std::array<FBeliefNavigationVisibility, 5> Visibility;
	std::size_t InputCount = 0, ControlCount = 0, VisibilityCount = 0;
};
struct FCognitionDecodeStorage
{
	std::array<FRuntimeBeliefAudience, 2> Audiences;
	std::array<FRuntimeBeliefTrackRecord, 32> Tracks;
	std::array<Beliefs::FBeliefMode, 1024> Modes;
	std::array<Beliefs::FBeliefReappearance, 1024> Reappearances;
	std::array<FRuntimeBeliefTransition, 128> Transitions;
};
bool CognitionVisionFence()
{
	auto Config = CognitionConfig(); Config.Stimulus.bEnabled = Config.Hearing.bEnabled = false; Config.Vision.bEnabled = true;
	Config.Vision.Profile.Limits = {1, 1, 1, 4, 8, 0, 2, 1, 1024 * 1024}; Config.Vision.Profile.NearCandidates = Config.Vision.Profile.FarCandidates = 1;
	Config.Vision.Profile.PointWeights.fill(0); Config.Vision.Profile.PointWeights[0] = 1; Config.Vision.Profile.MinimumHoldUs = 0;
	Config.Vision.Profile.Hysteresis = 0; Config.Vision.Profile.Thresholds = {0, .001, .002, .003, .004};
	Config.Vision.Profile.UnseenRefreshUs = Config.Vision.Profile.EngagedRefreshUs = Config.Vision.Profile.NoticedRefreshUs = Config.Vision.Profile.IdentifiedRefreshUs = 1;
	FRuntimeInstance Runtime; FRuntimeOwner Owner; FCognitionPort Client; FCognitionSolidProvider Solid;
	auto Decode = RuntimeSupport::TryMakeUnique<FCognitionDecodeStorage>(); REQUIRE(Decode);
	REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Client.Prepare(Runtime, Owner, 10) && Solid.Prepare(Runtime, Owner));
	Vision::FVisionCandidateRef Candidate{{2, 1}, 0, Vision::EVisionPrefilter::Unknown}; Vision::FVisionObserver Observer;
	Observer.Entity = {1, 1}; Observer.Audience = 77; Observer.Nearby = std::span{&Candidate, 1}; Vision::FVisionTarget Target;
	Target.Entity = Candidate.Expected; Target.Points[0] = {5, 0, 0};
	FRuntimeAudienceKey Audience; std::uint64_t Domain = 0;
	std::array<std::byte, 262144> Bytes; std::array<Vision::FVisionObservation, 1> Observations; std::array<Vision::FVisionTransition, 10> Transitions;
	for (std::uint64_t Tick = 1; Tick <= 9; ++Tick)
	{
		if (Tick == 1 || Tick == 6)
		{
			FVisionCommandView Input; Input.Kind = EVisionCommand::SubmitFrame; Input.Frame.Sequence = Input.Frame.SampleTick = Tick;
			Input.Frame.SolidProvider = 20; Input.Frame.Observers = std::span{&Observer, 1}; Input.Frame.Targets = std::span{&Target, 1};
			REQUIRE(Client.Send(Input, Tick));
		}
		if (Tick == 3)
		{
			FRuntimeAttentionCommand Remove; Remove.Kind = ERuntimeAttentionCommand::RemoveAudience; Remove.Audience = Audience; REQUIRE(Client.Send(Remove, Tick));
		}
		if (Tick == 1 || Tick == 3) { REQUIRE(Client.Send(CognitionRegister({}, 77, Tick), Tick)); }
		REQUIRE(CognitionStep(Runtime, Owner));
		for (unsigned Index = 0; Index < 3; ++Index)
		{
			const auto Received = Client.Replies.TryReceive(Client.Reply); if (Received == ETransportStatus::Empty) { break; }
			REQUIRE(Received == ETransportStatus::Success && Client.Reply.Completion.Outcome == ERequestOutcome::Completed);
			FVisionCommandReply V; FRuntimeAttentionReply A;
			if (DecodeVisionReply(Client.Reply.GetPayload(), V) == ERuntimeStatus::Ready) { REQUIRE(V.Disposition == EVisionDisposition::Ready); }
			else
			{
				REQUIRE(DecodeAttentionReply(Client.Reply.GetPayload(), A) == ERuntimeStatus::Ready && A.Disposition == ECognitionDisposition::Ready);
				if (A.Kind == ERuntimeAttentionCommand::RegisterAudience) { Audience = A.Audience; REQUIRE(Audience.Incarnation == (Tick == 1 ? 1 : 2)); }
			}
		}
		FStagePublication Publication; FRuntimeVisionOutputView VisionFrame;
		REQUIRE(Runtime.CopyStagePublication(Owner, VisionStageId, Bytes, Publication) == ERuntimeStatus::Ready && Publication.Tick == Tick
			&& DecodeVisionOutput(std::span{Bytes}.first(Publication.ByteCount), {Observations, Transitions}, VisionFrame) == ERuntimeStatus::Ready
			&& VisionFrame.Tick == Tick && VisionFrame.FrameSequence == (Tick < 6 ? 1 : 6) && VisionFrame.Owner == FAgentSourceKey{10, 1, 10});
		if (Tick == 1) { Domain = VisionFrame.DomainIncarnation; REQUIRE(Domain != 0); }
		REQUIRE(VisionFrame.DomainIncarnation == Domain);
		FRuntimeBeliefsFrame BeliefsFrame;
		REQUIRE(Runtime.CopyStagePublication(Owner, BeliefsStageId, Bytes, Publication) == ERuntimeStatus::Ready && Publication.Tick == Tick
			&& DecodeBeliefsFrame(std::span{Bytes}.first(Publication.ByteCount), {Decode->Audiences, Decode->Tracks, Decode->Modes, Decode->Reappearances, Decode->Transitions}, BeliefsFrame) == ERuntimeStatus::Ready
			&& BeliefsFrame.Audiences.size() == 1 && BeliefsFrame.Audiences[0].Key == Audience);
		if (Tick < 6) { REQUIRE(BeliefsFrame.Tracks.empty()); }
		if (Tick == 9) { REQUIRE(!BeliefsFrame.Tracks.empty() && BeliefsFrame.Tracks[0].Audience == Audience); }
		if (Tick >= 3) { REQUIRE(Solid.Pump() && Solid.Drain()); }
	}
	REQUIRE(Solid.Dispatches == 2 && Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
bool CognitionCombinedReplay()
{
	auto Capture = RuntimeSupport::TryMakeUnique<FCognitionReplayCapture>(); auto Decode = RuntimeSupport::TryMakeUnique<FCognitionDecodeStorage>();
	REQUIRE(Capture && Decode); auto Config = CognitionConfig(); Config.MaxStages = 6; Config.MaxStageDependencies = 12; Config.StageBudget = 1;
	Config.Admission.MaxStreams = 4; Config.BeliefNavigation.bEnabled = true; Config.Vision.bEnabled = true;
	Config.Vision.Profile.Limits = {1, 1, 1, 4, 8, 0, 2, 1, 1024 * 1024}; Config.Vision.Profile.NearCandidates = 1; Config.Vision.Profile.FarCandidates = 1;
	Config.Vision.Profile.PointWeights.fill(0); Config.Vision.Profile.PointWeights[0] = 1; Config.Vision.Profile.MinimumHoldUs = 0;
	Config.Vision.Profile.Hysteresis = 0; Config.Vision.Profile.Thresholds = {0, .001, .002, .003, .004};
	Config.Vision.Profile.UnseenRefreshUs = 1; Config.Vision.Profile.EngagedRefreshUs = 1; Config.Vision.Profile.NoticedRefreshUs = 1; Config.Vision.Profile.IdentifiedRefreshUs = 1;
	Config.Vision.MaxDispatchRecords = 16; Config.Vision.MaxDispatchBytes = 65536;
	const std::array<FStageEdge, 5> Edges{{{StimulusStageId, 99, EStageVisibility::SameTick}, {HearingStageId, 99, EStageVisibility::SameTick},
		{VisionStageId, 99, EStageVisibility::SameTick}, {AttentionStageId, 99, EStageVisibility::SameTick}, {BeliefsStageId, 99, EStageVisibility::SameTick}}};
	{
		auto Recorder = RuntimeSupport::TryMakeShared<FCognitionRecorder>(); REQUIRE(Recorder);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Recorder};
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FCognitionPort Receiver, Emitter, Replacement; FCognitionSolidProvider Solid;
		REQUIRE(Runtime.Prepare(Config, std::span{&Registration, 1}, Edges) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& Receiver.Prepare(Runtime, Owner, 10) && Emitter.Prepare(Runtime, Owner, 11) && Replacement.Prepare(Runtime, Owner, 12) && Solid.Prepare(Runtime, Owner));
		FBeliefNavigationPublisher Publisher; std::array<Beliefs::FBeliefNavigationLease, 3> Navigation;
		REQUIRE(Runtime.AcquireBeliefNavigationPublisher(Owner, Publisher) == ERuntimeStatus::Ready);
		for (std::size_t Index = 0; Index < 3; ++Index) { REQUIRE(CognitionNavigationLease(Index == 2 ? 99 : 1, Index + 1, Navigation[Index])); }
		Beliefs::FBeliefNavigationKey Published;
		REQUIRE(Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready && Publisher.TryPublish(Navigation[0], Published) == EBeliefNavigationPublicationStatus::Ready);
		FHearingListenerKey Listener; FRuntimeAudienceKey Audience, OtherAudience, NewAudience;
		Vision::FVisionCandidateRef Candidate{{2, 1}, 0, Vision::EVisionPrefilter::Unknown}; Vision::FVisionObserver Observer;
		Observer.Entity = {1, 1}; Observer.Audience = 77; Observer.Nearby = std::span{&Candidate, 1}; Vision::FVisionTarget Target; Target.Entity = Candidate.Expected; Target.Points[0] = {5, 0, 0};
		std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t Written = 0; REQUIRE(EncodeHearingAcousticPayload({2, 120}, Acoustic, Written) == ERuntimeStatus::Ready);
		bool Cancelled = false, Committed = false, NoNavigation = false;
		const auto Drain = [&](FCognitionPort& Port, FRuntimeAudienceKey& Registered)
		{
			for (unsigned Index = 0; Index < 8; ++Index)
			{
				const auto Status = Port.Replies.TryReceive(Port.Reply); if (Status == ETransportStatus::Empty) { return true; }
				if (Status != ETransportStatus::Success || Port.Reply.Completion.Outcome != ERequestOutcome::Completed) { return false; }
				FHearingCommandReply H; FStimulusCommandReply S; FRuntimeAttentionReply A; FRuntimeBeliefsReply B; FVisionCommandReply V;
				if (DecodeHearingReply(Port.Reply.GetPayload(), H) == ERuntimeStatus::Ready) { if (H.Disposition != EHearingDisposition::Ready) { return false; } if (H.Kind == EHearingCommand::RegisterListener) { Listener = H.Listener; } }
				else if (DecodeStimulusReply(Port.Reply.GetPayload(), S) == ERuntimeStatus::Ready) { if (S.Disposition != EStimulusDisposition::Selected) { return false; } }
				else if (DecodeAttentionReply(Port.Reply.GetPayload(), A) == ERuntimeStatus::Ready)
				{
					if (A.Kind == ERuntimeAttentionCommand::RegisterAudience) { if (A.Disposition != ECognitionDisposition::Ready) { return false; } Registered = A.Audience; }
					else if (A.Kind == ERuntimeAttentionCommand::CancelCue) { if (A.Disposition != ECognitionDisposition::Cancelled) { return false; } Cancelled = true; }
					else if (A.Kind == ERuntimeAttentionCommand::ReadCue)
					{
						if (A.Cue.AcousticCategory != 2 || A.Cue.Sound.Source != FAgentSourceKey{11, 1, 11}) { return false; }
						if (A.Cue.Key.Ordinal == 2 && A.Tick == 11) { if (!A.Cue.bCommitted || !A.Cue.bHasCognitive || A.Disposition != ECognitionDisposition::Ready || A.Cue.ReceptionUs != 100000 || A.Cue.SampleUs != 85714) { return false; } Committed = true; }
						else if (A.Disposition != ECognitionDisposition::Pending) { return false; }
					}
				}
				else if (DecodeBeliefsReply(Port.Reply.GetPayload(), B) == ERuntimeStatus::Ready)
				{
					if (B.Disposition != ECognitionDisposition::Ready) { return false; }
					if (B.Kind == ERuntimeBeliefsCommand::ReadAudience && B.Tick == 14) { if (B.State.Navigation.Id || B.State.LastStatus != Beliefs::EBeliefStatus::Ok || !B.State.Counters.TrackHighWater) { return false; } NoNavigation = true; }
				}
				else if (DecodeVisionReply(Port.Reply.GetPayload(), V) != ERuntimeStatus::Ready || V.Disposition != EVisionDisposition::Ready) { return false; }
			}
			return false;
		};
		for (std::uint64_t Tick = 1; Tick <= 14; ++Tick)
		{
			if (Tick == 1) { REQUIRE(Receiver.Send(CognitionListener(), Tick)); }
			if (Tick == 2) { REQUIRE(Receiver.Send(CognitionRegister(Listener), Tick) && Emitter.Send(CognitionRegister({}, 88), Tick)); }
			if (Tick == 2 || Tick == 4 || Tick == 7)
			{
				FVisionCommandView Vision; Vision.Kind = EVisionCommand::SubmitFrame; Vision.Frame.Sequence = Tick; Vision.Frame.SampleTick = Tick;
				Vision.Frame.SolidProvider = 20; Vision.Frame.Observers = std::span{&Observer, 1}; Vision.Frame.Targets = std::span{&Target, 1}; REQUIRE(Receiver.Send(Vision, Tick));
			}
			if (Tick == 3 || Tick == 4 || Tick == 6 || Tick == 7)
			{
				auto Update = CognitionListener(); Update.Kind = EHearingCommand::UpdateListener; Update.ListenerIncarnation = Listener.Incarnation;
				Update.Sample.Tick = Tick; Update.Sample.Revision = Tick; Update.Sample.Reception.SampleTimeUs = Tick * 1000000 / 70; REQUIRE(Receiver.Send(Update, Tick));
			}
			if (Tick == 3 || Tick == 6)
			{
				FStimulusCommandView Emit; Emit.Kind = EStimulusCommand::Emit; Emit.Event.Emitter = 5; Emit.Event.Generation = 1; Emit.Event.Sequence = Tick == 3 ? 1 : 2;
				Emit.Event.EmissionTick = Tick; Emit.Event.Category = 7; Emit.Event.Position = {1, 0, 0}; Emit.Event.Strength = 1; Emit.Event.Payload = std::span{Acoustic}.first(Written); REQUIRE(Emitter.Send(Emit, Tick));
			}
			if (Tick == 4 || Tick == 5 || Tick == 7 || Tick == 11)
			{
				FRuntimeAttentionCommand Cue; Cue.Kind = Tick == 5 ? ERuntimeAttentionCommand::CancelCue : ERuntimeAttentionCommand::ReadCue;
				Cue.Audience = Audience; Cue.Cue = {Audience, Tick <= 5 ? 1ULL : 2ULL}; REQUIRE(Receiver.Send(Cue, Tick));
			}
			if (Tick == 5 || Tick == 6 || Tick == 13)
			{
				if (Tick == 6) { REQUIRE(Publisher.TryPublish(Navigation[1], Published) == EBeliefNavigationPublicationStatus::Ready); }
				FRuntimeBeliefsCommand Select; Select.Kind = ERuntimeBeliefsCommand::SelectNavigation; Select.Audience = Audience;
				if (Tick != 13) { Select.Navigation = Navigation[Tick == 5 ? 0 : 1]->GetKey(); } REQUIRE(Receiver.Send(Select, Tick));
			}
			if (Tick == 11) { Emitter.Producer.RequestClose(); }
			if (Tick == 12) { REQUIRE(Replacement.Send(CognitionRegister({}, 99, Tick), Tick)); }
			if (Tick == 14) { FRuntimeBeliefsCommand Read; Read.Kind = ERuntimeBeliefsCommand::ReadAudience; Read.Audience = Audience; REQUIRE(Receiver.Send(Read, Tick)); }
			const bool Stepped = CognitionStep(Runtime, Owner);
			const bool ReceiverDrained = Stepped && Drain(Receiver, Audience);
			const bool EmitterDrained = ReceiverDrained && (Tick >= 11 || Drain(Emitter, OtherAudience));
			const bool ReplacementDrained = EmitterDrained && Drain(Replacement, NewAudience);
			const bool ProviderPumped = ReplacementDrained && Solid.Pump() && Solid.Drain();
			if (!ProviderPumped)
			{
				std::fprintf(stderr, "Combined tick=%llu step=%u receiver=%u emitter=%u replacement=%u provider=%u\n", static_cast<unsigned long long>(Tick), unsigned(Stepped), unsigned(ReceiverDrained), unsigned(EmitterDrained), unsigned(ReplacementDrained), unsigned(ProviderPumped));
			}
			REQUIRE(ProviderPumped);
			if (Tick == 4)
			{
				FRuntimeBeliefsFrame Frame; const auto Bytes = Recorder->Frames[3].Bytes(4);
				REQUIRE(DecodeBeliefsFrame(Bytes, {Decode->Audiences, Decode->Tracks, Decode->Modes, Decode->Reappearances, Decode->Transitions}, Frame) == ERuntimeStatus::Ready && Frame.Tracks.empty());
			}
		}
		REQUIRE(Cancelled && Committed && NoNavigation && OtherAudience.Incarnation == 2 && NewAudience.Incarnation == 3 && Solid.Dispatches == 3);
		REQUIRE(Publisher.TryPublish(Navigation[2], Published) == EBeliefNavigationPublicationStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready
			&& Runtime.ReadPerceptionReplaySetup(Owner, Capture->Setup) == ERuntimeStatus::Ready && Capture->Setup.NavigationManifestCount == 3);
		Capture->Expected = Recorder;
		for (const auto Id : {10u, 11u, 12u, 20u})
		{
			while (Capture->InputCount < Capture->Trace.size())
			{
				auto& Entry = Capture->Trace[Capture->InputCount]; const auto Status = Runtime.TryExtractAdmissionTrace(Owner, Id, Entry.Buffers(), Entry.Record);
				if (Status == ERuntimeStatus::Empty) { break; } REQUIRE(Status == ERuntimeStatus::Ready); Capture->Inputs[Capture->InputCount++] = Entry.View();
			}
		}
		while (Capture->ControlCount < Capture->Controls.size())
		{
			const auto Status = Runtime.TryExtractAdmissionControl(Owner, Capture->Controls[Capture->ControlCount]); if (Status == ERuntimeStatus::Empty) { break; }
			REQUIRE(Status == ERuntimeStatus::Ready); ++Capture->ControlCount;
		}
		for (std::uint32_t Index = 0; Index < Capture->Setup.VisionDispatchCount; ++Index)
		{
			std::size_t Count = 0; REQUIRE(Runtime.CopyPerceptionVisionDispatch(Owner, Index, Capture->DispatchBytes[Index], Capture->Dispatches[Index].Record, Count) == ERuntimeStatus::Ready);
			Capture->Dispatches[Index].Bytes = std::span{Capture->DispatchBytes[Index]}.first(Count);
		}
		for (std::uint32_t Index = 0; Index < 3; ++Index)
		{
			std::size_t Count = 0; REQUIRE(Runtime.CopyPerceptionNavigationRevision(Owner, Index, Capture->NavigationBytes[Index], Capture->Navigation[Index].Key, Count) == ERuntimeStatus::Ready);
			Capture->Navigation[Index].Bytes = std::span{Capture->NavigationBytes[Index]}.first(Count);
		}
		REQUIRE(Runtime.CopyPerceptionNavigationVisibility(Owner, Capture->Visibility, Capture->VisibilityCount) == ERuntimeStatus::Ready
			&& Capture->VisibilityCount == 2 && Capture->Visibility[0] == FBeliefNavigationVisibility{1, 1} && Capture->Visibility[1] == FBeliefNavigationVisibility{6, 2});
	}
	const auto PrepareReplay = [&](FRuntimeInstance& Runtime, FRuntimeOwner Owner, const FPerceptionReplaySetup& Setup,
		std::span<const FPerceptionReplayNavigation> Navigation, std::span<const FBeliefNavigationVisibility> Visibility)
	{
		return Runtime.PreparePerceptionReplay(Owner, Setup, std::span{Capture->Inputs}.first(Capture->InputCount),
			std::span{Capture->Controls}.first(Capture->ControlCount), {}, {}, std::span{Capture->Dispatches}.first(Capture->Setup.VisionDispatchCount), Navigation, Visibility);
	};
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeObservation Before, After;
		REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready && Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		for (unsigned Case = 0; Case < 8; ++Case)
		{
			auto Setup = Capture->Setup; auto Navigation = Capture->Navigation; auto Visibility = Capture->Visibility;
			switch (Case)
			{
				case 0: Setup.Cognition.NextAudience = 0; break;
				case 1: Setup.Cognition.NextCue = UINT64_MAX; break;
				case 2: Setup.Cognition.NextVisionEvidence = 0; break;
				case 3: ++Setup.NavigationManifestCount; break;
				case 4: Navigation[1].Key.Revision = Navigation[0].Key.Revision; break;
				case 5: Navigation[2].Key.Id = 0; break;
				case 6: Visibility[1].PublishedPrefix = 4; break;
				case 7: Visibility[1].Tick = Visibility[0].Tick; break;
			}
			const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			REQUIRE(PrepareReplay(Runtime, Owner, Setup, Navigation, std::span{Visibility}.first(Capture->VisibilityCount)) == ERuntimeStatus::InvalidReplay
				&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
		}
		REQUIRE(CognitionStep(Runtime, Owner) && Runtime.Stop() == ERuntimeStatus::Ready);
	}
	std::uint64_t ReplaySites = 0;
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(PrepareReplay(Runtime, Owner, Capture->Setup, Capture->Navigation, std::span{Capture->Visibility}.first(Capture->VisibilityCount)) == ERuntimeStatus::Ready);
		ReplaySites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	}
	REQUIRE(ReplaySites);
	for (std::uint64_t Index = 0; Index < ReplaySites; ++Index)
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeObservation Before, After;
		REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready && Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		{
			RuntimeSupport::FAllocationFailureScope Failure(Index);
			REQUIRE(PrepareReplay(Runtime, Owner, Capture->Setup, Capture->Navigation, std::span{Capture->Visibility}.first(Capture->VisibilityCount)) == ERuntimeStatus::AllocationFailure
				&& Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
		}
		REQUIRE(CognitionStep(Runtime, Owner) && Runtime.Stop() == ERuntimeStatus::Ready);
	}
	std::printf("Combined perception replay cold sites=%llu\n", static_cast<unsigned long long>(ReplaySites));
	for (bool Native : {false, true})
	{
		auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); auto Recorder = RuntimeSupport::TryMakeShared<FCognitionRecorder>(); REQUIRE(Runtime && Recorder);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Recorder}; FRuntimeOwner Owner;
		REQUIRE(Runtime->Prepare(Config, std::span{&Registration, 1}, Edges) == ERuntimeStatus::Ready && Runtime->Start(Owner) == ERuntimeStatus::Ready
			&& Runtime->PreparePerceptionReplay(Owner, Capture->Setup, std::span{Capture->Inputs}.first(Capture->InputCount), std::span{Capture->Controls}.first(Capture->ControlCount), {}, {},
				std::span{Capture->Dispatches}.first(Capture->Setup.VisionDispatchCount), Capture->Navigation, std::span{Capture->Visibility}.first(Capture->VisibilityCount)) == ERuntimeStatus::Ready);
		if (Native)
		{
			FRuntimeWorker Worker; REQUIRE(Runtime->Pause(Owner) == ERuntimeStatus::Ready && Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready && Worker.Join() == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation Observation; REQUIRE(Worker.TryObserve(Observation) == ERuntimeWorkerStatus::Ready && Observation.Status == ERuntimeWorkerStatus::Ready
				&& Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Runtime.Admission.ReplayMismatches == 0);
		}
		else { for (unsigned Tick = 0; Tick < 14; ++Tick) { REQUIRE(CognitionStep(*Runtime, Owner)); } }
		REQUIRE(Recorder->Count == 14);
		for (std::size_t Tick = 0; Tick < 14; ++Tick)
		{
			for (std::size_t Stage = 0; Stage < 5; ++Stage) { REQUIRE(Recorder->Frames[Tick].Publications[Stage] == Capture->Expected->Frames[Tick].Publications[Stage]
				&& std::ranges::equal(Recorder->Frames[Tick].Bytes(Stage), Capture->Expected->Frames[Tick].Bytes(Stage))); }
		}
	}
	return true;
}
bool CognitionAudio()
{
	const auto Config = CognitionConfig(); FRuntimeInstance Runtime; FRuntimeOwner Owner; FCognitionPort Receiver, Emitter;
	REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
		&& Receiver.Prepare(Runtime, Owner, 10) && Emitter.Prepare(Runtime, Owner, 11));
	FHearingCommandReply Listener;
	REQUIRE(Receiver.Send(CognitionListener(), 1) && CognitionStep(Runtime, Owner) && Receiver.Receive(Listener) && Listener.Disposition == EHearingDisposition::Ready);
	FRuntimeAttentionReply Attention;
	REQUIRE(Receiver.Send(CognitionRegister(Listener.Listener), 2) && CognitionStep(Runtime, Owner) && Receiver.Receive(Attention)
		&& Attention.Disposition == ECognitionDisposition::Ready);
	const auto Audience = Attention.Audience;
	REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	const auto HotAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	RuntimeSupport::FAllocationFailureScope NoHotAllocation(0);
	AITransport::Tests::AllocationProbe::Begin();
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t Written = 0;
	REQUIRE(EncodeHearingAcousticPayload({2, 120}, Acoustic, Written) == ERuntimeStatus::Ready);
	for (std::uint64_t Ordinal = 1; Ordinal <= 2; ++Ordinal)
	{
		const auto Tick = Ordinal == 1 ? 3ULL : 6ULL;
		FStimulusCommandView Emit; Emit.Kind = EStimulusCommand::Emit; Emit.Event.Emitter = 5; Emit.Event.Generation = 1;
		Emit.Event.Sequence = Ordinal; Emit.Event.EmissionTick = Tick; Emit.Event.Category = 7; Emit.Event.Strength = 1;
		Emit.Event.Position = {1, 0, 0}; Emit.Event.Payload = std::span{Acoustic}.first(Written);
		auto Update = CognitionListener(); Update.Kind = EHearingCommand::UpdateListener; Update.ListenerIncarnation = Listener.Listener.Incarnation;
		Update.Sample.Tick = Tick; Update.Sample.Revision = Tick; Update.Sample.Reception.SampleTimeUs = Tick * 1000000 / 70;
		FRuntimeAttentionCommand Read; Read.Kind = ERuntimeAttentionCommand::ReadCue; Read.Audience = Audience; Read.Cue = {Audience, Ordinal};
		FStimulusCommandReply Emitted; FHearingCommandReply Updated;
		REQUIRE(Emitter.Send(Emit, Tick) && Receiver.Send(Update, Tick) && CognitionStep(Runtime, Owner)
			&& Emitter.Receive(Emitted) && Emitted.Disposition == EStimulusDisposition::Selected
			&& Receiver.Receive(Updated) && Updated.Disposition == EHearingDisposition::Ready);
		Update.Sample.Tick = Tick + 1; Update.Sample.Revision = Tick + 1; Update.Sample.Reception.SampleTimeUs = (Tick + 1) * 1000000 / 70;
		REQUIRE(Receiver.Send(Update, Tick + 1) && Receiver.Send(Read, Tick + 1) && CognitionStep(Runtime, Owner)
			&& Receiver.Receive(Updated) && Updated.Disposition == EHearingDisposition::Ready && Receiver.Receive(Attention)
			&& Attention.Disposition == ECognitionDisposition::Pending && Attention.Cue.AcousticCategory == 2
			&& Attention.Cue.Sound.Source == FAgentSourceKey{11, 1, 11} && !Attention.Cue.bCommitted);
		if (Ordinal == 1)
		{
			auto Cancel = Read; Cancel.Kind = ERuntimeAttentionCommand::CancelCue;
			REQUIRE(Receiver.Send(Cancel, 5) && CognitionStep(Runtime, Owner) && Receiver.Receive(Attention) && Attention.Disposition == ECognitionDisposition::Cancelled);
		}
	}
	REQUIRE(CognitionStep(Runtime, Owner, 2));
	FRuntimeBeliefsCommand ReadAudience; ReadAudience.Kind = ERuntimeBeliefsCommand::ReadAudience; ReadAudience.Audience = Audience;
	FRuntimeBeliefsReply Beliefs; FHearingCommandView ReadSound; ReadSound.Kind = EHearingCommand::ReadResult; ReadSound.ResultOrdinal = 2;
	FHearingCommandReply Sound;
	REQUIRE(Receiver.Send(ReadSound, 10) && Receiver.Send(ReadAudience, 10) && CognitionStep(Runtime, Owner) && Receiver.Receive(Sound) && Receiver.Receive(Beliefs));
	REQUIRE(Sound.Result.ReceptionSampleUs == 100000 && Sound.Result.Localization && Sound.Result.Localization->SampleUs == 85714);
	REQUIRE(Beliefs.Disposition == ECognitionDisposition::Ready && Beliefs.State.LastStatus == Nexus::Beliefs::EBeliefStatus::Ok
		&& Beliefs.State.Counters.TrackHighWater > 0);
	FRuntimeAttentionCommand Read; Read.Kind = ERuntimeAttentionCommand::ReadCue; Read.Audience = Audience; Read.Cue = {Audience, 2};
	REQUIRE(Receiver.Send(Read, 11) && CognitionStep(Runtime, Owner) && Receiver.Receive(Attention) && Attention.Disposition == ECognitionDisposition::Ready
		&& Attention.Cue.bCommitted && Attention.Cue.bHasCognitive && Attention.Cue.Cognitive.ReadyUs > Attention.Cue.ArrivalUs);
	Emitter.Producer.RequestClose();
	REQUIRE(CognitionStep(Runtime, Owner) && Receiver.Send(ReadAudience, 13) && CognitionStep(Runtime, Owner) && Receiver.Receive(Beliefs)
		&& Beliefs.Disposition == ECognitionDisposition::Ready && Beliefs.State.Counters.TrackHighWater > 0 && Runtime.Stop() == ERuntimeStatus::Ready);
	const auto HotAllocations = AITransport::Tests::AllocationProbe::End();
	REQUIRE(HotAllocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == HotAttempts);
	return true;
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; } const std::string_view Case = Argv[1];
	if (Case == "config") { return CognitionConfiguration() ? 0 : 1; }
	if (Case == "navigation") { return CognitionNavigation() ? 0 : 1; }
	if (Case == "faults") { return CognitionFaults() ? 0 : 1; }
	if (Case == "audio") { return CognitionAudio() ? 0 : 1; }
	if (Case == "replay") { return CognitionCombinedReplay() ? 0 : 1; }
	return 2;
}
