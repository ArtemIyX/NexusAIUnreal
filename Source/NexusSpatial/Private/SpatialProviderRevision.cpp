#include "Spatial/Providers/SpatialProviderRevision.h"

#include <array>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialProviderRevisionCodec::Encode(const FSpatialRevision& Revision, std::span<std::byte> Out) noexcept
{
	if (Out.size() != EncodedBytes || !Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	const std::array Fields{Revision.Key.World, Revision.Key.Tile, Revision.Tile, Revision.Navigation, Revision.Collision};
	std::size_t Cursor = 0;
	for (std::uint64_t Field : Fields)
	{
		for (std::size_t Byte = 0; Byte < sizeof(Field); ++Byte)
		{
			Out[Cursor++] = static_cast<std::byte>((Field >> (Byte * 8)) & 0xFF);
		}
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialProviderRevisionCodec::Decode(std::span<const std::byte> Bytes, FSpatialRevision& Out) noexcept
{
	if (Bytes.size() != EncodedBytes)
	{
		return ESpatialStatus::InvalidInput;
	}
	std::array<std::uint64_t, 5> Fields{};
	std::size_t Cursor = 0;
	for (std::uint64_t& Field : Fields)
	{
		for (std::size_t Byte = 0; Byte < sizeof(Field); ++Byte)
		{
			Field |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(Bytes[Cursor++])) << (Byte * 8);
		}
	}
	const FSpatialRevision Candidate{{Fields[0], Fields[1]}, Fields[2], Fields[3], Fields[4]};
	if (!Candidate.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	Out = Candidate;
	return ESpatialStatus::Ready;
}
}
