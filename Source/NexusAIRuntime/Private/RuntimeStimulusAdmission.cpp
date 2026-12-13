#include "RuntimeStimulusData.h"
#include <algorithm>
#include "AIRuntime/RuntimeSimulationTime.h"
#include "StimulusBus/Data/Structs/AmbientMessage.h"

namespace Nexus::AIRuntime
{
std::uint32_t FRuntimeStimulusData::FindSource(FAgentSourceKey Key, bool bCreate) noexcept
{
	std::uint32_t Empty = StimulusNoIndex;
	for (std::uint32_t Index = 0; Index < Sources.size(); ++Index)
	{
		if (Sources[Index].bUsed && Sources[Index].Key == Key) { return Index; }
		if (!Sources[Index].bUsed && Sources[Index].BusGeneration != UINT32_MAX && Empty == StimulusNoIndex) { Empty = Index; }
	}
	if (!bCreate || Empty == StimulusNoIndex) { return StimulusNoIndex; }
	auto& Source = Sources[Empty];
	const auto Generation = Source.BusGeneration + 1;
	Source = {}; Source.Key = Key; Source.BusGeneration = Generation; Source.bUsed = true;
	return Empty;
}
std::uint32_t FRuntimeStimulusData::FindEmitter(std::uint32_t Source, std::uint64_t Id, bool bCreate) noexcept
{
	const auto First = Source * Config.MaxEmittersPerSource;
	std::uint32_t Empty = StimulusNoIndex;
	for (std::uint32_t Index = First; Index < First + Config.MaxEmittersPerSource; ++Index)
	{
		if (WorkingEmitters[Index].Id == Id) { return Index; }
		if (WorkingEmitters[Index].Id == 0 && Empty == StimulusNoIndex) { Empty = Index; }
	}
	if (bCreate && Empty != StimulusNoIndex) { WorkingEmitters[Empty].Id = Id; }
	return bCreate ? Empty : StimulusNoIndex;
}
namespace StimulusAdmissionDetail
{
FAgentSourceKey SourceOf(const FRuntimeRequestView& R) noexcept { return {R.Key.Source, R.Key.Generation, R.Key.Connection}; }
bool Mutation(EStimulusCommand Kind) noexcept { return Kind <= EStimulusCommand::ReconcileAmbientSnapshot; }
bool TimeValid(std::uint64_t Emission, std::uint64_t Tick) noexcept { return Emission <= Tick; }
bool AmbientShape(const FRuntimeStimulusAmbient& V, StimulusBus::EAmbientOperation Op, FRuntimeStimulusData& D) noexcept
{
	std::uint64_t Time = 0;
	if (!TimeValid(V.EmissionTick, D.Tick) || SimulationTickToMicroseconds(V.EmissionTick, D.RateNumerator, D.RateDenominator, Time) != ERuntimeStatus::Ready) { return false; }
	StimulusBus::FAmbientMessage Domain;
	Domain.Key = {Time, {0, 1}, V.Category, 1, 1}; Domain.Operation = Op;
	Domain.Position = V.Position; Domain.Strength = V.Strength; Domain.Radius = V.Radius; Domain.RoomId = V.RoomId;
	return StimulusBus::FStimulusBus::ValidateAmbient(Domain, D.TimeUs, std::span{D.Config.Categories}.first(D.Config.CategoryCount));
}
EStimulusDisposition ValidateGroup(FRuntimeStimulusData& D, FStageContext& Context, FAgentSourceKey Source) noexcept
{
	std::uint64_t Events = 0, Payload = 0, Controls = 0;
	for (const auto& R : Context.Requests())
	{
		if (SourceOf(R) != Source || R.ReplyCapacity < StimulusWire::ReplyHeaderBytes) { continue; }
		FStimulusCommandView V;
		if (R.Schema != StimulusCommandSchema || (R.bHasSnapshot && R.SnapshotSchema != StimulusCommandSchema))
		{
			return EStimulusDisposition::Invalid;
		}
		const auto Status = DecodeStimulusCommand(R.Payload, R.SnapshotBytes, {D.DecodeAmbient}, V);
		if (Status != ERuntimeStatus::Ready) { return Status == ERuntimeStatus::CapacityExceeded ? EStimulusDisposition::Capacity : EStimulusDisposition::Invalid; }
		if (!Mutation(V.Kind)) { continue; }
		if (V.Kind == EStimulusCommand::Emit)
		{
			++Events; Payload += V.Event.Payload.size();
			std::uint64_t Time = 0;
			if (!TimeValid(V.Event.EmissionTick, D.Tick)
				|| SimulationTickToMicroseconds(V.Event.EmissionTick, D.RateNumerator, D.RateDenominator, Time) != ERuntimeStatus::Ready) { return EStimulusDisposition::Invalid; }
			StimulusBus::FStimulusInput Input;
			Input.Key = {Time, {0, 1}, V.Event.Category, 1, 1}; Input.Kind = V.Event.Kind; Input.Flags = V.Event.Flags;
			Input.Position = V.Event.Position; Input.Direction = V.Event.Direction; Input.Strength = V.Event.Strength; Input.Count = V.Event.Count;
			if (StimulusBus::FStimulusBus::ValidateInput(Input, D.TimeUs, std::span{D.Config.Categories}.first(D.Config.CategoryCount)) != StimulusBus::EStimulusStatus::Ok) { return EStimulusDisposition::Invalid; }
		}
		else if (V.Kind == EStimulusCommand::ReconcileAmbientSnapshot)
		{
			Controls += (std::max)(std::size_t{1}, V.Desired.size());
			for (const auto& Value : V.Desired)
			{
				if (!AmbientShape(Value, StimulusBus::EAmbientOperation::Start, D)) { return EStimulusDisposition::Invalid; }
			}
		}
		else
		{
			Controls += V.Kind == EStimulusCommand::ReplaceAmbient ? 2 : 1;
			const auto Op = V.Kind == EStimulusCommand::StartAmbient ? StimulusBus::EAmbientOperation::Start : StimulusBus::EAmbientOperation::Stop;
			if (!AmbientShape(V.Ambient, Op, D) || (V.Kind == EStimulusCommand::ReplaceAmbient
				&& !AmbientShape(V.Replacement, StimulusBus::EAmbientOperation::Start, D))) { return EStimulusDisposition::Invalid; }
		}
	}
	return Events > D.Config.MaxEventsPerSource || Payload > D.Config.MaxPayloadBytesPerSource || Controls > D.Config.MaxAmbientControlsPerSource
		? EStimulusDisposition::Capacity : EStimulusDisposition::Ready;
}
void Identity(const FRuntimeStimulusPlan& P, std::uint8_t& Namespace, std::uint64_t& Id, std::uint64_t& Generation, std::uint64_t& Sequence) noexcept
{
	if (P.Command.Kind == EStimulusCommand::Emit)
	{
		Namespace = 0; Id = P.Command.Event.Emitter; Generation = P.Command.Event.Generation; Sequence = P.Command.Event.Sequence;
	}
	else if (P.Command.Kind == EStimulusCommand::ReconcileAmbientSnapshot)
	{
		Namespace = 2; Id = 0; Generation = 0; Sequence = P.Command.SnapshotSequence;
	}
	else
	{
		const auto& Value = P.Command.Kind == EStimulusCommand::ReplaceAmbient ? P.Command.Replacement : P.Command.Ambient;
		Namespace = 1; Id = Value.Id; Generation = Value.Generation; Sequence = Value.Sequence;
	}
}
bool SameBytes(const FRuntimeStimulusPlan& A, const FRuntimeStimulusPlan& B) noexcept
{
	return A.CanonicalBytes == B.CanonicalBytes && std::equal(A.Canonical.begin(), A.Canonical.begin() + A.CanonicalBytes, B.Canonical.begin())
		&& std::ranges::equal(A.Snapshot, B.Snapshot);
}
}
EStimulusDisposition FRuntimeStimulusData::ValidateSourceGroup(FStageContext& Context, FAgentSourceKey Source) noexcept
{
	return StimulusAdmissionDetail::ValidateGroup(*this, Context, Source);
}
EStimulusDisposition FRuntimeStimulusData::RecentDisposition(const FRuntimeStimulusPlan& P) const noexcept
{
	std::uint8_t Namespace = 0; std::uint64_t Id = 0, Generation = 0, Sequence = 0;
	StimulusAdmissionDetail::Identity(P, Namespace, Id, Generation, Sequence);
	const auto Source = Sources[P.Source].Key;
	for (std::uint32_t Offset = 0; Offset < RecentCount; ++Offset)
	{
		const auto& Entry = Recent[(RecentHead + Offset) % Config.RecentInputs];
		if (Entry.Source != Source || Entry.Namespace != Namespace || Entry.Id != Id || Entry.Generation != Generation || Entry.Sequence != Sequence) { continue; }
		bool Same = Entry.CanonicalBytes == P.CanonicalBytes && Entry.PayloadBytes == P.Snapshot.size()
			&& std::equal(P.Canonical.begin(), P.Canonical.begin() + P.CanonicalBytes, Entry.Canonical.begin());
		for (std::size_t Index = 0; Same && Index < P.Snapshot.size(); ++Index)
		{
			Same = P.Snapshot[Index] == RecentPayload[(Entry.PayloadOffset + Index) % Config.RecentPayloadBytes];
		}
		return Same ? EStimulusDisposition::Duplicate : EStimulusDisposition::Conflict;
	}
	for (const auto& Prior : Plans)
	{
		if (&Prior == &P) { break; }
		std::uint8_t PriorNamespace = 0; std::uint64_t PriorId = 0, PriorGeneration = 0, PriorSequence = 0;
		StimulusAdmissionDetail::Identity(Prior, PriorNamespace, PriorId, PriorGeneration, PriorSequence);
		if (Prior.bCommitRecent && Prior.Source == P.Source && PriorNamespace == Namespace && PriorId == Id
			&& PriorGeneration == Generation && PriorSequence == Sequence)
		{
			return StimulusAdmissionDetail::SameBytes(P, Prior) ? EStimulusDisposition::Duplicate : EStimulusDisposition::Conflict;
		}
	}
	return EStimulusDisposition::Ready;
}
void FRuntimeStimulusData::CommitRecent(const FRuntimeStimulusPlan& P) noexcept
{
	while (RecentCount != 0 && (RecentCount == Config.RecentInputs || P.Snapshot.size() > Config.RecentPayloadBytes - RecentPayloadUsed))
	{
		const auto& Old = Recent[RecentHead]; RecentPayloadUsed -= Old.PayloadBytes;
		RecentHead = (RecentHead + 1) % Config.RecentInputs; --RecentCount;
	}
	auto& Entry = Recent[(RecentHead + RecentCount) % Config.RecentInputs];
	Entry = {}; Entry.Source = Sources[P.Source].Key;
	StimulusAdmissionDetail::Identity(P, Entry.Namespace, Entry.Id, Entry.Generation, Entry.Sequence);
	Entry.Canonical = P.Canonical; Entry.CanonicalBytes = P.CanonicalBytes;
	Entry.PayloadOffset = RecentPayloadTail; Entry.PayloadBytes = static_cast<std::uint32_t>(P.Snapshot.size());
	for (auto Byte : P.Snapshot)
	{
		RecentPayload[RecentPayloadTail] = Byte; RecentPayloadTail = (RecentPayloadTail + 1) % Config.RecentPayloadBytes;
	}
	RecentPayloadUsed += Entry.PayloadBytes; ++RecentCount;
}
ERuntimeStatus FRuntimeStimulusData::Intake(FStageContext& Context) noexcept
{
	Plans.clear(); PendingEvents.clear(); PlanAmbient.clear();
	for (auto& Source : Sources) { Source.bBad = false; }
	for (const auto& R : Context.Requests())
	{
		const auto Key = StimulusAdmissionDetail::SourceOf(R);
		auto Index = FindSource(Key, false);
		if (Index != StimulusNoIndex) { continue; }
		if (StimulusAdmissionDetail::ValidateGroup(*this, Context, Key) == EStimulusDisposition::Ready) { static_cast<void>(FindSource(Key, true)); }
	}
	for (auto& Source : Sources)
	{
		if (!Source.bUsed) { continue; }
		Source.Failure = Source.bClosing ? EStimulusDisposition::Closed : StimulusAdmissionDetail::ValidateGroup(*this, Context, Source.Key);
		Source.bBad = Source.Failure != EStimulusDisposition::Ready;
	}
	std::copy(Sources.begin(), Sources.end(), WorkingSources.begin());
	std::copy(Emitters.begin(), Emitters.end(), WorkingEmitters.begin());
	std::copy(Ambient.begin(), Ambient.end(), WorkingAmbient.begin());
	std::copy(SnapshotCanonical.begin(), SnapshotCanonical.end(), WorkingSnapshotCanonical.begin());
	for (const auto& R : Context.Requests())
	{
		const auto Source = FindSource(StimulusAdmissionDetail::SourceOf(R), false);
		if (Source == StimulusNoIndex || Sources[Source].bBad || R.ReplyCapacity < StimulusWire::ReplyHeaderBytes) { continue; }
		FStimulusCommandView Command;
		if (DecodeStimulusCommand(R.Payload, R.SnapshotBytes, {DecodeAmbient}, Command) != ERuntimeStatus::Ready || !StimulusAdmissionDetail::Mutation(Command.Kind)) { continue; }
		FRuntimeStimulusPlan Plan; Plan.Key = R.Key; Plan.Source = Source; Plan.Command = Command; Plan.Snapshot = R.SnapshotBytes;
		if (Command.Kind == EStimulusCommand::ReconcileAmbientSnapshot)
		{
			const auto Offset = PlanAmbient.size();
			PlanAmbient.insert(PlanAmbient.end(), Command.Desired.begin(), Command.Desired.end());
			Plan.Command.Desired = std::span{PlanAmbient}.subspan(Offset, Command.Desired.size());
		}
		std::size_t HeaderBytes = 0, SnapshotBytes = 0;
		if (EncodeStimulusCommand(Plan.Command, Plan.Canonical, TempSnapshot, HeaderBytes, SnapshotBytes) != ERuntimeStatus::Ready) { return ERuntimeStatus::AdmissionFailure; }
		Plan.CanonicalBytes = static_cast<std::uint32_t>(HeaderBytes);
		Plans.push_back(Plan);
	}
	for (auto& Plan : Plans)
	{
		Plan.Disposition = RecentDisposition(Plan);
		if (Plan.Disposition != EStimulusDisposition::Ready) { continue; }
		if (Plan.Command.Kind != EStimulusCommand::Emit)
		{
			Plan.Disposition = ApplyAmbient(Plan); continue;
		}
		const auto& Input = Plan.Command.Event;
		if (Tick - Input.EmissionTick > Config.MaxInputAgeTicks) { Plan.Disposition = EStimulusDisposition::Stale; continue; }
		const auto Emitter = FindEmitter(Plan.Source, Input.Emitter, true);
		if (Emitter == StimulusNoIndex) { Plan.Disposition = EStimulusDisposition::Capacity; continue; }
		auto& Water = WorkingEmitters[Emitter];
		if (Input.Generation < Water.Generation || (Input.Generation == Water.Generation && Input.Sequence <= Water.Sequence))
		{
			Plan.Disposition = EStimulusDisposition::Stale; continue;
		}
		Water.Generation = Input.Generation; Water.Sequence = Input.Sequence;
		FRuntimeStimulusPendingEvent Pending;
		Pending.Value.Source = Sources[Plan.Source].Key; Pending.Value.Input = Input;
		const auto Converted = SimulationTickToMicroseconds(Input.EmissionTick, RateNumerator, RateDenominator, Pending.Value.EmissionTimeUs);
		if (Converted != ERuntimeStatus::Ready) { return Converted; }
		Pending.Source = Plan.Source; Pending.Emitter = Emitter; Pending.Plan = static_cast<std::uint32_t>(&Plan - Plans.data());
		Plan.Event = static_cast<std::uint32_t>(PendingEvents.size()); Plan.bCommitRecent = true;
		Plan.Disposition = EStimulusDisposition::Selected; PendingEvents.push_back(Pending);
	}
	// Accepted desired ambient state survives a failed frame; event identities and recent receipts wait for publication.
	std::copy(WorkingAmbient.begin(), WorkingAmbient.end(), Ambient.begin());
	std::copy(WorkingSnapshotCanonical.begin(), WorkingSnapshotCanonical.end(), SnapshotCanonical.begin());
	for (std::size_t Index = 0; Index < Sources.size(); ++Index)
	{
		Sources[Index].SnapshotSequence = WorkingSources[Index].SnapshotSequence;
		Sources[Index].SnapshotBytes = WorkingSources[Index].SnapshotBytes;
	}
	return ERuntimeStatus::Ready;
}
}
