#include "RuntimeStimulusState.h"
#include "RuntimeStimulusData.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"
#include "StimulusBus/Data/Structs/StimulusEvent.h"
#include "StimulusBus/Data/Structs/StimulusFrameInfo.h"
#include "StimulusBus/Data/Structs/AmbientMessage.h"
#include <algorithm>
#include <limits>

namespace Nexus::AIRuntime
{
StimulusBus::FStimulusBusConfig RuntimeStimulusBusConfig(const FRuntimeStimulusConfig& C) noexcept
{
	return {C.MaxSources, C.MaxEventsPerSource, C.MaxPayloadBytesPerSource, C.MaxFrameEvents, C.MaxOutputEvents,
		C.MaxFramePayloadBytes, 2, C.MaxFrameAmbientControls};
}
namespace StimulusStateDetail
{
bool ValidConfig(const FRuntimeStimulusConfig& C) noexcept
{
	return C.MaxSources != 0 && C.MaxSources <= 16 && C.MaxEmittersPerSource != 0 && C.MaxEmittersPerSource <= 256
		&& C.MaxEventsPerSource != 0 && C.MaxEventsPerSource <= 256 && C.MaxPayloadBytesPerSource <= 65536
		&& C.MaxAmbientKeysPerSource != 0 && C.MaxAmbientKeysPerSource <= 256
		&& C.MaxAmbientControlsPerSource >= 2 && C.MaxAmbientControlsPerSource <= 512
		&& C.MaxFrameEvents <= 4096 && C.MaxFramePayloadBytes <= 65536 && C.MaxFrameAmbientControls <= 1024
		&& C.MaxSources * C.MaxEventsPerSource <= C.MaxFrameEvents
		&& std::uint64_t(C.MaxSources) * C.MaxPayloadBytesPerSource <= C.MaxFramePayloadBytes
		&& C.MaxSources * C.MaxAmbientControlsPerSource <= C.MaxFrameAmbientControls
		&& C.MaxOutputEvents <= C.MaxFrameEvents && C.RecentInputs != 0 && C.RecentInputs <= 65536
		&& C.RecentPayloadBytes >= (std::max)({1U, C.MaxPayloadBytesPerSource, C.MaxAmbientKeysPerSource * 58U})
		&& C.RecentPayloadBytes <= 16 * 1024 * 1024 && C.MaxFramePins != 0 && C.MaxFramePins <= 256
		&& C.MaxPinsPerSource != 0 && std::uint64_t(C.MaxSources) * C.MaxPinsPerSource <= C.MaxFramePins
		&& C.PinLifetimeTicks != 0 && C.MaxFrameBytes <= StimulusMaxFrameBytes
		&& C.CategoryCount != 0 && C.CategoryCount <= C.Categories.size()
		&& StimulusWire::FrameHeaderBytes + std::uint64_t(C.MaxSources) * 24 + std::uint64_t(C.MaxOutputEvents) * StimulusWire::FrameEventBytes
			+ C.MaxFramePayloadBytes + std::uint64_t(C.MaxFrameAmbientControls) * StimulusWire::FrameAmbientBytes <= C.MaxFrameBytes;
}
std::size_t PlanCount(const FRuntimeStimulusConfig& C) noexcept { return std::size_t(C.MaxSources) * (C.MaxEventsPerSource + C.MaxAmbientControlsPerSource); }
std::size_t SnapshotWidth(const FRuntimeStimulusConfig& C) noexcept { return 19 + std::size_t(C.MaxAmbientKeysPerSource) * StimulusWire::AmbientBytes; }
}
ERuntimeStatus FRuntimeStimulusData::Measure(const FRuntimeStimulusConfig& C, std::uint64_t& Out) noexcept
{
	if (!C.bEnabled) { Out = 0; return ERuntimeStatus::Ready; }
	if (!StimulusStateDetail::ValidConfig(C)) { return ERuntimeStatus::InvalidConfiguration; }
	StimulusBus::FStimulusPreparationCapacity BusCapacity;
	if (StimulusBus::FStimulusBus::MeasurePreparation(RuntimeStimulusBusConfig(C),
		std::span{C.Categories}.first(C.CategoryCount), BusCapacity) != StimulusBus::EStimulusStatus::Ok) { return ERuntimeStatus::InvalidConfiguration; }
	std::uint64_t Total = sizeof(FRuntimeStimulusState) + sizeof(FRuntimeStimulusData) + BusCapacity.RetainedBytes;
	auto Add = [&](std::uint64_t Count, std::uint64_t Width)
	{
		if (Total > C.MaxReservedBytes || Count > (C.MaxReservedBytes - Total) / Width) { return false; }
		Total += Count * Width; return true;
	};
	const auto Sources = C.MaxSources;
	const auto Emitters = std::uint64_t(Sources) * C.MaxEmittersPerSource;
	const auto AmbientCount = std::uint64_t(Sources) * C.MaxAmbientKeysPerSource;
	if (!Add(Sources * 2, sizeof(FRuntimeStimulusSource)) || !Add(Emitters * 2, sizeof(FRuntimeStimulusEmitter))
		|| !Add(AmbientCount * 2, sizeof(FRuntimeStimulusAmbientState))
		|| !Add(StimulusStateDetail::PlanCount(C), sizeof(FRuntimeStimulusPlan))
		|| !Add(C.MaxFrameEvents, sizeof(FRuntimeStimulusPendingEvent)) || !Add(C.MaxFrameAmbientControls, sizeof(FRuntimeStimulusPendingAmbient))
		|| !Add(C.MaxOutputEvents, sizeof(FStimulusFrameEvent)) || !Add(C.MaxFrameAmbientControls, sizeof(FStimulusFrameAmbient))
		|| !Add(Sources, sizeof(FAgentSourceKey)) || !Add(C.MaxAmbientKeysPerSource, sizeof(FRuntimeStimulusAmbient))
		|| !Add(C.MaxFrameAmbientControls, sizeof(FRuntimeStimulusAmbient)) || !Add(C.RecentInputs, sizeof(FRuntimeStimulusRecent))
		|| !Add(C.MaxFramePins + 2, sizeof(FRuntimeStimulusBank)) || !Add(C.MaxFramePins, sizeof(FRuntimeStimulusPin))
		|| !Add(C.RecentPayloadBytes, 1) || !Add(std::uint64_t(C.MaxFramePins + 2) * C.MaxFrameBytes, 1)
		|| !Add(std::uint64_t(Sources) * StimulusStateDetail::SnapshotWidth(C) * 2, 1)
		|| !Add((std::max)(std::size_t(C.MaxPayloadBytesPerSource), std::size_t(C.MaxAmbientKeysPerSource) * StimulusWire::AmbientBytes), 1))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Out = Total; return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeStimulusData::Prepare(const FRuntimeStimulusConfig& C) noexcept
{
	std::uint64_t Bytes = 0;
	const auto Valid = Measure(C, Bytes);
	if (Valid != ERuntimeStatus::Ready) { return Valid; }
	Config = C;
	const auto S = C.MaxSources, E = S * C.MaxEmittersPerSource, A = S * C.MaxAmbientKeysPerSource;
	if (!Sources.TryResize(S) || !WorkingSources.TryResize(S) || !Emitters.TryResize(E) || !WorkingEmitters.TryResize(E)
		|| !Ambient.TryResize(A) || !WorkingAmbient.TryResize(A) || !Plans.TryReserve(StimulusStateDetail::PlanCount(C))
		|| !PendingEvents.TryReserve(C.MaxFrameEvents) || !PendingAmbient.TryReserve(C.MaxFrameAmbientControls)
		|| !FrameEvents.TryReserve(C.MaxOutputEvents) || !FrameAmbient.TryReserve(C.MaxFrameAmbientControls)
		|| !FrameSources.TryReserve(S) || !DecodeAmbient.TryResize(C.MaxAmbientKeysPerSource) || !PlanAmbient.TryReserve(C.MaxFrameAmbientControls)
		|| !Recent.TryResize(C.RecentInputs) || !Banks.TryResize(C.MaxFramePins + 2) || !Pins.TryResize(C.MaxFramePins)
		|| !RecentPayload.TryResize(C.RecentPayloadBytes) || !BankBytes.TryResize(std::size_t(C.MaxFramePins + 2) * C.MaxFrameBytes)
		|| !SnapshotCanonical.TryResize(std::size_t(S) * StimulusStateDetail::SnapshotWidth(C))
		|| !WorkingSnapshotCanonical.TryResize(SnapshotCanonical.size())
		|| !TempSnapshot.TryResize((std::max)(std::size_t(C.MaxPayloadBytesPerSource), std::size_t(C.MaxAmbientKeysPerSource) * StimulusWire::AmbientBytes)))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	return Bus.Initialize(RuntimeStimulusBusConfig(C), std::span{C.Categories}.first(C.CategoryCount)) == StimulusBus::EStimulusStatus::Ok
		? ERuntimeStatus::Ready : ERuntimeStatus::AllocationFailure;
}
FRuntimeStimulusState::FRuntimeStimulusState() noexcept = default;
FRuntimeStimulusState::~FRuntimeStimulusState() noexcept = default;
ERuntimeStatus FRuntimeStimulusState::Measure(const FRuntimeStimulusConfig& Config, std::uint64_t& Out) noexcept { return FRuntimeStimulusData::Measure(Config, Out); }
ERuntimeStatus FRuntimeStimulusState::Prepare(const FRuntimeStimulusConfig& Config, std::uint64_t Instance, std::uint64_t Epoch,
	std::uint32_t Numerator, std::uint32_t Denominator) noexcept
{
	if (!Config.bEnabled) { Data.reset(); return ERuntimeStatus::Ready; }
	std::uint64_t Bytes = 0, Time = 0;
	const auto Measured = Measure(Config, Bytes);
	if (Measured != ERuntimeStatus::Ready) { return Measured; }
	if (Instance == 0 || Epoch == 0 || SimulationTickToMicroseconds(0, Numerator, Denominator, Time) != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidConfiguration; }
	auto Candidate = RuntimeSupport::TryMakeUnique<FRuntimeStimulusData>();
	if (!Candidate) { return ERuntimeStatus::AllocationFailure; }
	const auto Status = Candidate->Prepare(Config);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	Candidate->RateNumerator = Numerator; Candidate->RateDenominator = Denominator;
	Candidate->Seeds = GetSeeds(); Data = std::move(Candidate); return ERuntimeStatus::Ready;
}
FRuntimeStimulusSeeds FRuntimeStimulusState::GetSeeds() const noexcept { return Data ? Data->Seeds : FRuntimeStimulusSeeds{}; }
ERuntimeStatus FRuntimeStimulusState::SetSeeds(FRuntimeStimulusSeeds Seeds) noexcept
{
	if (!Data || !IsPristine()) { return ERuntimeStatus::InvalidTransition; }
	if (Seeds.NextFramePin == 0 || Seeds.NextAmbientControl == 0) { return ERuntimeStatus::InvalidConfiguration; }
	Data->Seeds = Seeds; return ERuntimeStatus::Ready;
}
bool FRuntimeStimulusState::IsPristine() const noexcept { return !Data || (Data->bPristine && Data->Tick == 0 && !Data->bStopped); }
void FRuntimeStimulusState::Shutdown() noexcept
{
	if (!Data) { return; }
	Data->bStopped = true; Data->ClearBorrows();
	for (auto& Pin : Data->Pins) { Pin = {}; }
	for (auto& Bank : Data->Banks) { Bank.References = 0; }
	for (auto& Source : Data->Sources) { Source.bClosing = true; }
	for (auto& Ambient : Data->Ambient) { Ambient.bDesired = false; Ambient.bPublished = false; }
}
void FRuntimeStimulusState::CloseSource(FAgentSourceKey Source, std::uint64_t Tick) noexcept { if (Data) { Data->CloseSource(Source, Tick); } }
ERuntimeStatus FRuntimeStimulusState::Execute(FStageContext& Context) noexcept { return Data ? Data->Execute(Context) : ERuntimeStatus::NotPrepared; }
void FRuntimeStimulusData::ClearBorrows() noexcept
{
	Plans.clear(); PendingEvents.clear(); PendingAmbient.clear(); FrameEvents.clear(); FrameAmbient.clear(); FrameSources.clear(); PlanAmbient.clear();
}
void FRuntimeStimulusData::ExpirePins() noexcept
{
	for (auto& Pin : Pins)
	{
		if (Pin.Bank != StimulusNoIndex && Tick > Pin.Expiry) { --Banks[Pin.Bank].References; Pin = {}; }
	}
}
ERuntimeStatus FRuntimeStimulusData::Reply(FStageContext& Context, const FRuntimeRequestView& Request, FStimulusCommandReply& Value) noexcept
{
	std::array<std::byte, StimulusWire::ReplyHeaderBytes + StimulusFrameChunkBytes> Bytes;
	std::size_t Written = 0;
	if (EncodeStimulusReply(Value, Bytes, Written) != ERuntimeStatus::Ready || Written > Request.ReplyCapacity)
	{
		return Context.CompleteRequest(Request.Key, StimulusReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed);
	}
	return Context.CompleteRequest(Request.Key, StimulusReplySchema, std::span{Bytes}.first(Written));
}
namespace StimulusExecuteDetail
{
bool AmbientEqual(const FRuntimeStimulusAmbient& A, const FRuntimeStimulusAmbient& B) noexcept
{
	std::array<std::byte, StimulusWire::AmbientBytes> Left, Right;
	StimulusWire::FWriter LW{Left}, RW{Right}; StimulusWire::WriteAmbient(LW, A); StimulusWire::WriteAmbient(RW, B); return Left == Right;
}
bool SourceVisible(const FRuntimeStimulusData& D, std::uint32_t Source) noexcept
{
	for (std::uint32_t Index = Source * D.Config.MaxAmbientKeysPerSource; Index < (Source + 1) * D.Config.MaxAmbientKeysPerSource; ++Index)
	{
		const auto& V = D.Ambient[Index];
		if (V.bDesired != V.bPublished || (V.bDesired && !AmbientEqual(V.Desired, V.Published))) { return false; }
	}
	return true;
}
void Count(FStimulusCounters& V, EStimulusDisposition Status) noexcept
{
	std::uint64_t* Target = nullptr;
	switch (Status)
	{
	case EStimulusDisposition::Selected: Target = &V.Selected; break;
	case EStimulusDisposition::Dropped: Target = &V.Dropped; break;
	case EStimulusDisposition::Duplicate: Target = &V.Duplicates; break;
	case EStimulusDisposition::Stale: Target = &V.Stale; break;
	case EStimulusDisposition::Conflict: Target = &V.Conflicts; break;
	case EStimulusDisposition::Invalid: Target = &V.Invalid; break;
	case EStimulusDisposition::Capacity: Target = &V.Capacity; break;
	default: break;
	}
	if (Target && *Target != UINT64_MAX) { ++*Target; }
}
}
ERuntimeStatus FRuntimeStimulusData::Execute(FStageContext& Context) noexcept
{
	if (bStopped) { return ERuntimeStatus::InvalidTransition; }
	struct FCleanup
	{
		FRuntimeStimulusData& D;
		~FCleanup() { D.ClearBorrows(); }
	} Cleanup{*this};
	std::uint64_t Now = 0;
	const auto Converted = SimulationTickToMicroseconds(Context.Tick(), RateNumerator, RateDenominator, Now);
	if (Converted != ERuntimeStatus::Ready) { return Converted; }
	Tick = Context.Tick(); TimeUs = Now;
	if (!Context.Requests().empty()) { bPristine = false; }
	ExpirePins();
	const auto IntakeStatus = Intake(Context);
	if (IntakeStatus != ERuntimeStatus::Ready) { return IntakeStatus; }
	auto NextAmbientOrdinal = Seeds.NextAmbientControl;
	BuildAmbient(NextAmbientOrdinal);
	std::uint32_t Candidate = StimulusNoIndex;
	for (std::uint32_t Index = 0; Index < Banks.size(); ++Index)
	{
		if (Index != Latest && Banks[Index].References == 0) { Candidate = Index; break; }
	}
	if (Candidate == StimulusNoIndex) { return ERuntimeStatus::CapacityExceeded; }
	if (Bus.BeginFrame(Tick, TimeUs) != StimulusBus::EStimulusStatus::Ok) { return ERuntimeStatus::AdmissionFailure; }
	for (std::uint32_t Index = 0; Index < PendingEvents.size(); ++Index)
	{
		const auto& Pending = PendingEvents[Index]; const auto& V = Pending.Value.Input;
		StimulusBus::FStimulusInput Input;
		Input.Key = {Pending.Value.EmissionTimeUs, {Pending.Source, Sources[Pending.Source].BusGeneration},
			V.Category, Index + 1, Pending.Emitter % Config.MaxEmittersPerSource + 1};
		Input.Position = V.Position; Input.Direction = V.Direction; Input.Strength = V.Strength;
		Input.RoomId = V.RoomId; Input.Count = V.Count; Input.Kind = V.Kind; Input.Flags = V.Flags;
		if (Bus.TryEmit(Pending.Source, Input, V.Payload) != StimulusBus::EStimulusStatus::Ok) { return ERuntimeStatus::AdmissionFailure; }
	}
	for (std::uint32_t Index = 0; Index < PendingAmbient.size(); ++Index)
	{
		const auto& Pending = PendingAmbient[Index]; const auto& V = Pending.Value.Value;
		StimulusBus::FAmbientMessage Control;
		// Adapter-local keys enforce authoritative Stop-before-Start; canonical metadata retains the supplied emission tick.
		Control.Key = {TimeUs, {Pending.Ambient, Sources[Pending.Source].BusGeneration}, Config.Categories[0].Id, Index + 1, 1};
		Control.Operation = Pending.Value.Operation; Control.Position = V.Position; Control.Strength = V.Strength; Control.Radius = V.Radius; Control.RoomId = V.RoomId;
		if (Bus.TryEmitAmbient(Control) != StimulusBus::EStimulusStatus::Ok) { return ERuntimeStatus::AdmissionFailure; }
	}
	if (Bus.SealFrame() != StimulusBus::EStimulusStatus::Ok || Bus.TryPublish() != StimulusBus::EStimulusStatus::Ok) { return ERuntimeStatus::AdmissionFailure; }
	std::size_t Written = 0;
	{
		StimulusBus::FStimulusLease Lease;
		if (Bus.GetConsumer().TryAcquireNext(Lease) != StimulusBus::EStimulusStatus::Ok) { return ERuntimeStatus::AdmissionFailure; }
		FrameEvents.clear(); FrameAmbient.clear(); FrameSources.clear();
		for (const auto& Source : Sources) { if (Source.bUsed) { FrameSources.push_back(Source.Key); } }
		std::sort(FrameSources.begin(), FrameSources.end(), StimulusWire::SourceBefore);
		for (const auto& Event : Lease.GetEvents())
		{
			if (Event.Input.Key.Sequence == 0 || Event.Input.Key.Sequence > PendingEvents.size()) { return ERuntimeStatus::AdmissionFailure; }
			auto& Pending = PendingEvents[Event.Input.Key.Sequence - 1]; Pending.bSelected = true;
			auto Value = Pending.Value; Value.Input.Payload = Lease.GetPayload().subspan(Event.PayloadOffset, Event.PayloadLength);
			FrameEvents.push_back(Value);
		}
		for (const auto& Control : Lease.GetAmbient())
		{
			if (Control.Key.Sequence == 0 || Control.Key.Sequence > PendingAmbient.size()) { return ERuntimeStatus::AdmissionFailure; }
			FrameAmbient.push_back(PendingAmbient[Control.Key.Sequence - 1].Value);
		}
		const FStimulusFrameView Frame{Tick, TimeUs, Lease.GetFrame()->Stats, FrameSources, FrameEvents, FrameAmbient};
		const auto Status = EncodeStimulusFrame(Frame, std::span{BankBytes}.subspan(std::size_t(Candidate) * Config.MaxFrameBytes, Config.MaxFrameBytes), Written);
		if (Status != ERuntimeStatus::Ready) { return Status; }
		FrameEvents.clear();
		Lease.Release();
	}
	const auto Publication = std::span<const std::byte>{BankBytes}.subspan(std::size_t(Candidate) * Config.MaxFrameBytes, Written);
	const auto Published = Context.Publish(Publication);
	if (Published != ERuntimeStatus::Ready) { return Published; }
	Banks[Candidate].Tick = Tick; Banks[Candidate].Bytes = static_cast<std::uint32_t>(Written); Banks[Candidate].bPublished = true; Latest = Candidate;
	Seeds.NextAmbientControl = NextAmbientOrdinal;
	CommitAmbient();
	std::copy(WorkingEmitters.begin(), WorkingEmitters.end(), Emitters.begin());
	for (const auto& Pending : PendingEvents) { Plans[Pending.Plan].Disposition = Pending.bSelected ? EStimulusDisposition::Selected : EStimulusDisposition::Dropped; }
	for (const auto& Plan : Plans) { if (Plan.bCommitRecent) { CommitRecent(Plan); } }
	for (std::uint32_t Source = 0; Source < Sources.size(); ++Source)
	{
		for (std::uint32_t Index = Source * Config.MaxAmbientKeysPerSource; Index < (Source + 1) * Config.MaxAmbientKeysPerSource; ++Index)
		{
			auto& AmbientState = Ambient[Index];
			if (AmbientState.LastInputBytes == 0) { continue; }
			FRuntimeStimulusPlan Receipt; Receipt.Source = Source; Receipt.Canonical = AmbientState.LastInput; Receipt.CanonicalBytes = AmbientState.LastInputBytes;
			if (DecodeStimulusCommand(std::span{Receipt.Canonical}.first(Receipt.CanonicalBytes), {}, {}, Receipt.Command) == ERuntimeStatus::Ready
				&& RecentDisposition(Receipt) == EStimulusDisposition::Ready) { CommitRecent(Receipt); }
			AmbientState.LastInputBytes = 0;
		}
		auto& SourceState = Sources[Source];
		if (SourceState.SnapshotBytes != 0)
		{
			const auto Width = 19 + std::size_t(Config.MaxAmbientKeysPerSource) * StimulusWire::AmbientBytes;
			const auto Stored = std::span<const std::byte>{SnapshotCanonical}.subspan(Source * Width, SourceState.SnapshotBytes);
			FRuntimeStimulusPlan Receipt; Receipt.Source = Source; Receipt.CanonicalBytes = 19;
			std::copy_n(Stored.begin(), 19, Receipt.Canonical.begin()); Receipt.Snapshot = Stored.subspan(19);
			if (DecodeStimulusCommand(Stored.first(19), Receipt.Snapshot, {DecodeAmbient}, Receipt.Command) == ERuntimeStatus::Ready
				&& RecentDisposition(Receipt) == EStimulusDisposition::Ready) { CommitRecent(Receipt); }
			SourceState.SnapshotBytes = 0;
		}
	}
	for (const auto& Request : Context.Requests())
	{
		FStimulusCommandReply Value; Value.Tick = Tick;
		const FAgentSourceKey Owner{Request.Key.Source, Request.Key.Generation, Request.Key.Connection};
		const auto Source = FindSource(Owner, false);
		FStimulusCommandView Command;
		const bool Valid = Request.Schema == StimulusCommandSchema && (!Request.bHasSnapshot || Request.SnapshotSchema == StimulusCommandSchema)
			&& DecodeStimulusCommand(Request.Payload, Request.SnapshotBytes, {DecodeAmbient}, Command) == ERuntimeStatus::Ready;
		if (!Valid || Request.ReplyCapacity < StimulusWire::ReplyHeaderBytes)
		{
			const auto Status = Context.CompleteRequest(Request.Key, StimulusReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready) { return Status; }
			continue;
		}
		Value.Kind = Command.Kind; Value.Disposition = EStimulusDisposition::Ready;
		if (Source == StimulusNoIndex)
		{
			const auto Group = ValidateSourceGroup(Context, Owner);
			Value.Disposition = Group == EStimulusDisposition::Ready ? EStimulusDisposition::Capacity : Group;
		}
		else if (Sources[Source].bClosing) { Value.Disposition = EStimulusDisposition::Closed; }
		else if (Command.Kind <= EStimulusCommand::ReconcileAmbientSnapshot)
		{
			const auto Plan = std::find_if(Plans.begin(), Plans.end(), [&](const auto& Item) { return Item.Key == Request.Key; });
			Value.Disposition = Sources[Source].bBad ? Sources[Source].Failure
				: Plan == Plans.end() ? EStimulusDisposition::Invalid : Plan->Disposition;
			Value.bDesiredVisible = StimulusExecuteDetail::SourceVisible(*this, Source);
			if (Value.Disposition == EStimulusDisposition::DesiredRecorded && Value.bDesiredVisible) { Value.Disposition = EStimulusDisposition::Visible; }
			StimulusExecuteDetail::Count(Sources[Source].Counters, Value.Disposition);
		}
		else if (Command.Kind == EStimulusCommand::PinFrame)
		{
			std::uint32_t Bank = StimulusNoIndex, Free = StimulusNoIndex, Owned = 0;
			for (std::uint32_t Index = 0; Index < Banks.size(); ++Index)
			{
				if (Banks[Index].bPublished && (Command.FrameTick == 0 ? Index == Latest : Banks[Index].Tick == Command.FrameTick)) { Bank = Index; break; }
			}
			for (std::uint32_t Index = 0; Index < Pins.size(); ++Index)
			{
				if (Pins[Index].Bank == StimulusNoIndex) { Free = Index; }
				else if (Pins[Index].Source == Owner) { ++Owned; }
			}
			if (Bank == StimulusNoIndex) { Value.Disposition = EStimulusDisposition::UnknownFrame; }
			else if (Free == StimulusNoIndex || Owned >= Config.MaxPinsPerSource) { Value.Disposition = EStimulusDisposition::Capacity; }
			else if (Seeds.NextFramePin == UINT64_MAX || Tick > UINT64_MAX - Config.PinLifetimeTicks) { Value.Disposition = EStimulusDisposition::IdentityExhausted; }
			else
			{
				auto& Pin = Pins[Free]; Pin.Source = Owner; Pin.Value = {Seeds.NextFramePin++, Banks[Bank].Tick};
				Pin.Expiry = Tick + Config.PinLifetimeTicks; Pin.Bank = Bank; ++Banks[Bank].References;
				Value.Pin = Pin.Value; Value.TotalBytes = Banks[Bank].Bytes;
			}
		}
		else if (Command.Kind == EStimulusCommand::ReadFrameChunk || Command.Kind == EStimulusCommand::ReleaseFrame)
		{
			const auto Pin = std::find_if(Pins.begin(), Pins.end(), [&](const auto& Item) { return Item.Bank != StimulusNoIndex && Item.Source == Owner && Item.Value == Command.Pin; });
			if (Pin == Pins.end()) { Value.Disposition = EStimulusDisposition::StalePin; }
			else if (Command.Kind == EStimulusCommand::ReleaseFrame) { --Banks[Pin->Bank].References; *Pin = {}; }
			else if (Command.Offset > Banks[Pin->Bank].Bytes || Command.Length > Banks[Pin->Bank].Bytes - Command.Offset) { Value.Disposition = EStimulusDisposition::Invalid; }
			else if (Request.ReplyCapacity < StimulusWire::ReplyHeaderBytes + Command.Length) { Value.Disposition = EStimulusDisposition::Capacity; }
			else
			{
				Value.Pin = Pin->Value; Value.TotalBytes = Banks[Pin->Bank].Bytes; Value.Offset = Command.Offset;
				Value.Chunk = std::span<const std::byte>{BankBytes}.subspan(std::size_t(Pin->Bank) * Config.MaxFrameBytes + Command.Offset, Command.Length);
			}
		}
		if (Source != StimulusNoIndex)
		{
			Value.Counters = Sources[Source].Counters; Value.bDesiredVisible = StimulusExecuteDetail::SourceVisible(*this, Source);
		}
		const auto Status = Reply(Context, Request, Value);
		if (Status != ERuntimeStatus::Ready) { return Status; }
	}
	for (std::uint32_t Index = 0; Index < Sources.size(); ++Index)
	{
		if (!Sources[Index].bUsed || !Sources[Index].bClosing || !StimulusExecuteDetail::SourceVisible(*this, Index)) { continue; }
		const auto Generation = Sources[Index].BusGeneration; Sources[Index] = {}; Sources[Index].BusGeneration = Generation;
		for (std::uint32_t E = Index * Config.MaxEmittersPerSource; E < (Index + 1) * Config.MaxEmittersPerSource; ++E) { Emitters[E] = {}; }
		for (std::uint32_t A = Index * Config.MaxAmbientKeysPerSource; A < (Index + 1) * Config.MaxAmbientKeysPerSource; ++A) { Ambient[A] = {}; }
	}
	return ERuntimeStatus::Ready;
}
}
