#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
#include "SpatialNativeFactoryLookup.h"
#include "SpatialNativeOverwatchFixture.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/NexusSpatialQueryPreview.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "Spatial/SpatialQueryServiceStats.h"
#include "Spatial/SpatialUnrealCoordinates.h"
#include "Components/BoxComponent.h"
#include "CoreGlobals.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

namespace Nexus::Spatial::Tests
{
using namespace Nexus::Spatial::Editor;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeOverwatchPreviewTest, "NexusAI.Spatial.Native.OverwatchPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FSpatialNativeOverwatchPreviewRun final : public IAutomationLatentCommand
{
public:
	explicit FSpatialNativeOverwatchPreviewRun(FAutomationTestBase& InTest) : Test(InTest) {}
	bool Update() override;

private:
	enum class EPhase : uint8
	{
		Start,
		Tile,
		Cover,
		FiringPosition,
		Overwatch,
		Direct,
		Threshold,
		Cancel,
		Retire
	};

	using FFixture = FSpatialNativeOverwatchFixture;
	static constexpr int32 TickLimit = 160;

	[[nodiscard]] static FVector ToCentimeters(const FSpatialPoint& Point);
	[[nodiscard]] static bool Matches(const FSpatialQueryResult& Preview, const FSpatialQueryResult& Direct);
	[[nodiscard]] bool Start();
	[[nodiscard]] bool AddObservationBlocker();
	[[nodiscard]] bool StartCover();
	[[nodiscard]] bool StartFiringPosition();
	[[nodiscard]] bool StartOverwatch();
	[[nodiscard]] bool CheckAndSubmitDirect();
	[[nodiscard]] bool StartStrictThreshold();
	[[nodiscard]] bool CheckThresholdLabel();
	[[nodiscard]] bool StartCancellation();
	[[nodiscard]] bool DestroyPendingMarker();
	[[nodiscard]] bool CheckRetired();
	[[nodiscard]] bool StepPhase();
	void RecordResult(const TCHAR* Mode, const FSpatialQueryResult& Result);
	void SetPhase(EPhase Next);

	FAutomationTestBase& Test;
	FSpatialNativeWorld World;
	ANexusSpatialQueryPreview* Marker = nullptr;
	TStrongObjectPtr<UNexusSpatialQuery> Asset;
	FSpatialEditorPreviewTileLease Pin;
	FSpatialRevision Revision;
	FSpatialWorldQueryTicket DirectTicket;
	FSpatialQueryResult OverwatchResult;
	uint64 LastTickedFrame = MAX_uint64;
	uint64 PhaseStarted = 0;
	int32 PhaseTicks = 0;
	EPhase Phase = EPhase::Start;
};

bool FSpatialNativeOverwatchPreviewTest::RunTest(const FString&)
{
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>()
		|| !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable both Unreal companions to run the overwatch preview fixture."));
		return true;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FSpatialNativeOverwatchPreviewRun(*this));
	return true;
}

FVector FSpatialNativeOverwatchPreviewRun::ToCentimeters(const FSpatialPoint& Point)
{
	return FSpatialUnrealCoordinates::CentimetersPerMetre * FVector(Point.X, Point.Y, Point.Z);
}

bool FSpatialNativeOverwatchPreviewRun::Matches(const FSpatialQueryResult& Preview, const FSpatialQueryResult& Direct)
{
	if (Preview.Revision != Direct.Revision || Preview.TerrainRevision != Direct.TerrainRevision
		|| Preview.ExposureRevision != Direct.ExposureRevision || Preview.Count != Direct.Count)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Preview.Count; ++Index)
	{
		const FSpatialQueryRow& A = Preview.Rows[Index];
		const FSpatialQueryRow& B = Direct.Rows[Index];
		if (A.Key != B.Key || A.Location.Polygon != B.Location.Polygon || A.Location.Position != B.Location.Position
			|| A.Eye != B.Eye || A.VisibleFraction != B.VisibleFraction || A.Score != B.Score
			|| A.PathCost != B.PathCost || A.PathDistance != B.PathDistance || A.PathExposure != B.PathExposure
			|| A.PathExposureCoverage != B.PathExposureCoverage)
		{
			return false;
		}
	}
	return true;
}

