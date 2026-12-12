#include "SpatialFakeNav.h"
#include "SpatialFakePhysics.h"
#include "Spatial/SpatialCoverGenerator.h"
#include "Spatial/SpatialCoverPeek.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <cstdio>

namespace Nexus::Spatial::Tests
{
class FSpatialCoverTest
{
public:
	[[nodiscard]] static bool Run() noexcept;

private:
	[[nodiscard]] static ESpatialStatus Complete(FSpatialCoverGenerator& Job, FSpatialFakePhysics& Physics,
		FSpatialCoverLease& Out) noexcept;
	[[nodiscard]] static bool Generate(std::span<const FSpatialBoundary> Edges, FSpatialCoverLease& Out) noexcept;
	[[nodiscard]] static ESpatialStatus RunScene(FSpatialFakeNav& Nav, FSpatialFakePhysics& Physics,
		const FSpatialCoverSettings& Config, FSpatialCoverLease& Out) noexcept;
	[[nodiscard]] static bool CheckProbeEvidence() noexcept;
	[[nodiscard]] static bool CheckPeekMovement() noexcept;
	[[nodiscard]] static bool CheckStrongerDuplicate() noexcept;
	[[nodiscard]] static bool CheckProjection() noexcept;
	[[nodiscard]] static bool CheckGolden(const FSpatialCoverTile& Tile) noexcept;
	[[nodiscard]] static bool CheckFailures(FSpatialCoverLease& Published) noexcept;
	[[nodiscard]] static bool CheckDrain(FSpatialCoverLease& Published, bool bIsStale) noexcept;
	[[nodiscard]] static bool CheckEmpty(FSpatialCoverLease& Published) noexcept;
	[[nodiscard]] static std::uint64_t Hash(std::span<const std::byte> Bytes) noexcept;

