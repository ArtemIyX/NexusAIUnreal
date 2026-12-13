#include "Spatial/SpatialCoverWork.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <utility>

namespace Nexus::Spatial
{
namespace
{
std::atomic<std::uint64_t> NextIssuer{1};
std::uint64_t Issue() noexcept
{
	auto Current = NextIssuer.load(std::memory_order_relaxed);
	while (Current != (std::numeric_limits<std::uint64_t>::max)())
	{
		if (NextIssuer.compare_exchange_weak(Current, Current + 1, std::memory_order_relaxed))
		{
			return Current;
		}
	}
	return 0;
}
}
ESpatialStatus FSpatialCoverWork::ValidateSettings(const FSpatialCoverSettings& Settings) noexcept
{
	if (!std::isfinite(Settings.Spacing) || Settings.Spacing <= 0.0 || !std::isfinite(Settings.StandOff) || Settings.StandOff <= 0.0
		|| !std::isfinite(Settings.MergeDistance) || Settings.MergeDistance < 0.0
		|| !std::isfinite(Settings.CellSize) || Settings.CellSize <= 0.0)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Settings.Materials.size() > FSpatialCoverLimits::MaxMaterials)
	{
		return ESpatialStatus::Capacity;
	}
	for (std::size_t Index = 0; Index < Settings.Materials.size(); ++Index)
	{
		const FSpatialCoverMaterial& Entry = Settings.Materials[Index];
		if (Entry.Material == 0)
		{
			return ESpatialStatus::InvalidInput;
		}
		for (std::size_t Earlier = 0; Earlier < Index; ++Earlier)
		{
			if (Settings.Materials[Earlier].Material == Entry.Material)
			{
				return ESpatialStatus::InvalidInput;
			}
		}
	}
	return ESpatialStatus::Ready;
}

