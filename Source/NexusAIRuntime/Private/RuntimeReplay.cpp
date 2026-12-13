#include "AIRuntime/RuntimeReplay.h"
#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeReplayCandidate.h"
#include "RuntimeCompleteReplayPolicy.h"
#include "RuntimeReplayState.h"
#include "RuntimeInstanceState.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <tuple>

namespace Nexus::AIRuntime
{
namespace
{
using namespace AITransport;
std::size_t ReplayStride(const FRuntimeAdmissionConfig& Config) noexcept
{
	return static_cast<std::size_t>(Config.MaxRequestBytes) + Config.MaxReplyBytes + 2ULL * Config.MaxSnapshotBytes;
}
FSnapshotConfig SnapshotConfig(const FRuntimeAdmissionConfig& Config) noexcept
{
	FSnapshotConfig Result;
	Result.Slots = 1;
	Result.MaxBytes = Config.MaxSnapshotBytes;
	Result.MaxLeases = Config.MaxSnapshotClonesPerRequest + 2;
	Result.MaxReservedBytes = std::numeric_limits<std::size_t>::max();
	return Result;
}
bool ReplayBytesEqual(std::span<const std::byte> Left, std::span<const std::byte> Right) noexcept
{
	return Left.size() == Right.size() && std::equal(Left.begin(), Left.end(), Right.begin());
}
}

FRequestLimits FAdmissionReplayState::Limits(const FRuntimeAdmissionConfig& Config) noexcept
{
	FRequestLimits Result;
	Result.MaxOutstanding = Config.MaxPendingPerStream;
	Result.RequestQueueSlots = std::bit_ceil(Config.MaxPendingPerStream);
	Result.CancelQueueSlots = std::bit_ceil(Config.MaxPendingPerStream);
	Result.TraceRecords = 0;
	Result.MaxRequestBytes = Config.MaxRequestBytes;
	Result.MaxReplyBytes = Config.MaxReplyBytes;
	Result.MaxSnapshotBytes = Config.MaxSnapshotBytes;
	Result.InputSnapshotClones = Config.MaxSnapshotClonesPerRequest;
	Result.MaxReservedBytes = std::numeric_limits<std::size_t>::max();
	return Result;
}

ERuntimeStatus FAdmissionReplayState::Measure(const FRuntimeAdmissionConfig& Config, std::uint64_t Budget, std::uint64_t& Out) noexcept
{
	if (Config.MaxReplayRecords == 0) { Out = 0; return ERuntimeStatus::Ready; }
	FChannelCapacity Channel;
	FChannelCapacity Snapshot;
	if (FRequestChannel::Measure(Limits(Config), Channel) != ETransportStatus::Success
		|| FSnapshotStore::Measure(SnapshotConfig(Config), Snapshot) != ETransportStatus::Success)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	std::uint64_t Total = 0;
	auto Add = [&Total, Budget](std::uint64_t Count, std::uint64_t Size)
	{
		if (Size != 0 && Count > (Budget - Total) / Size) { return false; }
		Total += Count * Size;
		return true;
	};
	if (!Add(1, sizeof(FAdmissionReplayState))
		|| !Add(static_cast<std::uint64_t>(Config.MaxReplayRecords) + Config.MaxStreams, sizeof(FAdmissionReplayStream) + Channel.ReservedBytes)
		|| !Add(Config.MaxReplayRecords, sizeof(FAdmissionReplayEntry) + ReplayStride(Config) + Snapshot.ReservedBytes)
		|| !Add(static_cast<std::uint64_t>(Config.MaxBudgetControls) + Config.MaxReplayRecords + Config.MaxStreams + 1, sizeof(FAdmissionControlRecord)))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Out = Total;
	return ERuntimeStatus::Ready;
}

std::span<const std::byte> FAdmissionReplayState::Part(std::size_t Index, std::uint32_t PartIndex) const noexcept
{
	const std::array<std::size_t, 4> Limits{{Config.MaxRequestBytes, Config.MaxSnapshotBytes, Config.MaxReplyBytes, Config.MaxSnapshotBytes}};
	if (Limits[PartIndex] == 0) { return {}; }
	std::size_t Offset = Index * ReplayStride(Config);
	for (std::uint32_t Prior = 0; Prior < PartIndex; ++Prior) { Offset += Limits[Prior]; }
	const FAdmissionTraceRecord& Record = Entries[Index].Record;
	const std::array<std::size_t, 4> Sizes{{Record.RequestBytes, Record.InputSnapshotBytes, Record.ReplyBytes, Record.ReplySnapshotBytes}};
	return {Bytes.data() + Offset, Sizes[PartIndex]};
}

ERuntimeStatus FAdmissionReplayState::Prepare(const FRuntimeAdmissionConfig& InConfig,
	std::span<const FAdmissionReplayRecord> Records, std::span<const FAdmissionControlRecord> InControls) noexcept
{
	Config = InConfig;
	if (Records.size() > Config.MaxReplayRecords || InControls.size() > static_cast<std::size_t>(Config.MaxBudgetControls) + Config.MaxReplayRecords + Config.MaxStreams + 1)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	for (std::size_t Index = 0; Index < Records.size(); ++Index)
	{
		const FAdmissionReplayRecord& Input = Records[Index];
		const FAdmissionTraceRecord& R = Input.Record;
		if (R.Key.Source == 0 || R.Key.Generation == 0 || R.Key.Connection == 0 || R.Key.Sequence == 0 || R.Schema == 0
			|| R.ReplySchema == 0 || R.IntakeOrdinal == 0 || R.TerminalOrdinal == 0
			|| R.IntakeTick > R.CompletionTick || (R.StageAdmissionTick && (*R.StageAdmissionTick < R.IntakeTick || *R.StageAdmissionTick > R.CompletionTick))
			|| (R.CancelAdmissionTick && *R.CancelAdmissionTick > R.CompletionTick)
			|| R.RequestBytes != Input.Request.size() || R.InputSnapshotBytes != Input.InputSnapshot.size()
			|| R.ReplyBytes != Input.Reply.size() || R.ReplySnapshotBytes != Input.ReplySnapshot.size()
			|| R.RequestBytes > Config.MaxRequestBytes || R.ReplyBytes > Config.MaxReplyBytes
			|| R.InputSnapshotBytes > Config.MaxSnapshotBytes || R.ReplySnapshotBytes > Config.MaxSnapshotBytes
			|| R.CloneBudget > Config.MaxSnapshotClonesPerRequest || R.ReplyCapacity > Config.MaxReplyBytes || R.SnapshotCapacity > Config.MaxSnapshotBytes
			|| R.ReplyBytes > R.ReplyCapacity || R.InputSnapshotBytes > R.SnapshotCapacity || R.ReplySnapshotBytes > R.SnapshotCapacity
			|| (R.OriginalTargetTick == 0 ? R.EffectiveTargetTick != R.IntakeTick : R.EffectiveTargetTick != R.OriginalTargetTick)
			|| (R.bInputSnapshot ? R.InputSnapshotSchema == 0 || R.InputSnapshotRevision == 0 : R.InputSnapshotBytes != 0)
			|| (R.bReplySnapshot ? R.ReplySnapshotSchema == 0 || R.ReplySnapshotRevision == 0 : R.ReplySnapshotBytes != 0)
			|| static_cast<unsigned>(R.Outcome) > static_cast<unsigned>(ERequestOutcome::Expired)
			|| static_cast<unsigned>(R.Boundary) > static_cast<unsigned>(EAdmissionBoundary::AfterTickClose)
			|| static_cast<unsigned>(R.IntakeBoundary) > static_cast<unsigned>(EAdmissionBoundary::AfterTickClose)
			|| R.IntakeBoundary == EAdmissionBoundary::AfterStage)
		{
			return ERuntimeStatus::InvalidReplay;
		}
		for (std::size_t Prior = 0; Prior < Index; ++Prior)
		{
			const FAdmissionTraceRecord& P = Records[Prior].Record;
			if (P.Key.Source == R.Key.Source && P.Key.Generation == R.Key.Generation && P.Key.Connection == R.Key.Connection && (P.CloneBudget != R.CloneBudget || P.ReplyCapacity != R.ReplyCapacity || P.SnapshotCapacity != R.SnapshotCapacity)) { return ERuntimeStatus::InvalidReplay; }
			if (P.Key.Source == R.Key.Source && P.Key.Generation == R.Key.Generation && P.Key.Connection == R.Key.Connection
				&& (P.IntakeOrdinal == R.IntakeOrdinal || P.TerminalOrdinal == R.TerminalOrdinal))
			{
				return ERuntimeStatus::InvalidReplay;
			}
		}
	}
	std::uint64_t LastOrder = 0;
	std::uint64_t LastTick = 0;
	for (const FAdmissionControlRecord& Control : InControls)
	{
		if (Control.Order == 0 || Control.Order <= LastOrder || Control.Tick < LastTick
			|| ((Control.Kind == EAdmissionControlKind::StreamClose || Control.Kind == EAdmissionControlKind::AfterTickClose)
				&& (Control.Source == 0 || Control.Generation == 0 || Control.Connection == 0))
			|| (Control.Kind == EAdmissionControlKind::WakeStage && Control.Stage == 0)
			|| static_cast<unsigned>(Control.Kind) > static_cast<unsigned>(EAdmissionControlKind::Stop))
		{
			return ERuntimeStatus::InvalidReplay;
		}
		LastOrder = Control.Order;
		LastTick = Control.Tick;
		if (StopTick && Control.Tick > *StopTick) { return ERuntimeStatus::InvalidReplay; }
		if (Control.Kind == EAdmissionControlKind::Stop)
		{
			if (StopTick) { return ERuntimeStatus::InvalidReplay; }
			StopTick = Control.Tick;
		}
	}
	for (const FAdmissionReplayRecord& Input : Records)
	{
		if (StopTick && Input.Record.CompletionTick > *StopTick) { return ERuntimeStatus::InvalidReplay; }
	}
	if ((!Records.empty() && (!Entries.TryResize(Records.size()) || (ReplayStride(Config) != 0 && !Bytes.TryResize(Records.size() * ReplayStride(Config)))))
		|| (!Streams.TryResize(static_cast<std::size_t>(Config.MaxReplayRecords) + Config.MaxStreams))
		|| (!InControls.empty() && !Controls.TryResize(InControls.size())))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	for (std::size_t Index = 0; Index < InControls.size(); ++Index) { Controls[Index] = InControls[Index]; }
	RecordCount = Records.size();
	for (std::size_t Index = 0; Index < Records.size(); ++Index)
	{
		FAdmissionReplayEntry& Entry = Entries[Index];
		Entry.Record = Records[Index].Record;
		const ERuntimeStatus StreamReady = PrepareStream(Entry.Record.Key, Entry.Record.CloneBudget,
			Entry.Record.ReplyCapacity, Entry.Record.SnapshotCapacity, Entry.Stream);
		if (StreamReady != ERuntimeStatus::Ready) { return StreamReady; }
		const std::array<std::span<const std::byte>, 4> Parts{{Records[Index].Request, Records[Index].InputSnapshot, Records[Index].Reply, Records[Index].ReplySnapshot}};
		std::size_t Offset = Index * ReplayStride(Config);
		const std::array<std::size_t, 4> Sizes{{Config.MaxRequestBytes, Config.MaxSnapshotBytes, Config.MaxReplyBytes, Config.MaxSnapshotBytes}};
		for (std::size_t PartIndex = 0; PartIndex < Parts.size(); ++PartIndex)
		{
			if (!Parts[PartIndex].empty()) { std::memcpy(Bytes.data() + Offset, Parts[PartIndex].data(), Parts[PartIndex].size()); }
			Offset += Sizes[PartIndex];
		}
		if (Entry.Record.bInputSnapshot)
		{
			FSnapshotConfig PoolConfig = SnapshotConfig(Config);
			PoolConfig.MaxLeases = Entry.Record.CloneBudget + 2;
			if (Entry.SnapshotStore.Prepare(PoolConfig) != ETransportStatus::Success
				|| Entry.SnapshotStore.TryPublish(Entry.Record.InputSnapshotSchema, Entry.Record.InputSnapshotRevision, Part(Index, 1)) != ETransportStatus::Success
				|| Entry.SnapshotStore.TryAcquireLatest(Entry.Snapshot) != ETransportStatus::Success)
			{
				return ERuntimeStatus::AllocationFailure;
			}
		}
	}
	for (const FAdmissionControlRecord& Control : InControls)
	{
		if (Control.Kind != EAdmissionControlKind::StreamClose && Control.Kind != EAdmissionControlKind::AfterTickClose) { continue; }
		std::size_t Stream = 0;
		const ERuntimeStatus Ready = PrepareStream({Control.Source, Control.Generation, 0, Control.Connection}, Config.MaxSnapshotClonesPerRequest,
			Config.MaxReplyBytes, Config.MaxSnapshotBytes, Stream);
		if (Ready != ERuntimeStatus::Ready) { return Ready; }
	}
	return ERuntimeStatus::Ready;
}

ERuntimeStatus FAdmissionReplayState::PrepareStream(FRuntimeRequestKey Key, std::uint32_t CloneBudget,
	std::uint32_t ReplyCapacity, std::uint32_t SnapshotCapacity, std::size_t& Out) noexcept
{
	for (std::size_t Index = 0; Index < StreamCount; ++Index)
	{
		if (Streams[Index].Source.Source == Key.Source && Streams[Index].Source.Generation == Key.Generation
			&& Streams[Index].Source.Connection == Key.Connection) { Out = Index; return ERuntimeStatus::Ready; }
	}
	if (StreamCount == Streams.size()) { return ERuntimeStatus::CapacityExceeded; }
	FAdmissionReplayStream& Source = Streams[StreamCount];
	Source.Source = {Key.Source, Key.Generation, 0, Key.Connection};
	const FPairHandle Pair{1, Key.Connection, static_cast<std::uint32_t>(StreamCount)};
	const FEndpointHandle Requester{1, Key.Source, Key.Generation};
	const FEndpointHandle Responder{1, Key.Source == 1 ? 2ULL : 1ULL, 1};
	FRequestLimits FlowLimits = Limits(Config);
	FlowLimits.InputSnapshotClones = CloneBudget;
	FlowLimits.MaxReplyBytes = ReplyCapacity;
	FlowLimits.MaxSnapshotBytes = SnapshotCapacity;
	if (Source.Channel.Prepare(FlowLimits, Pair, Requester, Responder) != ETransportStatus::Success
		|| Source.Channel.OpenRoles(Source.Producer, Source.Replies, Source.Reader, Source.Writer) != ETransportStatus::Success)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	Out = StreamCount++;
	return ERuntimeStatus::Ready;
}

bool FAdmissionReplayState::AttachStream(FRuntimeAdmissionState& Admission, std::size_t Index) noexcept
{
	if (Streams[Index].bAttached) { return true; }
	const ERuntimeStatus Status = Admission.Attach(std::move(Streams[Index].Reader), std::move(Streams[Index].Writer), true);
	if (Status != ERuntimeStatus::Ready) { ++Admission.Observation.ReplayMismatches; return false; }
	Streams[Index].bAttached = true;
	return true;
}

std::size_t FAdmissionReplayState::Find(FRequestTicket Ticket) const noexcept
{
	for (std::size_t Index = 0; Index < RecordCount; ++Index)
	{
		if (Entries[Index].bSubmitted && Entries[Index].Ticket == Ticket) { return Index; }
	}
	return NoAdmissionIndex;
}

void FAdmissionReplayState::Inject(FRuntimeAdmissionState& Admission, FInstanceState& Instance, std::uint64_t Tick) noexcept
{
	for (std::size_t ControlIndex = 0; ControlIndex < Controls.size(); ++ControlIndex)
	{
		const FAdmissionControlRecord& Control = Controls[ControlIndex];
		if ((Control.Kind == EAdmissionControlKind::StageBudget || Control.Kind == EAdmissionControlKind::WakeStage)
			&& Tick != 0 && Control.Tick == Tick - 1)
		{
			if (Control.Kind == EAdmissionControlKind::StageBudget) { Instance.Config.StageBudget = Control.Budget; }
			else
			{
				const std::size_t Stage = Instance.FindStage(Control.Stage);
				if (Stage != Instance.StageCount) { Instance.Stages[Stage].Observation.bWakePending = true; }
				else { ++Admission.Observation.ReplayMismatches; }
			}
		}
	}
	InjectRequests(Admission, Tick, EAdmissionBoundary::BeforeStages);
}

void FAdmissionReplayState::InjectRequests(FRuntimeAdmissionState& Admission, std::uint64_t Tick, EAdmissionBoundary Phase,
	std::uint64_t Source, std::uint64_t Generation, std::uint64_t Connection) noexcept
{
	// Repeated bounded minimum selection preserves intake order even when extraction used terminal order.
	for (std::size_t Position = 0; Position < RecordCount; ++Position)
	{
		std::size_t Chosen = NoAdmissionIndex;
		for (std::size_t Index = 0; Index < RecordCount; ++Index)
		{
			const FAdmissionReplayEntry& E = Entries[Index];
			const std::uint64_t SubmitTick = E.Record.CancelAdmissionTick ? (std::min)(E.Record.IntakeTick, *E.Record.CancelAdmissionTick) : E.Record.IntakeTick;
			if (E.bSubmitted || SubmitTick > Tick) { continue; }
			if (Source != 0 && (E.Record.Key.Source != Source || E.Record.Key.Generation != Generation || E.Record.Key.Connection != Connection)) { continue; }
			if (Phase == EAdmissionBoundary::BeforeStages)
			{
				if (E.Record.IntakeBoundary != Phase && (!E.Record.CancelAdmissionTick || *E.Record.CancelAdmissionTick >= E.Record.IntakeTick)) { continue; }
			}
			else if (E.Record.IntakeBoundary != Phase || E.Record.IntakeTick != Tick) { continue; }
			if (Chosen == NoAdmissionIndex || std::tie(E.Record.IntakeTick, E.Record.Key.Source, E.Record.IntakeOrdinal)
				< std::tie(Entries[Chosen].Record.IntakeTick, Entries[Chosen].Record.Key.Source, Entries[Chosen].Record.IntakeOrdinal)) { Chosen = Index; }
		}
		if (Chosen == NoAdmissionIndex) { break; }
		FAdmissionReplayEntry& Entry = Entries[Chosen];
		if (!AttachStream(Admission, Entry.Stream)) { break; }
		FRequestSubmission Submission{Entry.Record.Key.Sequence, Entry.Record.OriginalTargetTick, Entry.Record.Route, Entry.Record.Schema, Part(Chosen, 0)};
		if (Streams[Entry.Stream].Producer.TryRequest(Submission, Entry.Snapshot.IsValid() ? &Entry.Snapshot : nullptr, Entry.Ticket) != ETransportStatus::Success)
		{
			++Admission.Observation.ReplayMismatches;
			break;
		}
		Entry.bSubmitted = true;
		Entry.Snapshot.Reset();
	}
	for (std::size_t Index = 0; Index < RecordCount; ++Index)
	{
		FAdmissionReplayEntry& Entry = Entries[Index];
		if (Entry.bSubmitted && !Entry.bCancelSent && Entry.Record.CancelAdmissionTick && *Entry.Record.CancelAdmissionTick == Tick)
		{
			if (Streams[Entry.Stream].Producer.TryCancel(Entry.Ticket) != ETransportStatus::Success) { ++Admission.Observation.ReplayMismatches; }
			Entry.bCancelSent = true;
		}
	}
	for (std::size_t ControlIndex = 0; ControlIndex < Controls.size(); ++ControlIndex)
	{
		const FAdmissionControlRecord& Control = Controls[ControlIndex];
		if (Phase == EAdmissionBoundary::BeforeStages && Control.Kind == EAdmissionControlKind::StreamClose && Control.Tick == Tick)
		{
			for (std::size_t Stream = 0; Stream < StreamCount; ++Stream)
			{
				if (Streams[Stream].Source.Source == Control.Source && Streams[Stream].Source.Generation == Control.Generation && Streams[Stream].Source.Connection == Control.Connection)
				{
					if (AttachStream(Admission, Stream)) { Streams[Stream].Producer.RequestClose(); }
				}
			}
		}
	}
}

void FAdmissionReplayState::AfterTick(FInstanceState& Instance, std::uint64_t Tick) noexcept
{
	FRuntimeAdmissionState& Admission = Instance.Admission;
	if (LastAfterTick && *LastAfterTick == Tick) { return; }
	LastAfterTick = Tick;
	for (std::size_t ControlIndex = 0; ControlIndex < Controls.size(); ++ControlIndex)
	{
		const FAdmissionControlRecord& Control = Controls[ControlIndex];
		if (Control.Kind == EAdmissionControlKind::AfterTickClose && Control.Tick == Tick)
		{
			InjectRequests(Admission, Tick, EAdmissionBoundary::AfterTickClose, Control.Source, Control.Generation, Control.Connection);
			for (std::size_t Stream = 0; Stream < StreamCount; ++Stream)
			{
				if (Streams[Stream].Source.Source == Control.Source && Streams[Stream].Source.Generation == Control.Generation
					&& Streams[Stream].Source.Connection == Control.Connection) { static_cast<void>(AttachStream(Admission, Stream)); }
			}
			if (Admission.Detach(Instance, Control.Source, Tick, false) != ERuntimeStatus::Ready) { ++Admission.Observation.ReplayMismatches; }
		}
		if (Control.Kind == EAdmissionControlKind::Stop && Control.Tick == Tick)
		{
			InjectRequests(Admission, Tick, EAdmissionBoundary::AfterTickStop);
			static_cast<void>(Instance.StopInstance(Tick, false));
		}
	}
}

void FAdmissionReplayState::Verify(FRuntimeAdmissionState& Admission, std::uint64_t Tick) noexcept
{
	for (std::size_t Stream = 0; Stream < StreamCount; ++Stream)
	{
		FRequestReply Reply;
		for (std::uint32_t Count = 0; Count < Config.MaxPendingPerStream; ++Count)
		{
			if (Streams[Stream].Replies.TryReceive(Reply) != ETransportStatus::Success) { break; }
			const std::size_t Index = Find(Reply.Metadata.Ticket);
			if (Index == NoAdmissionIndex) { ++Admission.Observation.ReplayMismatches; continue; }
			FAdmissionReplayEntry& Entry = Entries[Index];
			const FAdmissionTraceRecord& R = Entry.Record;
			const std::uint64_t Ordinal = ++Streams[Stream].TerminalOrdinal;
			if (Entry.bCompleted || R.TerminalOrdinal != Ordinal || R.IntakeTick != Reply.Completion.IntakeTick
				|| R.StageAdmissionTick != Reply.Completion.StageAdmissionTick || R.CompletionTick != Reply.Completion.CompletionTick
				|| R.Outcome != Reply.Completion.Outcome || R.ReplySchema != Reply.Completion.Schema
				|| !ReplayBytesEqual(Part(Index, 2), Reply.GetPayload()) || R.bReplySnapshot != Reply.Snapshot.IsValid()
				|| (R.bReplySnapshot && (R.ReplySnapshotSchema != Reply.Snapshot.GetSchema() || R.ReplySnapshotRevision != Reply.Snapshot.GetKey().Revision
					|| !ReplayBytesEqual(Part(Index, 3), Reply.Snapshot.GetBytes()))))
			{
				++Admission.Observation.ReplayMismatches;
			}
			Entry.bCompleted = true;
			Reply = {};
		}
	}
	for (std::size_t Index = 0; Index < RecordCount; ++Index)
	{
		if (!Entries[Index].bCompleted && Entries[Index].Record.CompletionTick < Tick) { ++Admission.Observation.ReplayMismatches; }
	}
}

void FAdmissionReplayState::VerifyCompletion(FRuntimeAdmissionState& Admission, const FAdmissionPending& Pending,
	const FAdmissionTraceRecord& Actual) noexcept
{
	const std::size_t Index = Pending.Replay;
	if (Index == NoAdmissionIndex || !(Entries[Index].Record == Actual))
	{
		++Admission.Observation.ReplayMismatches;
	}
}

void FRuntimeAdmissionState::StartReplay(FInstanceState& Instance) noexcept
{
	if (!Replay) { return; }
	Replay->Inject(*this, Instance, 0);
	EndTick(Instance, 0);
}

ERuntimeStatus FRuntimeAdmissionState::PrepareReplay(std::span<const FAdmissionReplayRecord> Records,
	std::span<const FAdmissionControlRecord> InControls) noexcept
{
	if (Replay || Observation.AttachedStreams != 0) { return ERuntimeStatus::InvalidTransition; }
	if (Config.MaxReplayRecords == 0 || Records.size() > Config.MaxReplayRecords
		|| InControls.size() > static_cast<std::size_t>(Config.MaxBudgetControls) + Config.MaxReplayRecords + Config.MaxStreams + 1)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FAdmissionReplayState>();
	if (!Candidate) { return ERuntimeStatus::AllocationFailure; }
	const ERuntimeStatus Status = Candidate->Prepare(Config, Records, InControls);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	Replay.swap(Candidate);
	return ERuntimeStatus::Ready;
}
}

