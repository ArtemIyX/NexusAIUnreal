#include "AIRuntime/RuntimeVisionProtocol.h"
#include "RuntimeVisionWire.h"
namespace Nexus::AIRuntime
{
namespace RuntimeVisionOutputCodec
{
bool ValidHeader(const FRuntimeVisionOutputView& V) noexcept
{
	if ((V.Owner.Id || V.Owner.Generation || V.Owner.Connection) && !RuntimeVisionWire::ValidSource(V.Owner))
	{
		return false;
	}
	if (V.SampleTick > V.Tick || V.SolidContextRevision.size() > MaxProviderRevisionBytes ||
		V.MediaContextRevision.size() > MaxProviderRevisionBytes)
	{
		return false;
	}
	if (V.Mode == EVisionBackendMode::SolidOnly &&
		(!V.MediaContextRevision.empty() || V.SceneRevision || V.LocalScene.Id || V.LocalScene.Revision))
	{
		return false;
	}
	if (V.Mode == EVisionBackendMode::SolidAndMedia && V.Owner.Id)
	{
		if (!V.SceneRevision || V.MediaContextRevision.empty())
		{
			return false;
		}
		if (V.MediaBackend == EVisionMediaBackend::FoliageGrid && (!V.LocalScene.Id || V.LocalScene.Revision != V.SceneRevision))
		{
			return false;
		}
		if (V.MediaBackend == EVisionMediaBackend::External && (V.LocalScene.Id || V.LocalScene.Revision))
		{
			return false;
		}
	}
	return true;
}
ERuntimeStatus Walk(RuntimeVisionWire::FArchive& A, FRuntimeVisionOutputView& V, FVisionOutputScratch Scratch, bool bWrite) noexcept
{
	A.Header(RuntimeVisionWire::OutputMagic);
	A.Source(V.Owner);
	A.UInt(V.DomainIncarnation);
	A.UInt(V.FrameSequence);
	A.UInt(V.Tick);
	A.UInt(V.SampleTick);
	A.Enum(V.Mode, EVisionBackendMode::SolidAndMedia);
	A.Enum(V.MediaBackend, EVisionMediaBackend::FoliageGrid);
	A.Enum(V.MediaAccuracy, EVisionMediaAccuracyPolicy::AllowRegionalFallback);
	A.UInt(V.SceneRevision);
	A.Scene(V.LocalScene);
	A.Revision(V.SolidContextRevision);
	A.Revision(V.MediaContextRevision);
	A.Enum(V.DomainStatus, Vision::EVisionStatus::SequenceExhausted);
	A.Counters(V.Counters);
	std::size_t Observations = V.Observations.size(), Transitions = V.Transitions.size();
	A.Count(Observations);
	A.Count(Transitions);
	A.Pad(VisionFrameHeaderBytes);
	if (!A.bValid || !ValidHeader(V))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (A.bRead && (Observations > Scratch.Observations.size() || Transitions > Scratch.Transitions.size()))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	for (std::size_t I = 0; I < Observations; ++I)
	{
		auto Value = A.bRead ? Vision::FVisionObservation{} : V.Observations[I];
		A.Observation(Value);
		if (!Value.Id)
		{
			A.bValid = false;
		}
		if (A.bRead && bWrite)
		{
			Scratch.Observations[I] = Value;
		}
	}
	for (std::size_t I = 0; I < Transitions; ++I)
	{
		auto Value = A.bRead ? Vision::FVisionTransition{} : V.Transitions[I];
		A.Transition(Value);
		if (!Value.Observation.Id)
		{
			A.bValid = false;
		}
		if (A.bRead && bWrite)
		{
			Scratch.Transitions[I] = Value;
		}
	}
	if (!A.Done())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (A.bRead && bWrite)
	{
		V.Observations = Scratch.Observations.first(Observations);
		V.Transitions = Scratch.Transitions.first(Transitions);
	}
	return ERuntimeStatus::Ready;
}
} // namespace RuntimeVisionOutputCodec
ERuntimeStatus MeasureVisionOutput(const FRuntimeVisionOutputView& Value, std::size_t& Out) noexcept
{
	auto Copy = Value;
	auto Archive = RuntimeVisionWire::FArchive::Measure();
	const auto Status = RuntimeVisionOutputCodec::Walk(Archive, Copy, {}, false);
	if (Status == ERuntimeStatus::Ready)
	{
		Out = Archive.Position;
	}
	return Status;
}
ERuntimeStatus EncodeVisionOutput(const FRuntimeVisionOutputView& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	std::size_t Size = 0;
	const auto Status = MeasureVisionOutput(Value, Size);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (Bytes.size() < Size)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (RuntimeVisionWire::Overlap(Bytes, std::as_bytes(Value.Observations)) ||
		RuntimeVisionWire::Overlap(Bytes, std::as_bytes(Value.Transitions)) ||
		RuntimeVisionWire::Overlap(Bytes, Value.SolidContextRevision) || RuntimeVisionWire::Overlap(Bytes, Value.MediaContextRevision))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	auto Copy = Value;
	auto Archive = RuntimeVisionWire::FArchive::Write(Bytes);
	static_cast<void>(RuntimeVisionOutputCodec::Walk(Archive, Copy, {}, false));
	Out = Size;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeVisionOutput(std::span<const std::byte> Bytes, FVisionOutputScratch Scratch, FRuntimeVisionOutputView& Out) noexcept
{
	const auto Observations = std::as_bytes(Scratch.Observations), Transitions = std::as_bytes(Scratch.Transitions),
			   Output = std::as_bytes(std::span{&Out, std::size_t{1}});
	if (RuntimeVisionWire::Overlap(Bytes, Observations) || RuntimeVisionWire::Overlap(Bytes, Transitions) ||
		RuntimeVisionWire::Overlap(Bytes, Output) || RuntimeVisionWire::Overlap(Observations, Transitions) ||
		RuntimeVisionWire::Overlap(Observations, Output) || RuntimeVisionWire::Overlap(Transitions, Output))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FRuntimeVisionOutputView Candidate;
	auto Check = RuntimeVisionWire::FArchive::Read(Bytes);
	auto Status = RuntimeVisionOutputCodec::Walk(Check, Candidate, Scratch, false);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	auto Reader = RuntimeVisionWire::FArchive::Read(Bytes);
	Status = RuntimeVisionOutputCodec::Walk(Reader, Candidate, Scratch, true);
	if (Status == ERuntimeStatus::Ready)
	{
		Out = Candidate;
	}
	return Status;
}
} // namespace Nexus::AIRuntime
