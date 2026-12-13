#include "AIRuntime/RuntimeVisionProtocol.h"
#include "RuntimeVisionWire.h"
namespace Nexus::AIRuntime
{
namespace RuntimeVisionProviderCodec
{
inline constexpr auto SolidCapability = static_cast<std::uint64_t>(EVisionProviderCapability::SolidRays);
inline constexpr auto MediaCapability = static_cast<std::uint64_t>(EVisionProviderCapability::MediaTransmittance);
bool ValidOutcome(EProviderStatus Outcome) noexcept
{
	return Outcome == EProviderStatus::Ready || Outcome == EProviderStatus::Empty || Outcome == EProviderStatus::Failed ||
		   Outcome == EProviderStatus::Unavailable || Outcome == EProviderStatus::Unsupported || Outcome == EProviderStatus::StaleRevision;
}
ERuntimeStatus Request(RuntimeVisionWire::FArchive& A, FVisionProviderRequestView& V, FVisionProviderScratch Scratch, bool bWrite) noexcept
{
	A.Header(RuntimeVisionWire::RequestMagic);
	A.UInt(V.Record.Tick);
	A.Key(V.Record.Key);
	A.UInt(V.Record.Capability);
	A.UInt(V.Record.Schema);
	A.UInt(V.Record.ExpiryTick);
	A.Source(V.Owner);
	A.UInt(V.DomainIncarnation);
	A.UInt(V.SceneRevision);
	A.Scene(V.LocalScene);
	A.Enum(V.MediaAccuracy, EVisionMediaAccuracyPolicy::AllowRegionalFallback);
	A.Revision(V.ContextRevision);
	const bool Solid = V.Record.Capability == SolidCapability, Media = V.Record.Capability == MediaCapability;
	std::size_t Count = Solid ? V.Solid.size() : V.Media.size();
	A.Count(Count);
	if (!A.bValid || (!Solid && !Media) || !RuntimeVisionWire::ValidKey(V.Record.Key) || !RuntimeVisionWire::ValidSource(V.Owner) ||
		!V.DomainIncarnation || V.ContextRevision.empty() ||
		V.Record.Schema != (Solid ? VisionSolidRequestSchema : VisionMediaRequestSchema) || !Count || V.Record.ExpiryTick < V.Record.Tick ||
		(Media && !V.SceneRevision) || (V.LocalScene.Id && (!V.LocalScene.Revision || V.LocalScene.Revision != V.SceneRevision)) ||
		(!V.LocalScene.Id && V.LocalScene.Revision))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (!A.bRead && ((Solid && !V.Media.empty()) || (Media && !V.Solid.empty()) || (V.Record.Elements && V.Record.Elements != Count)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (A.bRead && Count > (Solid ? Scratch.SolidRequests.size() : Scratch.MediaRequests.size()))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	for (std::size_t I = 0; I < Count; ++I)
	{
		if (Solid)
		{
			auto Value = A.bRead ? Vision::FVisionRayRequest{} : V.Solid[I];
			A.Ray(Value);
			if (A.bRead && bWrite)
			{
				Scratch.SolidRequests[I] = Value;
			}
		}
		else
		{
			auto Value = A.bRead ? Foliage::FTransmittanceQuery{} : V.Media[I];
			A.Query(Value);
			if (Value.Revision != V.SceneRevision)
			{
				A.bValid = false;
			}
			if (A.bRead && bWrite)
			{
				Scratch.MediaRequests[I] = Value;
			}
		}
	}
	if (!A.Done())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (A.bRead && bWrite)
	{
		V.Record.ByteCount = static_cast<std::uint32_t>(A.Position);
		V.Record.Elements = static_cast<std::uint32_t>(Count);
		V.Solid = Solid ? Scratch.SolidRequests.first(Count) : std::span<Vision::FVisionRayRequest>{};
		V.Media = Media ? Scratch.MediaRequests.first(Count) : std::span<Foliage::FTransmittanceQuery>{};
	}
	return ERuntimeStatus::Ready;
}
ERuntimeStatus Result(RuntimeVisionWire::FArchive& A, FVisionProviderResultView& V, FVisionProviderScratch Scratch, bool bWrite) noexcept
{
	A.Header(RuntimeVisionWire::ResultMagic);
	A.Key(V.Key);
	A.UInt(V.Capability);
	A.UInt(V.Schema);
	A.Enum(V.Outcome, EProviderStatus::Empty);
	A.Revision(V.ContextRevision);
	const bool Solid = V.Capability == SolidCapability, Media = V.Capability == MediaCapability;
	std::size_t Count = Solid ? V.Solid.size() : V.Media.size();
	A.Count(Count);
	if (!A.bValid || (!Solid && !Media) || !RuntimeVisionWire::ValidKey(V.Key) || !ValidOutcome(V.Outcome) || V.ContextRevision.empty() ||
		V.Schema != (Solid ? VisionSolidResultSchema : VisionMediaResultSchema) || ((V.Outcome == EProviderStatus::Ready) != (Count != 0)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (!A.bRead && ((Solid && !V.Media.empty()) || (Media && !V.Solid.empty())))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (A.bRead && Count > (Solid ? Scratch.SolidResults.size() : Scratch.MediaResults.size()))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	for (std::size_t I = 0; I < Count; ++I)
	{
		if (Solid)
		{
			auto Value = A.bRead ? Vision::FVisionRayResult{} : V.Solid[I];
			A.SolidResult(Value);
			if (A.bRead && bWrite)
			{
				Scratch.SolidResults[I] = Value;
			}
		}
		else
		{
			auto Value = A.bRead ? Foliage::FTransmittanceResult{} : V.Media[I];
			A.MediaResult(Value);
			if (A.bRead && bWrite)
			{
				Scratch.MediaResults[I] = Value;
			}
		}
	}
	if (!A.Done())
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (A.bRead && bWrite)
	{
		V.Solid = Solid ? Scratch.SolidResults.first(Count) : std::span<Vision::FVisionRayResult>{};
		V.Media = Media ? Scratch.MediaResults.first(Count) : std::span<Foliage::FTransmittanceResult>{};
	}
	return ERuntimeStatus::Ready;
}
bool ScratchOverlap(std::span<const std::byte> Bytes, FVisionProviderScratch Scratch, std::span<const std::byte> Out) noexcept
{
	const std::array Spans{std::as_bytes(Scratch.SolidRequests), std::as_bytes(Scratch.MediaRequests), std::as_bytes(Scratch.SolidResults),
						   std::as_bytes(Scratch.MediaResults), Out};
	for (std::size_t I = 0; I < Spans.size(); ++I)
	{
		if (RuntimeVisionWire::Overlap(Bytes, Spans[I]))
		{
			return true;
		}
		for (std::size_t J = 0; J < I; ++J)
		{
			if (RuntimeVisionWire::Overlap(Spans[I], Spans[J]))
			{
				return true;
			}
		}
	}
	return false;
}
} // namespace RuntimeVisionProviderCodec
ERuntimeStatus EncodeVisionProviderRequest(const FVisionProviderRequestView& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	auto Copy = Value;
	auto Check = RuntimeVisionWire::FArchive::Measure();
	auto Status = RuntimeVisionProviderCodec::Request(Check, Copy, {}, false);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (Bytes.size() < Check.Position)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (RuntimeVisionWire::Overlap(Bytes, Value.ContextRevision) || RuntimeVisionWire::Overlap(Bytes, std::as_bytes(Value.Solid)) ||
		RuntimeVisionWire::Overlap(Bytes, std::as_bytes(Value.Media)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	auto Writer = RuntimeVisionWire::FArchive::Write(Bytes);
	static_cast<void>(RuntimeVisionProviderCodec::Request(Writer, Copy, {}, false));
	Out = Check.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeVisionProviderRequest(std::span<const std::byte> Bytes, FVisionProviderScratch Scratch,
										   FVisionProviderRequestView& Out) noexcept
{
	if (Bytes.size() > UINT32_MAX ||
		RuntimeVisionProviderCodec::ScratchOverlap(Bytes, Scratch, std::as_bytes(std::span{&Out, std::size_t{1}})))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FVisionProviderRequestView Candidate;
	auto Check = RuntimeVisionWire::FArchive::Read(Bytes);
	auto Status = RuntimeVisionProviderCodec::Request(Check, Candidate, Scratch, false);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	auto Reader = RuntimeVisionWire::FArchive::Read(Bytes);
	Status = RuntimeVisionProviderCodec::Request(Reader, Candidate, Scratch, true);
	if (Status == ERuntimeStatus::Ready)
	{
		Out = Candidate;
	}
	return Status;
}
ERuntimeStatus EncodeVisionProviderResult(const FVisionProviderResultView& Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	auto Copy = Value;
	auto Check = RuntimeVisionWire::FArchive::Measure();
	auto Status = RuntimeVisionProviderCodec::Result(Check, Copy, {}, false);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (Bytes.size() < Check.Position)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (RuntimeVisionWire::Overlap(Bytes, Value.ContextRevision) || RuntimeVisionWire::Overlap(Bytes, std::as_bytes(Value.Solid)) ||
		RuntimeVisionWire::Overlap(Bytes, std::as_bytes(Value.Media)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	auto Writer = RuntimeVisionWire::FArchive::Write(Bytes);
	static_cast<void>(RuntimeVisionProviderCodec::Result(Writer, Copy, {}, false));
	Out = Check.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeVisionProviderResult(std::span<const std::byte> Bytes, FVisionProviderScratch Scratch,
										  FVisionProviderResultView& Out) noexcept
{
	if (RuntimeVisionProviderCodec::ScratchOverlap(Bytes, Scratch, std::as_bytes(std::span{&Out, std::size_t{1}})))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FVisionProviderResultView Candidate;
	auto Check = RuntimeVisionWire::FArchive::Read(Bytes);
	auto Status = RuntimeVisionProviderCodec::Result(Check, Candidate, Scratch, false);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	auto Reader = RuntimeVisionWire::FArchive::Read(Bytes);
	Status = RuntimeVisionProviderCodec::Result(Reader, Candidate, Scratch, true);
	if (Status == ERuntimeStatus::Ready)
	{
		Out = Candidate;
	}
	return Status;
}
ERuntimeStatus EncodeVisionProviderAck(FProviderWireKey Value, std::span<std::byte> Bytes, std::size_t& Out) noexcept
{
	if (!RuntimeVisionWire::ValidKey(Value))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	auto Check = RuntimeVisionWire::FArchive::Measure();
	Check.Header(RuntimeVisionWire::AckMagic);
	Check.Key(Value);
	if (Bytes.size() < Check.Position)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	auto Writer = RuntimeVisionWire::FArchive::Write(Bytes);
	Writer.Header(RuntimeVisionWire::AckMagic);
	Writer.Key(Value);
	Out = Check.Position;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeVisionProviderAck(std::span<const std::byte> Bytes, FProviderWireKey& Out) noexcept
{
	FProviderWireKey Candidate;
	auto Reader = RuntimeVisionWire::FArchive::Read(Bytes);
	Reader.Header(RuntimeVisionWire::AckMagic);
	Reader.Key(Candidate);
	if (!Reader.Done() || !RuntimeVisionWire::ValidKey(Candidate))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Out = Candidate;
	return ERuntimeStatus::Ready;
}
} // namespace Nexus::AIRuntime
