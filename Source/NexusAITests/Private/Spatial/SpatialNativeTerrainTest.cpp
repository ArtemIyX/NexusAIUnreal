#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "Spatial/SpatialTerrainTile.h"
#include "Misc/AutomationTest.h"
#include <algorithm>
#include <array>
#include <cstdlib>

namespace Nexus::Spatial::Tests
{
class FSpatialProceduralRidge
{
public:
	[[nodiscard]] static ESpatialStatus Build(const FSpatialRevision& Revision, double Elevation, FSpatialTerrainLease& Out)
	{
		std::array<FSpatialTerrainSample, FSpatialTerrainLimits::MaxCells> Input;
		for (int Y = 0; Y < Axis; ++Y)
		{
			for (int X = 0; X < Axis; ++X)
			{
				const double Height = (std::max)(0.0, Elevation - 2.0 * std::abs(X - Axis / 2));
				Input[static_cast<std::size_t>(Y * Axis + X)] = {Height, true};
			}
		}
		return FSpatialTerrainTile::Build(Revision, Grid, Input, Out);
	}

	static constexpr int Axis = static_cast<int>(FSpatialTerrainLimits::MaxAxis);
	static constexpr FSpatialTerrainGrid Grid{-128.0, -128.0, 4.0, 32.0, Axis, Axis};
	static constexpr std::uint16_t East = 1u << 0;
	static constexpr std::uint16_t West = 1u << 8;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeTerrainTest, "NexusAI.Spatial.Native.StreamedTerrain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativeTerrainTest::RunTest(const FString&)
{
	using FRidge = FSpatialProceduralRidge;
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>()
		|| !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable both Unreal companions to run the streamed terrain fixture."));
		return true;
	}
	FSpatialNativeWorld World;
	FIntPoint XY;
	if (!TestTrue(TEXT("Start a real provider-backed Game world"), World.Start() && World.FindWallTile(XY)))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	const FSpatialRevision Initial{{1, World.GetTileId(XY)}, 1, 1, 1};
	FSpatialTileHandle Tile;
	FSpatialTerrainLease Terrain;
	FSpatialTerrainLease Reader;
	constexpr double InitialElevation = 12.0;
	constexpr double UpdatedElevation = 15.0;
	if (!TestTrue(TEXT("Stream exact procedural terrain while cover is still queued"),
		Host.RegisterTile(Initial.Key, Tile) == ESpatialStatus::Ready
			&& Host.RequestTile(Tile, Initial) == ESpatialStatus::Pending
			&& Host.AcquireTerrain(Tile, Initial, Reader) == ESpatialStatus::Unavailable && !Reader
			&& FRidge::Build(Initial, InitialElevation, Terrain) == ESpatialStatus::Ready
			&& Host.PublishTerrain(Tile, Terrain) == ESpatialStatus::Ready
			&& Host.AcquireTerrain(Tile, Initial, Reader) == ESpatialStatus::Ready && Reader.get() == Terrain.get()))
	{
		return false;
	}
	const FSpatialTerrainCell* Crest = Reader->FindCell(2.0, 2.0);
	const FSpatialTerrainCell* Shoulder = Reader->FindCell(6.0, 2.0);
	constexpr std::uint16_t AxisMask = FRidge::East | FRidge::West;
	if (!TestTrue(TEXT("A real-sized procedural ridge marks both faces and the descending shoulder"),
		Crest && Shoulder && Crest->Height == InitialElevation && Crest->bHasSlope && Crest->SlopeDegrees == 0
			&& (Crest->CrestFacing & AxisMask) == AxisMask && (Crest->HorizonComplete & AxisMask) == AxisMask
			&& Crest->HorizonDegrees[0] < 0 && (Shoulder->MilitaryCrestFacing & FRidge::East) != 0))
	{
		return false;
	}
	FSpatialTerrainLease Equivalent;
	FSpatialTerrainLease Changed;
	TestTrue(TEXT("Equivalent bytes are idempotent and changed content cannot reuse the same source tuple"),
		FRidge::Build(Initial, InitialElevation, Equivalent) == ESpatialStatus::Ready
			&& FRidge::Build(Initial, UpdatedElevation, Changed) == ESpatialStatus::Ready
			&& Host.PublishTerrain(Tile, Equivalent) == ESpatialStatus::Ready
			&& Host.PublishTerrain(Tile, Changed) == ESpatialStatus::InvalidInput
			&& Host.AcquireTerrain(Tile, Initial, Reader) == ESpatialStatus::Ready
			&& Reader.get() == Terrain.get());

	FSpatialRevision Next = Initial;
	++Next.Collision;
	if (!TestTrue(TEXT("Revision turnover rejects old ingress and preserves the caller lease until new data publishes"),
		Host.RequestTile(Tile, Next) == ESpatialStatus::Pending
			&& Host.PublishTerrain(Tile, Terrain) == ESpatialStatus::StaleRevision
			&& Host.AcquireTerrain(Tile, Initial, Reader) == ESpatialStatus::StaleRevision
			&& Host.AcquireTerrain(Tile, Next, Reader) == ESpatialStatus::Unavailable
			&& Reader.get() == Terrain.get() && Crest->Height == InitialElevation))
	{
		return false;
	}
	FSpatialTerrainLease Published;
	if (!TestTrue(TEXT("Only matching replacement terrain can become visible to new readers"),
		FRidge::Build(Next, UpdatedElevation, Changed) == ESpatialStatus::Ready
			&& Host.PublishTerrain(Tile, Changed) == ESpatialStatus::Ready
			&& Host.AcquireTerrain(Tile, Next, Published) == ESpatialStatus::Ready && Published.get() == Changed.get()
			&& Reader->GetSource() == Initial && Published->GetSource() == Next
			&& Published->GetContentId() != Reader->GetContentId()))
	{
		return false;
	}
	const FSpatialTerrainCell* NewCrest = Published->FindCell(2.0, 2.0);
	TestTrue(TEXT("Retiring the real host tile does not destroy acquired terrain"),
		NewCrest && NewCrest->Height == UpdatedElevation && Host.RetireTile(Tile) == ESpatialStatus::Ready
			&& Host.AcquireTerrain(Tile, Next, Published) == ESpatialStatus::StaleRevision
			&& Published.get() == Changed.get() && NewCrest->Height == UpdatedElevation && Crest->Height == InitialElevation);
	return true;
}
}
#endif
