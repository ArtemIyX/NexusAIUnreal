#include "Spatial/Providers/SpatialNavSourceCodec.h"
#include "Spatial/Providers/SpatialProviderRevision.h"

#include <algorithm>
#include <bit>

namespace Nexus::Spatial
{
namespace
{
constexpr std::uint32_t NavSourceMagic = 0x4E534E53;
constexpr std::uint16_t NavSourceVersion = 1;
struct FNavSourceWriter
{
	std::span<std::byte> Bytes;
	std::size_t Offset = 0;
	void Put(std::uint64_t Value, std::size_t Count) noexcept
	{
		for (std::size_t Index = 0; Index < Count; ++Index) { Bytes[Offset++] = static_cast<std::byte>((Value >> (8 * Index)) & 255); }
	}
	void Point(FSpatialPoint Value) noexcept
	{
		Put(std::bit_cast<std::uint64_t>(Value.X), 8); Put(std::bit_cast<std::uint64_t>(Value.Y), 8); Put(std::bit_cast<std::uint64_t>(Value.Z), 8);
	}
	void Boundary(const FSpatialBoundary& Value) noexcept
	{
		Put(Value.Id, 8); Put(Value.Polygon, 8); Point(Value.Start); Point(Value.End); Put(static_cast<std::uint8_t>(Value.Kind), 1);
	}
};
struct FNavSourceReader
{
	std::span<const std::byte> Bytes;
	std::size_t Offset = 0;
	std::uint64_t Get(std::size_t Count) noexcept
	{
		std::uint64_t Value = 0;
		for (std::size_t Index = 0; Index < Count; ++Index) { Value |= static_cast<std::uint64_t>(Bytes[Offset++]) << (8 * Index); }
		return Value;
	}
	FSpatialPoint Point() noexcept
	{
		FSpatialPoint Value;
		Value.X = std::bit_cast<double>(Get(8)); Value.Y = std::bit_cast<double>(Get(8)); Value.Z = std::bit_cast<double>(Get(8));
		return Value;
	}
	FSpatialBoundary Boundary() noexcept
	{
		FSpatialBoundary Value;
		Value.Id = Get(8); Value.Polygon = Get(8); Value.Start = Point(); Value.End = Point(); Value.Kind = static_cast<ESpatialBoundaryKind>(Get(1));
		return Value;
	}
};
bool NavSourceValid(const FSpatialBoundary& Boundary, std::uint64_t Previous) noexcept
{
	return Boundary.Id > Previous && Boundary.Polygon != 0 && Boundary.Start.IsFinite() && Boundary.End.IsFinite()
		&& (Boundary.Start.X != Boundary.End.X || Boundary.Start.Y != Boundary.End.Y) && Boundary.Kind <= ESpatialBoundaryKind::DropOff;
}
bool NavSourceSame(FSpatialPoint Left, FSpatialPoint Right) noexcept
{
	return std::bit_cast<std::uint64_t>(Left.X) == std::bit_cast<std::uint64_t>(Right.X)
		&& std::bit_cast<std::uint64_t>(Left.Y) == std::bit_cast<std::uint64_t>(Right.Y)
		&& std::bit_cast<std::uint64_t>(Left.Z) == std::bit_cast<std::uint64_t>(Right.Z);
}
bool NavSourceSame(const FSpatialBoundary& Left, const FSpatialBoundary& Right) noexcept
{
	return Left.Id == Right.Id && Left.Polygon == Right.Polygon && Left.Kind == Right.Kind && NavSourceSame(Left.Start, Right.Start) && NavSourceSame(Left.End, Right.End);
}
ESpatialStatus NavSourceValidate(std::span<const std::byte> Bytes, FSpatialRevision& Revision, std::uint32_t& Count) noexcept
{
	if (Bytes.size() < FSpatialNavSourceCodec::HeaderBytes) { return ESpatialStatus::InvalidInput; }
	FNavSourceReader Reader{Bytes};
	if (Reader.Get(4) != NavSourceMagic) { return ESpatialStatus::InvalidInput; }
	if (Reader.Get(2) != NavSourceVersion) { return ESpatialStatus::UnsupportedVersion; }
	if (FSpatialProviderRevisionCodec::Decode(Bytes.subspan(Reader.Offset, FSpatialProviderRevisionCodec::EncodedBytes), Revision) != ESpatialStatus::Ready)
	{
		return ESpatialStatus::InvalidInput;
	}
	Reader.Offset += FSpatialProviderRevisionCodec::EncodedBytes;
	Count = static_cast<std::uint32_t>(Reader.Get(4));
	if (Count > FSpatialNavSourceCodec::MaxBoundaryCount) { return ESpatialStatus::Capacity; }
	if (Bytes.size() != FSpatialNavSourceCodec::HeaderBytes + Count * FSpatialNavSourceCodec::BoundaryBytes) { return ESpatialStatus::InvalidInput; }
	std::uint64_t Previous = 0;
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		const auto Boundary = Reader.Boundary();
		if (!NavSourceValid(Boundary, Previous)) { return ESpatialStatus::InvalidInput; }
		Previous = Boundary.Id;
	}
	return ESpatialStatus::Ready;
}
}
ESpatialStatus FSpatialNavSourceCodec::Measure(const FSpatialNavSnapshot& Nav, std::size_t& OutBytes) noexcept
{
	if (!Nav.GetRevision().IsValid()) { return ESpatialStatus::InvalidInput; }
	const auto Boundaries = Nav.GetBoundaries();
	if (Boundaries.size() > MaxBoundaryCount) { return ESpatialStatus::Capacity; }
	std::uint64_t Previous = 0;
	for (const auto& Boundary : Boundaries)
	{
		if (!NavSourceValid(Boundary, Previous)) { return ESpatialStatus::InvalidInput; }
		Previous = Boundary.Id;
	}
	OutBytes = HeaderBytes + BoundaryBytes * Boundaries.size();
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialNavSourceCodec::Write(const FSpatialNavSnapshot& Nav, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	std::size_t Required = 0;
	const auto Status = Measure(Nav, Required);
	if (Status != ESpatialStatus::Ready) { return Status; }
	if (Bytes.size() < Required) { return ESpatialStatus::Capacity; }
	FNavSourceWriter Writer{Bytes};
	Writer.Put(NavSourceMagic, 4); Writer.Put(NavSourceVersion, 2);
	static_cast<void>(FSpatialProviderRevisionCodec::Encode(Nav.GetRevision(), Bytes.subspan(Writer.Offset, FSpatialProviderRevisionCodec::EncodedBytes)));
	Writer.Offset += FSpatialProviderRevisionCodec::EncodedBytes;
	Writer.Put(Nav.GetBoundaries().size(), 4);
	for (const auto& Boundary : Nav.GetBoundaries()) { Writer.Boundary(Boundary); }
	OutWritten = Writer.Offset;
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialNavSourceCodec::Validate(std::span<const std::byte> Bytes) noexcept
{
	FSpatialRevision Revision;
	std::uint32_t Count = 0;
	return NavSourceValidate(Bytes, Revision, Count);
}
ESpatialStatus FSpatialNavSourceCodec::MeasureCanonical(std::span<const std::byte> Bytes, FSpatialNavSourceCapacity& Out) noexcept
{
	if (!Bytes.empty())
	{
		const auto Input = reinterpret_cast<std::uintptr_t>(Bytes.data());
		const auto Output = reinterpret_cast<std::uintptr_t>(&Out);
		if (Input <= Output ? Output - Input < Bytes.size() : Input - Output < sizeof(Out))
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	FSpatialNavSourceCapacity Candidate;
	const auto Status = NavSourceValidate(Bytes, Candidate.Revision, Candidate.BoundaryCount);
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	const auto BoundaryStorage = std::size_t(Candidate.BoundaryCount) * sizeof(FSpatialBoundary);
	Candidate.CanonicalBytes = Bytes.size();
	Candidate.RetainedBytes = RuntimeSupport::SharedAllocationSize<FSpatialNavSnapshot>() + BoundaryStorage;
	Candidate.ColdPeakBytes = Candidate.RetainedBytes + BoundaryStorage;
	Candidate.AllocationCount = Candidate.BoundaryCount ? 3 : 1;
	Out = Candidate;
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialNavSourceCodec::Load(std::span<const std::byte> Bytes, FSpatialNavLease& Out) noexcept
{
	FSpatialRevision Revision;
	std::uint32_t Count = 0;
	const auto Status = NavSourceValidate(Bytes, Revision, Count);
	if (Status != ESpatialStatus::Ready) { return Status; }
	RuntimeSupport::FBuffer<FSpatialBoundary> Boundaries;
	if (Count != 0 && !Boundaries.TryResize(Count)) { return ESpatialStatus::AllocationFailure; }
	FNavSourceReader Reader{Bytes, HeaderBytes};
	for (std::uint32_t Index = 0; Index < Count; ++Index) { Boundaries[Index] = Reader.Boundary(); }
	FSpatialNavLease Candidate;
	const auto Created = FSpatialNavSnapshot::Create(Revision, {Boundaries.data(), Boundaries.size()}, Candidate);
	if (Created != ESpatialStatus::Ready) { return Created; }
	Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}
bool FSpatialNavSourceCodec::Equal(const FSpatialNavSnapshot& Left, const FSpatialNavSnapshot& Right) noexcept
{
	if (Left.GetRevision() != Right.GetRevision() || Left.GetBoundaries().size() != Right.GetBoundaries().size()) { return false; }
	for (std::size_t Index = 0; Index < Left.GetBoundaries().size(); ++Index)
	{
		if (!NavSourceSame(Left.GetBoundaries()[Index], Right.GetBoundaries()[Index])) { return false; }
	}
	return true;
}
bool FSpatialNavSourceCodec::Matches(const FSpatialNavSnapshot& Nav, std::span<const std::byte> Bytes) noexcept
{
	FSpatialRevision Revision; std::uint32_t Count = 0;
	if (NavSourceValidate(Bytes, Revision, Count) != ESpatialStatus::Ready || Nav.GetRevision() != Revision || Nav.GetBoundaries().size() != Count) { return false; }
	FNavSourceReader Reader{Bytes, HeaderBytes};
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		if (!NavSourceSame(Nav.GetBoundaries()[Index], Reader.Boundary())) { return false; }
	}
	return true;
}
}