FSpatialCoverWork::FSpatialCoverWork(FSpatialCoverWork&& Other) noexcept
{
	*this = std::move(Other);
}
FSpatialCoverWork& FSpatialCoverWork::operator=(FSpatialCoverWork&& Other) noexcept
{
	if (this == &Other)
	{
		return *this;
	}
	Boundaries = std::move(Other.Boundaries);
	Candidate = std::move(Other.Candidate);
	Config = Other.Config;
	Materials = Other.Materials;
	Config.Materials = std::span{Materials}.first(Config.Materials.size());
	Samples = Other.Samples;
	Rays = Other.Rays;
	Hits = Other.Hits;
	CurrentSample = Other.CurrentSample;
	Projection = Other.Projection;
	Issuer = std::exchange(Other.Issuer, 0);
	Generation = std::exchange(Other.Generation, 0);
	Sequence = std::exchange(Other.Sequence, 0);
	BoundaryCount = Other.BoundaryCount;
	EdgeIndex = Other.EdgeIndex;
	EdgeSamples = Other.EdgeSamples;
	SampleOrdinal = Other.SampleOrdinal;
	SampleCount = Other.SampleCount;
	Processed = Other.Processed;
	BatchSamples = Other.BatchSamples;
	Received = Other.Received;
	Offered = std::exchange(Other.Offered, 0);
	Phase = std::exchange(Other.Phase, ESpatialCoverWorkPhase::Idle);
	Status = std::exchange(Other.Status, ESpatialStatus::InvalidInput);
	bPrepared = std::exchange(Other.bPrepared, false);
	Other.Config.Materials = {};
	return *this;
}
ESpatialStatus FSpatialCoverWork::Measure(const FSpatialCoverSettings& Settings, FSpatialCoverWorkPreparation& Out) noexcept
{
	const auto Result = ValidateSettings(Settings);
	if (Result != ESpatialStatus::Ready)
	{
		return Result;
	}
	static_assert(BoundaryCapacity <= RuntimeSupport::FBuffer<FSpatialBoundary>::max_size());
	static_assert(BoundaryCapacity <= ((std::numeric_limits<std::size_t>::max)() - sizeof(FSpatialCoverWork)) / sizeof(FSpatialBoundary));
	Out = {sizeof(FSpatialCoverWork) + BoundaryCapacity * sizeof(FSpatialBoundary), 1};
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialCoverWork::Prepare(const FSpatialCoverSettings& Settings) noexcept
{
	if (IsBusy())
	{
		return ESpatialStatus::Busy;
	}
	FSpatialCoverWorkPreparation Preparation;
	const auto Result = Measure(Settings, Preparation);
	if (Result != ESpatialStatus::Ready)
	{
		return Result;
	}
	RuntimeSupport::FBuffer<FSpatialBoundary> Storage;
	if (!Storage.TryReserve(BoundaryCapacity))
	{
		return ESpatialStatus::AllocationFailure;
	}
	const auto NewIssuer = Issue();
	if (NewIssuer == 0)
	{
		return ESpatialStatus::Capacity;
	}
	std::copy(Settings.Materials.begin(), Settings.Materials.end(), Materials.begin());
	Config = Settings;
	Config.Materials = std::span{Materials}.first(Settings.Materials.size());
	Boundaries = std::move(Storage);
	Issuer = NewIssuer;
	Generation = 0;
	Sequence = 0;
	Phase = ESpatialCoverWorkPhase::Idle;
	Status = ESpatialStatus::Ready;
	bPrepared = true;
	return ESpatialStatus::Ready;
}
std::size_t FSpatialCoverWork::GetPreparedStorageBytes() const noexcept
{
	return sizeof(*this) + Boundaries.capacity() * sizeof(FSpatialBoundary);
}
ESpatialStatus FSpatialCoverWork::Begin(FSpatialCoverPublicationPool& Pool, const FSpatialRevision& Revision,
	std::span<const FSpatialBoundary> Input) noexcept
{
	if (IsBusy())
	{
		return ESpatialStatus::Busy;
	}
	if (!bPrepared || !Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Generation == (std::numeric_limits<std::uint64_t>::max)())
	{
		return ESpatialStatus::Capacity;
	}
	const auto Result = ValidateBoundaries(Input);
	if (Result != ESpatialStatus::Ready)
	{
		return Result;
	}
	RuntimeSupport::TShared<FSpatialCoverTile> Tile;
	const auto Acquired = Pool.Acquire(Tile);
	if (Acquired != ESpatialStatus::Ready)
	{
		return Acquired;
	}
	Start(std::move(Tile), Revision, Input.size());
	return ESpatialStatus::Pending;
}
ESpatialStatus FSpatialCoverWork::BeginUnpooled(RuntimeSupport::TShared<FSpatialCoverTile> Tile,
	const FSpatialRevision& Revision, std::span<const FSpatialBoundary> Input) noexcept
{
	if (IsBusy())
	{
		return ESpatialStatus::Busy;
	}
	if (!bPrepared || !Tile || !Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Generation == (std::numeric_limits<std::uint64_t>::max)())
	{
		return ESpatialStatus::Capacity;
	}
	const auto Result = ValidateBoundaries(Input);
	if (Result != ESpatialStatus::Ready)
	{
		return Result;
	}
	Tile->Reset();
	Start(std::move(Tile), Revision, Input.size());
	return ESpatialStatus::Pending;
}
void FSpatialCoverWork::Start(RuntimeSupport::TShared<FSpatialCoverTile> Tile,
	const FSpatialRevision& Revision, std::size_t Count) noexcept
{
	Candidate = std::move(Tile);
	Candidate->Revision = Revision;
	Candidate->CellSize = Config.CellSize;
	++Generation;
	Sequence = 1;
	BoundaryCount = Count;
	EdgeIndex = 0;
	EdgeSamples = 0;
	SampleOrdinal = 0;
	SampleCount = 0;
	Processed = 0;
	BatchSamples = 0;
	Received = 0;
	Offered = 0;
	Samples = {};
	Rays = {};
	Hits = {};
	Status = ESpatialStatus::Pending;
	NextSample();
}
FSpatialCoverWorkToken FSpatialCoverWork::MakeToken() const noexcept
{
	FSpatialCoverWorkToken Token;
	Token.Issuer = Issuer;
	Token.Generation = Generation;
	Token.Sequence = Sequence;
	return Token;
}
bool FSpatialCoverWork::Matches(FSpatialCoverWorkToken Token, const FSpatialRevision& Revision) const noexcept
{
	return Candidate && Token.IsValid() && Token == MakeToken() && Revision == Candidate->Revision;
}
ESpatialStatus FSpatialCoverWork::GetNextProjection(FSpatialCoverProjectionWork& Out) const noexcept
{
	if (Phase != ESpatialCoverWorkPhase::ProjectBase && Phase != ESpatialCoverWorkPhase::ProjectLeft
		&& Phase != ESpatialCoverWorkPhase::ProjectRight)
	{
		return ESpatialStatus::InvalidInput;
	}
	Out = {MakeToken(), Candidate->Revision, Projection};
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialCoverWork::GetNextRayBatch(std::size_t MaxRays, FSpatialCoverRayWork& Out) noexcept
{
	if (Phase != ESpatialCoverWorkPhase::RayBatch)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (MaxRays == 0 || (Offered != 0 && MaxRays < Offered))
	{
		return ESpatialStatus::Capacity;
	}
	if (Offered == 0)
	{
		if (Received == 0 && !std::all_of(Rays.begin(), Rays.begin() + BatchSamples * RaysPerSample, &IsRayValid))
		{
			return Abort(ESpatialStatus::InvalidInput);
		}
		Offered = std::min(MaxRays, BatchSamples * RaysPerSample - Received);
	}
	Out = {MakeToken(), Candidate->Revision, std::span{Rays}.subspan(Received, Offered)};
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialCoverWork::AcceptRayResults(FSpatialCoverWorkToken Token, const FSpatialRevision& Revision,
	ESpatialStatus Result, std::span<const FSpatialRayHit> Results) noexcept
{
	if (!Matches(Token, Revision))
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Phase != ESpatialCoverWorkPhase::RayBatch || Offered == 0)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Result == ESpatialStatus::Pending || Result == ESpatialStatus::Capacity)
	{
		return ESpatialStatus::Pending;
	}
	if (Result != ESpatialStatus::Ready)
	{
		return Abort(Result == ESpatialStatus::Empty ? ESpatialStatus::Failed : Result);
	}
	if (Results.size() != Offered)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Sequence == (std::numeric_limits<std::uint64_t>::max)())
	{
		return ESpatialStatus::Capacity;
	}
	std::copy(Results.begin(), Results.end(), Hits.begin() + Received);
	Received += Offered;
	Offered = 0;
	++Sequence;
	if (Received == BatchSamples * RaysPerSample)
	{
		if (!ConsumeBatch())
		{
			return Abort(ESpatialStatus::Failed);
		}
		Processed += BatchSamples;
		Received = 0;
		if (Processed == SampleCount)
		{
			Phase = ESpatialCoverWorkPhase::Complete;
		}
		else
		{
			BuildBatch();
		}
	}
	return ESpatialStatus::Ready;
}
bool FSpatialCoverWork::IsRayValid(const FSpatialRay& Ray) noexcept
{
	return Ray.Start.IsFinite() && Ray.End.IsFinite() && Ray.Start != Ray.End;
}
ESpatialStatus FSpatialCoverWork::Finish(const FSpatialRevision& Current, FSpatialCoverLease& Out) noexcept
{
	if (!Candidate)
	{
		return Phase == ESpatialCoverWorkPhase::Terminal ? Status : ESpatialStatus::InvalidInput;
	}
	if (Current != Candidate->Revision)
	{
		return Abort(ESpatialStatus::StaleRevision);
	}
	if (Phase != ESpatialCoverWorkPhase::Complete)
	{
		return ESpatialStatus::Pending;
	}
	MergeDuplicates();
	if (!Candidate->Seal())
	{
		return Abort(ESpatialStatus::InvalidInput);
	}
	Status = Candidate->GetPoints().empty() ? ESpatialStatus::Empty : ESpatialStatus::Ready;
	Out = std::move(Candidate);
	Offered = 0;
	Phase = ESpatialCoverWorkPhase::Terminal;
	return Status;
}
ESpatialStatus FSpatialCoverWork::Abort(ESpatialStatus Reason) noexcept
{
	Candidate.reset();
	Offered = 0;
	Phase = ESpatialCoverWorkPhase::Terminal;
	Status = Reason;
	return Reason;
}
void FSpatialCoverWork::Cancel() noexcept
{
	if (IsBusy())
	{
		(void)Abort(ESpatialStatus::Cancelled);
	}
}
}