bool FSpatialNativeOverwatchPreviewRun::AddObservationBlocker()
{
	AActor* Blocker = World.GetWorld()->SpawnActor<AActor>();
	if (!Blocker)
	{
		return false;
	}
	UBoxComponent* Box = NewObject<UBoxComponent>(Blocker);
	if (!Box)
	{
		return false;
	}
	Blocker->SetRootComponent(Box);
	Box->SetCanEverAffectNavigation(false);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	constexpr double HalfExtentCm = 25.0;
	constexpr double AdvanceCm = 30.0;
	Box->InitBoxExtent(FVector(HalfExtentCm));
	Box->SetWorldLocation(ToCentimeters(FFixture::Samples[0].Aim) - FVector(AdvanceCm, 0.0, 0.0));
	Blocker->AddInstanceComponent(Box);
	Box->RegisterComponent();
	return Box->IsRegistered();
}

bool FSpatialNativeOverwatchPreviewRun::Start()
{
	FIntPoint XY;
	if (!Test.TestTrue(TEXT("Create an editor world with the procedural ridge, wall and a visibility-only occluder"),
		World.StartOverwatch(EWorldType::Editor) && World.FindWallTile(XY) && AddObservationBlocker()))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	const FSpatialTileKey Key{1, World.GetTileId(XY)};
	if (!Test.TestTrue(TEXT("Pin the native tile across all three preview queries"),
		Host.AcquireEditorPreviewTile(Key, Pin) == ESpatialStatus::Ready))
	{
		return false;
	}
	Revision = {Key, Pin.Tile.Generation, 1, 1};
	FSpatialTerrainLease Terrain;
	if (!Test.TestTrue(TEXT("Publish the procedural terrain under the exact preview revision"),
		Host.RequestTile(Pin.Tile, Revision) == ESpatialStatus::Pending
			&& FFixture::BuildTerrain(Revision, Terrain) == ESpatialStatus::Ready
			&& Host.PublishTerrain(Pin.Tile, Terrain) == ESpatialStatus::Ready))
	{
		return false;
	}
	const FVector CoverOrigin(-120.0, 110.0, 30.0);
	Marker = World.GetWorld()->SpawnActor<ANexusSpatialQueryPreview>(CoverOrigin, FRotator::ZeroRotator);
	Asset.Reset(NewObject<UNexusSpatialQuery>());
	if (!Test.TestTrue(TEXT("Create the preview marker and a v1 query asset"), IsValid(Marker) && Asset.IsValid()))
	{
		return false;
	}
	Asset->QueryId = 612;
	Asset->Radius = 2.0;
	Asset->ResultLimit = 1;
	Asset->PathWeight = 0.75;
	Marker->Query = Asset.Get();
	SetPhase(EPhase::Tile);
	return true;
}

bool FSpatialNativeOverwatchPreviewRun::StartCover()
{
	Marker->RunPreview();
	SetPhase(EPhase::Cover);
	return Test.TestTrue(TEXT("Start Cover preview on the procedural tile"), Marker->IsRunningPreview());
}

bool FSpatialNativeOverwatchPreviewRun::StartFiringPosition()
{
	const FSpatialQueryResult& Result = Marker->GetPreview().GetResult();
	if (!Test.TestTrue(TEXT("Cover returns the wall candidate on the shared revision"),
		Result.Revision == Revision && Result.Count == 1 && Result.Rows[0].Key.Source == ESpatialQuerySource::Cover))
	{
		Test.AddInfo(Marker->PreviewStatus);
		return false;
	}
	RecordResult(TEXT("Cover"), Result);
	Asset->Kind = ENexusSpatialQueryKind::FindFiringPosition;
	Marker->RunPreview();
	SetPhase(EPhase::FiringPosition);
	return Test.TestTrue(TEXT("Start Firing Position on the same tile"), Marker->IsRunningPreview());
}

