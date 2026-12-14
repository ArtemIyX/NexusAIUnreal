#include "Hearing/Hearing.h"

#include "HearingPrepared.h"
#include "HearingPropagation.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/HearingCategoryRef.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"

#include <limits>
#include <utility>

namespace Nexus::Hearing
{
FHearing::FHearing() noexcept = default;
FHearing::~FHearing() = default;

EHearingStatus FHearing::Initialize(const FHearingConfig& Config, const std::span<const FHearingCategory> Categories) noexcept
{
	FHearingPreparation Measurement;
	if (Generation == (std::numeric_limits<FHearingGeneration>::max)() ||
		MeasurePreparation(Config, Categories, Measurement) != EHearingStatus::Ok)
	{
		return EHearingStatus::InvalidConfig;
	}
	RuntimeSupport::TUnique<FHearingPrepared> Candidate = RuntimeSupport::TryMakeUnique<FHearingPrepared>();
	if (!Candidate)
	{
		return EHearingStatus::AllocationFailure;
	}
	const EHearingStatus Status = Candidate->Prepare(Config, Categories);
	if (Status != EHearingStatus::Ok)
	{
		return Status;
	}
	Prepared = std::move(Candidate);
	++Generation;
	NEXUS_CHECKF(Generation != 0, "A prepared hearing state must have a valid generation");
	return EHearingStatus::Ok;
}

EHearingStatus FHearing::MeasurePreparation(const FHearingConfig& Config, std::span<const FHearingCategory> Categories,
											FHearingPreparation& Out) noexcept
{
	if (!FHearingPrepared::IsValidConfig(Config, Categories.size()) ||
		Categories.size() > RuntimeSupport::FBuffer<FHearingCategory>::max_size())
	{
		return EHearingStatus::InvalidConfig;
	}
	for (std::size_t Index = 0; Index < Categories.size(); ++Index)
	{
		if (!FHearingPrepared::IsValidCategory(Categories[Index], Config))
		{
			return EHearingStatus::InvalidConfig;
		}
		for (std::size_t Earlier = 0; Earlier < Index; ++Earlier)
		{
			if (Categories[Earlier].Id == Categories[Index].Id)
			{
				return EHearingStatus::InvalidConfig;
			}
		}
	}
	const std::size_t Base = sizeof(FHearing) + sizeof(FHearingPrepared);
	if (Categories.size() > (SIZE_MAX - Base) / sizeof(FHearingCategory))
	{
		return EHearingStatus::InvalidConfig;
	}
	FHearingPreparation Candidate;
	Candidate.RetainedBytes = Base + Categories.size() * sizeof(FHearingCategory);
	Candidate.PeakBytes = Candidate.RetainedBytes;
	Candidate.AllocationCount = Categories.empty() ? 1 : 2;
	Out = Candidate;
	return EHearingStatus::Ok;
}
std::size_t FHearing::GetPreparedStorageBytes() const noexcept
{
	return sizeof(FHearing) + (Prepared ? sizeof(FHearingPrepared) + Prepared->GetCategories().size() * sizeof(FHearingCategory) : 0);
}

double FHearing::GetCoordinateLimitM() const noexcept
{
	return Prepared ? Prepared->GetConfig().MaxAbsCoordinateM : 0.0;
}

EHearingStatus FHearing::ResolveCategory(const FHearingCategoryId Id, FHearingCategoryRef& OutCategory) const noexcept
{
	OutCategory = {};
	if (!Prepared)
	{
		return EHearingStatus::Uninitialized;
	}
	if (Id == 0)
	{
		return EHearingStatus::InvalidInput;
	}
	const FHearingCount Index = Prepared->FindCategory(Id);
	const std::span<const FHearingCategory> Categories = Prepared->GetCategories();
	if (Index == Categories.size())
	{
		return EHearingStatus::UnknownCategory;
	}
	OutCategory.Owner = this;
	OutCategory.Generation = Generation;
	OutCategory.Index = Index;
	OutCategory.MaxRangeM = Categories[Index].MaxRangeM;
	return EHearingStatus::Ok;
}

EHearingStatus FHearing::ValidateReference(const FHearingCategoryRef& Category, const FHearingCategoryId Id) const noexcept
{
	if (!Prepared)
	{
		return EHearingStatus::Uninitialized;
	}
	if (Category.Owner != this || Category.Generation != Generation || Category.Index >= Prepared->GetCategories().size())
	{
		return EHearingStatus::StaleCategory;
	}
	return Prepared->GetCategories()[Category.Index].Id == Id ? EHearingStatus::Ok : EHearingStatus::InvalidInput;
}

EHearingStatus FHearing::CheckRange(const FHearingCategoryRef& Category, const FHearingSound& Sound,
									const FHearingPosition& Listener) const noexcept
{
	const EHearingStatus Status = ValidateReference(Category, Sound.Category);
	return Status == EHearingStatus::Ok
			   ? FHearingPropagation::CheckRange(Prepared->GetConfig(), Prepared->GetCategories()[Category.Index], Sound, Listener)
			   : Status;
}

FHearingPropagationResult FHearing::EvaluateResolvedPair(const FHearingCategoryRef& Category, const FHearingPair& Pair) const noexcept
{
	const EHearingStatus Status = ValidateReference(Category, Pair.Sound.Category);
	return Status == EHearingStatus::Ok
			   ? FHearingPropagation::Evaluate(Prepared->GetConfig(), Prepared->GetCategories()[Category.Index], Pair)
			   : FHearingPropagationResult{Status};
}

FHearingPropagationResult FHearing::EvaluatePair(const FHearingPair& Pair) const noexcept
{
	FHearingCategoryRef Category;
	const EHearingStatus Status = ResolveCategory(Pair.Sound.Category, Category);
	return Status == EHearingStatus::Ok ? EvaluateResolvedPair(Category, Pair) : FHearingPropagationResult{Status};
}
} // namespace Nexus::Hearing