	static constexpr FSpatialRevision Initial{{1, 9}, 1, 1, 1};
	static constexpr FSpatialRevision Updated{{1, 9}, 2, 2, 2};
	static constexpr std::array<FSpatialCoverMaterial, 1> Materials{{{3, 200}}};
	static constexpr FSpatialCoverSettings Settings{.Spacing = 1.0, .Materials = Materials};
	static constexpr std::array<FSpatialBoundary, 8> Boundaries
	{{
		{20, 2, {0, -4, 0}, {0, 4, 0}, ESpatialBoundaryKind::Obstacle},
		{18, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::Obstacle},
		{7, 2, {0, 0, 0}, {0, 1, 0}, ESpatialBoundaryKind::Unknown},
		{9, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::Obstacle},
		{10, 2, {0, -0.1, 0}, {0, 0.1, 0}, ESpatialBoundaryKind::Obstacle},
		{5, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::DropOff},
		{6, 3, {8, -1, 0}, {8, 0, 0}, ESpatialBoundaryKind::Obstacle},
		{11, 2, {0, 2, 0}, {0, 3, 0}, ESpatialBoundaryKind::Unknown},
	}};
};

ESpatialStatus FSpatialCoverTest::Complete(FSpatialCoverGenerator& Job, FSpatialFakePhysics& Physics,
	FSpatialCoverLease& Out) noexcept
{
	for (std::size_t Call = 0; Call <= FSpatialCoverLimits::MaxSamples; ++Call)
	{
		const ESpatialStatus Status = Job.Advance(Initial, Out);
		if (Status != ESpatialStatus::Pending)
		{
			return Status;
		}
		Physics.Finish();
	}
	return ESpatialStatus::Failed;
}

bool FSpatialCoverTest::Generate(std::span<const FSpatialBoundary> Edges, FSpatialCoverLease& Out) noexcept
{
	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	return Nav.Publish(Initial, Edges) == ESpatialStatus::Ready && RunScene(Nav, Physics, Settings, Out) == ESpatialStatus::Ready
		&& Out && Physics.GetSubmissionCount() > 1;
}

ESpatialStatus FSpatialCoverTest::RunScene(FSpatialFakeNav& Nav, FSpatialFakePhysics& Physics,
	const FSpatialCoverSettings& Config, FSpatialCoverLease& Out) noexcept
{
	using FCppAllocation = Attention::Tests::FAttentionAllocationProbe;
	using FRuntimeAllocation = RuntimeSupport::FFallibleAllocation;
	FSpatialCoverGenerator Job;
	Physics.Publish(Initial);
	Physics.EnableCoverScene();
	if (Job.Prepare(Config) != ESpatialStatus::Ready)
	{
		return ESpatialStatus::Failed;
	}
	const std::size_t BeforeCpp = FCppAllocation::GetCount();
	const std::size_t BeforeRuntime = FRuntimeAllocation::AllocationAttempts();
	if (Job.Begin(Nav, Physics, Initial) != ESpatialStatus::Pending)
	{
		return ESpatialStatus::Failed;
	}
	const ESpatialStatus Status = Complete(Job, Physics, Out);
	return !Job.IsBusy() && FCppAllocation::GetCount() == BeforeCpp && FRuntimeAllocation::AllocationAttempts() == BeforeRuntime
		? Status : ESpatialStatus::Failed;
}

bool FSpatialCoverTest::CheckGolden(const FSpatialCoverTile& Tile) noexcept
{
	const std::span<const FSpatialCoverPoint> Points = Tile.GetPoints();
	constexpr std::uint16_t LowMask = 0xE007;
	constexpr std::uint16_t HighMask = 0xC007;
	constexpr std::uint64_t ExpectedHash = 0x3ec3b8569ed9ab9aULL;
	if (Tile.GetRevision() != Initial || Points.size() != 2 || Hash(Tile.GetBytes()) != ExpectedHash)
	{
		return false;
	}
	const FSpatialCoverPoint& Low = Points.front();
	const FSpatialCoverPoint& High = Points.back();
	const std::span<const FSpatialCoverIndexEntry> OnWall = Tile.FindObstacle(7);
	const std::span<const FSpatialCoverIndexEntry> ByHigh = Tile.FindCell(High.Location.Position);
	const std::uint8_t LowPeeks = static_cast<std::uint8_t>(ESpatialCoverPeek::Left) | static_cast<std::uint8_t>(ESpatialCoverPeek::Over);
	return Low.Key == FSpatialCoverKey{7, 0} && Low.Height == ESpatialCoverHeight::Crouched
		&& Low.CoveredDirections == LowMask && Low.Peeks == LowPeeks && Low.Material == 0 && Low.Protection == 0
		&& High.Key == FSpatialCoverKey{9, 0} && High.Height == ESpatialCoverHeight::Standing
		&& High.CoveredDirections == HighMask && High.Peeks == static_cast<std::uint8_t>(ESpatialCoverPeek::Right)
		&& High.Protection == 200 && High.Location.Position == FSpatialPoint{-0.35, -0.5, 0}
		&& OnWall.size() == 2 && OnWall[0].Point == 0 && OnWall[1].Point == 1
		&& ByHigh.size() == 1 && ByHigh.front().Point == 1 && Tile.FindObstacle(11).empty();
}

bool FSpatialCoverTest::CheckProbeEvidence() noexcept
{
	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	FSpatialCoverLease Tile;
	Physics.BlockLateralPath();
	Physics.MixStandingMaterial();
	if (Nav.Publish(Initial, Boundaries) != ESpatialStatus::Ready || RunScene(Nav, Physics, Settings, Tile) != ESpatialStatus::Ready
		|| !Tile || Tile->GetPoints().size() != 2)
	{
		return false;
	}
	const FSpatialCoverPoint& Low = Tile->GetPoints().front();
	const FSpatialCoverPoint& High = Tile->GetPoints().back();
	constexpr std::uint16_t OppositeDirection = 1U << 8;
	constexpr std::uint16_t StandingGap = 1U << 3;
	constexpr std::uint8_t Over = static_cast<std::uint8_t>(ESpatialCoverPeek::Over);
	return Low.Peeks == Over && (Low.CoveredDirections & OppositeDirection) == 0
		&& High.Height == ESpatialCoverHeight::Standing && (High.CoveredDirections & StandingGap) == 0
		&& High.Obstacle == 7 && High.Material == 0 && High.Protection == 0;
}

bool FSpatialCoverTest::CheckPeekMovement() noexcept
{
	FSpatialFakeNav Nav;
	FSpatialFakePhysics LowBarrier;
	FSpatialCoverLease Tile;
	const FSpatialBoundary LowEdge[]{ {7, 2, {0, 0, 0}, {0, 1, 0}, ESpatialBoundaryKind::Unknown} };
	constexpr double LowBarrierHeight = 0.3;
	constexpr std::uint8_t Over = static_cast<std::uint8_t>(ESpatialCoverPeek::Over);
	LowBarrier.BlockLateralPath(LowBarrierHeight);
	if (Nav.Publish(Initial, LowEdge) != ESpatialStatus::Ready || RunScene(Nav, LowBarrier, Settings, Tile) != ESpatialStatus::Ready
		|| !Tile || Tile->GetPoints().size() != 1 || Tile->GetPoints().front().Peeks != Over)
	{
		return false;
	}
	FSpatialFakePhysics ClearPath;
	Nav.SeparateNorthStrip();
	return RunScene(Nav, ClearPath, Settings, Tile) == ESpatialStatus::Ready && Tile && Tile->GetPoints().size() == 1
		&& Tile->GetPoints().front().Peeks == Over;
}

bool FSpatialCoverTest::CheckStrongerDuplicate() noexcept
{
	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	FSpatialCoverLease Tile;
	const FSpatialBoundary Adjacent[]
	{
		{10, 2, {0, 0.8, 0}, {0, 1.0, 0}, ESpatialBoundaryKind::Obstacle},
		{20, 2, {0, 0.5, 0}, {0, 0.7, 0}, ESpatialBoundaryKind::Obstacle},
	};
	return Nav.Publish(Initial, Adjacent) == ESpatialStatus::Ready && RunScene(Nav, Physics, Settings, Tile) == ESpatialStatus::Ready
		&& Tile && Tile->GetPoints().size() == 1 && Tile->GetPoints().front().Key == FSpatialCoverKey{20, 0};
}

bool FSpatialCoverTest::CheckProjection() noexcept
{
	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	FSpatialCoverLease Tile;
	FSpatialCoverSettings Config = Settings;
	Config.StandOff = 0.1;
	const FSpatialBoundary Edge[]{ {1, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::Obstacle} };
	if (Nav.Publish(Initial, Edge) != ESpatialStatus::Ready)
	{
		return false;
	}
	Nav.SetProjectionOffset(0.15);
	if (RunScene(Nav, Physics, Config, Tile) != ESpatialStatus::Empty || !Tile || !Tile->GetPoints().empty())
	{
		return false;
	}
	Nav.SetProjectionOffset(-1.0);
	return RunScene(Nav, Physics, Config, Tile) == ESpatialStatus::Empty && Tile && Tile->GetPoints().empty()
		&& Physics.GetSubmissionCount() == 0;
}

bool FSpatialCoverTest::CheckFailures(FSpatialCoverLease& Published) noexcept
{
	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	FSpatialCoverGenerator Job;
	const FSpatialCoverTile* Previous = Published.get();
	const FSpatialBoundary Oversize[]{ {1, 2, {0, 0, 0}, {0, 300, 0}, ESpatialBoundaryKind::Obstacle} };
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		if (Job.Prepare(Settings) != ESpatialStatus::AllocationFailure || Published.get() != Previous)
		{
			return false;
		}
	}
	Physics.Publish(Initial);
	if (Nav.Publish(Initial, Oversize) != ESpatialStatus::Ready || Job.Prepare(Settings) != ESpatialStatus::Ready
		|| Job.Begin(Nav, Physics, Initial) != ESpatialStatus::Capacity || Job.IsBusy() || Published.get() != Previous)
	{
		return false;
	}
	if (Nav.Publish(Initial, Boundaries) != ESpatialStatus::Ready || Job.Prepare(Settings) != ESpatialStatus::Ready
		|| Job.Begin(Nav, Physics, Initial) != ESpatialStatus::Pending)
	{
		return false;
	}
	Physics.InjectInvalidHit();
	return Complete(Job, Physics, Published) == ESpatialStatus::Failed && Published.get() == Previous
		&& !Job.IsBusy() && !Physics.GetRetainedRevision().IsValid();
}

