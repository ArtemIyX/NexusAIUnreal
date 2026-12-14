#include "Spatial/SpatialCoverGenerator.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialCoverGenerator::ValidateSettings(const FSpatialCoverSettings& Settings) noexcept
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

ESpatialStatus FSpatialCoverGenerator::Prepare(const FSpatialCoverSettings& Settings) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverPrepare);
	if (IsBusy())
	{
		return ESpatialStatus::Capacity;
	}
	const ESpatialStatus Validation = ValidateSettings(Settings);
	if (Validation != ESpatialStatus::Ready)
	{
		return Validation;
	}
	RuntimeSupport::TShared<FSpatialCoverTile> NewTile =
		RuntimeSupport::TryMakeShared<FSpatialCoverTile>(FSpatialCoverTile::FConstructionToken{});
	if (!NewTile)
	{
		return ESpatialStatus::AllocationFailure;
	}
	std::copy(Settings.Materials.begin(), Settings.Materials.end(), Materials.begin());
	Config = Settings;
	Config.Materials = std::span{Materials}.first(Settings.Materials.size());
	NewTile->CellSize = Config.CellSize;
	Candidate = std::move(NewTile);
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialCoverGenerator::Begin(INavQuery& Nav, IPhysicsQuery& Physics, const FSpatialRevision& Revision) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverBegin);
	if (IsBusy())
	{
		return ESpatialStatus::Capacity;
	}
	if (!Candidate || !Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	const ESpatialStatus Status = Nav.AcquireTile(Revision, Navigation);
	if (Status != ESpatialStatus::Ready)
	{
		if (Status == ESpatialStatus::Empty || Status == ESpatialStatus::Pending)
		{
			return Finish(ESpatialStatus::Unavailable);
		}
		return Finish(Status);
	}
	if (!Navigation || Navigation->GetRevision() != Revision)
	{
		return Finish(ESpatialStatus::StaleRevision);
	}
	Candidate->Revision = Revision;
	SampleCount = 0;
	Processed = 0;
	StopReason = ESpatialStatus::Pending;
	const ESpatialStatus SamplesStatus = CollectSamples(Nav);
	if (SamplesStatus != ESpatialStatus::Ready)
	{
		return Finish(SamplesStatus);
	}
	PhysicsProvider = &Physics;
	return ESpatialStatus::Pending;
}

ESpatialStatus FSpatialCoverGenerator::Advance(const FSpatialRevision& Current, FSpatialCoverLease& Out) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverAdvance);
	if (!IsBusy())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (Current != Candidate->Revision)
	{
		Stop(ESpatialStatus::StaleRevision);
	}
	if (Pending.IsValid())
	{
		const ESpatialStatus Status = PollBatch();
		if (Status != ESpatialStatus::Ready)
		{
			return Status;
		}
	}
	if (StopReason != ESpatialStatus::Pending)
	{
		return Finish(StopReason);
	}
	if (Processed == SampleCount)
	{
		return FinishTile(Out);
	}

	BuildBatch();
	if (!std::all_of(Rays.begin(), Rays.begin() + BatchSamples * RaysPerSample, &FSpatialCoverGenerator::IsRayValid))
	{
		return Finish(ESpatialStatus::InvalidInput);
	}
	const FSpatialRayBatch Batch{Candidate->Revision, std::span{Rays}.first(BatchSamples * RaysPerSample)};
	const ESpatialStatus Status = PhysicsProvider->SubmitRays(Batch, Pending);
	if (Status == ESpatialStatus::Capacity)
	{
		return ESpatialStatus::Pending;
	}
	if (Status != ESpatialStatus::Pending)
	{
		return Finish(Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty ? ESpatialStatus::Failed : Status);
	}
	return Pending.IsValid() ? ESpatialStatus::Pending : Finish(ESpatialStatus::Failed);
}

ESpatialStatus FSpatialCoverGenerator::PollBatch() noexcept
{
	const std::size_t Expected = BatchSamples * RaysPerSample;
	const FSpatialPoll Poll = PhysicsProvider->PollRays(Pending, std::span{Hits}.first(Expected));
	if (Poll.Status == ESpatialStatus::Pending)
	{
		return ESpatialStatus::Pending;
	}
	if (Poll.Status == ESpatialStatus::Capacity)
	{
		// The provider still owns this ticket after Capacity.
		Stop(ESpatialStatus::Failed);
		return ESpatialStatus::Pending;
	}
	Pending = {};
	if (StopReason != ESpatialStatus::Pending)
	{
		return Finish(StopReason);
	}
	if (Poll.Status != ESpatialStatus::Ready)
	{
		return Finish(Poll.Status == ESpatialStatus::Empty ? ESpatialStatus::Failed : Poll.Status);
	}
	if (Poll.Count != Expected || !ConsumeBatch())
	{
		return Finish(ESpatialStatus::Failed);
	}
	Processed += BatchSamples;
	return ESpatialStatus::Ready;
}

bool FSpatialCoverGenerator::IsRayValid(const FSpatialRay& Ray) noexcept
{
	return Ray.Start.IsFinite() && Ray.End.IsFinite() && Ray.Start != Ray.End;
}

void FSpatialCoverGenerator::RequestCancel() noexcept
{
	if (IsBusy())
	{
		Stop(ESpatialStatus::Cancelled);
	}
}

void FSpatialCoverGenerator::Stop(ESpatialStatus Reason) noexcept
{
	if (StopReason != ESpatialStatus::Pending)
	{
		return;
	}
	StopReason = Reason;
	if (Pending.IsValid())
	{
		PhysicsProvider->RequestCancel(Pending);
	}
}

ESpatialStatus FSpatialCoverGenerator::Finish(ESpatialStatus Status) noexcept
{
	Candidate.reset();
	Navigation.reset();
	PhysicsProvider = nullptr;
	Pending = {};
	return Status;
}

ESpatialStatus FSpatialCoverGenerator::FinishTile(FSpatialCoverLease& Out) noexcept
{
	MergeDuplicates();
	if (!Candidate->Seal())
	{
		return Finish(ESpatialStatus::InvalidInput);
	}
	const ESpatialStatus Status = Candidate->GetPoints().empty() ? ESpatialStatus::Empty : ESpatialStatus::Ready;
	Out = std::move(Candidate);
	return Finish(Status);
}
}
