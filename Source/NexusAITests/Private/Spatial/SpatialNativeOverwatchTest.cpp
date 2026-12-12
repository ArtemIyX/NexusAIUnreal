#include "SpatialNativeOverwatchFixture.h"
#include "SpatialNativeWorld.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "Spatial/SpatialOverwatchRequest.h"
#include "Spatial/SpatialQueryResult.h"
#include "Spatial/SpatialQueryServiceStats.h"
#include "Spatial/SpatialUnrealCoordinates.h"
#include "Spatial/SpatialWorldQueryRequest.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include <array>

namespace Nexus::Spatial::Tests
{
class FSpatialNativeOverwatchSteps
{
public:
	[[nodiscard]] static bool Publish(FSpatialNativeWorld& World, FSpatialTileHandle Tile,
		const FSpatialRevision& Revision, FSpatialCoverLease& Out);
	[[nodiscard]] static const FSpatialCoverPoint* PickCover(const FSpatialCoverTile& Cover);
	[[nodiscard]] static ESpatialStatus Wait(FSpatialNativeWorld& World, FSpatialWorldQueryTicket Ticket, FSpatialQueryResult& Out);
	[[nodiscard]] static bool WaitForVisibilityDispatch(FSpatialNativeWorld& World, FSpatialWorldQueryTicket Ticket);
	[[nodiscard]] static UBoxComponent* AddOccluder(AActor& Owner);
	static void MoveOccluder(UBoxComponent& Obstacle, const FSpatialQueryRow& Position, std::size_t Sample);
	static void LogResult(FAutomationTestBase& Test, const TCHAR* Pass, ESpatialStatus Status, const FSpatialQueryResult& Result,
		uint64 Started);
	static constexpr double ExpectedHigh = 0.75;
	static constexpr double ExpectedLow = 0.50;
	static constexpr double MetricTolerance = 1.0e-9;
	static constexpr std::size_t CandidateCount = 2;
private:
	static constexpr int32 TickLimit = 96;
};

bool FSpatialNativeOverwatchSteps::Publish(FSpatialNativeWorld& World, FSpatialTileHandle Tile,
	const FSpatialRevision& Revision, FSpatialCoverLease& Out)
{
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	FSpatialTerrainLease Terrain;
	if (FSpatialNativeOverwatchFixture::BuildTerrain(Revision, Terrain) != ESpatialStatus::Ready
		|| Host.RequestTile(Tile, Revision) != ESpatialStatus::Pending
		|| Host.PublishTerrain(Tile, Terrain) != ESpatialStatus::Ready)
	{
		return false;
	}
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		World.Step();
		FSpatialTileObservation Observation;
		if (Host.ObserveTile(Tile, Observation) != ESpatialStatus::Ready)
		{
			return false;
		}
		if (Observation.Status != ESpatialStatus::Pending)
		{
			if (Observation.Status != ESpatialStatus::Ready || !Observation.Active || Observation.Active->GetRevision() != Revision)
			{
				return false;
			}
			Out = Observation.Active;
			return true;
		}
	}
	return false;
}

const FSpatialCoverPoint* FSpatialNativeOverwatchSteps::PickCover(const FSpatialCoverTile& Cover)
{
	const FSpatialCoverPoint* Best = nullptr;
	const FSpatialPoint& Origin = FSpatialNativeOverwatchFixture::Origin;
	constexpr double WallSideLimit = -0.5;
	constexpr double MinWallSideX = -1.6;
	constexpr double MaxWallSideX = -0.3;
	constexpr double MaxOffsetY = 1.0;
	double BestOffset = MaxOffsetY;
	for (const FSpatialCoverPoint& Candidate : Cover.GetPoints())
	{
		const FSpatialPoint& Position = Candidate.Location.Position;
		const double Offset = FMath::Abs(Position.Y - Origin.Y);
		if (Candidate.WalkableNormal.X < WallSideLimit && Position.X >= MinWallSideX && Position.X <= MaxWallSideX
			&& Offset < BestOffset)
		{
			Best = &Candidate;
			BestOffset = Offset;
		}
	}
	return Best;
}

ESpatialStatus FSpatialNativeOverwatchSteps::Wait(FSpatialNativeWorld& World, FSpatialWorldQueryTicket Ticket,
	FSpatialQueryResult& Out)
{
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		const ESpatialStatus Status = World.GetHost()->PollQuery(Ticket, Out);
		if (Status != ESpatialStatus::Pending)
		{
			return Status;
		}
		World.Step();
	}
	return ESpatialStatus::Pending;
}

