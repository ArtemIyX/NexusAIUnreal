#include "Foliage/Bake/FoliageCook.h"
#include "Cooked/FoliageByteReader.h"
#include "Cooked/FoliageByteWriter.h"
#include "Cooked/FoliageCookCodec.h"
#include "Cooked/FoliageCookRecords.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <limits>
#include <utility>

namespace Nexus::Foliage
{
EFoliageBuildStatus FFoliageCook::Encode(
	const FFoliageCookedData& Data, const FFoliageCookLimits& Limits, FFoliageCookedBytes& Output) noexcept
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
	FFoliageCookedData Sorted;
	Sorted.Layout = Data.Layout;
	if (!Sorted.Profiles.TryCopy(Data.Profiles) || !Sorted.Placements.TryCopy(Data.Placements)
		|| !Sorted.Tiles.TryCopy(Data.Tiles))
	{
		return EFoliageBuildStatus::Capacity;
	}
	FFoliageCookRecords::Sort(Sorted);
	if (!FFoliageCookRecords::Validate(Sorted))
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	FFoliageCookedBytes Bytes;
	if (!Bytes.TryReserve(Layout.End))
	{
		return EFoliageBuildStatus::Capacity;
	}
	FFoliageCookCodec::WriteHeader(Layout, Bytes);
	FFoliageByteWriter Writer(Bytes);
	FFoliageCookRecords::Write(Sorted, Writer);
	NEXUS_CHECKF(Bytes.size() == Layout.End, "Foliage cook layout must match encoded size");
	FFoliageCookCodec::Seal(Bytes);
	Output = std::move(Bytes);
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
	FFoliageCookedData Decoded;
	Decoded.Layout = Layout.Grid;
	if (!Decoded.Profiles.TryResize(Layout.ProfileCount) || !Decoded.Placements.TryResize(Layout.InstanceCount)
		|| !Decoded.Tiles.TryResize(Layout.TileCount))
	{
		return EFoliageBuildStatus::Capacity;
	}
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
	return EFoliageBuildStatus::Ready;
}
}
