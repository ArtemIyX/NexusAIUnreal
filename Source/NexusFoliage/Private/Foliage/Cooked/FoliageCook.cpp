#include "Foliage/Bake/FoliageCook.h"
#include "Cooked/FoliageByteReader.h"
#include "Cooked/FoliageByteWriter.h"
#include "Cooked/FoliageCookCodec.h"
#include "Cooked/FoliageCookRecords.h"
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace Nexus::Foliage
{
EFoliageBuildStatus FFoliageCook::Encode(
	const FFoliageCookedData& Data, const FFoliageCookLimits& Limits, std::vector<std::byte>& Output) noexcept
{
	constexpr std::uint32_t MaxCount = std::numeric_limits<std::uint32_t>::max();
	if (Data.Profiles.size() > MaxCount || Data.Placements.size() > MaxCount || Data.Tiles.size() > MaxCount)
	{
		return EFoliageBuildStatus::Capacity;
	}
	FFoliageCookLayout Layout{static_cast<std::uint32_t>(Data.Profiles.size()),
		static_cast<std::uint32_t>(Data.Placements.size()), static_cast<std::uint32_t>(Data.Tiles.size())};
	Layout.Grid = Data.Layout;
	if (!FFoliageCookCodec::SetOffsets(Layout, Limits))
	{
		return EFoliageBuildStatus::Capacity;
	}
	try
	{
		FFoliageCookedData Sorted = Data;
		FFoliageCookRecords::Sort(Sorted);
		if (!FFoliageCookRecords::Validate(Sorted))
		{
			return EFoliageBuildStatus::InvalidInput;
		}
		std::vector<std::byte> Bytes;
		Bytes.reserve(Layout.End);
		FFoliageCookCodec::WriteHeader(Layout, Bytes);
		FFoliageByteWriter Writer(Bytes);
		FFoliageCookRecords::Write(Sorted, Writer);
		FFoliageCookCodec::Seal(Bytes);
		Output = std::move(Bytes);
	}
	catch (const std::bad_alloc&)
	{
		return EFoliageBuildStatus::Capacity;
	}
	catch (const std::length_error&)
	{
		return EFoliageBuildStatus::Capacity;
	}
	return EFoliageBuildStatus::Ready;
}

EFoliageBuildStatus FFoliageCook::Decode(const std::span<const std::byte> Bytes, const FFoliageCookLimits& Limits,
	FFoliageCookedData& Output) noexcept
{
	FFoliageCookLayout Layout;
	const EFoliageBuildStatus Status = FFoliageCookCodec::ReadHeader(Bytes, Limits, Layout);
	if (Status != EFoliageBuildStatus::Ready)
	{
		return Status;
	}
	try
	{
		FFoliageCookedData Decoded;
		Decoded.Layout = Layout.Grid;
		Decoded.Profiles.resize(Layout.ProfileCount);
		Decoded.Placements.resize(Layout.InstanceCount);
		Decoded.Tiles.resize(Layout.TileCount);
		FFoliageByteReader Profiles(Bytes.subspan(Layout.ProfileOffset, Layout.InstanceOffset - Layout.ProfileOffset));
		FFoliageByteReader Instances(Bytes.subspan(Layout.InstanceOffset, Layout.TileOffset - Layout.InstanceOffset));
		FFoliageByteReader Tiles(Bytes.subspan(Layout.TileOffset));
		if (!FFoliageCookRecords::ReadProfiles(Profiles, Decoded.Profiles)
			|| !FFoliageCookRecords::ReadInstances(Instances, Decoded.Placements)
			|| !FFoliageCookRecords::ReadTiles(Tiles, Decoded.Tiles) || !FFoliageCookRecords::Validate(Decoded))
		{
			return EFoliageBuildStatus::CorruptData;
		}
		Output = std::move(Decoded);
	}
	catch (const std::bad_alloc&)
	{
		return EFoliageBuildStatus::Capacity;
	}
	catch (const std::length_error&)
	{
		return EFoliageBuildStatus::Capacity;
	}
	return EFoliageBuildStatus::Ready;
}
}