bool FSpatialNativeOverwatchPreviewRun::StartOverwatch()
{
	const FSpatialQueryResult& Result = Marker->GetPreview().GetResult();
	if (!Test.TestTrue(TEXT("Firing Position returns an elevated pose on the shared revision"),
		Result.Revision == Revision && Result.Count == 1 && Result.Rows[0].Pose != ESpatialQueryPose::Crouch))
	{
		Test.AddInfo(Marker->PreviewStatus);
		return false;
	}
	RecordResult(TEXT("Firing Position"), Result);
	const FVector Origin = ToCentimeters(FFixture::Origin);
	if (!Test.TestTrue(TEXT("Place the overwatch marker at the shared runtime origin"), Marker->SetActorLocation(Origin)))
	{
		return false;
	}
	Marker->Mode = ESpatialPreviewMode::Overwatch;
	Marker->ObservationSamples.Reset();
	for (const FSpatialObservationSample& Sample : FFixture::Samples)
	{
		FSpatialPreviewObservationSample& PreviewSample = Marker->ObservationSamples.AddDefaulted_GetRef();
		PreviewSample.Offset = ToCentimeters(Sample.Aim) - Origin;
		PreviewSample.Weight = Sample.Weight;
	}
	Marker->RunPreview();
	SetPhase(EPhase::Overwatch);
	return Test.TestTrue(TEXT("Start typed Overwatch preview with the same terrain and path context"), Marker->IsRunningPreview());
}

bool FSpatialNativeOverwatchPreviewRun::CheckAndSubmitDirect()
{
	const FSpatialEditorPreviewSession& Preview = Marker->GetPreview();
	OverwatchResult = Preview.GetResult();
	if (!Test.TestTrue(TEXT("Overwatch publishes observable and reachable rows from the shared revision"),
		Preview.IsPublishedOverwatch() && OverwatchResult.Revision == Revision && OverwatchResult.TerrainRevision == Revision
			&& OverwatchResult.Count > 0 && OverwatchResult.Diagnostics && OverwatchResult.Stats.RaysSubmitted > 0))
	{
		Test.AddInfo(Marker->PreviewStatus);
		return false;
	}
	bool bSawClear = false;
	bool bSawBlocked = false;
	bool bSawEye = false;
	bool bSawMetrics = false;
	std::size_t SamplesDrawn = 0;
	for (const FSpatialPreviewDrawRecord& Record : Preview.GetDrawRecords())
	{
		bSawClear |= Record.Kind == ESpatialPreviewDrawKind::ClearRay;
		bSawBlocked |= Record.Kind == ESpatialPreviewDrawKind::BlockedRay;
		bSawEye |= Record.Kind == ESpatialPreviewDrawKind::Pose && Record.Start != Record.End;
		SamplesDrawn += Record.Kind == ESpatialPreviewDrawKind::Target ? 1 : 0;
	}
	for (const FSpatialPreviewLabel& Label : Preview.GetLabels())
	{
		bSawMetrics |= Label.Text.Contains(TEXT("Visible")) && Label.Text.Contains(TEXT("Path cost"));
	}
	Test.TestTrue(TEXT("Preview draws captured targets, eye points, clear and blocked samples, and selected metrics"),
		bSawClear && bSawBlocked && bSawEye && bSawMetrics && SamplesDrawn == FFixture::Samples.size());
	Test.TestTrue(TEXT("Preview reports navigation, terrain and exposure sources"),
		Marker->PreviewStatus.Contains(TEXT("Nav")) && Marker->PreviewStatus.Contains(TEXT("Terrain"))
			&& Marker->PreviewStatus.Contains(TEXT("Exposure static")));
	RecordResult(TEXT("Overwatch"), OverwatchResult);

	FSpatialWorldQueryRequest Request;
	Request.Tile = Pin.Tile;
	Request.Revision = Revision;
	Request.Origin = FFixture::Origin;
	Request.Requester = 91;
	Request.Sequence = 1;
	Request.Overwatch.emplace();
	Request.Overwatch->Definition.Id = OverwatchResult.DefinitionId;
	Request.Overwatch->Definition.Radius = Marker->OverwatchRadius;
	Request.Overwatch->Definition.EyeHeight = Marker->OverwatchEyeHeight;
	Request.Overwatch->Definition.MinVisibleFraction = Marker->MinVisibleFraction;
	Request.Overwatch->Samples = FFixture::Samples;
	SetPhase(EPhase::Direct);
	return Test.TestTrue(TEXT("Submit Overwatch through the runtime host on the same tile and samples"),
		World.GetHost()->SubmitQuery(Request, DirectTicket) == ESpatialStatus::Pending);
}