bool FSpatialNativeOverwatchSteps::WaitForVisibilityDispatch(FSpatialNativeWorld& World, FSpatialWorldQueryTicket Ticket)
{
	FSpatialQueryResult Out;
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	for (int32 Tick = 0; Tick < TickLimit; ++Tick)
	{
		if (Host.PollQuery(Ticket, Out) != ESpatialStatus::Pending)
		{
			return false;
		}
		World.Step();
		FSpatialQueryServiceStats Frame;
		if (Host.GetQueryTickStats(Frame) == ESpatialStatus::Ready && Frame.RaysDispatched > 0)
		{
			return true;
		}
	}
	return false;
}

UBoxComponent* FSpatialNativeOverwatchSteps::AddOccluder(AActor& Owner)
{
	constexpr double HalfExtentCm = 3.0;
	UBoxComponent* Box = NewObject<UBoxComponent>(&Owner);
	if (Box)
	{
		Box->SetupAttachment(Owner.GetRootComponent());
		Box->SetMobility(EComponentMobility::Movable);
		Box->SetCanEverAffectNavigation(false);
		Box->SetBoxExtent(FVector(HalfExtentCm));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToAllChannels(ECR_Ignore);
		Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Owner.AddInstanceComponent(Box);
		Box->RegisterComponent();
	}
	return Box;
}

void FSpatialNativeOverwatchSteps::MoveOccluder(UBoxComponent& Obstacle, const FSpatialQueryRow& Position, std::size_t Sample)
{
	// Keep the moving occluder beyond the cover generator's local ray fan.
	constexpr double FractionAlongRay = 0.75;
	const FSpatialPoint& Aim = FSpatialNativeOverwatchFixture::Samples[Sample].Aim;
	const FVector Eye(Position.Eye.X, Position.Eye.Y, Position.Eye.Z);
	const FVector Target(Aim.X, Aim.Y, Aim.Z);
	Obstacle.SetWorldLocation(FMath::Lerp(Eye, Target, FractionAlongRay) * FSpatialUnrealCoordinates::CentimetersPerMetre);
}

