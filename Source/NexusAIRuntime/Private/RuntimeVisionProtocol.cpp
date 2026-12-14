#include "AIRuntime/RuntimeVisionProtocol.h"
#include "RuntimeVisionWire.h"
#include <array>

namespace Nexus::AIRuntime
{
namespace RuntimeVisionCommandCodec
{
void Metadata(RuntimeVisionWire::FArchive& A, FVisionCommandView& V) noexcept
{
	A.Header(RuntimeVisionWire::CommandMagic);
	A.Enum(V.Kind, EVisionCommand::ReadCounters);
	A.UInt(V.Frame.Sequence);
	A.UInt(V.Frame.SampleTick);
	A.Enum(V.Frame.Mode, EVisionBackendMode::SolidAndMedia);
	A.Enum(V.Frame.MediaBackend, EVisionMediaBackend::FoliageGrid);
	A.UInt(V.Frame.SolidProvider);
	A.UInt(V.Frame.MediaProvider);
	A.UInt(V.Frame.SceneRevision);
	A.Scene(V.Frame.LocalScene);
	A.UInt(V.Provider);
	A.UInt(V.ExpectedSequence);
	A.Boolean(V.bActive);
	A.Boolean(V.bReplace);
	A.Pad(RuntimeVisionWire::CommandBytes);
	if (V.Kind == EVisionCommand::SubmitFrame && (!V.Frame.Sequence || !V.Frame.SolidProvider))
	{
		A.bValid = false;
	}
	if (V.Kind == EVisionCommand::SetProviderActive && !V.Provider)
	{
		A.bValid = false;
	}
}
void Target(RuntimeVisionWire::FArchive& A, Vision::FVisionTarget& V) noexcept
{
	A.Entity(V.Entity);
	for (auto& Point : V.Points)
	{
		A.Vector(Point);
	}
	A.UInt(V.PointMask);
	A.Real(V.Threat);
	A.Real(V.AngularSize);
	A.Real(V.Motion);
	A.Real(V.Contrast);
	A.Boolean(V.bHasRecognitionCue);
}
void Candidate(RuntimeVisionWire::FArchive& A, Vision::FVisionCandidateRef& V) noexcept
{
	A.Entity(V.Expected);
	A.Count(V.TargetIndex);
	A.Enum(V.Prefilter, Vision::EVisionPrefilter::Occluded);
}
ERuntimeStatus Pose(RuntimeVisionWire::FArchive& A, FRuntimeVisionFrameInput& V, FVisionFrameScratch Scratch, bool bWrite) noexcept
{
	A.Header(RuntimeVisionWire::PoseMagic);
	std::size_t Observers = V.Observers.size(), Targets = V.Targets.size(), Discoveries = 0;
	if (!A.bRead)
	{
		for (const auto& Observer : V.Observers)
		{
			if (Observer.Engaged.size() > UINT32_MAX - Discoveries)
			{
				return ERuntimeStatus::CapacityExceeded;
			}
			Discoveries += Observer.Engaged.size();
			if (Observer.Nearby.size() > UINT32_MAX - Discoveries)
			{
				return ERuntimeStatus::CapacityExceeded;
			}
			Discoveries += Observer.Nearby.size();
		}
	}
	A.Count(Observers);
	A.Count(Targets);
	A.Count(Discoveries);
	if (!A.bValid)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (A.bRead && (Observers > Scratch.Observers.size() || Targets > Scratch.Targets.size() || Discoveries > Scratch.Discoveries.size()))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (Targets > SIZE_MAX / RuntimeVisionWire::TargetBytes || Observers > SIZE_MAX / RuntimeVisionWire::ObserverBytes ||
		Discoveries > SIZE_MAX / RuntimeVisionWire::CandidateBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Vision::FVisionEntity Previous{};
	for (std::size_t I = 0; I < Targets; ++I)
	{
		auto Value = A.bRead ? Vision::FVisionTarget{} : V.Targets[I];
		Target(A, Value);
		if (Value.Entity.Id <= Previous.Id)
		{
			A.bValid = false;
		}
		Previous = Value.Entity;
		if (A.bRead && bWrite)
		{
			Scratch.Targets[I] = Value;
		}
	}
	Previous = {};
	std::size_t Offset = 0;
	for (std::size_t I = 0; I < Observers; ++I)
	{
		auto Value = A.bRead ? Vision::FVisionObserver{} : V.Observers[I];
		A.Entity(Value.Entity);
		A.UInt(Value.Audience);
		A.Vector(Value.Eye);
		A.Vector(Value.Forward);
		A.Enum(Value.Tier, Vision::EVisionTier::Far);
		A.Real(Value.ViewRangeScale);
		A.Real(Value.AttentionGain);
		std::size_t Engaged = Value.Engaged.size(), Nearby = Value.Nearby.size();
		A.Count(Engaged);
		A.Count(Nearby);
		if (Value.Entity.Id <= Previous.Id)
		{
			A.bValid = false;
		}
		Previous = Value.Entity;
		if (Offset > Discoveries || Engaged > Discoveries - Offset || Nearby > Discoveries - Offset - Engaged)
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		const auto Begin = Offset;
		for (std::size_t J = 0; J < Engaged + Nearby; ++J)
		{
			auto Reference = A.bRead ? Vision::FVisionCandidateRef{} : J < Engaged ? Value.Engaged[J] : Value.Nearby[J - Engaged];
			Candidate(A, Reference);
			if (A.bRead && bWrite)
			{
				Scratch.Discoveries[Offset] = Reference;
			}
			++Offset;
		}
		if (A.bRead && bWrite)
		{
			Value.Engaged = Scratch.Discoveries.subspan(Begin, Engaged);
			Value.Nearby = Scratch.Discoveries.subspan(Begin + Engaged, Nearby);
			Scratch.Observers[I] = Value;
		}
	}
	if (Offset != Discoveries || !A.Done())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (A.bRead && bWrite)
	{
		V.Observers = Scratch.Observers.first(Observers);
		V.Targets = Scratch.Targets.first(Targets);
	}
	return ERuntimeStatus::Ready;
}
bool SourceOverlap(const FVisionCommandView& V, std::span<std::byte> Bytes) noexcept
{
	if (RuntimeVisionWire::Overlap(Bytes, std::as_bytes(V.Frame.Observers)) ||
		RuntimeVisionWire::Overlap(Bytes, std::as_bytes(V.Frame.Targets)))
	{
		return true;
	}
	for (const auto& Observer : V.Frame.Observers)
	{
		if (RuntimeVisionWire::Overlap(Bytes, std::as_bytes(Observer.Engaged)) ||
			RuntimeVisionWire::Overlap(Bytes, std::as_bytes(Observer.Nearby)))
		{
			return true;
		}
	}
	return false;
}
void Reply(RuntimeVisionWire::FArchive& A, FVisionCommandReply& V) noexcept
{
	A.Header(RuntimeVisionWire::ReplyMagic);
	A.Enum(V.Kind, EVisionCommand::ReadCounters);
	A.Enum(V.Disposition, EVisionDisposition::ReplayMismatch);
	A.UInt(V.Tick);
	A.UInt(V.FrameSequence);
	A.UInt(V.DomainIncarnation);
	A.Enum(V.DomainStatus, Vision::EVisionStatus::SequenceExhausted);
	A.Enum(V.ProviderStatus, EProviderStatus::Empty);
	A.Counters(V.Counters);
	A.Pad(VisionReplyBytes);
}
} // namespace RuntimeVisionCommandCodec
ERuntimeStatus EncodeVisionCommand(const FVisionCommandView& Value, std::span<std::byte> Payload, std::span<std::byte> Snapshot,
								   std::size_t& OutPayload, std::size_t& OutSnapshot) noexcept
{
	auto Copy = Value;
	auto Check = RuntimeVisionWire::FArchive::Measure();
	RuntimeVisionCommandCodec::Metadata(Check, Copy);
	if (!Check.bValid)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	auto Body = RuntimeVisionWire::FArchive::Measure();
	if (Value.Kind == EVisionCommand::SubmitFrame)
	{
		const auto Status = RuntimeVisionCommandCodec::Pose(Body, Copy.Frame, {}, false);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	if (Payload.size() < Check.Position || Snapshot.size() < Body.Position)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (RuntimeVisionWire::Overlap(Payload, Snapshot) || RuntimeVisionCommandCodec::SourceOverlap(Value, Payload) ||
		RuntimeVisionCommandCodec::SourceOverlap(Value, Snapshot))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	auto Writer = RuntimeVisionWire::FArchive::Write(Payload);
	RuntimeVisionCommandCodec::Metadata(Writer, Copy);
	if (Value.Kind == EVisionCommand::SubmitFrame)
	{
		auto SnapshotWriter = RuntimeVisionWire::FArchive::Write(Snapshot);
		static_cast<void>(RuntimeVisionCommandCodec::Pose(SnapshotWriter, Copy.Frame, {}, false));
	}
	OutPayload = Check.Position;
	OutSnapshot = Body.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeVisionCommand(std::span<const std::byte> Payload, std::span<const std::byte> Snapshot, FVisionFrameScratch Scratch,
								   FVisionCommandView& Out) noexcept
{
	const auto Observers = std::as_bytes(Scratch.Observers), Targets = std::as_bytes(Scratch.Targets),
			   Discoveries = std::as_bytes(Scratch.Discoveries), Output = std::as_bytes(std::span{&Out, std::size_t{1}});
	for (auto Span : {Observers, Targets, Discoveries, Output})
	{
		if (RuntimeVisionWire::Overlap(Payload, Span) || RuntimeVisionWire::Overlap(Snapshot, Span))
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
	}
	if (RuntimeVisionWire::Overlap(Observers, Targets) || RuntimeVisionWire::Overlap(Observers, Discoveries) ||
		RuntimeVisionWire::Overlap(Targets, Discoveries) || RuntimeVisionWire::Overlap(Output, Observers) ||
		RuntimeVisionWire::Overlap(Output, Targets) || RuntimeVisionWire::Overlap(Output, Discoveries))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FVisionCommandView Candidate;
	auto Reader = RuntimeVisionWire::FArchive::Read(Payload);
	RuntimeVisionCommandCodec::Metadata(Reader, Candidate);
	if (!Reader.Done())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Candidate.Kind == EVisionCommand::SubmitFrame)
	{
		auto Check = RuntimeVisionWire::FArchive::Read(Snapshot);
		auto Status = RuntimeVisionCommandCodec::Pose(Check, Candidate.Frame, Scratch, false);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
		auto Body = RuntimeVisionWire::FArchive::Read(Snapshot);
		Status = RuntimeVisionCommandCodec::Pose(Body, Candidate.Frame, Scratch, true);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	else if (!Snapshot.empty())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeVisionReply(const FVisionCommandReply& Value, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	auto Copy = Value;
	auto Check = RuntimeVisionWire::FArchive::Measure();
	RuntimeVisionCommandCodec::Reply(Check, Copy);
	if (!Check.bValid)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Bytes.size() < Check.Position)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	auto Writer = RuntimeVisionWire::FArchive::Write(Bytes);
	RuntimeVisionCommandCodec::Reply(Writer, Copy);
	OutWritten = Check.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeVisionReply(std::span<const std::byte> Bytes, FVisionCommandReply& Out) noexcept
{
	FVisionCommandReply Candidate;
	auto Reader = RuntimeVisionWire::FArchive::Read(Bytes);
	RuntimeVisionCommandCodec::Reply(Reader, Candidate);
	if (!Reader.Done())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
} // namespace Nexus::AIRuntime
