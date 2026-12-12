#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "Spatial/Providers/SpatialProviderRevision.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace Nexus::Spatial;
using FCodec = FSpatialProviderRevisionCodec;
void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Spatial provider contract failure: %s\n", Message);
		std::exit(EXIT_FAILURE);
	}
}
constexpr FSpatialRevision Revision{{0x0807060504030201ULL, 0x100F0E0D0C0B0A09ULL},
	0x1817161514131211ULL, 0x201F1E1D1C1B1A19ULL, 0x2827262524232221ULL};
using FBytes = std::array<std::byte, FCodec::EncodedBytes>;
constexpr FBytes Golden()
{
	FBytes Bytes{};
	for (std::size_t Index = 0; Index < Bytes.size(); ++Index)
	{
		Bytes[Index] = static_cast<std::byte>(Index + 1);
	}
	return Bytes;
}
void CheckCapabilities()
{
	using ECapability = ESpatialProviderCapability;
	constexpr std::array Capabilities{ECapability::BoundarySnapshot, ECapability::Projection,
		ECapability::Reachability, ECapability::SolidRays};
	static_assert(ToMask(ECapability::None) == 0);
	static_assert(ToMask(ECapability::BoundarySnapshot) == 1);
	static_assert(ToMask(ECapability::Projection) == 2);
	static_assert(ToMask(ECapability::Reachability) == 4);
	static_assert(ToMask(ECapability::SolidRays) == 8);
	for (std::size_t Index = 0; Index < Capabilities.size(); ++Index)
	{
		const auto Mask = ToMask(Capabilities[Index]);
		Require((Mask & (Mask - 1)) == 0, "single independent bit");
		for (std::size_t Other = 0; Other < Capabilities.size(); ++Other)
		{
			Require(Index == Other || (Mask & ToMask(Capabilities[Other])) == 0, "capability independence");
		}
	}
	const auto Boundary = ToMask(ECapability::BoundarySnapshot);
	Require((Boundary & (ToMask(ECapability::Projection) | ToMask(ECapability::Reachability))) == 0,
		"local boundaries imply no navigation execution");
}
void CheckGolden()
{
	FBytes Bytes{};
	Require(FCodec::Encode(Revision, Bytes) == ESpatialStatus::Ready && Bytes == Golden(), "canonical little endian golden");
	FSpatialRevision Loaded;
	Require(FCodec::Decode(Bytes, Loaded) == ESpatialStatus::Ready && Loaded == Revision, "round trip");
	for (std::size_t Index = 0; Index < 5; ++Index)
	{
		auto Changed = Revision;
		const std::array Fields{&Changed.Key.World, &Changed.Key.Tile, &Changed.Tile, &Changed.Navigation, &Changed.Collision};
		*Fields[Index] ^= 0x80;
		auto Expected = Golden();
		Expected[Index * sizeof(std::uint64_t)] ^= std::byte{0x80};
		Require(FCodec::Encode(Changed, Bytes) == ESpatialStatus::Ready && Bytes == Expected, "each field participates");
		Require(FCodec::Decode(Bytes, Loaded) == ESpatialStatus::Ready && Loaded == Changed && Loaded != Revision,
			"each field mismatch survives decode");
	}
}
void CheckFailures()
{
	constexpr auto Sentinel = FSpatialRevision{{101, 102}, 103, 104, 105};
	std::array<std::byte, FCodec::EncodedBytes * 2 + 1> Storage{};
	Storage.fill(std::byte{0x77});
	const auto Before = Storage;
	for (std::size_t Size = 0; Size <= Storage.size(); ++Size)
	{
		if (Size == FCodec::EncodedBytes)
		{
			continue;
		}
		FSpatialRevision Out = Sentinel;
		Require(FCodec::Decode(std::span{Storage}.first(Size), Out) == ESpatialStatus::InvalidInput && Out == Sentinel,
			"all malformed lengths preserve revision");
		Require(FCodec::Encode(Revision, std::span{Storage}.first(Size)) == ESpatialStatus::InvalidInput && Storage == Before,
			"all invalid output lengths preserve bytes");
	}
	for (std::size_t Index = 0; Index < 5; ++Index)
	{
		auto Invalid = Revision;
		const std::array Fields{&Invalid.Key.World, &Invalid.Key.Tile, &Invalid.Tile, &Invalid.Navigation, &Invalid.Collision};
		*Fields[Index] = 0;
		FBytes Output{};
		Output.fill(std::byte{0x77});
		const auto OldOutput = Output;
		Require(!Invalid.IsValid() && FCodec::Encode(Invalid, Output) == ESpatialStatus::InvalidInput && Output == OldOutput,
			"each zero field preserves encode output");
		auto Malformed = Golden();
		for (std::size_t Byte = 0; Byte < sizeof(std::uint64_t); ++Byte)
		{
			Malformed[Index * sizeof(std::uint64_t) + Byte] = std::byte{0};
		}
		FSpatialRevision Out = Sentinel;
		Require(FCodec::Decode(Malformed, Out) == ESpatialStatus::InvalidInput && Out == Sentinel,
			"each zero field preserves decode output");
	}
	FBytes EmptyBytes{};
	FSpatialRevision Out = Sentinel;
	Require(FCodec::Decode(EmptyBytes, Out) == ESpatialStatus::InvalidInput && Out == Sentinel, "empty revision rejected");
}
}

int main()
{
	const auto Before = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	CheckCapabilities();
	CheckGolden();
	CheckFailures();
	Require(Before == Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts(), "no fallible allocations");
	return 0;
}
