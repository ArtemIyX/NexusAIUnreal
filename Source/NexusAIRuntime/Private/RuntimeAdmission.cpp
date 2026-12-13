#include "AIRuntime/RuntimeAdmission.h"
#include "RuntimeAdmissionState.h"
#include "RuntimeReplayState.h"
#include "RuntimeInstanceState.h"

#include <algorithm>
#if defined(NEXUS_AI_RUNTIME_TEST_HOOKS)
#include <thread>
#endif
#include <cstring>
#include <tuple>
#include <utility>

namespace Nexus::AIRuntime
{
namespace
{
using namespace AITransport;
inline constexpr std::size_t MaxAdmissionStreams = MaxAdmissionStreamCount;
inline constexpr std::uint32_t MaxAdmissionPending = 256;
inline constexpr std::uint32_t MaxAdmissionRecords = 4096;
inline constexpr std::uint32_t MaxAdmissionSnapshotBytes = 16 * 1024 * 1024;
inline constexpr std::uint32_t MaxAdmissionSnapshotClones = 64;

[[nodiscard]] ERuntimeStatus Map(ETransportStatus Status) noexcept
{
	if (Status == ETransportStatus::Success) { return ERuntimeStatus::Ready; }
	if (Status == ETransportStatus::AllocationFailure) { return ERuntimeStatus::AllocationFailure; }
	if (Status == ETransportStatus::CapacityExceeded || Status == ETransportStatus::LeaseLimit) { return ERuntimeStatus::CapacityExceeded; }
	return ERuntimeStatus::AdmissionFailure;
}

[[nodiscard]] std::size_t Stride(const FRuntimeAdmissionConfig& Config) noexcept
{
	return static_cast<std::size_t>(Config.MaxRequestBytes) + Config.MaxReplyBytes + 2 * static_cast<std::size_t>(Config.MaxSnapshotBytes);
}

void Copy(std::span<const std::byte> Source, std::span<std::byte> Destination) noexcept
{
	if (!Source.empty()) { std::memcpy(Destination.data(), Source.data(), Source.size()); }
}
}

FRuntimeAdmissionState::FRuntimeAdmissionState() noexcept = default;
FRuntimeAdmissionState::~FRuntimeAdmissionState() noexcept = default;

ERuntimeStatus FRuntimeAdmissionState::Measure(const FRuntimeAdmissionConfig& Config, std::uint64_t Budget, std::uint64_t& Out) noexcept
{
	if (Config.MaxStreams > MaxAdmissionStreams || Config.MaxPendingPerStream == 0 || Config.MaxPendingPerStream > MaxAdmissionPending
		|| Config.IntakePerStream == 0 || Config.IntakePerStream > Config.MaxPendingPerStream
		|| Config.StageAdmissionsPerStream == 0 || Config.StageAdmissionsPerStream > Config.MaxPendingPerStream
		|| Config.MaxRequestBytes > MaxInlinePayloadBytes || Config.MaxReplyBytes > MaxInlinePayloadBytes
		|| Config.MaxSnapshotBytes > MaxAdmissionSnapshotBytes || Config.TraceRecordsPerStream > MaxAdmissionRecords
		|| Config.MaxReplayRecords > MaxAdmissionRecords || Config.MaxBudgetControls > MaxAdmissionRecords || Config.MaxSnapshotClonesPerRequest > MaxAdmissionSnapshotClones)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	const std::uint64_t Count = static_cast<std::uint64_t>(Config.MaxStreams) * Config.MaxPendingPerStream;
	const std::uint64_t Records = static_cast<std::uint64_t>(Config.MaxStreams) * Config.TraceRecordsPerStream;
	std::uint64_t Total = 0;
	auto Add = [&Total, Budget](std::uint64_t Count, std::uint64_t Size)
	{
		if (Size != 0 && Count > (Budget - Total) / Size) { return false; }
		Total += Count * Size;
		return true;
	};
	if (!Add(Config.MaxStreams, sizeof(FAdmissionStream)) || !Add(Count, sizeof(FAdmissionPending) + sizeof(FAdmissionIntent)
		+ sizeof(std::size_t) * 2 + sizeof(FRuntimeRequestView) + Config.MaxReplyBytes)
		|| !Add(Records, sizeof(FAdmissionTraceEntry)) || !Add(Records, Stride(Config))
		|| (Config.TraceRecordsPerStream != 0 && !Add(static_cast<std::uint64_t>(Config.MaxBudgetControls) + Config.MaxStreams + 1,
			sizeof(FAdmissionControlEntry))))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::uint64_t ReplayBytes = 0;
	const ERuntimeStatus ReplayReady = FAdmissionReplayState::Measure(Config, Budget - Total, ReplayBytes);
	if (ReplayReady != ERuntimeStatus::Ready) { return ReplayReady; }
	Out = Total + ReplayBytes;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeAdmissionState::Prepare(const FRuntimeAdmissionConfig& InConfig) noexcept
{
	Config = InConfig;
	const std::size_t Count = static_cast<std::size_t>(Config.MaxStreams) * Config.MaxPendingPerStream;
	const std::size_t Records = static_cast<std::size_t>(Config.MaxStreams) * Config.TraceRecordsPerStream;
	if ((Config.MaxStreams != 0 && !Streams.TryResize(Config.MaxStreams))
		|| (Count != 0 && (!Pending.TryResize(Count) || !Intents.TryResize(Count) || !Ready.TryResize(Count)
			|| !Views.TryResize(Count) || !ViewPending.TryResize(Count)))
		|| (Count != 0 && Config.MaxReplyBytes != 0 && !IntentBytes.TryResize(Count * Config.MaxReplyBytes))
		|| (Records != 0 && (!Trace.TryResize(Records) || (Stride(Config) != 0 && !TraceBytes.TryResize(Records * Stride(Config)))))
		|| (Config.TraceRecordsPerStream != 0 && !Controls.TryResize(Config.MaxBudgetControls + Config.MaxStreams + 1)))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeAdmissionState::Attach(FRequestReader&& Reader, FReplyWriter&& Writer, bool bReplay) noexcept
{
	if (Replay && !bReplay) { return ERuntimeStatus::InvalidReplay; }
	const FRequestBinding Binding = Reader.GetBinding();
	const FRequestLimits Limits = Reader.GetLimits();
	if ((Replay && !bReplay) || Binding.Flow == 0 || Binding != Writer.GetBinding()
		|| Binding.Requester.Id == 0 || Binding.Requester.Generation == 0
		|| Limits.MaxOutstanding > Config.MaxPendingPerStream || Limits.MaxRequestBytes > Config.MaxRequestBytes
		|| Limits.MaxReplyBytes > Config.MaxReplyBytes || Limits.MaxSnapshotBytes > Config.MaxSnapshotBytes
		|| Limits.InputSnapshotClones > Config.MaxSnapshotClonesPerRequest
		|| (!bReplay && (Limits.TraceRecords > Config.TraceRecordsPerStream || (Config.TraceRecordsPerStream != 0 && Limits.TraceRecords == 0))))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	for (std::size_t Index = 0; Index < Streams.size(); ++Index) { ReleaseClosed(Index); }
	std::size_t Free = Streams.size();
	for (std::size_t Index = 0; Index < Streams.size(); ++Index)
	{
		if (Streams[Index].bAttached && !Streams[Index].bClosed && Streams[Index].Binding.Requester.Id == Binding.Requester.Id)
		{
			return ERuntimeStatus::OwnerConflict;
		}
		if (!Streams[Index].bAttached && Free == Streams.size()) { Free = Index; }
	}
	if (Free == Streams.size()) { return ERuntimeStatus::CapacityExceeded; }
	FAdmissionStream& Stream = Streams[Free];
	Stream.Binding = Binding;
	Stream.Reader = std::move(Reader);
	Stream.Writer = std::move(Writer);
	Stream.bAttached = true;
	++Observation.AttachedStreams;
	return ERuntimeStatus::Ready;
}

std::span<std::byte> FRuntimeAdmissionState::TracePart(std::size_t Index, std::uint32_t Part) noexcept
{
	if (TraceBytes.empty()) { return {}; }
	const std::array<std::size_t, 4> Counts{{Config.MaxRequestBytes, Config.MaxSnapshotBytes, Config.MaxReplyBytes, Config.MaxSnapshotBytes}};
	std::size_t Offset = Index * Stride(Config);
	for (std::uint32_t Prior = 0; Prior < Part; ++Prior) { Offset += Counts[Prior]; }
	return {TraceBytes.data() + Offset, Counts[Part]};
}

ERuntimeStatus FRuntimeAdmissionState::Initialize(std::size_t Index, std::uint64_t Tick, EAdmissionBoundary Boundary) noexcept
{
	FAdmissionPending& Item = Pending[Index];
	const FRequestMetadata Metadata = Item.Request.GetMetadata();
	const std::size_t Source = Index / Config.MaxPendingPerStream;
	Item.Key = {Streams[Source].Binding.Requester.Id, Streams[Source].Binding.Requester.Generation, Metadata.Sequence, Streams[Source].Binding.Pair.Generation};
	Item.IntakeBoundary = Boundary;
	Item.IntakeTick = Tick;
	const std::uint64_t IntakeOrdinal = ++Streams[Source].IntakeOrdinal;
	Item.IntakeOrdinal = IntakeOrdinal;
	Item.EffectiveTick = Metadata.TargetTick == 0 ? Tick : Metadata.TargetTick;
	Item.bIntaken = true;
	++Observation.Intake;
	if (Config.TraceRecordsPerStream != 0 && !Replay)
	{
		if (RecordedReplayRecords == UINT64_MAX) { return ERuntimeStatus::GenerationExhausted; }
		for (std::size_t Offset = 0; Offset < Config.TraceRecordsPerStream; ++Offset)
		{
			const std::size_t Record = Source * Config.TraceRecordsPerStream + Offset;
			if (Trace[Record].bOccupied) { continue; }
			FAdmissionTraceEntry& Entry = Trace[Record];
			Entry.Record = {};
			Entry.Record.Key = Item.Key;
			Entry.Record.OriginalTargetTick = Metadata.TargetTick;
			Entry.Record.EffectiveTargetTick = Item.EffectiveTick;
			Entry.Record.IntakeTick = Tick;
			Entry.Record.IntakeOrdinal = IntakeOrdinal;
			Entry.Record.CloneBudget = Item.Request.GetSnapshotCloneBudget();
			Entry.Record.ReplyCapacity = static_cast<std::uint32_t>(Streams[Source].Writer.GetLimits().MaxReplyBytes);
			Entry.Record.SnapshotCapacity = static_cast<std::uint32_t>(Streams[Source].Writer.GetLimits().MaxSnapshotBytes);
			Entry.Record.IntakeBoundary = Boundary;
			Entry.Record.Route = Metadata.Route;
			Entry.Record.Schema = Metadata.Schema;
			Entry.Record.RequestBytes = static_cast<std::uint32_t>(Item.Request.GetPayload().size());
			Entry.Record.CancelAdmissionTick = Item.Request.GetCancelAdmissionTick();
			FRequestSnapshotView Snapshot;
			if (Item.Request.GetSnapshotView(Snapshot) != ETransportStatus::Success) { return ERuntimeStatus::AdmissionFailure; }
			Entry.Record.bInputSnapshot = Snapshot.bPresent;
			Entry.Record.InputSnapshotSchema = Snapshot.Schema;
			Entry.Record.InputSnapshotRevision = Snapshot.Key.Revision;
			Entry.Record.InputSnapshotBytes = static_cast<std::uint32_t>(Snapshot.Bytes.size());
			Copy(Item.Request.GetPayload(), TracePart(Record, 0));
			Copy(Snapshot.Bytes, TracePart(Record, 1));
			Entry.Credit = Item.Request.TakeAdmissionCredit();
			if (!Entry.Credit.IsValid()) { return ERuntimeStatus::AdmissionFailure; }
			Entry.bOccupied = true;
			Item.Trace = Record;
			++Observation.Recorded;
			++RecordedReplayRecords;
			return ERuntimeStatus::Ready;
		}
		return ERuntimeStatus::CapacityExceeded;
	}
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeAdmissionState::Complete(std::size_t Index, std::uint64_t Tick, ERequestOutcome Outcome,
	std::uint32_t Schema, std::span<const std::byte> Bytes, FSnapshotLease&& Snapshot, EAdmissionBoundary Boundary) noexcept
{
	FAdmissionPending& Item = Pending[Index];
	if (Schema == 0) { Schema = Item.Request.GetMetadata().Schema; }
	FAdmissionStream& Stream = Streams[Index / Config.MaxPendingPerStream];
	FAdmissionTraceRecord Record;
	if (Replay)
	{
		const FRequestMetadata Metadata = Item.Request.GetMetadata();
		Record.Key = Item.Key;
		Record.IntakeTick = Item.IntakeTick;
		Record.IntakeOrdinal = Item.IntakeOrdinal;
		Record.CloneBudget = Item.Request.GetSnapshotCloneBudget();
		Record.ReplyCapacity = static_cast<std::uint32_t>(Stream.Writer.GetLimits().MaxReplyBytes);
		Record.SnapshotCapacity = static_cast<std::uint32_t>(Stream.Writer.GetLimits().MaxSnapshotBytes);
		Record.IntakeBoundary = Item.IntakeBoundary;
		Record.OriginalTargetTick = Metadata.TargetTick;
		Record.EffectiveTargetTick = Item.EffectiveTick;
		Record.Route = Metadata.Route;
		Record.Schema = Metadata.Schema;
		Record.RequestBytes = static_cast<std::uint32_t>(Item.Request.GetPayload().size());
		FRequestSnapshotView SnapshotView;
		static_cast<void>(Item.Request.GetSnapshotView(SnapshotView));
		Record.bInputSnapshot = SnapshotView.bPresent;
		Record.InputSnapshotSchema = SnapshotView.Schema;
		Record.InputSnapshotRevision = SnapshotView.Key.Revision;
		Record.InputSnapshotBytes = static_cast<std::uint32_t>(SnapshotView.Bytes.size());
	}
	if (Item.Trace != NoAdmissionIndex || Replay)
	{
		if (Item.Trace != NoAdmissionIndex) { Record = Trace[Item.Trace].Record; }
		Record.StageAdmissionTick = Item.StageTick;
		Record.CancelAdmissionTick = Item.Request.GetCancelAdmissionTick();
		Record.CompletionTick = Tick;
		Record.TerminalOrdinal = Stream.TerminalOrdinal + 1;
		Record.Outcome = Outcome;
		Record.Boundary = Boundary;
		Record.ReplySchema = Schema;
		Record.ReplyBytes = static_cast<std::uint32_t>(Bytes.size());
		Record.bReplySnapshot = Snapshot.IsValid();
		Record.ReplySnapshotSchema = Snapshot.GetSchema();
		Record.ReplySnapshotRevision = Snapshot.GetKey().Revision;
		Record.ReplySnapshotBytes = static_cast<std::uint32_t>(Snapshot.GetBytes().size());
		if (Item.Trace != NoAdmissionIndex)
		{
			Copy(Bytes, TracePart(Item.Trace, 2));
			Copy(Snapshot.GetBytes(), TracePart(Item.Trace, 3));
		}
	}
	if (Replay) { Replay->VerifyCompletion(*this, Item, Record); }
	const FRequestCompletion Completion{Item.IntakeTick, Item.StageTick, Tick, Outcome, Schema};
	const ETransportStatus Status = Stream.Writer.Complete(std::move(Item.Request), Completion, Bytes, std::move(Snapshot));
	if (Status != ETransportStatus::Success)
	{
		++Observation.TransportFailures;
		return Map(Status);
	}
	if (Item.Trace != NoAdmissionIndex)
	{
		Trace[Item.Trace].Record = Record;
		Trace[Item.Trace].bFinalized = true;
	}
	++Stream.TerminalOrdinal;
	++Observation.Terminals;
	--Observation.Pending;
	Item = {};
	return ERuntimeStatus::Ready;
}

void FRuntimeAdmissionState::ApplyControls(std::size_t Stream, std::uint64_t Tick) noexcept
{
	FRequestCancel Cancel;
	for (std::uint32_t Count = 0; Count < Streams[Stream].Reader.GetLimits().CancelQueueSlots; ++Count)
	{
		const ETransportStatus Status = Streams[Stream].Reader.TryTakeCancelThrough(Streams[Stream].Cutoff, Cancel);
		if (Status == ETransportStatus::Empty || Status == ETransportStatus::Closed) { break; }
		if (Status != ETransportStatus::Success) { ++Observation.TransportFailures; break; }
		const ETransportStatus Admitted = Streams[Stream].Reader.AdmitCancel(Cancel, Tick);
		if (Admitted != ETransportStatus::Success) { ++Observation.IgnoredControls; }
	}
}

void FRuntimeAdmissionState::CaptureAll(std::uint64_t Tick) noexcept
{
	if (bCaptured && CapturedTick == Tick) { return; }
	for (std::size_t Index = 0; Index < Streams.size(); ++Index)
	{
		if (Streams[Index].bAttached && !Streams[Index].bClosed
			&& Streams[Index].Reader.CaptureCutoff(Streams[Index].Cutoff) != ETransportStatus::Success)
		{
			++Observation.TransportFailures;
		}
	}
	CapturedTick = Tick;
	bCaptured = true;
}

void FRuntimeAdmissionState::Intake(FInstanceState* Instance, std::size_t StreamIndex, std::uint64_t Tick, bool bClosing, ERequestOutcome ClosingOutcome, EAdmissionBoundary Boundary) noexcept
{
	FAdmissionStream& Stream = Streams[StreamIndex];
	const std::uint32_t Limit = bClosing || Replay ? Config.MaxPendingPerStream : Config.IntakePerStream;
	for (std::uint32_t Count = 0; Count < Limit; ++Count)
	{
		std::size_t Free = NoAdmissionIndex;
		for (std::size_t Offset = 0; Offset < Config.MaxPendingPerStream; ++Offset)
		{
			const std::size_t Index = StreamIndex * Config.MaxPendingPerStream + Offset;
			if (!Pending[Index].Request.IsValid()) { Free = Index; break; }
		}
		if (Free == NoAdmissionIndex) { break; }
		const ETransportStatus Status = Stream.Reader.TryTakeThrough(Stream.Cutoff, Pending[Free].Request);
		if (Status == ETransportStatus::Empty || Status == ETransportStatus::Closed) { break; }
		if (Status != ETransportStatus::Success) { ++Observation.TransportFailures; break; }
		++Observation.Pending;
		Pending[Free].ReceiptOrdinal = ++Stream.ReceiptOrdinal;
		if (Replay) { Pending[Free].Replay = Replay->Find(Pending[Free].Request.GetMetadata().Ticket); }
	}
	std::array<std::size_t, MaxAdmissionPending> Ordered;
	std::size_t OrderedCount = 0;
	for (std::size_t Offset = 0; Offset < Config.MaxPendingPerStream; ++Offset)
	{
		const std::size_t Index = StreamIndex * Config.MaxPendingPerStream + Offset;
		if (Pending[Index].Request.IsValid()) { Ordered[OrderedCount++] = Index; }
	}
	std::sort(Ordered.begin(), Ordered.begin() + OrderedCount, [this](std::size_t Left, std::size_t Right)
	{
		if (Replay && Pending[Left].Replay != NoAdmissionIndex && Pending[Right].Replay != NoAdmissionIndex)
		{
			return Replay->Entries[Pending[Left].Replay].Record.IntakeOrdinal < Replay->Entries[Pending[Right].Replay].Record.IntakeOrdinal;
		}
		return Pending[Left].ReceiptOrdinal < Pending[Right].ReceiptOrdinal;
	});
	std::uint32_t Initialized = 0;
	for (std::size_t Offset = 0; Offset < OrderedCount; ++Offset)
	{
		const std::size_t Index = Ordered[Offset];
		FAdmissionPending& Item = Pending[Index];
		if (!Item.Request.IsValid()) { continue; }
		if (!Item.bIntaken)
		{
			if (Replay && Item.Replay != NoAdmissionIndex && Replay->Entries[Item.Replay].Record.IntakeTick > Tick && !bClosing) { continue; }
			if (!bClosing && Initialized == Config.IntakePerStream) { continue; }
			if (Replay && !bClosing && Item.Replay != NoAdmissionIndex && Replay->Entries[Item.Replay].Record.IntakeBoundary != EAdmissionBoundary::BeforeStages) { continue; }
			if (Initialize(Index, Tick, Boundary) != ERuntimeStatus::Ready) { ++Observation.TransportFailures; continue; }
			++Initialized;
			const FRequestMetadata Metadata = Item.Request.GetMetadata();
			std::optional<ERequestOutcome> Rejected;
			if (!bClosing && Metadata.Sequence <= Stream.LastSequence) { Rejected = ERequestOutcome::RejectedSequence; }
			else { Stream.LastSequence = Metadata.Sequence; }
			if (!bClosing && !Rejected && Metadata.TargetTick != 0 && Metadata.TargetTick < Tick) { Rejected = ERequestOutcome::RejectedLate; }
			if (!bClosing && !Rejected && Metadata.TargetTick > Tick && Metadata.TargetTick - Tick > Config.MaxFutureTicks) { Rejected = ERequestOutcome::RejectedFuture; }
			if (!bClosing && !Rejected && Instance && Instance->FindStage(Metadata.Route) == Instance->StageCount) { Rejected = ERequestOutcome::UnknownRoute; }
			if (Rejected)
			{
				static_cast<void>(Complete(Index, Tick, *Rejected, 0, {}, {}, EAdmissionBoundary::BeforeStages));
				continue;
			}
		}
		if (bClosing || Item.Request.GetCancelAdmissionTick())
		{
			const ERequestOutcome Outcome = Item.Request.GetCancelAdmissionTick() ? ERequestOutcome::Cancelled : ClosingOutcome;
			static_cast<void>(Complete(Index, Tick, Outcome, 0, {}, {},
				Boundary));
		}
	}
}

void FRuntimeAdmissionState::BeginTick(FInstanceState& Instance, std::uint64_t Tick) noexcept
{
	if (Replay) { Replay->Inject(*this, Instance, Tick); }
#if defined(NEXUS_AI_RUNTIME_TEST_HOOKS)
	if (Instance.TestCutoffGate.load(std::memory_order_acquire) == 1)
	{
		Instance.TestCutoffGate.store(2, std::memory_order_release);
		while (Instance.TestCutoffGate.load(std::memory_order_acquire) != 3) { std::this_thread::yield(); }
	}
#endif
	CaptureAll(Tick);
#if defined(NEXUS_AI_RUNTIME_TEST_HOOKS)
	if (Instance.TestSpatialCatalogGate.load(std::memory_order_acquire) == 1)
	{
		Instance.TestSpatialCatalogGate.store(2, std::memory_order_release);
		while (Instance.TestSpatialCatalogGate.load(std::memory_order_acquire) != 3) { std::this_thread::yield(); }
	}
#endif
	// Request cutoff acquire precedes catalog acquire so Publish-ready then enqueue cannot observe an older prefix.
	if (Instance.Utility) { Instance.Utility->CaptureCatalog(Tick); }
	if (Instance.Spatial) { Instance.Spatial->CaptureCatalog(Tick); }
	Instance.CaptureFoliageVisibility(Tick);
	Instance.CaptureBeliefNavigationVisibility(Tick);
	Instance.CaptureConditionBundleVisibility(Tick);
	Instance.CaptureHfsmProgramVisibility(Tick);
	Instance.CapturePlanningProgramVisibility(Tick);
	for (std::size_t Index = 0; Index < Streams.size(); ++Index)
	{
		if (Streams[Index].bAttached && !Streams[Index].bClosed) { ApplyControls(Index, Tick); }
	}
	for (std::size_t Index = 0; Index < Streams.size(); ++Index)
	{
		FAdmissionStream& Stream = Streams[Index];
		if (!Stream.bAttached || Stream.bClosed) { continue; }
		Intake(&Instance, Index, Tick, Stream.Cutoff.IsClosed(), ERequestOutcome::Disconnected);
		if (Stream.Cutoff.IsClosed())
		{
			if (!Replay && !Controls.empty())
			{
				const ERuntimeStatus Recorded = RecordControl({EAdmissionControlKind::StreamClose, Tick}, Index);
				if (Recorded != ERuntimeStatus::Ready) { ++Observation.TransportFailures; }
			}
			if (Stream.Writer.DrainAndClose(ERequestOutcome::Disconnected, Tick) != ETransportStatus::Success) { ++Observation.TransportFailures; }
			Instance.RemoveConnectionAgents({Stream.Binding.Requester.Id, Stream.Binding.Requester.Generation, Stream.Binding.Pair.Generation}, Tick);
			Stream.bClosed = true;
			Stream.Reader = {};
			Stream.Writer = {};
		}
	}
	ReadyCount = 0;
	for (std::size_t Stream = 0; Stream < Streams.size(); ++Stream)
	{
		std::array<std::size_t, MaxAdmissionPending> Eligible;
		std::size_t Count = 0;
		for (std::size_t Offset = 0; Offset < Config.MaxPendingPerStream; ++Offset)
		{
			const std::size_t Index = Stream * Config.MaxPendingPerStream + Offset;
			if (Pending[Index].Request.IsValid() && Pending[Index].bIntaken && Pending[Index].EffectiveTick <= Tick) { Eligible[Count++] = Index; }
		}
		std::sort(Eligible.begin(), Eligible.begin() + Count, [this](std::size_t Left, std::size_t Right)
		{
			return std::tie(Pending[Left].EffectiveTick, Pending[Left].Key.Sequence) < std::tie(Pending[Right].EffectiveTick, Pending[Right].Key.Sequence);
		});
		for (std::size_t Offset = 0; Offset < (std::min)(Count, static_cast<std::size_t>(Config.StageAdmissionsPerStream)); ++Offset)
		{
			Ready[ReadyCount++] = Eligible[Offset];
		}
	}
	if (ReadyCount > 1) { std::sort(Ready.data(), Ready.data() + ReadyCount, [this](std::size_t Left, std::size_t Right)
	{
		return std::tie(Pending[Left].EffectiveTick, Pending[Left].Key.Source, Pending[Left].Key.Sequence)
			< std::tie(Pending[Right].EffectiveTick, Pending[Right].Key.Source, Pending[Right].Key.Sequence);
	}); }
	for (std::size_t Position = 0; Position < ReadyCount; ++Position)
	{
		const std::size_t Stage = Instance.FindStage(Pending[Ready[Position]].Request.GetMetadata().Route);
		if (Stage != Instance.StageCount) { Instance.Stages[Stage].Observation.bWakePending = true; }
	}
}

void FRuntimeAdmissionState::PrepareStage(std::uint64_t Stage, std::uint64_t Tick) noexcept
{
	ViewCount = 0;
	IntentStatus = ERuntimeStatus::Ready;
	for (std::size_t Position = 0; Position < ReadyCount; ++Position)
	{
		const std::size_t Index = Ready[Position];
		FAdmissionPending& Item = Pending[Index];
		if (!Item.Request.IsValid() || Item.Request.GetMetadata().Route != Stage) { continue; }
		if (!Item.StageTick) { Item.StageTick = Tick; ++Observation.StageAdmissions; }
		const FRequestMetadata Metadata = Item.Request.GetMetadata();
		FRequestSnapshotView Snapshot;
		if (Item.Request.GetSnapshotView(Snapshot) != ETransportStatus::Success) { IntentStatus = ERuntimeStatus::AdmissionFailure; continue; }
		Views[ViewCount] = {Item.Key, Metadata.TargetTick, Item.EffectiveTick, Item.IntakeTick, Metadata.Schema, Item.Request.GetPayload(),
			Snapshot.bPresent, Snapshot.Schema, Snapshot.Key.Revision, Snapshot.Bytes,
			static_cast<std::uint32_t>(Streams[Index / Config.MaxPendingPerStream].Writer.GetLimits().MaxReplyBytes)};
		ViewPending[ViewCount++] = Index;
	}
}

std::span<const FRuntimeRequestView> FRuntimeAdmissionState::Requests() const noexcept { return {Views.data(), ViewCount}; }

std::size_t FRuntimeAdmissionState::FindRequest(FRuntimeRequestKey Key) const noexcept
{
	for (std::size_t View = 0; View < ViewCount; ++View) { if (Views[View].Key == Key) { return ViewPending[View]; } }
	return NoAdmissionIndex;
}

ETransportStatus FRuntimeAdmissionState::CloneInput(FRuntimeRequestKey Key, FSnapshotLease& Out) const noexcept
{
	const std::size_t Index = FindRequest(Key);
	return Index == NoAdmissionIndex ? ETransportStatus::InvalidPayload : Pending[Index].Request.CloneSnapshot(Out);
}

ERuntimeStatus FRuntimeAdmissionState::Intent(FRuntimeRequestKey Key, std::uint32_t Schema, std::span<const std::byte> Bytes,
	FSnapshotLease&& Snapshot, ERequestOutcome Outcome) noexcept
{
	const std::size_t Index = FindRequest(Key);
	if (Index == NoAdmissionIndex) { IntentStatus = ERuntimeStatus::UnknownRequest; return IntentStatus; }
	const FRequestLimits FlowLimits = Streams[Index / Config.MaxPendingPerStream].Writer.GetLimits();
	if (Intents[Index].bValid || Schema == 0 || Bytes.size() > FlowLimits.MaxReplyBytes
		|| Snapshot.GetBytes().size() > FlowLimits.MaxSnapshotBytes || Outcome > ERequestOutcome::Expired)
	{
		IntentStatus = ERuntimeStatus::CapacityExceeded;
		return IntentStatus;
	}
	if (!Bytes.empty()) { Copy(Bytes, {IntentBytes.data() + Index * Config.MaxReplyBytes, Config.MaxReplyBytes}); }
	Intents[Index].Schema = Schema;
	Intents[Index].Bytes = Bytes.size();
	Intents[Index].Outcome = Outcome;
	Intents[Index].Snapshot = std::move(Snapshot);
	Intents[Index].bValid = true;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeAdmissionState::FinishStage(bool bSuccess, std::uint64_t Tick) noexcept
{
	ERuntimeStatus Result = bSuccess ? IntentStatus : ERuntimeStatus::Ready;
	for (std::size_t View = 0; View < ViewCount; ++View)
	{
		const std::size_t Index = ViewPending[View];
		FAdmissionIntent& Completion = Intents[Index];
		if (bSuccess && IntentStatus == ERuntimeStatus::Ready && Completion.bValid)
		{
			const std::span<const std::byte> Bytes = Completion.Bytes == 0 ? std::span<const std::byte>{}
				: std::span<const std::byte>{IntentBytes.data() + Index * Config.MaxReplyBytes, Completion.Bytes};
			const ERuntimeStatus Status = Complete(Index, Tick, Completion.Outcome, Completion.Schema, Bytes,
				std::move(Completion.Snapshot), EAdmissionBoundary::AfterStage);
			if (Status != ERuntimeStatus::Ready) { Result = Status; }
		}
		Completion = {};
	}
	ViewCount = 0;
	return Result;
}

void FRuntimeAdmissionState::EndTick(FInstanceState& Instance, std::uint64_t Tick) noexcept
{
	if (Replay) { Replay->AfterTick(Instance, Tick); Replay->Verify(*this, Tick); }
}

void FRuntimeAdmissionState::CloseIngress() noexcept
{
	for (std::size_t Index = 0; Index < Streams.size(); ++Index) { if (Streams[Index].bAttached && !Streams[Index].bClosed) { Streams[Index].Writer.RequestClose(); } }
}

ERuntimeStatus FRuntimeAdmissionState::DrainForStop(FInstanceState& Instance, std::uint64_t Tick, bool bRecordControl) noexcept
{
	const std::uint64_t PreviousFailures = Observation.TransportFailures;
	bCaptured = false;
	CaptureAll(Tick);
	for (std::size_t Index = 0; Index < Streams.size(); ++Index)
	{
		FAdmissionStream& Stream = Streams[Index];
		if (!Stream.bAttached || Stream.bClosed) { continue; }
		ApplyControls(Index, Tick);
		Intake(nullptr, Index, Tick, true, ERequestOutcome::Stopped, EAdmissionBoundary::AfterTickStop);
		if (Stream.Writer.DrainAndClose(ERequestOutcome::Stopped, Tick) != ETransportStatus::Success) { ++Observation.TransportFailures; }
		Instance.RemoveConnectionAgents({Stream.Binding.Requester.Id, Stream.Binding.Requester.Generation, Stream.Binding.Pair.Generation}, Tick);
		Stream.bClosed = true;
		Stream.Reader = {};
		Stream.Writer = {};
	}
	if (bRecordControl && !Replay && !Controls.empty() && !Controls.back().bValid)
	{
		if (RecordControl({EAdmissionControlKind::Stop, Tick}) != ERuntimeStatus::Ready) { ++Observation.TransportFailures; }
	}
	return Observation.TransportFailures == PreviousFailures ? ERuntimeStatus::Ready : ERuntimeStatus::AdmissionFailure;
}

ERuntimeStatus FRuntimeAdmissionState::Detach(FInstanceState& Instance, std::uint64_t Source, std::uint64_t Tick, bool bRecordControl) noexcept
{
	for (std::size_t Index = 0; Index < Streams.size(); ++Index)
	{
		FAdmissionStream& Stream = Streams[Index];
		if (Stream.bAttached && !Stream.bClosed && Stream.Binding.Requester.Id == Source)
		{
			Stream.Writer.RequestClose();
			if (Stream.Reader.CaptureCutoff(Stream.Cutoff) != ETransportStatus::Success) { return ERuntimeStatus::AdmissionFailure; }
			ApplyControls(Index, Tick);
			Intake(nullptr, Index, Tick, true, ERequestOutcome::Disconnected, EAdmissionBoundary::AfterTickClose);
			static_cast<void>(Stream.Writer.DrainAndClose(ERequestOutcome::Disconnected, Tick));
			Instance.RemoveConnectionAgents({Stream.Binding.Requester.Id, Stream.Binding.Requester.Generation, Stream.Binding.Pair.Generation}, Tick);
			Stream.bClosed = true;
			Stream.Reader = {};
			Stream.Writer = {};
			if (bRecordControl && !Replay)
			{
				const ERuntimeStatus Recorded = RecordControl({EAdmissionControlKind::AfterTickClose, Tick}, Index);
				if (Recorded != ERuntimeStatus::Ready) { ++Observation.TransportFailures; return Recorded; }
			}
			return ERuntimeStatus::Ready;
		}
	}
	return ERuntimeStatus::UnknownRequest;
}

ERuntimeStatus FRuntimeAdmissionState::Extract(std::uint64_t Source, FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept
{
	std::size_t Chosen = NoAdmissionIndex;
	for (std::size_t Index = 0; Index < Trace.size(); ++Index)
	{
		const FAdmissionTraceEntry& Entry = Trace[Index];
		if (Entry.bFinalized && (Source == 0 || Entry.Record.Key.Source == Source)
			&& (Chosen == NoAdmissionIndex || std::tie(Entry.Record.Key.Source, Entry.Record.Key.Generation, Entry.Record.Key.Connection, Entry.Record.TerminalOrdinal)
				< std::tie(Trace[Chosen].Record.Key.Source, Trace[Chosen].Record.Key.Generation, Trace[Chosen].Record.Key.Connection, Trace[Chosen].Record.TerminalOrdinal))) { Chosen = Index; }
	}
	if (Chosen == NoAdmissionIndex) { return ERuntimeStatus::Empty; }
	const FAdmissionTraceRecord Record = Trace[Chosen].Record;
	if (Buffers.Request.size() < Record.RequestBytes || Buffers.InputSnapshot.size() < Record.InputSnapshotBytes
		|| Buffers.Reply.size() < Record.ReplyBytes || Buffers.ReplySnapshot.size() < Record.ReplySnapshotBytes) { return ERuntimeStatus::CapacityExceeded; }
	Copy(TracePart(Chosen, 0).first(Record.RequestBytes), Buffers.Request);
	Copy(TracePart(Chosen, 1).first(Record.InputSnapshotBytes), Buffers.InputSnapshot);
	Copy(TracePart(Chosen, 2).first(Record.ReplyBytes), Buffers.Reply);
	Copy(TracePart(Chosen, 3).first(Record.ReplySnapshotBytes), Buffers.ReplySnapshot);
	Out = Record;
	Trace[Chosen] = {};
	--Observation.Recorded;
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FRuntimeAdmissionState::RecordBudget(std::uint32_t Budget, std::uint64_t Tick) noexcept
{
	return RecordControl({EAdmissionControlKind::StageBudget, Tick, 0, 0, Budget});
}

ERuntimeStatus FRuntimeAdmissionState::RecordWake(std::uint64_t Stage, std::uint64_t Tick) noexcept
{
	FAdmissionControlRecord Record{EAdmissionControlKind::WakeStage, Tick};
	Record.Stage = Stage;
	return RecordControl(Record);
}

ERuntimeStatus FRuntimeAdmissionState::RecordControl(FAdmissionControlRecord Record, std::size_t StreamIndex) noexcept
{
	if (Replay) { return ERuntimeStatus::InvalidReplay; }
	if (Controls.empty()) { return ERuntimeStatus::Ready; }
	std::size_t Index = NoAdmissionIndex;
	if (Record.Kind == EAdmissionControlKind::Stop) { Index = Controls.size() - 1; }
	else if (Record.Kind == EAdmissionControlKind::StreamClose || Record.Kind == EAdmissionControlKind::AfterTickClose)
	{
		if (StreamIndex >= Streams.size() || !Streams[StreamIndex].bAttached) { return ERuntimeStatus::AdmissionFailure; }
		const FRequestBinding& Binding = Streams[StreamIndex].Binding;
		Index = Config.MaxBudgetControls + StreamIndex;
		Record.Source = Binding.Requester.Id;
		Record.Generation = Binding.Requester.Generation;
		Record.Connection = Binding.Pair.Generation;
	}
	else
	{
		for (std::size_t Slot = 0; Slot < Config.MaxBudgetControls; ++Slot)
		{
			if (!Controls[Slot].bValid) { Index = Slot; break; }
		}
	}
	if (Index == NoAdmissionIndex || Controls[Index].bValid) { return ERuntimeStatus::CapacityExceeded; }
	if (ControlOrder == std::numeric_limits<std::uint64_t>::max()) { return ERuntimeStatus::CounterOverflow; }
	Record.Order = ++ControlOrder;
	Controls[Index] = {Record, true};
	return ERuntimeStatus::Ready;
}

void FRuntimeAdmissionState::ReleaseClosed(std::size_t Index) noexcept
{
	if (!Streams[Index].bAttached || !Streams[Index].bClosed) { return; }
	for (std::size_t Offset = 0; Offset < Config.TraceRecordsPerStream; ++Offset)
	{
		if (Trace[Index * Config.TraceRecordsPerStream + Offset].bOccupied) { return; }
	}
	if (!Controls.empty() && Controls[Config.MaxBudgetControls + Index].bValid) { return; }
	Streams[Index] = {};
	--Observation.AttachedStreams;
}

ERuntimeStatus FRuntimeAdmissionState::ExtractControl(FAdmissionControlRecord& Out) noexcept
{
	std::size_t Chosen = NoAdmissionIndex;
	for (std::size_t Index = 0; Index < Controls.size(); ++Index)
	{
		if (Controls[Index].bValid && (Chosen == NoAdmissionIndex || Controls[Index].Record.Order < Controls[Chosen].Record.Order)) { Chosen = Index; }
	}
	if (Chosen == NoAdmissionIndex) { return ERuntimeStatus::Empty; }
	Out = Controls[Chosen].Record;
	Controls[Chosen].bValid = false;
	return ERuntimeStatus::Ready;
}

FAdmissionObservation FRuntimeAdmissionState::Observe() const noexcept
{
	FAdmissionObservation Result = Observation;
	Result.bReplay = static_cast<bool>(Replay);
	return Result;
}

bool FRuntimeAdmissionState::ReplayRangeValid(std::uint64_t EndTick) const noexcept { return !Replay || !Replay->StopTick || EndTick <= *Replay->StopTick; }
std::optional<std::uint64_t> FRuntimeAdmissionState::ReplayStopTick() const noexcept { return Replay ? Replay->StopTick : std::optional<std::uint64_t>{}; }
bool FRuntimeAdmissionState::ReplayStopsAt(std::uint64_t Tick) const noexcept { return Replay && Replay->StopTick && Tick == *Replay->StopTick; }
}
