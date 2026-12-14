#include "RuntimeStimulusData.h"
#include <algorithm>
#include "AIRuntime/RuntimeSimulationTime.h"

namespace Nexus::AIRuntime
{
std::uint32_t FRuntimeStimulusData::FindAmbient(std::uint32_t Source, std::uint64_t Id, bool bCreate) noexcept
{
	const auto First = Source * Config.MaxAmbientKeysPerSource;
	std::uint32_t Empty = StimulusNoIndex;
	for (std::uint32_t Index = First; Index < First + Config.MaxAmbientKeysPerSource; ++Index)
	{
		if (WorkingAmbient[Index].Id == Id) { return Index; }
		if (WorkingAmbient[Index].Id == 0 && Empty == StimulusNoIndex) { Empty = Index; }
	}
	if (bCreate && Empty != StimulusNoIndex) { WorkingAmbient[Empty].Id = Id; }
	return bCreate ? Empty : StimulusNoIndex;
}
void FRuntimeStimulusData::CloseSource(FAgentSourceKey Key, std::uint64_t AtTick) noexcept
{
	for (std::uint32_t Index = 0; Index < Sources.size(); ++Index)
	{
		if (!Sources[Index].bUsed || Sources[Index].Key != Key) { continue; }
		Sources[Index].bClosing = true;
		for (std::uint32_t AmbientIndex = Index * Config.MaxAmbientKeysPerSource; AmbientIndex < (Index + 1) * Config.MaxAmbientKeysPerSource; ++AmbientIndex)
		{
			Ambient[AmbientIndex].bDesired = false; Ambient[AmbientIndex].bRetired = true; Ambient[AmbientIndex].StopEmissionTick = AtTick;
		}
	}
	for (auto& Pin : Pins)
	{
		if (Pin.Bank != StimulusNoIndex && Pin.Source == Key) { --Banks[Pin.Bank].References; Pin = {}; }
	}
}
namespace StimulusAmbientDetail
{
bool Equal(const FRuntimeStimulusAmbient& A, const FRuntimeStimulusAmbient& B) noexcept
{
	std::array<std::byte, StimulusWire::AmbientBytes> Left, Right;
	StimulusWire::FWriter LW{Left}, RW{Right}; StimulusWire::WriteAmbient(LW, A); StimulusWire::WriteAmbient(RW, B); return Left == Right;
}
EStimulusDisposition StartStatus(const FRuntimeStimulusAmbientState& State, const FRuntimeStimulusAmbient& V) noexcept
{
	if (V.Generation < State.Generation || (V.Generation == State.Generation && (State.bRetired || V.Sequence < State.Sequence))) { return EStimulusDisposition::Stale; }
	if (V.Generation == State.Generation && V.Sequence == State.Sequence)
	{
		return State.bDesired && Equal(State.Desired, V) ? EStimulusDisposition::DesiredRecorded : EStimulusDisposition::Conflict;
	}
	return EStimulusDisposition::Ready;
}
bool Visible(const FRuntimeStimulusAmbientState& V) noexcept
{
	return V.bDesired == V.bPublished && (!V.bDesired || Equal(V.Desired, V.Published));
}
}
namespace StimulusAmbientCapacityDetail
{
bool CanReconcile(const FRuntimeStimulusData& D, const FRuntimeStimulusPlan& Plan) noexcept
{
	std::uint64_t Required = 0;
	const auto Kind = Plan.Command.Kind;
	const auto First = Plan.Source * D.Config.MaxAmbientKeysPerSource;
	for (std::size_t Index = 0; Index < D.WorkingAmbient.size(); ++Index)
	{
		const auto& Current = D.WorkingAmbient[Index];
		if (Current.Id == 0) { continue; }
		bool Desired = Current.bDesired;
		const FRuntimeStimulusAmbient* Value = &Current.Desired;
		if (Index >= First && Index < First + D.Config.MaxAmbientKeysPerSource)
		{
			if (Kind == EStimulusCommand::ReconcileAmbientSnapshot)
			{
				const auto Found = std::find_if(Plan.Command.Desired.begin(), Plan.Command.Desired.end(),
					[&](const auto& V) { return V.Id == Current.Id; });
				Desired = Found != Plan.Command.Desired.end();
				if (Desired) { Value = &*Found; }
			}
			else if (Current.Id == Plan.Command.Ambient.Id)
			{
				Desired = Kind != EStimulusCommand::StopAmbient;
				Value = Kind == EStimulusCommand::ReplaceAmbient ? &Plan.Command.Replacement : &Plan.Command.Ambient;
			}
		}
		const bool Visible = Desired == Current.bPublished && (!Desired || StimulusAmbientDetail::Equal(*Value, Current.Published));
		if (!Visible) { Required += std::uint64_t(Current.bPublished) + std::uint64_t(Desired); }
		// Every accepted live value retains the ordinal needed to stop it on source close.
		Required += std::uint64_t(Desired);
	}
	auto IsNew = [&](std::uint64_t Id)
	{
		for (std::size_t Index = First; Index < First + D.Config.MaxAmbientKeysPerSource; ++Index)
		{
			if (D.WorkingAmbient[Index].Id == Id) { return false; }
		}
		return true;
	};
	if (Kind == EStimulusCommand::StartAmbient && IsNew(Plan.Command.Ambient.Id)) { Required += 2; }
	if (Kind == EStimulusCommand::ReconcileAmbientSnapshot)
	{
		for (const auto& Value : Plan.Command.Desired) { if (IsNew(Value.Id)) { Required += 2; } }
	}
	return Required <= UINT64_MAX - D.Seeds.NextAmbientControl;
}
}
EStimulusDisposition FRuntimeStimulusData::ApplyAmbient(FRuntimeStimulusPlan& Plan) noexcept
{
	const auto Kind = Plan.Command.Kind;
	if (Kind == EStimulusCommand::ReconcileAmbientSnapshot)
	{
		auto& Source = WorkingSources[Plan.Source];
		const auto Width = 19 + std::size_t(Config.MaxAmbientKeysPerSource) * StimulusWire::AmbientBytes;
		const auto Offset = std::size_t(Plan.Source) * Width;
		if (Plan.Command.SnapshotSequence < Source.SnapshotSequence) { return EStimulusDisposition::Stale; }
		if (Plan.Command.SnapshotSequence == Source.SnapshotSequence)
		{
			if (Source.SnapshotBytes == 0) { return EStimulusDisposition::Stale; }
			const bool Same = Source.SnapshotBytes == Plan.CanonicalBytes + Plan.Snapshot.size()
				&& std::equal(Plan.Canonical.begin(), Plan.Canonical.begin() + Plan.CanonicalBytes, WorkingSnapshotCanonical.begin() + Offset)
				&& std::equal(Plan.Snapshot.begin(), Plan.Snapshot.end(), WorkingSnapshotCanonical.begin() + Offset + Plan.CanonicalBytes);
			return Same ? EStimulusDisposition::DesiredRecorded : EStimulusDisposition::Conflict;
		}
		std::size_t Empty = 0, Needed = 0;
		const auto First = Plan.Source * Config.MaxAmbientKeysPerSource;
		for (std::uint32_t Index = First; Index < First + Config.MaxAmbientKeysPerSource; ++Index) { if (WorkingAmbient[Index].Id == 0) { ++Empty; } }
		for (const auto& Value : Plan.Command.Desired)
		{
			if (Tick - Value.EmissionTick > Config.MaxInputAgeTicks) { return EStimulusDisposition::Stale; }
			const auto Index = FindAmbient(Plan.Source, Value.Id, false);
			if (Index == StimulusNoIndex) { ++Needed; continue; }
			const auto Status = StimulusAmbientDetail::StartStatus(WorkingAmbient[Index], Value);
			if (Status != EStimulusDisposition::Ready && Status != EStimulusDisposition::DesiredRecorded) { return Status; }
		}
		if (Needed > Empty) { return EStimulusDisposition::Capacity; }
		if (!StimulusAmbientCapacityDetail::CanReconcile(*this, Plan)) { return EStimulusDisposition::IdentityExhausted; }
		for (std::uint32_t Index = First; Index < First + Config.MaxAmbientKeysPerSource; ++Index)
		{
			auto& Current = WorkingAmbient[Index];
			if (Current.Id != 0 && std::none_of(Plan.Command.Desired.begin(), Plan.Command.Desired.end(), [&](const auto& Value) { return Value.Id == Current.Id; }))
			{
				Current.bDesired = false; Current.bRetired = true; Current.StopEmissionTick = Tick;
			}
		}
		for (const auto& Value : Plan.Command.Desired)
		{
			auto& Current = WorkingAmbient[FindAmbient(Plan.Source, Value.Id, true)];
			Current.StopEmissionTick = Value.EmissionTick; Current.Desired = Value;
			Current.Generation = Value.Generation; Current.Sequence = Value.Sequence; Current.bDesired = true; Current.bRetired = false;
		}
		Source.SnapshotSequence = Plan.Command.SnapshotSequence;
		Source.SnapshotBytes = Plan.CanonicalBytes + static_cast<std::uint32_t>(Plan.Snapshot.size());
		std::copy_n(Plan.Canonical.begin(), Plan.CanonicalBytes, WorkingSnapshotCanonical.begin() + Offset);
		std::copy(Plan.Snapshot.begin(), Plan.Snapshot.end(), WorkingSnapshotCanonical.begin() + Offset + Plan.CanonicalBytes);
		Plan.bCommitRecent = true; return EStimulusDisposition::DesiredRecorded;
	}
	const auto& Value = Plan.Command.Ambient;
	if (Tick - Value.EmissionTick > Config.MaxInputAgeTicks
		|| (Kind == EStimulusCommand::ReplaceAmbient && Tick - Plan.Command.Replacement.EmissionTick > Config.MaxInputAgeTicks)) { return EStimulusDisposition::Stale; }
	auto Index = FindAmbient(Plan.Source, Value.Id, false);
	if (Index == StimulusNoIndex && Kind == EStimulusCommand::StartAmbient)
	{
		for (std::uint32_t Candidate = Plan.Source * Config.MaxAmbientKeysPerSource; Candidate < (Plan.Source + 1) * Config.MaxAmbientKeysPerSource; ++Candidate)
		{
			if (WorkingAmbient[Candidate].Id == 0) { Index = Candidate; break; }
		}
	}
	if (Index == StimulusNoIndex) { return Kind == EStimulusCommand::StartAmbient ? EStimulusDisposition::Capacity : EStimulusDisposition::Stale; }
	auto& Current = WorkingAmbient[Index];
	if (Current.LastInputBytes == Plan.CanonicalBytes && std::equal(Plan.Canonical.begin(), Plan.Canonical.begin() + Plan.CanonicalBytes, Current.LastInput.begin()))
	{
		return EStimulusDisposition::DesiredRecorded;
	}
	if (Kind == EStimulusCommand::StartAmbient)
	{
		const auto Status = StimulusAmbientDetail::StartStatus(Current, Value);
		if (Status != EStimulusDisposition::Ready) { return Status == EStimulusDisposition::DesiredRecorded ? EStimulusDisposition::Stale : Status; }
		if (!StimulusAmbientCapacityDetail::CanReconcile(*this, Plan)) { return EStimulusDisposition::IdentityExhausted; }
		Current.Id = Value.Id; Current.Generation = Value.Generation; Current.Sequence = Value.Sequence; Current.Desired = Value;
		Current.StopEmissionTick = Value.EmissionTick; Current.bDesired = true; Current.bRetired = false;
	}
	else
	{
		if (!Current.bDesired || Current.Generation != Value.Generation || Value.Sequence <= Current.Sequence)
		{
			return Current.LastInputBytes != 0 && Value.Generation == Current.Generation && Value.Sequence == Current.Sequence
				? EStimulusDisposition::Conflict : EStimulusDisposition::Stale;
		}
		if (Kind == EStimulusCommand::ReplaceAmbient)
		{
			const auto& Next = Plan.Command.Replacement;
			if (Next.Generation < Value.Generation || (Next.Generation == Value.Generation && Next.Sequence <= Value.Sequence)
				|| Next.EmissionTick < Value.EmissionTick) { return EStimulusDisposition::Invalid; }
			if (!StimulusAmbientCapacityDetail::CanReconcile(*this, Plan)) { return EStimulusDisposition::IdentityExhausted; }
			Current.Generation = Next.Generation; Current.Sequence = Next.Sequence; Current.Desired = Next;
			Current.bDesired = true; Current.bRetired = false;
		}
		else { Current.Sequence = Value.Sequence; Current.bDesired = false; Current.bRetired = true; }
		Current.StopEmissionTick = Value.EmissionTick;
	}
	Current.LastInput = Plan.Canonical; Current.LastInputBytes = Plan.CanonicalBytes;
	Plan.bCommitRecent = true; return EStimulusDisposition::DesiredRecorded;
}
void FRuntimeStimulusData::BuildAmbient(std::uint64_t& NextOrdinal) noexcept
{
	PendingAmbient.clear();
	for (std::uint32_t Source = 0; Source < Sources.size(); ++Source)
	{
		if (!Sources[Source].bUsed) { continue; }
		std::uint32_t Budget = Config.MaxAmbientControlsPerSource;
		for (std::uint32_t Index = Source * Config.MaxAmbientKeysPerSource; Index < (Source + 1) * Config.MaxAmbientKeysPerSource; ++Index)
		{
			auto& State = Ambient[Index];
			if (State.Id == 0 || StimulusAmbientDetail::Visible(State)) { continue; }
			const auto Needed = std::uint32_t(State.bPublished) + std::uint32_t(State.bDesired);
			if (Needed > Budget || NextOrdinal > UINT64_MAX - Needed) { continue; }
			auto Append = [&](StimulusBus::EAmbientOperation Op, FRuntimeStimulusAmbient Value)
			{
				FRuntimeStimulusPendingAmbient Pending;
				Pending.Source = Source; Pending.Ambient = Index; Pending.Value.Source = Sources[Source].Key;
				Pending.Value.Operation = Op; Pending.Value.Value = Value; Pending.Value.ControlOrdinal = NextOrdinal++;
				static_cast<void>(SimulationTickToMicroseconds(Value.EmissionTick, RateNumerator, RateDenominator, Pending.Value.EmissionTimeUs));
				PendingAmbient.push_back(Pending);
			};
			if (State.bPublished)
			{
				auto Stop = State.Published; Stop.EmissionTick = State.StopEmissionTick; Stop.Position = {}; Stop.Strength = 0; Stop.Radius = 0; Stop.RoomId = 0;
				Append(StimulusBus::EAmbientOperation::Stop, Stop);
			}
			if (State.bDesired) { Append(StimulusBus::EAmbientOperation::Start, State.Desired); }
			Budget -= Needed;
		}
	}
}
void FRuntimeStimulusData::CommitAmbient() noexcept
{
	for (const auto& Pending : PendingAmbient)
	{
		auto& State = Ambient[Pending.Ambient];
		if (Pending.Value.Operation == StimulusBus::EAmbientOperation::Stop) { State.bPublished = false; }
		else { State.Published = State.Desired; State.bPublished = true; }
	}
}
}