bool FSpatialNativeOverwatchPreviewRun::StartStrictThreshold()
{
	constexpr double FullVisibility = 1.0;
	Marker->MinVisibleFraction = FullVisibility;
	Marker->RunPreview();
	SetPhase(EPhase::Threshold);
	return Test.TestTrue(TEXT("Start preview requiring every observation sample to be clear"),
		Marker->GetPreview().IsPending());
}

bool FSpatialNativeOverwatchPreviewRun::CheckThresholdLabel()
{
	const FSpatialEditorPreviewSession& Preview = Marker->GetPreview();
	std::size_t ThresholdLabels = 0;
	for (const FSpatialPreviewLabel& Label : Preview.GetLabels())
	{
		if (Label.Record.Disposition == ESpatialQueryDisposition::BelowVisibility
			&& Label.Text == TEXT("Insufficient sample visibility") && Marker->MinVisibleFraction > Label.Record.Score)
		{
			++ThresholdLabels;
		}
	}
	const FSpatialQueryResult& Result = Preview.GetResult();
	return Test.TestTrue(TEXT("Preview draws one below-threshold label for candidates with blocked samples"),
		Preview.IsPublishedOverwatch() && Result.Revision == Revision && Result.Diagnostics
			&& Result.Diagnostics.get() != OverwatchResult.Diagnostics.get() && ThresholdLabels == 1);
}

bool FSpatialNativeOverwatchPreviewRun::StartCancellation()
{
	Marker->RunPreview();
	SetPhase(EPhase::Cancel);
	return Test.TestTrue(TEXT("Submit a second preview before exercising marker removal"), Marker->GetPreview().IsPending());
}

bool FSpatialNativeOverwatchPreviewRun::DestroyPendingMarker()
{
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	if (!Test.TestTrue(TEXT("Release the fixture holder while the marker still owns its holder"),
		Marker->GetPreview().IsPending() && Host.ReleaseEditorPreviewTile(Pin) == ESpatialStatus::Ready))
	{
		return false;
	}
	if (!Test.TestTrue(TEXT("Remove the marker while its visibility work is pending"), Marker->Destroy()))
	{
		return false;
	}
	Marker = nullptr;
	SetPhase(EPhase::Retire);
	return true;
}

bool FSpatialNativeOverwatchPreviewRun::CheckRetired()
{
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	FSpatialEditorPreviewTileLease Reopened;
	const ESpatialStatus Status = Host.AcquireEditorPreviewTile(Revision.Key, Reopened);
	if (Status == ESpatialStatus::Capacity)
	{
		return false;
	}
	FSpatialTileObservation Observation;
	Test.TestTrue(TEXT("Abandoned work drains and the final preview holder releases the old tile"),
		Status == ESpatialStatus::Ready && Reopened.Tile.Generation != Pin.Tile.Generation
			&& Host.ObserveTile(Pin.Tile, Observation) == ESpatialStatus::StaleRevision);
	if (Status == ESpatialStatus::Ready)
	{
		Test.TestTrue(TEXT("Release the replacement inspection holder"), Host.ReleaseEditorPreviewTile(Reopened) == ESpatialStatus::Ready);
	}
	return true;
}