void FSpatialNativeOverwatchSteps::LogResult(FAutomationTestBase& Test, const TCHAR* Pass, ESpatialStatus Status,
	const FSpatialQueryResult& Result, uint64 Started)
{
	Test.AddInfo(FString::Printf(TEXT("Overwatch %s status=%u candidates=%llu reachable=%llu nav=%llu rays=%llu rows=%llu whole=%.3f ms"),
		Pass, static_cast<unsigned>(Status), static_cast<uint64>(Result.Stats.Generated),
		static_cast<uint64>(Result.Stats.NavQualified), static_cast<uint64>(Result.Stats.NavSearches),
		static_cast<uint64>(Result.Stats.RaysSubmitted), static_cast<uint64>(Result.Count),
		FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Started)));
	for (const FSpatialQueryRow& Row : std::span{Result.Rows}.first(Result.Count))
	{
		Test.AddInfo(FString::Printf(TEXT("Overwatch key=%u/%llu/%u visibility=%.3f distance=%.3f cost=%.3f location=(%.3f,%.3f,%.3f)"),
			static_cast<unsigned>(Row.Key.Source), static_cast<uint64>(Row.Key.Point.Edge), Row.Key.Point.Sample,
			Row.VisibleFraction, Row.PathDistance, Row.PathCost, Row.Location.Position.X, Row.Location.Position.Y, Row.Location.Position.Z));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeOverwatchTest, "NexusAI.Spatial.Native.Overwatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativeOverwatchTest::RunTest(const FString&)
{
	using FFixture = FSpatialNativeOverwatchFixture;
	using FSteps = FSpatialNativeOverwatchSteps;
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>()
		|| !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable both Unreal companions to run the overwatch fixture."));
		return true;
	}

	FSpatialNativeWorld World;
	FIntPoint XY;
	if (!TestTrue(TEXT("Build native navigation over a raised ridge and beside a low wall"),
		World.StartOverwatch() && World.FindWallTile(XY)))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	FSpatialRevision Revision{{1, World.GetTileId(XY)}, 1, 1, 1};
	FSpatialTileHandle Tile;
	FSpatialCoverLease Cover;
	if (!TestTrue(TEXT("Publish native cover and procedural ridge terrain"),
		Host.RegisterTile(Revision.Key, Tile) == ESpatialStatus::Ready && FSteps::Publish(World, Tile, Revision, Cover)))
	{
		return false;
	}
	const FSpatialCoverPoint* Anchor = FSteps::PickCover(*Cover);
	if (!TestNotNull(TEXT("Find low-wall cover below the ridge"), Anchor))
	{
		return false;
	}
	std::array<FSpatialCoverKey, FSpatialQueryLimits::MaxExcluded> Exclusions;
	std::size_t ExclusionCount = 0;
	for (const FSpatialCoverPoint& Candidate : Cover->GetPoints())
	{
		if (Candidate.Key != Anchor->Key)
		{
			Exclusions[ExclusionCount++] = Candidate.Key;
		}
	}

	FSpatialOverwatchDefinition Definition;
	constexpr std::uint64_t OverwatchDefinition = 790;
	constexpr double RadiusMetres = 3.2;
	Definition.Id = OverwatchDefinition;
	Definition.Radius = RadiusMetres;
	Definition.ResultLimit = FSteps::CandidateCount;
	FSpatialWorldQueryRequest Request;
	Request.Tile = Tile;
	Request.Revision = Revision;
	Request.Origin = Anchor->Location.Position;
	Request.ExcludedCover = std::span{Exclusions}.first(ExclusionCount);
	Request.Requester = 1;
	Request.Sequence = 1;
	Request.bCollectDiagnostics = true;
	Request.Overwatch = FSpatialOverwatchRequest{Definition, FFixture::Samples, {}};

	FSpatialWorldQueryTicket Ticket;
	FSpatialQueryResult Baseline;
	uint64 Started = FPlatformTime::Cycles64();
	if (!TestTrue(TEXT("Submit the unoccluded native overwatch baseline"), Host.SubmitQuery(Request, Ticket) == ESpatialStatus::Pending))
	{
		return false;
	}
	const ESpatialStatus BaselineStatus = FSteps::Wait(World, Ticket, Baseline);
	FSteps::LogResult(*this, TEXT("unoccluded"), BaselineStatus, Baseline, Started);
	if (!TestTrue(TEXT("Both initial eyes resolve on live navigation"),
		BaselineStatus == ESpatialStatus::Ready && Baseline.Count == FSteps::CandidateCount
			&& FMath::IsNearlyEqual(Baseline.Rows[0].VisibleFraction, 1.0, FSteps::MetricTolerance)
			&& FMath::IsNearlyEqual(Baseline.Rows[1].VisibleFraction, 1.0, FSteps::MetricTolerance)))
	{
		return false;
	}
	const bool bIsCoverFirst = Baseline.Rows[0].Key.Source == ESpatialQuerySource::Cover;
	const FSpatialQueryRow& CoverRow = Baseline.Rows[bIsCoverFirst ? 0 : 1];
	const FSpatialQueryRow& RidgeRow = Baseline.Rows[bIsCoverFirst ? 1 : 0];
	if (!TestTrue(TEXT("The source keys identify lower cover and a genuinely elevated ridge"),
		CoverRow.Key.Source == ESpatialQuerySource::Cover && CoverRow.Key.Point == Anchor->Key
			&& RidgeRow.Key.Source == ESpatialQuerySource::TerrainCrest && RidgeRow.Location.Position.Z > CoverRow.Location.Position.Z))
	{
		return false;
	}

	AActor* Occluder = World.GetWorld()->SpawnActor<AActor>();
	USceneComponent* Root = Occluder ? NewObject<USceneComponent>(Occluder) : nullptr;
	if (!TestNotNull(TEXT("Create a moveable visibility-only occluder"), Root))
	{
		return false;
	}
	Root->SetMobility(EComponentMobility::Movable);
	Occluder->SetRootComponent(Root);
	Occluder->AddInstanceComponent(Root);
	Root->RegisterComponent();
	UBoxComponent* RidgeBlock = FSteps::AddOccluder(*Occluder);
	UBoxComponent* CoverBlock = FSteps::AddOccluder(*Occluder);
	if (!TestTrue(TEXT("Register both visibility occluder faces"), RidgeBlock && CoverBlock))
	{
		return false;
	}
	constexpr std::size_t LightSample = 0;
	constexpr std::size_t HeavySample = 1;
	FSteps::MoveOccluder(*RidgeBlock, RidgeRow, LightSample);
	FSteps::MoveOccluder(*CoverBlock, CoverRow, HeavySample);
	++Revision.Collision;
	Request.Revision = Revision;
	++Request.Sequence;
	if (!TestTrue(TEXT("Publish the occluded collision revision"),
		FSteps::Publish(World, Tile, Revision, Cover)))
	{
		return false;
	}
	Started = FPlatformTime::Cycles64();
	if (!TestTrue(TEXT("Run weighted overwatch against real occlusion"), Host.SubmitQuery(Request, Ticket) == ESpatialStatus::Pending))
	{
		return false;
	}
	FSpatialQueryResult Initial;
	const ESpatialStatus InitialStatus = FSteps::Wait(World, Ticket, Initial);
	FSteps::LogResult(*this, TEXT("ridge wins"), InitialStatus, Initial, Started);
	constexpr std::size_t ExpectedRays = FSteps::CandidateCount * FFixture::Samples.size();
	if (!TestTrue(TEXT("Native visibility publishes both live reachable positions"),
		InitialStatus == ESpatialStatus::Ready && Initial.Revision == Revision && Initial.Count == FSteps::CandidateCount
			&& Initial.Stats.NavQualified == FSteps::CandidateCount))
	{
		return false;
	}
	TestTrue(TEXT("Native rays rank the ridge above the more occluded cover point"),
		Initial.Rows[0].Key == RidgeRow.Key && Initial.Rows[1].Key == CoverRow.Key);
	TestTrue(TEXT("Weighted visibility is 0.75 on the ridge and 0.50 at the wall"),
		FMath::IsNearlyEqual(Initial.Rows[0].VisibleFraction, FSteps::ExpectedHigh, FSteps::MetricTolerance)
			&& FMath::IsNearlyEqual(Initial.Rows[1].VisibleFraction, FSteps::ExpectedLow, FSteps::MetricTolerance));
	TestTrue(TEXT("Neutral Travel reports a positive ridge distance and an equal path cost"),
		Initial.Rows[0].PathDistance > 0.0
			&& FMath::IsNearlyEqual(Initial.Rows[0].PathCost, Initial.Rows[0].PathDistance, FSteps::MetricTolerance));
	TestTrue(TEXT("Two candidates submit six sample rays"), Initial.Stats.RaysSubmitted == ExpectedRays);
	if (TestNotNull(TEXT("The native request collects diagnostics"), Initial.Diagnostics.get()))
	{
		TestEqual(TEXT("Diagnostics retain all six native ray outcomes"),
			static_cast<int32>(Initial.Diagnostics->GetRays().size()), static_cast<int32>(ExpectedRays));
	}

	++Request.Sequence;
	FSpatialWorldQueryTicket Stale;
	if (!TestTrue(TEXT("Leave the previous collision revision in flight during a native LOS packet"),
		Host.SubmitQuery(Request, Stale) == ESpatialStatus::Pending && FSteps::WaitForVisibilityDispatch(World, Stale)))
	{
		return false;
	}
	FSteps::MoveOccluder(*RidgeBlock, RidgeRow, HeavySample);
	FSteps::MoveOccluder(*CoverBlock, CoverRow, LightSample);
	++Revision.Collision;
	Request.Revision = Revision;
	++Request.Sequence;
	if (!TestTrue(TEXT("Advance collision and republish matching terrain"),
		FSteps::Publish(World, Tile, Revision, Cover)))
	{
		return false;
	}
	FSpatialQueryResult Sentinel = Initial;
	if (!TestTrue(TEXT("Old visibility work drains as stale without replacing an earlier result"),
		FSteps::Wait(World, Stale, Sentinel) == ESpatialStatus::StaleRevision
			&& Sentinel.Revision == Initial.Revision && Sentinel.Count == Initial.Count
			&& Sentinel.Diagnostics.get() == Initial.Diagnostics.get() && Sentinel.Rows[0].Key == Initial.Rows[0].Key))
	{
		return false;
	}

	Started = FPlatformTime::Cycles64();
	if (!TestTrue(TEXT("Submit against the moved occluder"), Host.SubmitQuery(Request, Ticket) == ESpatialStatus::Pending))
	{
		return false;
	}
	FSpatialQueryResult Updated;
	const ESpatialStatus UpdatedStatus = FSteps::Wait(World, Ticket, Updated);
	FSteps::LogResult(*this, TEXT("cover wins"), UpdatedStatus, Updated, Started);
	return TestTrue(TEXT("The moved occluder flips weighted visibility and preserves the live source keys"),
		UpdatedStatus == ESpatialStatus::Ready && Updated.Revision == Revision && Updated.Count == FSteps::CandidateCount
			&& Updated.Rows[0].Key == CoverRow.Key
			&& FMath::IsNearlyEqual(Updated.Rows[0].VisibleFraction, FSteps::ExpectedHigh, FSteps::MetricTolerance)
			&& Updated.Rows[1].Key == RidgeRow.Key
			&& FMath::IsNearlyEqual(Updated.Rows[1].VisibleFraction, FSteps::ExpectedLow, FSteps::MetricTolerance)
			&& Host.RetireTile(Tile) == ESpatialStatus::Ready);
}
}
#endif