bool FSpatialCoverTest::CheckDrain(FSpatialCoverLease& Published, bool bIsStale) noexcept
{
	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	FSpatialCoverGenerator Job;
	const FSpatialCoverTile* Previous = Published.get();
	Physics.Publish(Initial);
	if (Nav.Publish(Initial, Boundaries) != ESpatialStatus::Ready || Job.Prepare(Settings) != ESpatialStatus::Ready
		|| Job.Begin(Nav, Physics, Initial) != ESpatialStatus::Pending
		|| Job.Advance(Initial, Published) != ESpatialStatus::Pending)
	{
		return false;
	}
	if (bIsStale)
	{
		Physics.Publish(Updated);
	}
	else
	{
		Job.RequestCancel();
		Job.RequestCancel();
	}
	const FSpatialRevision& Current = bIsStale ? Updated : Initial;
	if (Job.Advance(Current, Published) != ESpatialStatus::Pending || !Job.IsBusy() || Published.get() != Previous
		|| Physics.GetRetainedRevision() != Initial || Job.Prepare(Settings) != ESpatialStatus::Capacity)
	{
		return false;
	}
	Physics.Finish();
	const ESpatialStatus Expected = bIsStale ? ESpatialStatus::StaleRevision : ESpatialStatus::Cancelled;
	return Job.Advance(Current, Published) == Expected && Published.get() == Previous
		&& !Job.IsBusy() && !Physics.GetRetainedRevision().IsValid();
}

