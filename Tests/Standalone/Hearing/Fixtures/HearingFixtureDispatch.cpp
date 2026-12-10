#include "HearingFixtureHost.h"

#include "HearingListenerSnapshot.h"
#include "HearingTerrainGrid.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Hearing.h"

namespace Nexus::Hearing::Tests
{
void FHearingFixtureHost::MeasureResult(
	const FHearingPropagationResult& Result, FHearingEvaluationStats& Stats) noexcept
{
	++Stats.Evaluated;
	if (Result.Status == EHearingStatus::Ok)
	{
		++Stats.Produced;
	}
	else if (Result.Status == EHearingStatus::MissingTerrain)
	{
		++Stats.Missing;
	}
	else
	{
		++Stats.Invalid;
	}
	if (Result.TerrainUse == EHearingTerrainUse::CertifiedClear)
	{
		++Stats.Certified;
	}
	if (Result.TerrainUse == EHearingTerrainUse::HorizonBlocked)
	{
		++Stats.Blocked;
	}
	if (Result.TerrainUse == EHearingTerrainUse::MissingFallback
		|| Result.TerrainUse == EHearingTerrainUse::ProvisionalFallback)
	{
		++Stats.Fallback;
	}
}

bool FHearingFixtureHost::EvaluateRange(const FHearingTerrainGrid& Terrain, const std::size_t Begin,
	const std::span<FHearingPropagationResult> Output, FHearingEvaluationStats& Stats) const noexcept
{
	if (Listeners == nullptr || Hearing == nullptr || !Listeners->MatchesTerrain(Terrain) || Begin > Work.size()
		|| Output.size() > Work.size() - Begin)
	{
		return false;
	}
	Stats = {};
	for (std::size_t Index = 0; Index < Output.size(); ++Index)
	{
		const FHearingWork& Item = Work[Begin + Index];
		const FHearingSound& Sound = Sounds[Item.SoundIndex].Sound;
		const FHearingPosition& Listener = Listeners->GetListeners()[Item.ListenerIndex].Position;
		const FHearingTerrainCell Cell =
			bIsOptimized ? Listeners->GetTerrainCell(Item.ListenerIndex) : Terrain.Lookup(Listener);
		const FHearingPair Pair{Sound, Listener, Terrain.Sample(Cell, Sound.Source, Listener, bUseCertificate)};
		Output[Index] = bIsOptimized ? Hearing->EvaluateResolvedPair(Categories[Item.SoundIndex], Pair)
									 : Hearing->EvaluatePair(Pair);
		Stats.CategoryLookups += bIsOptimized ? 0U : 1U;
		Stats.TerrainLookups += bIsOptimized ? 0U : 1U;
		MeasureResult(Output[Index], Stats);
	}
	return true;
}

std::size_t FHearingFixtureHost::GetStoredBytes() const noexcept
{
	return sizeof(FHearingFixtureHost) + (Work.capacity() + WorkScratch.capacity()) * sizeof(FHearingWork)
		 + (Categories.capacity() + CategoryScratch.capacity()) * sizeof(FHearingCategoryRef);
}
} // namespace Nexus::Hearing::Tests
