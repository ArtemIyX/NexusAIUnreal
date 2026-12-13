#include "RuntimeCognitionFixture.h"
#include "Attention/Attention.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Enums/AttentionStatus.h"
#include <cstdlib>
#include "AIRuntime/RuntimeBlackboardProtocol.h"
#include "AIRuntime/RuntimeUtilityProtocol.h"
#include "AIRuntime/RuntimeWorker.h"
#include "RuntimeInstanceState.h"
#include "../Utility/UtilityProfileFixture.h"
#include "../AITransport/TransportAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <optional>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
#define BP_REQUIRE(...)                                                                                                                    \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
inline constexpr std::size_t BlackboardPerceptionTicks = 14, BlackboardPerceptionStages = 6;
inline constexpr FAgentSourceKey BlackboardPerceptionSource{10, 1, 10};
struct FRuntimeAgentTestAccess
{
	static FInstanceState& Get(FRuntimeInstance& R) noexcept
	{
		return *R.State;
	}
};
ConditionVM::FConditionBundleLease PerceptionBundle(std::uint64_t Revision)
{
	using namespace Blackboard;
	using namespace ConditionVM;
	const std::array<FBlackboardKeyDefinition, 3> Fields{{{"Available", EBlackboardValueType::Bool, false, 1},
														  {"Confidence", EBlackboardValueType::Float32, 0.0F, 1},
														  {"TrackState", EBlackboardValueType::Int32, std::int32_t{0}, 1}}};
	FBlackboardLayout L;
	if (L.Prepare({EBlackboardKind::Agent, Fields}).Error != EBlackboardLayoutError::None)
	{
		return {};
	}
	const auto Offset = L.FindKey("Available")->Offset;
	const std::array<std::uint8_t, 4> Code{0x10, std::uint8_t(Offset), std::uint8_t(Offset >> 8), 0x7f};
	const FConditionBundleProgramInput Program{
		1, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Code}), L.GetHash(), {}}};
	FConditionBundleLease Out;
	if (FConditionBundle::Prepare({{230, Revision}, Fields, {}, std::span{&Program, 1}}, {}, Out).Status != EConditionBundleStatus::Ready)
	{
		return {};
	}
	return Out;
}
Utility::FUtilityRuntimeProfileLease PerceptionProfile()
{
	Utility::Tests::FUtilityProfileFixture F;
	F.Settings.Id = 230;
	F.Options[0].Clauses[0].Comparison = Utility::EUtilityGateComparison::Equal;
	Utility::FUtilityRuntimeProfileLease Out;
	if (Utility::FUtilityRuntimeProfile::Cook(F.Definition(), Out))
	{
		return {};
	}
	return Out;
}
bool PerceptionNavigation(std::uint64_t Id, std::uint64_t Revision, Beliefs::FBeliefNavigationLease& Out, double Height)
{
	std::array<Beliefs::FBeliefNavigationCell, 2> Cells;
	Cells[0].State = Cells[1].State = Beliefs::EBeliefNavigationCellState::Walkable;
	Cells[0].PositionM = {0, 0, Height};
	Cells[1].PositionM = {1.5, 0, Height};
	Cells[0].Count = Cells[1].Count = 1;
	Cells[0].Neighbours[0] = 1;
	Cells[1].Neighbours[0] = 0;
	return Beliefs::FBeliefNavigationSnapshot::Prepare({{Id, Revision}, 2, 1, 0, 0, 1.5, Cells}, {}, Out) == Beliefs::EBeliefStatus::Ok;
}
bool PerceptionConfiguration(bool UtilityEnabled, const ConditionVM::FConditionBundleLease& Bundle,
							 const Utility::FUtilityRuntimeProfileLease& Profile, FRuntimeConfig& Out)
{
	FRuntimeConfig C;
	C.MaxAgents = 4;
	C.MaxStages = UtilityEnabled ? 7 : 6;
	C.StageBudget = 1;
	C.MaxStageDependencies = 16;
	C.MaxStageOutputBytes = 262144;
	C.MaxReservedBytes = 256ULL * 1024 * 1024;
	C.MaxCatchUpSteps = 1;
	C.Admission.MaxStreams = 2;
	C.Admission.MaxPendingPerStream = C.Admission.IntakePerStream = C.Admission.StageAdmissionsPerStream = 8;
	C.Admission.MaxSnapshotBytes = 65536;
	C.Admission.MaxSnapshotClonesPerRequest = 0;
	C.Admission.TraceRecordsPerStream = 64;
	C.Admission.MaxReplayRecords = 128;
	C.Stimulus.bEnabled = true;
	C.Stimulus.CategoryCount = 1;
	C.Stimulus.Categories[0] = {7, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
	C.Hearing.bEnabled = true;
	C.Hearing.CategoryCount = 1;
	C.Hearing.Categories[0] = {2, Hearing::EHearingBand::Low, 1000, 0, 0};
	C.Hearing.PathPolicy = EHearingPathPolicy::Flat;
	C.Attention.bEnabled = C.Beliefs.bEnabled = true;
	C.Attention.MaxSources = C.Beliefs.MaxSources = 2;
	C.Attention.MaxAudiences = C.Beliefs.MaxAudiences = 2;
	C.Attention.MaxAudiencesPerSource = C.Beliefs.MaxAudiencesPerSource = 1;
	C.Attention.InputPerAudience = C.Attention.RetainedCuesPerAudience = 8;
	C.Attention.ReflexPerAudience = C.Attention.CognitivePerAudience = 4;
	std::array<Attention::FAttentionCategory, 1> Categories;
	Categories[0].Id = 2;
	Attention::FAttentionProfile AP;
	AP.Categories = Categories;
	AP.ReflexLatency = {10000, 10000};
	AP.CognitiveLatency = {40000, 40000};
	BP_REQUIRE(Attention::FAttention::PrepareProfile(AP, C.Attention.Profile) == Attention::EAttentionStatus::Ok);
	C.BeliefNavigation.bEnabled = true;
	C.ConditionBundles.bEnabled = true;
	auto& B = C.Blackboard;
	B.bEnabled = true;
	B.MaxSources = 2;
	B.MaxBoards = 4;
	B.MaxBoardsPerSource = 2;
	B.MaxFields = B.MaxBatchWrites = 3;
	B.WritesPerSource = 8;
	B.WritesPerTick = 16;
	B.EvaluationsPerSource = 2;
	B.EvaluationsPerTick = 4;
	B.PendingEvaluationsPerSource = 4;
	B.InstructionsPerTick = 16;
	B.MaxOutputBytes = 4096;
	std::array<FRuntimeBlackboardBindingRow, 3> Rows;
	const auto& L = Bundle->GetAgentLayout();
	Rows[0].Field = L.FindKey("Available")->Id;
	Rows[0].Writer = 1;
	Rows[1].Field = L.FindKey("Confidence")->Id;
	Rows[1].Writer = 1;
	Rows[1].Type = Blackboard::EBlackboardValueType::Float32;
	Rows[1].Projection = ERuntimeBeliefBoardProjection::Confidence;
	Rows[2].Field = L.FindKey("TrackState")->Id;
	Rows[2].Writer = 1;
	Rows[2].Type = Blackboard::EBlackboardValueType::Int32;
	Rows[2].Projection = ERuntimeBeliefBoardProjection::TrackState;
	std::array<FRuntimeBlackboardBindingTemplate, 2> T;
	T[0].Source = BlackboardPerceptionSource;
	T[0].AgentId = T[0].BoardId = 1;
	T[0].AudienceId = 77;
	T[0].Bundle = Bundle->GetKey();
	T[0].Rows = Rows;
	auto UtilityRow = Rows[0];
	UtilityRow.UtilityFact = 14;
	UtilityRow.Writer = 0;
	T[1] = T[0];
	T[1].Kind = ERuntimeBlackboardBindingKind::UtilityFacts;
	T[1].AudienceId = 0;
	T[1].Rows = std::span{&UtilityRow, 1};
	T[1].UtilityProfileSchema = Profile->GetCooked().GetSchemaFingerprint();
	const auto Templates = std::span{T}.first(UtilityEnabled ? 2 : 1);
	const std::array Bundles{Bundle};
	const std::array Profiles{Profile};
	BP_REQUIRE(FRuntimeBlackboardBindings::Prepare({Templates, Bundles, Profiles}, {}, C.BlackboardBindings) ==
			   ERuntimeBlackboardBindingsStatus::Ready);
	C.Utility.bEnabled = UtilityEnabled;
	C.Utility.NearPeriodTicks = C.Utility.FarPeriodTicks = 1;
	C.Utility.HistoryPerAgent = 0;
	C.Utility.Capture.MaxCaptures = 0;
	C.Utility.Catalog.MaxRetainedProfileBytes = 1024 * 1024;
	Out = C;
	return true;
}
struct FBlackboardPerceptionFrame
{
	std::array<std::array<std::byte, 65536>, 5> Small{};
	std::array<std::byte, 262144> Beliefs{};
	std::array<FStagePublication, BlackboardPerceptionStages> Publications{};
	std::span<std::byte> Buffer(std::size_t I) noexcept
	{
		return I == 3 ? std::span<std::byte>{Beliefs} : std::span<std::byte>{Small[I < 3 ? I : I - 1]};
	}
	std::span<const std::byte> Bytes(std::size_t I) const noexcept
	{
		return I == 3 ? std::span<const std::byte>{Beliefs}.first(Publications[I].ByteCount)
					  : std::span<const std::byte>{Small[I < 3 ? I : I - 1]}.first(Publications[I].ByteCount);
	}
};
class FBlackboardPerceptionRecorder final : public IRuntimeStage
{
public:
	explicit FBlackboardPerceptionRecorder(bool WithUtility, bool Blocking = false) noexcept : bUtility(WithUtility), bBlocking(Blocking) {}
	std::array<FBlackboardPerceptionFrame, BlackboardPerceptionTicks> Frames{};
	std::atomic_uint64_t Published{0}, Permission{0};
	std::atomic_bool Aborted{false}, Failed{false};
	std::size_t Count = 0, Attempts = 0, NewCalls = 0;
	bool Calibrated = false;
	std::uint64_t RetainedBytes() const noexcept override
	{
		return sizeof(*this);
	}
	void ResetForInstance() noexcept override
	{
		Count = 0;
		Published.store(0);
		Permission.store(0);
		Aborted.store(false);
		Failed.store(false);
	}
	bool Wait(std::uint64_t Tick) noexcept
	{
		const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		while (Published.load(std::memory_order_acquire) < Tick && !Failed.load(std::memory_order_acquire))
		{
			if (std::chrono::steady_clock::now() >= Deadline)
			{
				return false;
			}
			std::this_thread::yield();
		}
		return !Failed.load(std::memory_order_acquire);
	}
	void Release(std::uint64_t Tick) noexcept
	{
		Permission.store(Tick, std::memory_order_release);
	}
	void ReleaseAll() noexcept
	{
		Aborted.store(true, std::memory_order_release);
	}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		if (Count == Frames.size())
		{
			Failed.store(true, std::memory_order_release);
			return ERuntimeStatus::CapacityExceeded;
		}
		const std::array<std::uint64_t, 6> Ids{StimulusStageId, HearingStageId,	   AttentionStageId,
											   BeliefsStageId,	BlackboardStageId, UtilityStageId};
		for (std::size_t I = 0; I < (bUtility ? 6u : 5u); ++I)
		{
			FStageReadView Read;
			auto Buffer = Frames[Count].Buffer(I);
			if (Context.Read(Ids[I], Read) != ERuntimeStatus::Ready || Read.Publication.Tick != Context.Tick() ||
				Read.Bytes.size() > Buffer.size())
			{
				Failed.store(true, std::memory_order_release);
				return ERuntimeStatus::InvalidTransition;
			}
			Frames[Count].Publications[I] = Read.Publication;
			std::copy(Read.Bytes.begin(), Read.Bytes.end(), Buffer.begin());
		}
		if (!NoAllocations)
		{
			Calibrated = AITransport::Tests::AllocationProbe::Calibrate();
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Calibration(0);
				auto* P = RuntimeSupport::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
				Calibrated &= !P && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before + 1;
				RuntimeSupport::FFallibleAllocation::Free(P, alignof(std::max_align_t));
			}
			NoAllocations.emplace(0);
			InitialAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			AITransport::Tests::AllocationProbe::Begin();
		}
		++Count;
		Published.store(Context.Tick(), std::memory_order_release);
		while (bBlocking && !Aborted.load(std::memory_order_acquire) && Permission.load(std::memory_order_acquire) < Context.Tick())
		{
			std::this_thread::yield();
		}
		return ERuntimeStatus::Ready;
	}
	ERuntimeStatus StopForInstance() noexcept override
	{
		if (NoAllocations)
		{
			NewCalls = AITransport::Tests::AllocationProbe::End();
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - InitialAttempts;
			NoAllocations.reset();
		}
		return ERuntimeStatus::Ready;
	}