void FSpatialNativeOverwatchPreviewRun::RecordResult(const TCHAR* Mode, const FSpatialQueryResult& Result)
{
	const FSpatialQueryRow& Winner = Result.Rows[0];
	const double ElapsedMs = FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - PhaseStarted);
	Test.AddInfo(FString::Printf(
		TEXT("%s preview | winner %u/%llu/%u at (%.3f, %.3f, %.3f) | score %.3f visible %.3f path %.3f | %llu candidates, %llu nav batches, %llu rays | %.3f ms over %d viewport ticks"),
		Mode, static_cast<unsigned>(Winner.Key.Source), static_cast<uint64>(Winner.Key.Point.Edge),
		static_cast<unsigned>(Winner.Key.Point.Sample), Winner.Location.Position.X, Winner.Location.Position.Y, Winner.Location.Position.Z,
		Winner.Score, Winner.VisibleFraction, Winner.PathCost, static_cast<uint64>(Result.Stats.Generated),
		static_cast<uint64>(Result.Stats.NavSearches), static_cast<uint64>(Result.Stats.RaysSubmitted), ElapsedMs, PhaseTicks));
}

void FSpatialNativeOverwatchPreviewRun::SetPhase(EPhase Next)
{
	Phase = Next;
	PhaseTicks = 0;
	PhaseStarted = FPlatformTime::Cycles64();
}

bool FSpatialNativeOverwatchPreviewRun::StepPhase()
{
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	switch (Phase)
	{
	case EPhase::Tile:
	{
		FSpatialTileObservation Observation;
		if (!Test.TestTrue(TEXT("Observe the pinned procedural tile"), Host.ObserveTile(Pin.Tile, Observation) == ESpatialStatus::Ready))
		{
			return true;
		}
		if (Observation.Status == ESpatialStatus::Pending)
		{
			return false;
		}
		return !(Test.TestTrue(TEXT("Procedural tile provides current cover"), Observation.Status == ESpatialStatus::Ready
			&& Observation.Active && Observation.Active->GetRevision() == Revision) && StartCover());
	}
	case EPhase::Cover:
		return !Marker->IsRunningPreview() && !StartFiringPosition();
	case EPhase::FiringPosition:
		return !Marker->IsRunningPreview() && !StartOverwatch();
	case EPhase::Overwatch:
		return !Marker->IsRunningPreview() && !CheckAndSubmitDirect();
	case EPhase::Direct:
	{
		FSpatialQueryResult Direct;
		const ESpatialStatus Status = Host.PollQuery(DirectTicket, Direct);
		if (Status == ESpatialStatus::Pending)
		{
			return false;
		}
		return !(Test.TestTrue(TEXT("Runtime and preview match keys, ranks, visibility, eye and path metrics"),
			Status == ESpatialStatus::Ready && !Direct.Diagnostics && Matches(OverwatchResult, Direct)) && StartStrictThreshold());
	}
	case EPhase::Threshold:
		return !Marker->IsRunningPreview() && !(CheckThresholdLabel() && StartCancellation());
	case EPhase::Cancel:
	{
		FSpatialQueryServiceStats Stats;
		if (!Test.TestTrue(TEXT("Read query progress before removing a pending marker"), Host.GetQueryTickStats(Stats) == ESpatialStatus::Ready
			&& Marker->GetPreview().IsPending()))
		{
			return true;
		}
		return Stats.RaysDispatched > 0 && !DestroyPendingMarker();
	}
	case EPhase::Retire:
		return CheckRetired();
	default:
		return true;
	}
}

bool FSpatialNativeOverwatchPreviewRun::Update()
{
	if (LastTickedFrame == GFrameCounter)
	{
		return false;
	}
	LastTickedFrame = GFrameCounter;
	if (Phase == EPhase::Start)
	{
		return !Start();
	}
	if (Phase != EPhase::Retire && !IsValid(Marker))
	{
		Test.AddError(TEXT("Overwatch fixture lost its marker before removal."));
		return true;
	}
	World.Step();
	++PhaseTicks;
	if (StepPhase())
	{
		return true;
	}
	if (PhaseTicks >= TickLimit)
	{
		const TCHAR* Status = IsValid(Marker) ? *Marker->PreviewStatus : TEXT("marker removed");
		Test.AddError(FString::Printf(TEXT("Overwatch preview timed out in phase %u. Status %s."),
			static_cast<unsigned>(Phase), Status));
		return true;
	}
	return false;
}
}
#endif