bool FSpatialCoverTest::CheckEmpty(FSpatialCoverLease& Published) noexcept
{
	FSpatialFakeNav Nav;
	FSpatialFakePhysics Physics;
	FSpatialCoverGenerator Job;
	const FSpatialBoundary DropOff[]{ {5, 2, {0, -1, 0}, {0, 0, 0}, ESpatialBoundaryKind::DropOff} };
	return Nav.Publish(Initial, DropOff) == ESpatialStatus::Ready && Job.Prepare(Settings) == ESpatialStatus::Ready
		&& Job.Begin(Nav, Physics, Initial) == ESpatialStatus::Pending && Job.Advance(Initial, Published) == ESpatialStatus::Empty
		&& Published && Published->GetPoints().empty() && !Published->GetBytes().empty()
		&& Physics.GetSubmissionCount() == 0;
}

std::uint64_t FSpatialCoverTest::Hash(std::span<const std::byte> Bytes) noexcept
{
	constexpr std::uint64_t FnvOffset = 14695981039346656037ULL;
	constexpr std::uint64_t FnvPrime = 1099511628211ULL;
	std::uint64_t Value = FnvOffset;
	for (std::byte Byte : Bytes)
	{
		Value = (Value ^ std::to_integer<std::uint8_t>(Byte)) * FnvPrime;
	}
	return Value;
}

bool FSpatialCoverTest::Run() noexcept
{
	std::array<FSpatialBoundary, Boundaries.size()> Reversed = Boundaries;
	std::reverse(Reversed.begin(), Reversed.end());
	FSpatialCoverLease First;
	FSpatialCoverLease Second;
	if (!Attention::Tests::FAttentionAllocationProbe::Calibrate() || !Generate(Boundaries, First) || !Generate(Reversed, Second))
	{
		std::fputs("Cover generation or allocation check failed\n", stderr);
		return false;
	}
	if (!CheckGolden(*First) || !std::equal(First->GetBytes().begin(), First->GetBytes().end(),
			Second->GetBytes().begin(), Second->GetBytes().end()))
	{
		std::fprintf(stderr, "Cover golden mismatch (count=%zu hash=%llx)\n", First->GetPoints().size(),
			static_cast<unsigned long long>(Hash(First->GetBytes())));
		return false;
	}
	return CheckProbeEvidence() && CheckPeekMovement() && CheckStrongerDuplicate() && CheckProjection()
		&& CheckFailures(First) && CheckDrain(First, false) && CheckDrain(First, true) && CheckEmpty(First);
}
}

int main()
{
	if (Nexus::Spatial::Tests::FSpatialCoverTest::Run())
	{
		return 0;
	}
	std::fputs("Spatial cover contract failed\n", stderr);
	return 1;
}
