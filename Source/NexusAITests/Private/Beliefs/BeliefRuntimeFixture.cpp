#include "BeliefRuntimeFixture.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "AITransport/OwnedMessageLane.h"
#include "AITransport/SnapshotStore.h"
#include "Attention/Attention.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include <array>
#include <cstdio>
namespace Nexus::Perception::Tests
{
using namespace AIRuntime;
using namespace AITransport;
struct FBeliefRuntimeFixture::FImpl
{
	struct FPort
	{
		FRequestChannel Channel; FRequestProducer Producer; FReplyConsumer Replies; FRequestReply Reply;
		FSnapshotStore Snapshots; std::uint64_t Sequence = 0, SnapshotRevision = 0;
		bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t Id) noexcept
		{
			FRequestLimits Limits; Limits.MaxOutstanding = 8; Limits.RequestQueueSlots = 8; Limits.CancelQueueSlots = 8;
			Limits.MaxSnapshotBytes = 32768; Limits.InputSnapshotClones = 0; Limits.TraceRecords = 0;
			FRequestReader Reader; FReplyWriter Writer;
			return Channel.Prepare(Limits, {80, Id, 0}, {80, Id, 1}, {80, 99, 1}) == ETransportStatus::Success
				&& Channel.OpenRoles(Producer, Replies, Reader, Writer) == ETransportStatus::Success
				&& Snapshots.Prepare({4, 32768, 32, 1024 * 1024}) == ETransportStatus::Success
				&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
		}
		bool Send(std::uint64_t Route, std::uint32_t Schema, std::span<const std::byte> Bytes, std::span<const std::byte> Snapshot = {}) noexcept
		{
			FSnapshotLease InputSnapshot;
			if (!Snapshot.empty() && (Snapshots.TryPublish(Schema, ++SnapshotRevision, Snapshot) != ETransportStatus::Success || Snapshots.TryAcquireLatest(InputSnapshot) != ETransportStatus::Success)) { return false; }
			FRequestTicket Ticket;
			if (Producer.TryRequest({Sequence + 1, 0, Route, Schema, Bytes}, InputSnapshot.IsValid() ? &InputSnapshot : nullptr, Ticket) != ETransportStatus::Success) { return false; }
			++Sequence; return true;
		}
		bool Receive() noexcept
		{
			return Replies.TryReceive(Reply) == ETransportStatus::Success && Reply.Completion.Outcome == ERequestOutcome::Completed;
		}
		bool Drain() noexcept
		{
			for (unsigned Index = 0; Index < 8; ++Index)
			{
				const auto Status = Replies.TryReceive(Reply);
				if (Status == ETransportStatus::Empty) { return true; }
				if (Status != ETransportStatus::Success || Reply.Completion.Outcome != ERequestOutcome::Completed) { return false; }
			}
			return false;
		}
	};
	FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeConfig Settings;
	FPort Input, ProviderInput; FOwnedMessageLane Lane; FOwnedMessageConsumer Consumer;
	FProviderDataLease Context; FVisionProviderHandle Provider;
	std::uint64_t Tick = 0, VisionSequence = 0;
	std::array<std::byte, 262144> Bytes{};
	std::array<FRuntimeBeliefAudience, 8> Audiences{};
	std::array<FRuntimeBeliefTrackRecord, 128> Tracks{};
	std::array<Beliefs::FBeliefMode, 4096> Modes{};
	std::array<Beliefs::FBeliefReappearance, 4096> Reappearances{};
	std::array<FRuntimeBeliefTransition, 512> Transitions{};
	FRuntimeBeliefsFrame Frame;
	bool Pump() noexcept
	{
		for (unsigned Batch = 0; Batch < 8; ++Batch)
		{
			FOwnedMessage Message; const auto Status = Consumer.TryReceive(Message);
			if (Status == ETransportStatus::Empty) { return true; }
			if (Status != ETransportStatus::Success) { return false; }
			std::array<Vision::FVisionRayRequest, 128> Requests{};
			std::array<Vision::FVisionRayResult, 128> Results{};
			FVisionProviderRequestView Request;
			if (DecodeVisionProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes), {Requests, {}, Results, {}}, Request) != ERuntimeStatus::Ready) { return false; }
			for (std::size_t Index = 0; Index < Request.Solid.size(); ++Index) { Results[Index] = {Request.Solid[Index].Sequence, Vision::EVisionRayOutcome::Clear, 1}; }
			FVisionProviderResultView Result; Result.Key = Request.Record.Key; Result.Capability = 1; Result.Schema = VisionSolidResultSchema;
			Result.Outcome = EProviderStatus::Ready; Result.ContextRevision = Context->GetRevision(); Result.Solid = std::span{Results}.first(Request.Solid.size());
			std::size_t Written = 0;
			if (EncodeVisionProviderResult(Result, Bytes, Written) != ERuntimeStatus::Ready || !ProviderInput.Send(VisionStageId, VisionSolidResultSchema, std::span{Bytes}.first(Written))) { return false; }
		}
		return false;
	}
};
FBeliefRuntimeFixture::FBeliefRuntimeFixture() noexcept = default;
FBeliefRuntimeFixture::~FBeliefRuntimeFixture() = default;
FRuntimeConfig FBeliefRuntimeFixture::Config(bool WithAttention, bool FastAttention) noexcept
{
	FRuntimeConfig Value; Value.MaxAgents = 0; Value.MaxStages = 7; Value.MaxStageOutputBytes = 262144;
	Value.StageBudget = 0; Value.MaxReservedBytes = 512ULL * 1024 * 1024;
	Value.Admission.MaxStreams = 2; Value.Admission.MaxSnapshotBytes = 32768; Value.Admission.MaxSnapshotClonesPerRequest = 0;
	Value.Stimulus.bEnabled = true; Value.Stimulus.CategoryCount = 1; Value.Stimulus.Categories[0] = {7, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
	Value.Hearing.bEnabled = true; Value.Hearing.PathPolicy = EHearingPathPolicy::Flat; Value.Hearing.CategoryCount = 1;
	Value.Hearing.Categories[0] = {2, Hearing::EHearingBand::Low, 1000, 0, 0};
	Value.Vision.bEnabled = true; Value.Vision.Profile.MinimumHoldUs = 0; Value.Vision.Profile.Thresholds = {0, .01, .02, .03, .04}; Value.Vision.Profile.Hysteresis = .005;
	Value.Vision.Profile.PointWeights = {1, 0, 0, 0, 0, 0, 0, 0}; Value.Vision.Profile.DecayPerSecond = {0, 0, 0, 0, 0};
	Value.BeliefNavigation.bEnabled = true;
	Value.Attention.bEnabled = WithAttention;
	if (WithAttention)
	{
		std::array<Nexus::Attention::FAttentionCategory, 1> Categories{}; Categories[0].Id = 2;
		Nexus::Attention::FAttentionProfile Profile; Profile.Categories = Categories;
		if (FastAttention) { Profile.ReflexLatency = {10'000, 10'000}; Profile.CognitiveLatency = {40'000, 40'000}; }
		const auto Prepared = Nexus::Attention::FAttention::PrepareProfile(Profile, Value.Attention.Profile);
		if (Prepared != Nexus::Attention::EAttentionStatus::Ok)
		{
			std::fprintf(stderr, "Belief runtime fixture profile preparation failed: %u\n", static_cast<unsigned>(Prepared));
		}
	}
	Value.Beliefs.bEnabled = true; Value.Beliefs.HearingPolicy = WithAttention ? EBeliefHearingPolicy::ThroughAttention : EBeliefHearingPolicy::Immediate;
	Value.Beliefs.Settings.Filter.LostAfterUs = 900'000;
	return Value;
}
bool FBeliefRuntimeFixture::Prepare(const FRuntimeConfig& Settings) noexcept
{
	auto Candidate = RuntimeSupport::TryMakeUnique<FImpl>();
	if (!Candidate || Candidate->Runtime.Prepare(Settings) != ERuntimeStatus::Ready || Candidate->Runtime.Start(Candidate->Owner) != ERuntimeStatus::Ready) { return false; }
	Candidate->Settings = Settings;
	FOwnedMessageProducer Outbound;
	const std::array<std::byte, 1> Revision{std::byte{1}};
	const FProviderDescriptor Descriptor{20, EProviderMode::ExternalAsync, 1, EProviderUnits::Metres, {20, 1, 20}, VisionSolidRequestSchema, VisionSolidResultSchema, 4};
	if (!Candidate->Input.Prepare(Candidate->Runtime, Candidate->Owner, 10) || !Candidate->ProviderInput.Prepare(Candidate->Runtime, Candidate->Owner, 20)
		|| Candidate->Lane.Prepare({4, 32768, 1024 * 1024}, {80, 99, 1}, {80, 20, 1}) != ETransportStatus::Success
		|| Candidate->Lane.OpenRoles(Outbound, Candidate->Consumer) != ETransportStatus::Success
		|| FProviderData::Prepare(VisionProviderContextSchema, Revision, {}, Candidate->Context) != EProviderStatus::Ready
		|| Candidate->Runtime.AttachVisionProvider(Candidate->Owner, Descriptor, Candidate->Context, std::move(Outbound), Candidate->Provider) != ERuntimeStatus::Ready) { return false; }
	Impl = std::move(Candidate); return true;
}
bool FBeliefRuntimeFixture::Step(std::uint32_t Count) noexcept
{
	if (!Impl) { return false; }
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		FRuntimeAdvanceResult Advanced;
		if (!Impl->Pump() || Impl->Runtime.StepTicks(Impl->Owner, 1, Advanced) != ERuntimeStatus::Ready || Advanced.FirstFailure != ERuntimeStatus::Ready
			|| Advanced.Steps != 1 || !Impl->ProviderInput.Drain()) { return false; }
		++Impl->Tick;
	}
	return true;
}
bool FBeliefRuntimeFixture::Attention(const FRuntimeAttentionCommand& Command, FRuntimeAttentionReply& Out) noexcept
{
	if (!Impl) { return false; }
	if (!Impl->Settings.Attention.bEnabled)
	{
		FRuntimeBeliefsCommand Alias; Alias.Kind = ERuntimeBeliefsCommand::Common; Alias.Common = Command;
		FRuntimeBeliefsReply Reply;
		if (!Beliefs(Alias, Reply)) { return false; }
		Out = Reply.Common; return true;
	}
	std::size_t Written = 0;
	return EncodeAttentionCommand(Command, Impl->Bytes, Written) == ERuntimeStatus::Ready
		&& Impl->Input.Send(AttentionStageId, AttentionCommandSchema, std::span{Impl->Bytes}.first(Written)) && Step()
		&& Impl->Input.Receive() && DecodeAttentionReply(Impl->Input.Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
}
bool FBeliefRuntimeFixture::Beliefs(const FRuntimeBeliefsCommand& Command, FRuntimeBeliefsReply& Out) noexcept
{
	if (!Impl) { return false; }
	std::size_t Written = 0;
	return EncodeBeliefsCommand(Command, Impl->Bytes, Written) == ERuntimeStatus::Ready
		&& Impl->Input.Send(BeliefsStageId, BeliefsCommandSchema, std::span{Impl->Bytes}.first(Written)) && Step()
		&& Impl->Input.Receive() && DecodeBeliefsReply(Impl->Input.Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
}
bool FBeliefRuntimeFixture::Register(std::uint64_t Id, EBeliefAbsenceAuthority Authority, FRuntimeAudienceKey& Out) noexcept
{
	FRuntimeAttentionCommand Command; Command.Kind = ERuntimeAttentionCommand::RegisterAudience;
	Command.Audience.Source = {10, 1, 10}; Command.Audience.Id = Id; Command.AbsenceAuthority = Authority;
	FRuntimeAttentionReply Reply;
	if (!Attention(Command, Reply) || Reply.Disposition != ECognitionDisposition::Ready) { return false; }
	Out = Reply.Audience; return true;
}
bool FBeliefRuntimeFixture::SelectNavigation(FRuntimeAudienceKey Audience, const Beliefs::FBeliefNavigationLease& Lease) noexcept
{
	FBeliefNavigationPublisher Publisher; Beliefs::FBeliefNavigationKey Key;
	if (Lease && (Impl->Runtime.AcquireBeliefNavigationPublisher(Impl->Owner, Publisher) != ERuntimeStatus::Ready
		|| Publisher.TryPublish(Lease, Key) != EBeliefNavigationPublicationStatus::Ready)) { return false; }
	FRuntimeBeliefsCommand Command; Command.Kind = ERuntimeBeliefsCommand::SelectNavigation; Command.Audience = Audience; Command.Navigation = Key;
	FRuntimeBeliefsReply Reply;
	return Beliefs(Command, Reply) && Reply.Disposition == ECognitionDisposition::Ready;
}
bool FBeliefRuntimeFixture::Observe(FRuntimeAudienceKey Audience, Beliefs::FBeliefVector Point, std::uint32_t Frames) noexcept
{
	for (std::uint32_t Index = 0; Index < Frames; ++Index)
	{
		Vision::FVisionTarget Target; Target.Entity = {100, 1}; Target.Points[0] = {Point.X, Point.Y, Point.Z};
		const Vision::FVisionCandidateRef Reference{Target.Entity, 0, Vision::EVisionPrefilter::Unknown};
		Vision::FVisionObserver Observer; Observer.Entity = {Audience.Id, 1}; Observer.Audience = Audience.Id; Observer.Nearby = std::span{&Reference, std::size_t{1}};
		FVisionCommandView Command; Command.Kind = EVisionCommand::SubmitFrame; Command.Frame.Sequence = ++Impl->VisionSequence;
		Command.Frame.SampleTick = Impl->Tick + 1; Command.Frame.SolidProvider = 20;
		Command.Frame.Observers = std::span{&Observer, std::size_t{1}}; Command.Frame.Targets = std::span{&Target, std::size_t{1}};
		std::array<std::byte, 32768> Snapshot; std::size_t Written = 0, SnapshotBytes = 0;
		FVisionCommandReply Reply;
		if (EncodeVisionCommand(Command, Impl->Bytes, Snapshot, Written, SnapshotBytes) != ERuntimeStatus::Ready
			|| !Impl->Input.Send(VisionStageId, VisionCommandSchema, std::span{Impl->Bytes}.first(Written), std::span{Snapshot}.first(SnapshotBytes))
			|| !Step() || !Impl->Input.Receive() || DecodeVisionReply(Impl->Input.Reply.GetPayload(), Reply) != ERuntimeStatus::Ready
			|| Reply.Disposition != EVisionDisposition::Ready) { return false; }
	}
	return ReadFrame();
}
bool FBeliefRuntimeFixture::Coverage(std::span<const FRuntimeBeliefCoverageFact> Facts) noexcept
{
	if (!Impl || Facts.empty() || Facts.size() > 8) { return false; }
	for (const auto& Fact : Facts)
	{
		FRuntimeBeliefsCommand Command; Command.Kind = ERuntimeBeliefsCommand::SubmitCoverage; Command.Audience = Fact.Audience; Command.Coverage = Fact;
		std::size_t Written = 0;
		if (EncodeBeliefsCommand(Command, Impl->Bytes, Written) != ERuntimeStatus::Ready
			|| !Impl->Input.Send(BeliefsStageId, BeliefsCommandSchema, std::span{Impl->Bytes}.first(Written))) { return false; }
	}
	if (!Step()) { return false; }
	for (std::size_t Index = 0; Index < Facts.size(); ++Index)
	{
		FRuntimeBeliefsReply Reply;
		if (!Impl->Input.Receive() || DecodeBeliefsReply(Impl->Input.Reply.GetPayload(), Reply) != ERuntimeStatus::Ready || Reply.Disposition != ECognitionDisposition::Ready) { return false; }
	}
	return ReadFrame();
}
bool FBeliefRuntimeFixture::ReadFrame() noexcept
{
	FStagePublication Publication;
	return Impl && Impl->Runtime.CopyStagePublication(Impl->Owner, BeliefsStageId, Impl->Bytes, Publication) == ERuntimeStatus::Ready
		&& DecodeBeliefsFrame(std::span{Impl->Bytes}.first(Publication.ByteCount), {Impl->Audiences, Impl->Tracks, Impl->Modes, Impl->Reappearances, Impl->Transitions}, Impl->Frame) == ERuntimeStatus::Ready;
}
const FRuntimeBeliefsFrame& FBeliefRuntimeFixture::Frame() const noexcept { return Impl->Frame; }
bool FBeliefRuntimeFixture::Hearing(const FHearingCommandView& Command, FHearingCommandReply& Out) noexcept
{
	std::size_t Written = 0;
	return Impl && EncodeHearingCommand(Command, Impl->Bytes, Written) == ERuntimeStatus::Ready
		&& Impl->Input.Send(HearingStageId, HearingCommandSchema, std::span{Impl->Bytes}.first(Written)) && Step()
		&& Impl->Input.Receive() && DecodeHearingReply(Impl->Input.Reply.GetPayload(), Out) == ERuntimeStatus::Ready;
}
bool FBeliefRuntimeFixture::Listen(FRuntimeAudienceKey Audience, FHearingListenerKey& Out) noexcept
{
	FHearingCommandView Command; Command.Kind = EHearingCommand::RegisterListener; Command.ListenerId = 41;
	Command.Sample.Tick = Impl->Tick + 1; Command.Sample.Revision = 1; Command.Sample.Reception.SampleTimeUs = NextSampleUs();
	Command.Sample.Reception.EnvironmentDb = -100; Command.Sample.Reception.ThresholdDb = 0;
	FHearingCommandReply Reply;
	if (!Hearing(Command, Reply) || Reply.Disposition != EHearingDisposition::Ready) { return false; }
	Out = Reply.Listener;
	FRuntimeAttentionCommand Bind; Bind.Kind = ERuntimeAttentionCommand::BindHearing; Bind.Audience = Audience; Bind.HearingListener = Out;
	FRuntimeAttentionReply Bound;
	return Attention(Bind, Bound) && Bound.Disposition == ECognitionDisposition::Ready;
}
bool FBeliefRuntimeFixture::RefreshListener(FHearingListenerKey Listener, Beliefs::FBeliefVector Position) noexcept
{
	FHearingCommandView Command; Command.Kind = EHearingCommand::UpdateListener; Command.ListenerId = Listener.Id; Command.ListenerIncarnation = Listener.Incarnation;
	Command.Sample.Tick = Impl->Tick + 1; Command.Sample.Revision = Impl->Tick + 1; Command.Sample.Position = {Position.X, Position.Y, Position.Z};
	Command.Sample.Reception.SampleTimeUs = NextSampleUs(); Command.Sample.Reception.EnvironmentDb = -100; Command.Sample.Reception.ThresholdDb = 0;
	FHearingCommandReply Reply;
	return Hearing(Command, Reply) && Reply.Disposition == EHearingDisposition::Ready;
}
bool FBeliefRuntimeFixture::Emit(std::uint64_t Sequence, Beliefs::FBeliefVector Position, FStimulusLogicalKey& Out) noexcept
{
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic; std::size_t AcousticBytes = 0;
	if (EncodeHearingAcousticPayload({2, 120}, Acoustic, AcousticBytes) != ERuntimeStatus::Ready) { return false; }
	FStimulusCommandView Command; Command.Kind = EStimulusCommand::Emit; Command.Event.Emitter = 1; Command.Event.Generation = 1;
	Command.Event.Sequence = Sequence; Command.Event.EmissionTick = Impl->Tick + 1; Command.Event.Category = 7;
	Command.Event.Position = {static_cast<float>(Position.X), static_cast<float>(Position.Y), static_cast<float>(Position.Z)}; Command.Event.Strength = 1; Command.Event.Payload = std::span{Acoustic}.first(AcousticBytes);
	std::array<std::byte, 32768> Snapshot; std::size_t Written = 0, SnapshotBytes = 0;
	FStimulusCommandReply Reply;
	if (EncodeStimulusCommand(Command, Impl->Bytes, Snapshot, Written, SnapshotBytes) != ERuntimeStatus::Ready
		|| !Impl->Input.Send(StimulusStageId, StimulusCommandSchema, std::span{Impl->Bytes}.first(Written), std::span{Snapshot}.first(SnapshotBytes))
		|| !Step() || !Impl->Input.Receive() || DecodeStimulusReply(Impl->Input.Reply.GetPayload(), Reply) != ERuntimeStatus::Ready) { return false; }
	Out = {{10, 1, 10}, 1, 1, Sequence}; return Reply.Disposition == EStimulusDisposition::Selected;
}
std::uint64_t FBeliefRuntimeFixture::Tick() const noexcept { return Impl->Tick; }
std::uint64_t FBeliefRuntimeFixture::NextSampleUs() const noexcept
{
	std::uint64_t Result = 0;
	static_cast<void>(SimulationTickToMicroseconds(Impl->Tick + 1, Impl->Settings.RateNumerator, Impl->Settings.RateDenominator, Result));
	return Result;
}
FRuntimeInstance& FBeliefRuntimeFixture::Runtime() noexcept { return Impl->Runtime; }
FRuntimeOwner FBeliefRuntimeFixture::Owner() const noexcept { return Impl->Owner; }
}