namespace Nexus::AIRuntime
{
namespace RuntimeCompleteReplay
{
class FOperation
{
public:
	explicit FOperation(std::atomic_flag& InGate) noexcept : Gate(InGate), bHeld(!Gate.test_and_set(std::memory_order_acquire)) {}
	~FOperation() { if (bHeld) { Gate.clear(std::memory_order_release); } }
	explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Gate;
	bool bHeld;
};
auto DescriptorIdentity(const FProviderDescriptor& Value) noexcept
{
	return std::tie(Value.Id, Value.Mode, Value.Capabilities, Value.Units, Value.Peer, Value.RequestSchema, Value.ResultSchema, Value.MaxInFlight);
}
bool Pristine(const FInstanceState& State) noexcept
{
	for (const auto& Agent : State.Agents) { if (Agent.bOccupied) { return false; } }
	return State.Clock.Observe().Tick == 0 && (!State.Stimulus || State.Stimulus->IsPristine())
		&& (!State.Hearing || State.Hearing->IsPristine()) && (!State.Vision || State.Vision->IsPristine())
		&& (!State.Cognition || State.Cognition->IsPristine()) && (!State.Blackboard || State.Blackboard->IsPristine())
		&& (!State.Actions || State.Actions->IsPristine()) && (!State.Planning || State.Planning->IsPristine());
}
void CaptureCounts(const FInstanceState& State, FRuntimeReplayTopology& Topology) noexcept
{
	Topology.UtilityRevisionCount = State.Utility ? State.Utility->Catalog->PublishedCount() : 0;
	Topology.SpatialSourceCount = State.Spatial ? State.Spatial->Catalog->PublishedCount() : 0;
	Topology.SpatialExposureCount = State.Spatial && State.Spatial->Queries ? State.Spatial->Queries->Exposures->PublishedCount() : 0;
	Topology.SpatialDispatchCount = State.Spatial ? State.Spatial->DispatchCount : 0;
	Topology.SceneCount = State.Foliage ? State.Foliage->PublishedCount() : 0;
	Topology.NavigationCount = State.BeliefNavigation ? State.BeliefNavigation->PublishedCount() : 0;
	Topology.ConditionBundleCount = State.ConditionBundles ? State.ConditionBundles->PublishedCount() : 0;
	Topology.HfsmProgramCount = State.HfsmPrograms ? State.HfsmPrograms->PublishedCount() : 0;
	Topology.PlanningProgramCount = State.PlanningPrograms ? State.PlanningPrograms->PublishedCount() : 0;
	Topology.VisionDispatchCount = State.Vision ? State.Vision->DispatchCount() : 0;
}
}
bool FRuntimeReplayTopology::operator==(const FRuntimeReplayTopology& Other) const noexcept
{
	if (std::tie(UtilityRevisionCount, SpatialSourceCount, SpatialExposureCount, SceneCount, NavigationCount, ConditionBundleCount,
			HfsmProgramCount, PlanningProgramCount, SpatialDispatchCount, VisionDispatchCount, SpatialProviderCount, VisionProviderCount)
		!= std::tie(Other.UtilityRevisionCount, Other.SpatialSourceCount, Other.SpatialExposureCount, Other.SceneCount, Other.NavigationCount,
			Other.ConditionBundleCount, Other.HfsmProgramCount, Other.PlanningProgramCount, Other.SpatialDispatchCount,
			Other.VisionDispatchCount, Other.SpatialProviderCount, Other.VisionProviderCount)
		|| SpatialProviderCount > SpatialProviders.size() || VisionProviderCount > VisionProviders.size()) { return false; }
	for (std::size_t Index = 0; Index < SpatialProviderCount; ++Index)
	{
		const auto& A = SpatialProviders[Index]; const auto& B = Other.SpatialProviders[Index];
		if (RuntimeCompleteReplay::DescriptorIdentity(A.Descriptor) != RuntimeCompleteReplay::DescriptorIdentity(B.Descriptor)
			|| A.QueueSlots != B.QueueSlots || A.bLarge != B.bLarge || A.RetainedPortBytes != B.RetainedPortBytes) { return false; }
	}
	for (std::size_t Index = 0; Index < VisionProviderCount; ++Index)
	{
		const auto& A = VisionProviders[Index]; const auto& B = Other.VisionProviders[Index];
		if (RuntimeCompleteReplay::DescriptorIdentity(A.Descriptor) != RuntimeCompleteReplay::DescriptorIdentity(B.Descriptor)
			|| A.QueueSlots != B.QueueSlots || A.ContextRevisionBytes != B.ContextRevisionBytes
			|| A.ContextRevisionBytes > A.ContextRevision.size()
			|| !std::equal(A.ContextRevision.begin(), A.ContextRevision.begin() + A.ContextRevisionBytes, B.ContextRevision.begin())) { return false; }
	}
	return true;
}
bool FRuntimeReplaySetup::operator==(const FRuntimeReplaySetup& Other) const noexcept
{
	return Config == Other.Config && Seeds == Other.Seeds && Topology == Other.Topology;
}
ERuntimeStatus FRuntimeInstance::BeginRuntimeRecording(FRuntimeOwner Owner) noexcept
{
	RuntimeCompleteReplay::FOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	auto& S = *State;
	const auto Admission = S.Admission.Observe();
	if (S.bRuntimeRecording || S.bRuntimeReplay || S.bPerceptionRecording || Admission.bReplay
		|| !RuntimeCompleteReplay::Pristine(S) || !S.Config.Admission.TraceRecordsPerStream || !S.Config.Admission.MaxReplayRecords
		|| Admission.Intake || Admission.Terminals || Admission.Pending || Admission.Recorded) { return ERuntimeStatus::InvalidTransition; }
	if (S.Utility)
	{
		if (S.Utility->IsManaged()) { return ERuntimeStatus::InvalidTransition; }
		if (S.Utility->Captures) { for (const auto& Slot : S.Utility->Captures->Slots) { if (Slot.bOccupied) { return ERuntimeStatus::InvalidTransition; } } }
	}
	if (S.Spatial)
	{
		const auto& Spatial = *S.Spatial;
		if (Spatial.IsManaged() || !Spatial.Config.MaxDispatchTraceRecords || Spatial.bStopped || Spatial.bDispatchMismatch
			|| Spatial.CoverPool.HasNonUniqueAnchors() || Spatial.TerrainPool.HasNonUniqueAnchors()) { return ERuntimeStatus::InvalidTransition; }
		for (const auto& Tile : Spatial.Tiles) { if (Tile.bUsed) { return ERuntimeStatus::InvalidTransition; } }
		if (Spatial.Queries)
		{
			if (Spatial.Queries->Diagnostics.HasNonUniqueAnchors()) { return ERuntimeStatus::InvalidTransition; }
			for (const auto& Query : Spatial.Queries->Slots) { if (Query.bUsed) { return ERuntimeStatus::InvalidTransition; } }
		}
	}
	FRuntimeReplayInitialSeeds Seeds;
	Seeds.NextAgentOrdinal = S.NextAgentOrdinal;
	Seeds.NextUtilityCaptureOrdinal = S.Utility && S.Utility->Captures ? S.Utility->Captures->NextOrdinal : 1;
	Seeds.NextSpatialTileIncarnation = S.NextSpatialTileIncarnation;
	Seeds.NextSpatialProviderIncarnation = S.Spatial ? S.Spatial->Setup.InitialProviderIncarnation : S.NextSpatialProviderIncarnation;
	Seeds.NextSpatialPinOrdinal = S.Spatial ? S.Spatial->NextPin : S.NextSpatialPinOrdinal;
	Seeds.NextSpatialQueryIncarnation = S.Spatial && S.Spatial->Queries ? S.Spatial->Queries->NextIncarnation : S.NextSpatialQueryIncarnation;
	Seeds.Stimulus = S.Stimulus ? S.Stimulus->GetSeeds() : S.StimulusSeeds;
	Seeds.Hearing = S.Hearing ? S.Hearing->GetSeeds() : S.HearingSeeds;
	Seeds.Vision = S.VisionSeeds;
	Seeds.Cognition = S.Cognition ? S.Cognition->GetSeeds() : S.CognitionSeeds;
	Seeds.Blackboard = S.Blackboard ? S.Blackboard->GetSeeds() : S.BlackboardSeeds;
	Seeds.Actions = S.Actions ? S.Actions->GetSeeds() : S.ActionsSeeds;
	Seeds.Planning = S.Planning ? S.Planning->GetSeeds() : S.PlanningSeeds;
	if (!RuntimeCompleteReplayPolicy::SeedsValid(Seeds, static_cast<bool>(S.Spatial))) { return ERuntimeStatus::GenerationExhausted; }
	FRuntimeReplayTopology Topology;
	if (S.Spatial)
	{
		if (S.Spatial->Setup.Providers > Topology.SpatialProviders.size()) { return ERuntimeStatus::InvalidReplay; }
		Topology.SpatialProviderCount = S.Spatial->Setup.Providers;
		std::copy_n(S.Spatial->Setup.Links.begin(), Topology.SpatialProviderCount, Topology.SpatialProviders.begin());
	}
	Topology.VisionProviderCount = S.Vision ? S.Vision->ProviderCount() : 0;
	if (Topology.VisionProviderCount > Topology.VisionProviders.size()) { return ERuntimeStatus::InvalidReplay; }
	for (std::uint32_t Index = 0; Index < Topology.VisionProviderCount; ++Index)
	{
		const auto Status = S.Vision->ReadProviderSetup(Index, Topology.VisionProviders[Index]);
		if (Status != ERuntimeStatus::Ready) { return Status; }
	}
	// The journal transition is the last operation that can fail; all other feature flags publish together.
	if (S.Vision)
	{
		const auto Status = S.Vision->BeginRecording();
		if (Status != ERuntimeStatus::Ready) { return Status; }
	}
	S.RuntimeInitialSeeds = Seeds; S.RuntimeInitialTopology = Topology; S.RuntimeInitialBudget = S.Config.StageBudget;
	S.StimulusSeeds = Seeds.Stimulus; S.HearingSeeds = Seeds.Hearing; S.VisionSeeds = Seeds.Vision; S.CognitionSeeds = Seeds.Cognition;
	S.BlackboardSeeds = Seeds.Blackboard; S.ActionsSeeds = Seeds.Actions; S.PlanningSeeds = Seeds.Planning;
	S.PerceptionInitialNextAgentOrdinal = Seeds.NextAgentOrdinal; S.PerceptionInitialBudget = S.Config.StageBudget;
	S.VisionInitialProviders = Topology.VisionProviders; S.VisionInitialProviderCount = Topology.VisionProviderCount;
	if (S.Utility)
	{
		S.Utility->Setup = {Seeds.NextAgentOrdinal, S.Config.Utility, 0, Seeds.NextUtilityCaptureOrdinal};
		S.Utility->Mode = FRuntimeUtilityState::EMode::Recording;
	}
	if (S.Spatial)
	{
		S.Spatial->Setup.Config = S.Config; S.Spatial->Setup.InitialTileIncarnation = Seeds.NextSpatialTileIncarnation;
		S.Spatial->Setup.InitialPinOrdinal = Seeds.NextSpatialPinOrdinal; S.Spatial->Setup.InitialQueryIncarnation = Seeds.NextSpatialQueryIncarnation;
		S.Spatial->Mode = FRuntimeSpatialState::EMode::Recording;
	}
	S.bPerceptionRecording = true; S.bRuntimeRecording = true;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::ReadRuntimeReplaySetup(FRuntimeOwner Owner, FRuntimeReplaySetup& Out) const noexcept
{
	RuntimeCompleteReplay::FOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	const auto& S = *State;
	if ((!S.bRuntimeRecording && !S.bRuntimeReplay) || Lifecycle != ERuntimeLifecycle::Stopped) { return ERuntimeStatus::InvalidTransition; }
	if (S.bFoliageVisibilityFailure || S.bNavigationVisibilityFailure || S.bConditionBundleVisibilityFailure
		|| S.bHfsmProgramVisibilityFailure || S.bPlanningProgramVisibilityFailure
		|| (S.Spatial && S.Spatial->bDispatchMismatch) || (S.Vision && !S.Vision->DispatchReplayComplete())
		|| S.StopDiagnostics.AdmissionStatus != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidReplay; }
	const auto Records = S.Admission.Replay ? S.Admission.Replay->RecordCount : S.Admission.RecordedReplayRecords;
	if (Records > S.Config.Admission.MaxReplayRecords) { return ERuntimeStatus::InvalidReplay; }
	FRuntimeReplaySetup Candidate;
	Candidate.Config = S.Config; Candidate.Config.StageBudget = S.RuntimeInitialBudget;
	Candidate.Seeds = S.RuntimeInitialSeeds; Candidate.Topology = S.RuntimeInitialTopology;
	RuntimeCompleteReplay::CaptureCounts(S, Candidate.Topology);
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::PrepareRuntimeReplay(FRuntimeOwner Owner, const FRuntimeReplaySetup& Setup,
	const FRuntimeReplayInputsView& Inputs) noexcept
{
	RuntimeCompleteReplay::FOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	const auto Valid = ValidateRuntimeReplay(*State, Setup, Inputs);
	if (Valid != ERuntimeStatus::Ready) { return Valid; }
	FRuntimeReplayCandidate Candidate;
	const auto Prepared = PrepareRuntimeReplayCandidate(*State, Setup, Inputs, Candidate);
	if (Prepared != ERuntimeStatus::Ready) { return Prepared; }
	const auto Admission = State->Admission.PrepareReplay(Inputs.AdmissionRecords, Inputs.Controls);
	if (Admission != ERuntimeStatus::Ready) { return Admission; }
	CommitRuntimeReplayCandidate(*State, std::move(Candidate));
	State->RuntimeInitialSeeds = Setup.Seeds; State->RuntimeInitialTopology = Setup.Topology; State->RuntimeInitialBudget = Setup.Config.StageBudget;
	State->bRuntimeReplay = true; State->bRuntimeRecording = false; State->bPerceptionRecording = false;
	State->Admission.StartReplay(*State);
	if (State->Admission.ReplayStopsAt(0)) { Lifecycle = ERuntimeLifecycle::Stopped; }
	return ERuntimeStatus::Ready;
}
}