private:
	bool bUtility = false, bBlocking = false;
	std::size_t InitialAttempts = 0;
	std::optional<RuntimeSupport::FAllocationFailureScope> NoAllocations;
};
struct FBlackboardPerceptionInput
{
	FAdmissionTraceRecord Record;
	std::array<std::byte, 4096> Request{}, Reply{};
	std::array<std::byte, 65536> Input{}, Snapshot{};
	FAdmissionTraceBuffers Buffers() noexcept
	{
		return {Request, Input, Reply, Snapshot};
	}
	FAdmissionReplayRecord View() const noexcept
	{
		return {Record, std::span{Request}.first(Record.RequestBytes), std::span{Input}.first(Record.InputSnapshotBytes),
				std::span{Reply}.first(Record.ReplyBytes), std::span{Snapshot}.first(Record.ReplySnapshotBytes)};
	}
};
struct FBlackboardPerceptionCapture
{
	FRuntimeConfig Config;
	FPerceptionReplaySetup Setup;
	RuntimeSupport::TShared<FBlackboardPerceptionRecorder> Recorder;
	std::array<FBlackboardPerceptionInput, 64> Trace{};
	std::array<FAdmissionReplayRecord, 64> Inputs{};
	std::array<FAdmissionControlRecord, 8> Controls{};
	std::array<FPerceptionReplayNavigation, 3> Navigation{};
	std::array<std::array<std::byte, 65536>, 3> NavigationBytes{};
	std::array<FBeliefNavigationVisibility, 4> NavigationVisibility{};
	std::array<FPerceptionReplayConditionBundle, 3> Bundles{};
	std::array<std::array<std::byte, 131072>, 3> BundleBytes{};
	std::array<FConditionBundleVisibility, 4> BundleVisibility{};
	std::size_t InputCount = 0, ControlCount = 0, NavigationVisibilityCount = 0, BundleVisibilityCount = 0;
};
bool PerceptionSend(FCognitionPort& Port, const FRuntimeBlackboardCommand& C, std::uint64_t Tick)
{
	std::array<std::byte, BlackboardCommandBytes> Bytes;
	std::size_t Written = 0;
	return EncodeBlackboardCommand(C, Bytes, Written) == ERuntimeStatus::Ready &&
		   Port.Send(BlackboardStageId, BlackboardCommandSchema, std::span{Bytes}.first(Written), Tick);
}
bool PerceptionUtilityRead(FCognitionPort& Port, std::uint64_t Tick)
{
	FUtilityCommandView C;
	C.Kind = EUtilityCommand::ReadObservation;
	C.LogicalId = 1;
	C.Incarnation = 2;
	std::array<std::byte, 4096> Bytes;
	FUtilityCommandSizes Sizes;
	return EncodeUtilityCommand(C, Bytes, {}, Sizes) == ERuntimeStatus::Ready &&
		   Port.Send(UtilityStageId, static_cast<std::uint32_t>(EUtilityWireSchema::Command), std::span{Bytes}.first(Sizes.PayloadBytes),
					 Tick);
}
bool PerceptionDrain(FCognitionPort& Port)
{
	for (unsigned I = 0; I < 16; ++I)
	{
		const auto Status = Port.Replies.TryReceive(Port.Reply);
		if (Status == AITransport::ETransportStatus::Empty || Status == AITransport::ETransportStatus::Closed)
		{
			return true;
		}
		if (Status != AITransport::ETransportStatus::Success || Port.Reply.Completion.Outcome != AITransport::ERequestOutcome::Completed)
		{
			return false;
		}
	}
	return false;
}
bool PerceptionScript(std::uint64_t Tick, bool UtilityEnabled, FCognitionPort& Receiver, FCognitionPort& Emitter,
					  const std::array<ConditionVM::FConditionBundleLease, 3>& Bundles, FConditionBundlePublisher& BundlePublisher,
					  const std::array<Beliefs::FBeliefNavigationLease, 3>& Navigation, FBeliefNavigationPublisher& NavigationPublisher)
{
	const FHearingListenerKey Listener{BlackboardPerceptionSource, 7, 1};
	const FRuntimeAudienceKey Audience{BlackboardPerceptionSource, 77, Tick >= 13 ? 2ULL : 1ULL};
	const FRuntimeBoardKey Board{{BlackboardPerceptionSource, 1, 2}, 1, 7};
	if (Tick == 1)
	{
		BP_REQUIRE(Receiver.Send(CognitionListener(), Tick));
		FRuntimeBlackboardCommand Bind;
		Bind.Kind = UtilityEnabled ? ERuntimeBlackboardCommand::BindBoard : ERuntimeBlackboardCommand::RegisterSubject;
		Bind.Subject = Board.Subject;
		if (!UtilityEnabled)
		{
			Bind.Subject.Incarnation = 0;
		}
		Bind.Board.Id = 1;
		Bind.Bundle = Bundles[0]->GetKey();
		BP_REQUIRE(PerceptionSend(Receiver, Bind, Tick));
	}
	if (Tick == 2 || Tick == 13)
	{
		BP_REQUIRE(Receiver.Send(CognitionRegister(Listener, 77, Tick), Tick));
	}
	if (Tick == 3 || Tick == 4 || Tick == 6 || Tick == 7)
	{
		auto Update = CognitionListener();
		Update.Kind = EHearingCommand::UpdateListener;
		Update.ListenerIncarnation = 1;
		Update.Sample.Tick = Tick;
		Update.Sample.Revision = Tick;
		Update.Sample.Reception.SampleTimeUs = Tick * 1000000 / 70;
		BP_REQUIRE(Receiver.Send(Update, Tick));
	}
	if (Tick == 3 || Tick == 6)
	{
		std::array<std::byte, HearingAcousticPayloadBytes> Acoustic;
		std::size_t Written = 0;
		BP_REQUIRE(EncodeHearingAcousticPayload({2, 120}, Acoustic, Written) == ERuntimeStatus::Ready);
		FStimulusCommandView Emit;
		Emit.Kind = EStimulusCommand::Emit;
		Emit.Event.Emitter = 5;
		Emit.Event.Generation = 1;
		Emit.Event.Sequence = Tick == 3 ? 1 : 2;
		Emit.Event.EmissionTick = Tick;
		Emit.Event.Category = 7;
		Emit.Event.Strength = 1;
		Emit.Event.Position = {1, 0, 0};
		Emit.Event.Payload = std::span{Acoustic}.first(Written);
		BP_REQUIRE(Emitter.Send(Emit, Tick));
	}
	if (Tick == 5)
	{
		FRuntimeAttentionCommand Cancel;
		Cancel.Kind = ERuntimeAttentionCommand::CancelCue;
		Cancel.Cue = {Audience, 1};
		BP_REQUIRE(Receiver.Send(Cancel, Tick));
	}
	if (Tick == 5 || Tick == 9)
	{
		if (Tick == 9)
		{
			ConditionVM::FConditionBundleKey BK;
			Beliefs::FBeliefNavigationKey NK;
			BP_REQUIRE(BundlePublisher.TryPublish(Bundles[1], BK) == EConditionBundlePublicationStatus::Ready &&
					   NavigationPublisher.TryPublish(Navigation[1], NK) == EBeliefNavigationPublicationStatus::Ready);
		}
		FRuntimeBeliefsCommand Select;
		Select.Kind = ERuntimeBeliefsCommand::SelectNavigation;
		Select.Audience = Audience;
		Select.Navigation = Navigation[Tick == 5 ? 0 : 1]->GetKey();
		BP_REQUIRE(Receiver.Send(Select, Tick));
	}
	if (Tick == 4 || Tick == 11)
	{
		FRuntimeAttentionCommand Read;
		Read.Kind = ERuntimeAttentionCommand::ReadCue;
		Read.Cue = {Audience, Tick == 4 ? 1ULL : 2ULL};
		BP_REQUIRE(Receiver.Send(Read, Tick));
	}
	if (Tick == 11)
	{
		Emitter.Producer.RequestClose();
	}
	if (Tick == 12)
	{
		FRuntimeAttentionCommand Remove;
		Remove.Kind = ERuntimeAttentionCommand::RemoveAudience;
		Remove.Audience = Audience;
		BP_REQUIRE(Receiver.Send(Remove, Tick));
	}
	if (Tick == 14)
	{
		FRuntimeBeliefsCommand Read;
		Read.Kind = ERuntimeBeliefsCommand::ReadAudience;
		Read.Audience = Audience;
		BP_REQUIRE(Receiver.Send(Read, Tick));
	}
	FRuntimeBlackboardCommand Evaluate;
	Evaluate.Kind = ERuntimeBlackboardCommand::Evaluate;
	Evaluate.Board = Board;
	Evaluate.Bundle = Bundles[0]->GetKey();
	Evaluate.Program = 1;
	BP_REQUIRE(PerceptionSend(Receiver, Evaluate, Tick));
	if (UtilityEnabled)
	{
		BP_REQUIRE(PerceptionUtilityRead(Receiver, Tick));
	}
	return true;
}
bool PerceptionRun(bool UtilityEnabled, bool Native, FBlackboardPerceptionCapture& Capture)
{
	std::array<ConditionVM::FConditionBundleLease, 3> Bundles{PerceptionBundle(1), PerceptionBundle(2), PerceptionBundle(3)};
	const auto Profile = PerceptionProfile();
	BP_REQUIRE(Bundles[0] && Bundles[1] && Bundles[2] && Profile);
	FRuntimeConfig Config;
	BP_REQUIRE(PerceptionConfiguration(UtilityEnabled, Bundles[0], Profile, Config));
	Capture.Config = Config;
	auto Runtime = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	auto Recorder = RuntimeSupport::TryMakeShared<FBlackboardPerceptionRecorder>(UtilityEnabled, Native);
	BP_REQUIRE(Runtime && Recorder);
	const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Recorder};
	const std::array<FStageEdge, 6> Edges{{{StimulusStageId, 99, EStageVisibility::SameTick},
										   {HearingStageId, 99, EStageVisibility::SameTick},
										   {AttentionStageId, 99, EStageVisibility::SameTick},
										   {BeliefsStageId, 99, EStageVisibility::SameTick},
										   {BlackboardStageId, 99, EStageVisibility::SameTick},
										   {UtilityStageId, 99, EStageVisibility::SameTick}}};
	FRuntimeOwner Owner;
	FCognitionPort Receiver, Emitter;
	BP_REQUIRE(Runtime->Prepare(Config, std::span{&Registration, 1}, std::span{Edges}.first(UtilityEnabled ? 6 : 5)) ==
				   ERuntimeStatus::Ready &&
			   Runtime->Start(Owner) == ERuntimeStatus::Ready && Receiver.Prepare(*Runtime, Owner, 10, 64) &&
			   Emitter.Prepare(*Runtime, Owner, 11, 64));
	FAgentRegistrationResult Dummy;
	BP_REQUIRE(Runtime->RegisterAgent(Owner, {BlackboardPerceptionSource, 999}, Dummy) == ERuntimeStatus::Ready &&
			   Runtime->RemoveAgent(Owner, Dummy.Handle) == ERuntimeStatus::Ready);
	BP_REQUIRE(FRuntimeAgentTestAccess::Get(*Runtime).Blackboard->SetSeeds({7}) == ERuntimeStatus::Ready);
	if (UtilityEnabled)
	{
		FAgentRegistrationResult Agent;
		const std::array<Utility::FUtilityFactSample, 1> Facts{
			{{11, Utility::EUtilityFactType::Float32, Utility::EUtilityFactSource::OwnBody, .25}}};
		BP_REQUIRE(!Runtime->RegisterUtilityAgent(Owner, {BlackboardPerceptionSource, 1}, {Profile}, Agent) && Agent.Key.Incarnation == 2 &&
				   !Runtime->SetUtilityFacts(Owner, Agent.Handle, Facts));
	}
	FBeliefNavigationPublisher NavigationPublisher;
	FConditionBundlePublisher BundlePublisher;
	BP_REQUIRE(Runtime->AcquireBeliefNavigationPublisher(Owner, NavigationPublisher) == ERuntimeStatus::Ready &&
			   Runtime->AcquireConditionBundlePublisher(Owner, BundlePublisher) == ERuntimeStatus::Ready);
	std::array<Beliefs::FBeliefNavigationLease, 3> Navigation;
	for (std::size_t I = 0; I < Navigation.size(); ++I)
	{
		BP_REQUIRE(PerceptionNavigation(I == 2 ? 99 : 1, I + 1, Navigation[I], static_cast<double>(I)));
	}
	if (!UtilityEnabled)
	{
		BP_REQUIRE(Runtime->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready);
	}
	ConditionVM::FConditionBundleKey BK;
	Beliefs::FBeliefNavigationKey NK;
	BP_REQUIRE(BundlePublisher.TryPublish(Bundles[0], BK) == EConditionBundlePublicationStatus::Ready &&
			   NavigationPublisher.TryPublish(Navigation[0], NK) == EBeliefNavigationPublicationStatus::Ready);
	FRuntimeWorker Worker;
	bool Good = true;
	if (Native)
	{
		Good = PerceptionScript(1, UtilityEnabled, Receiver, Emitter, Bundles, BundlePublisher, Navigation, NavigationPublisher) &&
			   Runtime->Pause(Owner) == ERuntimeStatus::Ready && Worker.Start(Runtime, Owner) == ERuntimeWorkerStatus::Ready;
		if (Good)
		{
			for (std::uint64_t Tick = 1; Tick <= BlackboardPerceptionTicks && Good; ++Tick)
			{
				Good = Recorder->Wait(Tick) && PerceptionDrain(Receiver) && PerceptionDrain(Emitter);
				if (Good && Tick < BlackboardPerceptionTicks)
				{
					Good = PerceptionScript(Tick + 1, UtilityEnabled, Receiver, Emitter, Bundles, BundlePublisher, Navigation,
											NavigationPublisher);
				}
				if (Tick == BlackboardPerceptionTicks && Good)
				{
					Good = BundlePublisher.TryPublish(Bundles[2], BK) == EConditionBundlePublicationStatus::Ready &&
						   NavigationPublisher.TryPublish(Navigation[2], NK) == EBeliefNavigationPublicationStatus::Ready;
				}
				if (!Good || Tick == BlackboardPerceptionTicks)
				{
					static_cast<void>(Worker.RequestStop());
					Recorder->ReleaseAll();
				}
				else
				{
					Recorder->Release(Tick);
				}
			}
		}
		static_cast<void>(Worker.RequestStop());
		Recorder->ReleaseAll();
		const auto Joined = Worker.Join();
		Good &= Joined == ERuntimeWorkerStatus::Ready;
	}
	else
	{
		for (std::uint64_t Tick = 1; Tick <= BlackboardPerceptionTicks && Good; ++Tick)
		{
			Good = PerceptionScript(Tick, UtilityEnabled, Receiver, Emitter, Bundles, BundlePublisher, Navigation, NavigationPublisher);
			FRuntimeAdvanceResult Advance;
			Good = Good && Runtime->StepTicks(Owner, 1, Advance) == ERuntimeStatus::Ready &&
				   Advance.FirstFailure == ERuntimeStatus::Ready && PerceptionDrain(Receiver) && PerceptionDrain(Emitter);
		}
		Good = Good && BundlePublisher.TryPublish(Bundles[2], BK) == EConditionBundlePublicationStatus::Ready &&
			   NavigationPublisher.TryPublish(Navigation[2], NK) == EBeliefNavigationPublicationStatus::Ready;
		const auto Stopped = Runtime->Stop();
		Good &= Stopped == ERuntimeStatus::Ready;
	}
	BP_REQUIRE(Good && PerceptionDrain(Receiver) && PerceptionDrain(Emitter) && Recorder->Count == BlackboardPerceptionTicks &&
			   !Recorder->Failed.load() && Recorder->Calibrated && Recorder->Attempts == 0 && Recorder->NewCalls == 0);
	Capture.Recorder = Recorder;
	const std::size_t ExpectedReceiverInputs = 29 + (UtilityEnabled ? BlackboardPerceptionTicks : 0);
	for (const auto Id : {10u, 11u})
	{
		const auto SourceStart = Capture.InputCount;
		bool Empty = false;
		while (Capture.InputCount < Capture.Trace.size())
		{
			auto& T = Capture.Trace[Capture.InputCount];
			const auto Status = Native ? Worker.TryExtractAdmissionTrace(Id, T.Buffers(), T.Record)
									   : Runtime->TryExtractAdmissionTrace(Owner, Id, T.Buffers(), T.Record);
			if (Status == ERuntimeStatus::Empty)
			{
				Empty = true;
				break;
			}
			BP_REQUIRE(Status == ERuntimeStatus::Ready);
			Capture.Inputs[Capture.InputCount++] = T.View();
		}
		BP_REQUIRE(Empty && Capture.InputCount - SourceStart == (Id == 10 ? ExpectedReceiverInputs : 2));
	}
	BP_REQUIRE(Capture.InputCount == (UtilityEnabled ? 45u : 31u));
	bool ControlsEmpty = false;
	while (Capture.ControlCount < Capture.Controls.size())
	{
		const auto Status = Native ? Worker.TryExtractAdmissionControl(Capture.Controls[Capture.ControlCount])
								   : Runtime->TryExtractAdmissionControl(Owner, Capture.Controls[Capture.ControlCount]);
		if (Status == ERuntimeStatus::Empty)
		{
			ControlsEmpty = true;
			break;
		}
		BP_REQUIRE(Status == ERuntimeStatus::Ready);
		++Capture.ControlCount;
	}
	BP_REQUIRE(ControlsEmpty && Capture.ControlCount == 2 && Capture.Controls[0].Kind == EAdmissionControlKind::StreamClose &&
			   Capture.Controls[0].Tick == 11 && Capture.Controls[0].Source == 11 && Capture.Controls[0].Generation == 1 &&
			   Capture.Controls[0].Connection == 11 && Capture.Controls[1].Kind == EAdmissionControlKind::Stop &&
			   Capture.Controls[1].Tick == BlackboardPerceptionTicks);
	if (!UtilityEnabled)
	{
		BP_REQUIRE(Runtime->ReadPerceptionReplaySetup(Owner, Capture.Setup) == ERuntimeStatus::Ready &&
				   Capture.Setup.InitialNextAgentOrdinal == 2 && Capture.Setup.Blackboard.NextBoard == 7 &&
				   Capture.Setup.NavigationManifestCount == 3 && Capture.Setup.ConditionBundleManifestCount == 3);
		for (std::uint32_t I = 0; I < 3; ++I)
		{
			std::size_t Bytes = 0;
			BP_REQUIRE(Runtime->CopyPerceptionNavigationRevision(Owner, I, Capture.NavigationBytes[I], Capture.Navigation[I].Key, Bytes) ==
					   ERuntimeStatus::Ready);
			Capture.Navigation[I].Bytes = std::span{Capture.NavigationBytes[I]}.first(Bytes);
			BP_REQUIRE(Runtime->CopyConditionBundleRevision(Owner, I, Capture.BundleBytes[I], Capture.Bundles[I].Key, Bytes) ==
					   ERuntimeStatus::Ready);
			Capture.Bundles[I].Bytes = std::span{Capture.BundleBytes[I]}.first(Bytes);
		}
		BP_REQUIRE(Runtime->CopyPerceptionNavigationVisibility(Owner, Capture.NavigationVisibility, Capture.NavigationVisibilityCount) ==
					   ERuntimeStatus::Ready &&
				   Runtime->CopyConditionBundleVisibility(Owner, Capture.BundleVisibility, Capture.BundleVisibilityCount) ==
					   ERuntimeStatus::Ready &&
				   Capture.NavigationVisibilityCount == 2 && Capture.BundleVisibilityCount == 2 &&
				   Capture.NavigationVisibility[0] == FBeliefNavigationVisibility{1, 1} &&
				   Capture.NavigationVisibility[1] == FBeliefNavigationVisibility{9, 2} &&
				   Capture.BundleVisibility[0] == FConditionBundleVisibility{1, 1} &&
				   Capture.BundleVisibility[1] == FConditionBundleVisibility{9, 2});
	}
	return true;
}
bool PerceptionCompareFrames(const FBlackboardPerceptionRecorder& A, const FBlackboardPerceptionRecorder& B, bool UtilityEnabled)
{
	BP_REQUIRE(A.Count == BlackboardPerceptionTicks && B.Count == A.Count);
	for (std::size_t Tick = 0; Tick < A.Count; ++Tick)
	{
		for (std::size_t Stage = 0; Stage < (UtilityEnabled ? 6u : 5u); ++Stage)
		{
			BP_REQUIRE(A.Frames[Tick].Publications[Stage] == B.Frames[Tick].Publications[Stage] &&
					   std::ranges::equal(A.Frames[Tick].Bytes(Stage), B.Frames[Tick].Bytes(Stage)));
		}
	}
	return true;
}
bool PerceptionCompareInputs(const FBlackboardPerceptionCapture& A, const FBlackboardPerceptionCapture& B)
{
	BP_REQUIRE(A.InputCount == B.InputCount && A.ControlCount == B.ControlCount);
	for (std::size_t I = 0; I < A.InputCount; ++I)
	{
		const auto& X = A.Inputs[I];
		const auto& Y = B.Inputs[I];
		BP_REQUIRE(X.Record == Y.Record && std::ranges::equal(X.Request, Y.Request) &&
				   std::ranges::equal(X.InputSnapshot, Y.InputSnapshot) && std::ranges::equal(X.Reply, Y.Reply) &&
				   std::ranges::equal(X.ReplySnapshot, Y.ReplySnapshot));
	}
	for (std::size_t I = 0; I < A.ControlCount; ++I)
	{
		BP_REQUIRE(A.Controls[I] == B.Controls[I]);
	}
	return true;
}
bool PerceptionEvidence(const FBlackboardPerceptionCapture& Capture, bool UtilityEnabled)
{
	std::array<FAgentSourceKey, 4> Sources;
	std::array<FHearingGroupDisposition, 1024> Groups;
	std::array<FHearingTerminalResult, 128> Receptions;
	std::array<FRuntimeBlackboardBoard, 4> Boards;
	std::array<FRuntimeBoardFieldValue, 12> Values;
	std::array<FRuntimeBlackboardEvaluation, 4> Evaluations;
	std::array<FRuntimeAttentionCognitive, 4> Cognitive;
	std::array<FRuntimeAttentionReflex, 4> Reflex;
	std::array<FRuntimeCueAdmission, 8> Admissions;
	std::array<FRuntimeBeliefAudience, 2> Audiences;
	std::array<FRuntimeBeliefTrackRecord, 32> Tracks;
	std::array<Beliefs::FBeliefMode, 1024> Modes;
	std::array<Beliefs::FBeliefReappearance, 1024> Reappearances;
	std::array<FRuntimeBeliefTransition, 128> Transitions;
	std::size_t Heard = 0, Notices = 0, UtilityReplies = 0, NavigationReplies = 0;
	std::array<std::size_t, 2> NavigationFrames{};
	bool Cancelled = false, Committed = false;
	for (std::size_t I = 0; I < BlackboardPerceptionTicks; ++I)
	{
		const auto Tick = I + 1;
		const bool Available = Tick == 10 || Tick == 11;
		FHearingFrameView H;
		BP_REQUIRE(DecodeHearingFrame(Capture.Recorder->Frames[I].Bytes(1), {Sources, Groups, Receptions}, H) == ERuntimeStatus::Ready);
		for (const auto& R : H.Receptions)
		{
			BP_REQUIRE(R.Disposition == EHearingDisposition::Heard && R.AcousticCategory == 2 &&
					   R.Sound.Source == FAgentSourceKey{11, 1, 11} && R.Listener.Source == BlackboardPerceptionSource && R.Localization &&
					   R.ReceptionSampleUs > R.Localization->SampleUs);
			++Heard;
		}
		FRuntimeAttentionFrame A;
		BP_REQUIRE(DecodeAttentionFrame(Capture.Recorder->Frames[I].Bytes(2), {Admissions, Reflex, Cognitive}, A) == ERuntimeStatus::Ready);
		for (const auto& C : A.Cognitive)
		{
			BP_REQUIRE(Tick == 10 && C.Cue.Ordinal == 2 && C.Disposition == ECognitionDisposition::Pending);
			++Notices;
		}
		FRuntimeBeliefsFrame B;
		BP_REQUIRE(DecodeBeliefsFrame(Capture.Recorder->Frames[I].Bytes(3), {Audiences, Tracks, Modes, Reappearances, Transitions}, B) ==
				   ERuntimeStatus::Ready);
		BP_REQUIRE(Available ? !B.Tracks.empty() : B.Tracks.empty());
		const bool HasAudience = (Tick >= 2 && Tick <= 11) || Tick >= 13;
		BP_REQUIRE(B.Audiences.size() == (HasAudience ? 1u : 0u));
		if (HasAudience)
		{
			const auto ExpectedNavigation = Tick >= 5 && Tick <= 8	  ? Beliefs::FBeliefNavigationKey{1, 1}
											: Tick >= 9 && Tick <= 11 ? Beliefs::FBeliefNavigationKey{1, 2}
																	  : Beliefs::FBeliefNavigationKey{};
			BP_REQUIRE(B.Audiences[0].Key == FRuntimeAudienceKey{BlackboardPerceptionSource, 77, Tick >= 13 ? 2ULL : 1ULL} &&
					   B.Audiences[0].Navigation == ExpectedNavigation);
			if (ExpectedNavigation.Revision)
			{
				++NavigationFrames[ExpectedNavigation.Revision - 1];
			}
		}
		FRuntimeBlackboardFrame Board;
		BP_REQUIRE(DecodeBlackboardFrame(Capture.Recorder->Frames[I].Bytes(4), {Boards, Values, Evaluations}, Board) ==
					   ERuntimeStatus::Ready &&
				   Board.Boards.size() == 1 && Board.Boards[0].Key.Subject.Incarnation == 2 && Board.Boards[0].Key.Incarnation == 7 &&
				   Board.Epoch == Tick && Board.Boards[0].Revision.Epoch == Tick && Board.Values.size() == 3 &&
				   Board.Evaluations.size() == 1 && Board.Evaluations[0].Disposition == EBlackboardDisposition::Ready &&
				   Board.Evaluations[0].Epoch == Board.Epoch && Board.Evaluations[0].ResultBits == std::uint32_t(Available));
		const auto It = std::find_if(Board.Values.begin(), Board.Values.end(),
									 [](const auto& V) { return V.Value.Type == Blackboard::EBlackboardValueType::Bool; });
		BP_REQUIRE(It != Board.Values.end() && It->Value.Bits == std::uint32_t(Available));
	}
	for (std::size_t I = 0; I < Capture.InputCount; ++I)
	{
		const auto& T = Capture.Trace[I];
		FRuntimeAttentionReply A;
		FUtilityCommandReply U;
		if (T.Record.ReplySchema == AttentionReplySchema &&
			DecodeAttentionReply(std::span{T.Reply}.first(T.Record.ReplyBytes), A) == ERuntimeStatus::Ready)
		{
			if (A.Kind == ERuntimeAttentionCommand::CancelCue)
			{
				BP_REQUIRE(A.Disposition == ECognitionDisposition::Cancelled);
				Cancelled = true;
			}
			if (A.Kind == ERuntimeAttentionCommand::ReadCue && A.Tick == 11)
			{
				BP_REQUIRE(A.Disposition == ECognitionDisposition::Ready && A.Cue.bCommitted && A.Cue.bHasCognitive &&
						   A.Cue.Cognitive.Disposition == ECognitionDisposition::Ready && A.Cue.SampleUs == 85714 &&
						   A.Cue.ReceptionUs == 100000);
				Committed = true;
			}
		}
		if (T.Record.ReplySchema == BeliefsReplySchema)
		{
			FRuntimeBeliefsReply BeliefsReply;
			BP_REQUIRE(DecodeBeliefsReply(std::span{T.Reply}.first(T.Record.ReplyBytes), BeliefsReply) == ERuntimeStatus::Ready);
			if (BeliefsReply.Kind == ERuntimeBeliefsCommand::SelectNavigation)
			{
				BP_REQUIRE(BeliefsReply.Disposition == ECognitionDisposition::Ready &&
						   BeliefsReply.Tick == (NavigationReplies == 0 ? 5u : 9u) &&
						   BeliefsReply.Audience == FRuntimeAudienceKey{BlackboardPerceptionSource, 77, 1});
				++NavigationReplies;
			}
		}
		if (T.Record.ReplySchema == static_cast<std::uint32_t>(EUtilityWireSchema::Reply))
		{
			BP_REQUIRE(UtilityEnabled && DecodeUtilityReply(std::span{T.Reply}.first(T.Record.ReplyBytes), U) == ERuntimeStatus::Ready &&
					   U.Status == ERuntimeStatus::Ready && U.Kind == EUtilityCommand::ReadObservation &&
					   U.Decision.Key == FAgentLogicalKey{BlackboardPerceptionSource, 1, 2});
			const auto Expected = U.Tick == 10 || U.Tick == 11 ? 75u : 99u;
			BP_REQUIRE(U.Decision.Observation.Choice.Identity.Option == Expected);
			++UtilityReplies;
		}
	}
	BP_REQUIRE(Heard == 2 && Notices == 1 && Cancelled && Committed && NavigationReplies == 2 && NavigationFrames[0] == 4 &&
			   NavigationFrames[1] == 3 && UtilityReplies == (UtilityEnabled ? BlackboardPerceptionTicks : 0));
	return true;
}
bool BlackboardPerceptionPipeline()
{
	auto Manual = RuntimeSupport::TryMakeUnique<FBlackboardPerceptionCapture>();
	auto Native = RuntimeSupport::TryMakeUnique<FBlackboardPerceptionCapture>();
	BP_REQUIRE(Manual && Native);
	BP_REQUIRE(PerceptionRun(true, false, *Manual) && PerceptionEvidence(*Manual, true));
	BP_REQUIRE(PerceptionRun(true, true, *Native) && PerceptionEvidence(*Native, true));
	BP_REQUIRE(PerceptionCompareFrames(*Manual->Recorder, *Native->Recorder, true) && PerceptionCompareInputs(*Manual, *Native));
	std::printf("Blackboard pipeline: 14 exact manual/native frames; %zu admitted inputs; owner allocations 0/0\n", Manual->InputCount);
	return true;
}
ERuntimeStatus PerceptionReplay(FRuntimeInstance& R, FRuntimeOwner O, const FBlackboardPerceptionCapture& C,
								const FPerceptionReplaySetup& Setup, std::span<const FPerceptionReplayConditionBundle> Bundles,
								std::span<const FConditionBundleVisibility> Visibility)
{
	return R.PreparePerceptionReplay(O, Setup, std::span{C.Inputs}.first(C.InputCount), std::span{C.Controls}.first(C.ControlCount), {}, {},
									 {}, C.Navigation, std::span{C.NavigationVisibility}.first(C.NavigationVisibilityCount), Bundles,
									 Visibility);
}
bool BlackboardPerceptionReplay()
{
	auto C = RuntimeSupport::TryMakeUnique<FBlackboardPerceptionCapture>();
	BP_REQUIRE(C);
	BP_REQUIRE(PerceptionRun(false, false, *C) && PerceptionEvidence(*C, false));
	const auto Prepare = [&](FRuntimeInstance& R, FRuntimeOwner O)
	{ return PerceptionReplay(R, O, *C, C->Setup, C->Bundles, std::span{C->BundleVisibility}.first(C->BundleVisibilityCount)); };
	{
		FRuntimeInstance R;
		FRuntimeOwner O;
		FRuntimeObservation Before, After;
		BP_REQUIRE(R.Prepare(C->Config) == ERuntimeStatus::Ready && R.Start(O) == ERuntimeStatus::Ready &&
				   R.TryObserve(Before) == ERuntimeStatus::Ready);
		for (unsigned Case = 0; Case < 6; ++Case)
		{
			auto Setup = C->Setup;
			auto Bundles = C->Bundles;
			auto Visibility = C->BundleVisibility;
			switch (Case)
			{
			case 0:
				Setup.InitialNextAgentOrdinal = 0;
				break;
			case 1:
				Setup.Blackboard.NextBoard = 0;
				break;
			case 2:
				++Setup.ConditionBundleManifestCount;
				break;
			case 3:
				Bundles[1].Key = Bundles[0].Key;
				break;
			case 4:
				Visibility[1].PublishedPrefix = 4;
				break;
			case 5:
				Visibility[1].Tick = Visibility[0].Tick;
				break;
			}
			const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			BP_REQUIRE(PerceptionReplay(R, O, *C, Setup, Bundles, std::span{Visibility}.first(C->BundleVisibilityCount)) ==
						   ERuntimeStatus::InvalidReplay &&
					   RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts &&
					   R.TryObserve(After) == ERuntimeStatus::Ready && After == Before);
		}
		BP_REQUIRE(R.Stop() == ERuntimeStatus::Ready);
	}
	std::size_t Sites = 0;
	{
		FRuntimeInstance R;
		FRuntimeOwner O;
		BP_REQUIRE(R.Prepare(C->Config) == ERuntimeStatus::Ready && R.Start(O) == ERuntimeStatus::Ready);
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BP_REQUIRE(Prepare(R, O) == ERuntimeStatus::Ready);
		Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	}
	BP_REQUIRE(Sites);
	for (std::size_t I = 0; I < Sites; ++I)
	{
		FRuntimeInstance R;
		FRuntimeOwner O;
		FRuntimeObservation Before, After;
		BP_REQUIRE(R.Prepare(C->Config) == ERuntimeStatus::Ready && R.Start(O) == ERuntimeStatus::Ready &&
				   R.TryObserve(Before) == ERuntimeStatus::Ready);
		{
			RuntimeSupport::FAllocationFailureScope Fail(I);
			BP_REQUIRE(Prepare(R, O) == ERuntimeStatus::AllocationFailure && R.TryObserve(After) == ERuntimeStatus::Ready &&
					   Before == After);
		}
		FRuntimeAdvanceResult Advance;
		BP_REQUIRE(R.StepTicks(O, 1, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready &&
				   R.Stop() == ERuntimeStatus::Ready);
	}
	for (bool Native : {false, true})
	{
		auto R = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
		auto Recorder = RuntimeSupport::TryMakeShared<FBlackboardPerceptionRecorder>(false, false);
		BP_REQUIRE(R && Recorder);
		FRuntimeOwner O;
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Recorder};
		const std::array<FStageEdge, 5> Edges{{{StimulusStageId, 99, EStageVisibility::SameTick},
											   {HearingStageId, 99, EStageVisibility::SameTick},
											   {AttentionStageId, 99, EStageVisibility::SameTick},
											   {BeliefsStageId, 99, EStageVisibility::SameTick},
											   {BlackboardStageId, 99, EStageVisibility::SameTick}}};
		BP_REQUIRE(R->Prepare(C->Config, std::span{&Registration, 1}, Edges) == ERuntimeStatus::Ready &&
				   R->Start(O) == ERuntimeStatus::Ready && Prepare(*R, O) == ERuntimeStatus::Ready);
		if (Native)
		{
			FRuntimeWorker W;
			BP_REQUIRE(R->Pause(O) == ERuntimeStatus::Ready && W.Start(R, O) == ERuntimeWorkerStatus::Ready &&
					   W.Join() == ERuntimeWorkerStatus::Ready);
			FRuntimeWorkerObservation Observation;
			BP_REQUIRE(W.TryObserve(Observation) == ERuntimeWorkerStatus::Ready &&
					   Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped && Observation.Runtime.Admission.ReplayMismatches == 0);
		}
		else
		{
			for (std::size_t I = 0; I < BlackboardPerceptionTicks; ++I)
			{
				FRuntimeAdvanceResult Advance;
				BP_REQUIRE(R->StepTicks(O, 1, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready);
			}
			FRuntimeObservation Observation;
			BP_REQUIRE(R->TryObserve(Observation) == ERuntimeStatus::Ready && Observation.Lifecycle == ERuntimeLifecycle::Stopped &&
					   Observation.Admission.ReplayMismatches == 0);
		}
		BP_REQUIRE(Recorder->Calibrated && Recorder->Attempts == 0 && Recorder->NewCalls == 0 &&
				   PerceptionCompareFrames(*C->Recorder, *Recorder, false));
	}
	std::printf("Perception+Blackboard joint replay: %zu cold failure sites; 14 exact manual/native frames; hot allocations 0\n", Sites);
	return true;
}
} // namespace Nexus::AIRuntime::Tests
class FBlackboardPerceptionWatchdog
{
public:
	explicit FBlackboardPerceptionWatchdog(const char* Case)
		: Thread(
			  [this, Case]
			  {
				  const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
				  while (!Done.load(std::memory_order_relaxed))
				  {
					  if (std::chrono::steady_clock::now() >= Deadline)
					  {
						  std::fprintf(stderr, "Blackboard perception watchdog: %s\n", Case);
						  std::fflush(stderr);
						  std::_Exit(3);
					  }
					  std::this_thread::yield();
				  }
			  })
	{
	}
	~FBlackboardPerceptionWatchdog()
	{
		Done.store(true, std::memory_order_relaxed);
		Thread.join();
	}

private:
	std::atomic_bool Done{false};
	std::thread Thread;
};
int main(int N, char** V)
{
	using namespace Nexus::AIRuntime::Tests;
	if (N != 2)
	{
		return 2;
	}
	const FBlackboardPerceptionWatchdog Watchdog(V[1]);
	const std::string_view Case = V[1];
	return (Case == "pipeline" ? BlackboardPerceptionPipeline() : Case == "replay" ? BlackboardPerceptionReplay() : false) ? 0 : 1;
}
