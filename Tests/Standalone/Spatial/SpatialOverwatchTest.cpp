#include "SpatialOverwatchTestScene.h"
#include <algorithm>
#include <array>
#include <cstdio>

namespace Nexus::Spatial::Tests
{
class FSpatialOverwatchTest
{
public:
	using FFixture = FSpatialOverwatchTestScene;
	[[nodiscard]] static bool CheckScoring() noexcept;
	[[nodiscard]] static bool CheckCoincidentSamples() noexcept;
	[[nodiscard]] static bool CheckFallbackAndProjection() noexcept;
	[[nodiscard]] static bool CheckDuplicateProjection() noexcept;
	[[nodiscard]] static bool CheckShortlist() noexcept;
	[[nodiscard]] static bool CheckCostAndTieBreak() noexcept;

private:
	static constexpr std::array<FSpatialObservationSample, 1> SharedView{{FFixture::Samples[2]}};
	[[nodiscard]] static bool HasDisposition(const FSpatialQueryResult& Out, ESpatialQueryDisposition Disposition) noexcept;
};

bool FSpatialOverwatchTest::CheckScoring() noexcept
{
	FFixture Fixture;
	if (!Fixture.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Fixture.Input();
	FSpatialQueryResult Out;
	if (Fixture.Scene.Run(Request, Out) != ESpatialStatus::Ready || Out.Count != 2
		|| Out.Rows[0].Key != FFixture::RidgeKey || Out.Rows[0].VisibleFraction != FFixture::RidgeScore
		|| Out.Rows[1].Key != FFixture::CoverKey || Out.Rows[1].VisibleFraction != FFixture::CoverScore
		|| Out.Rows[0].PathDistance <= Out.Rows[1].PathDistance || Out.Rows[0].PathCost != Out.Rows[0].PathDistance
		|| Out.Rows[0].Eye.Z != Out.Rows[0].Location.Position.Z + Request.Overwatch->Definition.EyeHeight
		|| Out.Stats.Projections != 2 || Out.Stats.RaysSubmitted != 2 * FFixture::Samples.size())
	{
		return false;
	}
	Request.Overwatch->Definition.MinVisibleFraction = FFixture::RidgeScore;
	if (Fixture.Scene.Run(Request, Out) != ESpatialStatus::Ready || Out.Count != 1
		|| Out.Rows[0].Key != FFixture::RidgeKey || Out.Rows[0].VisibleFraction != FFixture::RidgeScore)
	{
		return false;
	}
	Fixture.Scene.Nav.SeparateNorthStrip();
	Request.Overwatch->Definition.MinVisibleFraction = FFixture::CoverScore;
	return Fixture.Scene.Run(Request, Out) == ESpatialStatus::Ready && Out.Count == 1
		&& Out.Rows[0].Key == FFixture::CoverKey && Out.Rows[0].VisibleFraction == FFixture::CoverScore
		&& Out.Stats.RaysSubmitted == FFixture::Samples.size();
}

bool FSpatialOverwatchTest::CheckCoincidentSamples() noexcept
{
	FFixture Fixture;
	if (!Fixture.Build())
	{
		return false;
	}
	const std::span<const FSpatialCoverPoint> Cover = Fixture.Scene.Cover->GetPoints();
	const std::span<const FSpatialCoverPoint>::iterator South = std::ranges::find(Cover, FFixture::FScene::South, &FSpatialCoverPoint::Key);
	if (South == Cover.end())
	{
		return false;
	}
	FSpatialQueryRequest Request = Fixture.Input();
	FSpatialOverwatchRequest& Overwatch = *Request.Overwatch;
	Overwatch.Terrain.reset();
	FSpatialPoint Eye = South->Location.Position;
	Eye.Z += Overwatch.Definition.EyeHeight;
	constexpr double CoincidentWeight = 5.0;
	const FSpatialObservationSample Coincident{Eye, CoincidentWeight};
	const std::array<FSpatialObservationSample, 3> Mixed{Coincident, SharedView[0], FFixture::Samples[1]};
	constexpr double MixedVisibleFraction = 0.75;
	Overwatch.Samples = Mixed;
	Overwatch.Definition.MinVisibleFraction = MixedVisibleFraction;
	constexpr std::size_t ExpectedRays = Mixed.size() - 1;
	Overwatch.Definition.RayLimit = ExpectedRays;
	Request.bCollectDiagnostics = true;
	FSpatialQueryJob Job;
	FSpatialQueryResult Out;
	if (Job.Prepare() != ESpatialStatus::Ready
		|| Job.Begin(Fixture.Scene.Nav, Fixture.Scene.Physics, Request) != ESpatialStatus::Pending
		|| FSpatialQueryTestScene::Complete(Job, Fixture.Scene.Physics, Request.Revision, Out) != ESpatialStatus::Ready
		|| Out.Count != 1 || Out.Rows[0].Key != FFixture::CoverKey || Out.Rows[0].Eye != Eye
		|| Out.Rows[0].VisibleFraction != MixedVisibleFraction || Out.Stats.RaysSubmitted != ExpectedRays
		|| !Out.Diagnostics || Out.Diagnostics->GetCandidates().size() != 1 || Out.Diagnostics->GetRays().size() != ExpectedRays
		|| Out.Diagnostics->GetCandidates().front().CoincidentSampleMask != 0b01)
	{
		return false;
	}
	const std::span<const FSpatialQueryRayDiagnostic> Rays = Out.Diagnostics->GetRays();
	if (Rays[0].SampleIndex != 1 || Rays[0].Ray.End != Mixed[1].Aim || Rays[0].Hit.bIsBlocking
		|| Rays[1].SampleIndex != 2 || Rays[1].Ray.End != Mixed[2].Aim || !Rays[1].Hit.bIsBlocking)
	{
		return false;
	}

	const std::array<FSpatialObservationSample, 2> AllCoincident{Coincident, FSpatialObservationSample{Eye, 1.0}};
	Overwatch.Samples = AllCoincident;
	Overwatch.Definition.MinVisibleFraction = 1.0;
	Overwatch.Definition.RayLimit = 0;
	const std::uint32_t BeforeSubmissions = Fixture.Scene.Physics.GetSubmissionCount();
	return Job.Begin(Fixture.Scene.Nav, Fixture.Scene.Physics, Request) == ESpatialStatus::Pending
		&& FSpatialQueryTestScene::Complete(Job, Fixture.Scene.Physics, Request.Revision, Out, 0) == ESpatialStatus::Ready
		&& Out.Count == 1 && Out.Rows[0].Key == FFixture::CoverKey && Out.Rows[0].Eye == Eye
		&& Out.Rows[0].VisibleFraction == 1.0 && Out.Stats.RaysSubmitted == 0 && Out.Stats.RayPackets == 0
		&& Out.Stats.RayEvaluated == 0 && Fixture.Scene.Physics.GetSubmissionCount() == BeforeSubmissions
		&& Out.Diagnostics && Out.Diagnostics->GetRays().empty() && Out.Diagnostics->GetCandidates().size() == 1
		&& Out.Diagnostics->GetCandidates().front().CoincidentSampleMask == 0b11;
}

bool FSpatialOverwatchTest::HasDisposition(const FSpatialQueryResult& Out, ESpatialQueryDisposition Disposition) noexcept
{
	return Out.Diagnostics && std::ranges::find(Out.Diagnostics->GetCandidates(), Disposition,
		&FSpatialQueryCandidateDiagnostic::Disposition) != Out.Diagnostics->GetCandidates().end();
}

bool FSpatialOverwatchTest::CheckFallbackAndProjection() noexcept
{
	FFixture Fixture;
	if (!Fixture.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Fixture.Input();
	Request.Overwatch->Terrain.reset();
	FSpatialQueryResult Out;
	if (Fixture.Scene.Run(Request, Out) != ESpatialStatus::Ready || Out.Count != 1 || Out.Rows[0].Key != FFixture::CoverKey)
	{
		return false;
	}
	Request.Cover = Fixture.Scene.EmptyCover;
	if (Fixture.Scene.Run(Request, Out) != ESpatialStatus::Empty || Out.Count != 0 || Out.Stats.Projections != 0)
	{
		return false;
	}
	Request.Cover = Fixture.Scene.Cover;
	constexpr FSpatialTerrainGrid Grid{-3.5, 1.0, 1.0, 2.0, 3, 1};
	constexpr std::array<FSpatialTerrainSample, 3> Heights{{{0, true}, {0, true}, {0, false}}};
	if (FSpatialTerrainTile::Build(Request.Revision, Grid, Heights, Request.Overwatch->Terrain) != ESpatialStatus::Ready
		|| Fixture.Scene.Run(Request, Out) != ESpatialStatus::Ready || Out.Count != 1
		|| Out.Rows[0].Key != FFixture::CoverKey || Out.Stats.Projections != 1)
	{
		return false;
	}
	constexpr double HighShoulder = 2.0;
	if (!Fixture.BuildRidge(Request.Overwatch->Terrain, HighShoulder))
	{
		return false;
	}
	Request.Overwatch->Definition.ProjectionDistance = 0.25;
	Request.Overwatch->Definition.Radius = 4.0;
	Request.bCollectDiagnostics = true;
	FSpatialQueryJob Job;
	return Job.Prepare() == ESpatialStatus::Ready
		&& Job.Begin(Fixture.Scene.Nav, Fixture.Scene.Physics, Request) == ESpatialStatus::Pending
		&& FSpatialQueryTestScene::Complete(Job, Fixture.Scene.Physics, Request.Revision, Out) == ESpatialStatus::Ready
		&& HasDisposition(Out, ESpatialQueryDisposition::ProjectionRejected)
		&& std::ranges::find(Out.GetRows(), FFixture::CoverKey, &FSpatialQueryRow::Key) != Out.GetRows().end();
}

bool FSpatialOverwatchTest::CheckDuplicateProjection() noexcept
{
	FFixture Fixture;
	if (!Fixture.Build())
	{
		return false;
	}
	const std::span<const FSpatialCoverPoint> Cover = Fixture.Scene.Cover->GetPoints();
	const std::span<const FSpatialCoverPoint>::iterator North = std::ranges::find(Cover, FFixture::FScene::North, &FSpatialCoverPoint::Key);
	if (North == Cover.end())
	{
		return false;
	}
	FSpatialQueryRequest Request = Fixture.Input();
	Request.Origin = North->Location;
	Request.ExcludedCover = {};
	Request.Overwatch->Definition.Radius = 0.30;
	Request.Overwatch->Samples = SharedView;
	constexpr double CellSize = 0.25;
	constexpr double EastCellCenter = 2.5;
	constexpr double FirstRowCenter = 0.5;
	const FSpatialTerrainGrid Grid{Request.Origin.Position.X - EastCellCenter * CellSize,
		Request.Origin.Position.Y - FirstRowCenter * CellSize, CellSize, 1, 3, 1};
	constexpr std::array<FSpatialTerrainSample, 3> Heights{{{0, true}, {0.5, true}, {0, true}}};
	if (FSpatialTerrainTile::Build(Request.Revision, Grid, Heights, Request.Overwatch->Terrain) != ESpatialStatus::Ready)
	{
		return false;
	}
	FSpatialQueryResult Out;
	return Fixture.Scene.Run(Request, Out) == ESpatialStatus::Ready && Out.Count == 1
		&& Out.Rows[0].Key == FFixture::RidgeKey
		&& Out.Rows[0].Location.Position == North->Location.Position && Out.Rows[0].Location.Polygon == North->Location.Polygon
		&& Out.Stats.Projections == 2 && Out.Stats.RaysSubmitted == 1;
}

bool FSpatialOverwatchTest::CheckShortlist() noexcept
{
	FFixture Fixture;
	if (!Fixture.Build())
	{
		return false;
	}
	constexpr FSpatialTerrainGrid Grid{-2.25, -3.9375, 0.125, 0.5, 5, 64};
	constexpr std::array<double, Grid.Width> CrossSection{0, 0.25, 0.5, 0.25, 0};
	std::array<FSpatialTerrainSample, Grid.Width * Grid.Height> Heights;
	for (std::size_t Index = 0; Index < Heights.size(); ++Index)
	{
		Heights[Index] = {CrossSection[Index % Grid.Width], true};
	}
	FSpatialQueryRequest Request = Fixture.Input();
	Request.ExcludedCover = {};
	Request.Overwatch->Definition.Radius = 8.0;
	Request.Overwatch->Definition.ResultLimit = 3;
	std::array<FSpatialObservationSample, FSpatialOverwatchDefinition::MaxSamples> Samples;
	for (std::size_t Index = 0; Index < Samples.size(); ++Index)
	{
		Samples[Index] = SharedView[0];
		Samples[Index].Aim.X += static_cast<double>(Index);
	}
	Request.Overwatch->Samples = Samples;
	if (FSpatialTerrainTile::Build(Request.Revision, Grid, Heights, Request.Overwatch->Terrain) != ESpatialStatus::Ready)
	{
		return false;
	}
	FSpatialQueryResult Out;
	return Fixture.Scene.Run(Request, Out) == ESpatialStatus::Ready && Out.Count == 3
		&& Out.Stats.Projections == FSpatialOverwatchDefinition::MaxCandidates
		&& Out.Stats.RaysSubmitted == FSpatialOverwatchDefinition::MaxRays
		&& Out.Rows[0].Key == FFixture::CoverKey
		&& Out.Rows[1].Key == FSpatialQueryKey{ESpatialQuerySource::Cover, FFixture::FScene::North}
		&& Out.Rows[2].Key.Source == ESpatialQuerySource::TerrainCrest;
}

bool FSpatialOverwatchTest::CheckCostAndTieBreak() noexcept
{
	FFixture Fixture;
	FFixture Reversed;
	if (!Fixture.Build() || !Reversed.Build(true))
	{
		return false;
	}
	FSpatialQueryRequest Request = Fixture.Input();
	Request.Overwatch->Terrain.reset();
	Request.ExcludedCover = {};
	Request.Overwatch->Samples = SharedView;
	FSpatialQueryResult Out;
	if (Fixture.Scene.Run(Request, Out) != ESpatialStatus::Ready || Out.Count != 2
		|| Out.Rows[0].Key != FFixture::CoverKey || Out.Rows[0].PathCost >= Out.Rows[1].PathCost)
	{
		return false;
	}
	Request.Origin.Position.Y = 0.0;
	if (Fixture.Scene.Run(Request, Out) != ESpatialStatus::Ready || Out.Count != 2)
	{
		return false;
	}
	FSpatialQueryResult Replayed;
	Request.Cover = Reversed.Scene.Cover;
	return Reversed.Scene.Run(Request, Replayed) == ESpatialStatus::Ready && Replayed.Count == 2
		&& Out.Rows[0].PathCost == Out.Rows[1].PathCost && Out.Rows[0].Key.Point == FFixture::FScene::North
		&& Out.Rows[1].Key.Point == FFixture::FScene::South
		&& std::ranges::equal(Out.GetRows(), Replayed.GetRows(), {}, &FSpatialQueryRow::Key, &FSpatialQueryRow::Key);
}
}

int main()
{
	using FTest = Nexus::Spatial::Tests::FSpatialOverwatchTest;
	if (!FTest::CheckScoring())
	{
		std::fputs("Overwatch visibility, reachability, or acceptance threshold failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckCoincidentSamples())
	{
		std::fputs("Overwatch coincident observation weight or ray accounting failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckFallbackAndProjection())
	{
		std::fputs("Overwatch terrain fallback or projection rejection failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckDuplicateProjection())
	{
		std::fputs("Overwatch projection deduplication failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckShortlist())
	{
		std::fputs("Overwatch shortlist fairness or work caps failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckCostAndTieBreak())
	{
		std::fputs("Overwatch deterministic ranking failed.\n", stderr);
		return 1;
	}
	return 0;
}
