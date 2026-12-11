#include "BeliefStorage.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace Nexus::Beliefs
{
void FBeliefStorage::BuildAssociationGrid(const FBeliefState& Candidate) noexcept
{
	constexpr std::size_t MinimumBatch = 8;
	constexpr double MinimumSpanM = 0.01;
	AssociationGrid.bIsEnabled = false;
	if (Input.size() < MinimumBatch || Candidate.Slots.size() > FBeliefAssociationGrid::MaxSlots)
	{
		return;
	}
	double MinX = (std::numeric_limits<double>::max)();
	double MaxX = -MinX;
	double MaxSigma = 0.0;
	for (const FBeliefEvidence& Evidence : Input)
	{
		const FBeliefPosition* const Position = std::get_if<FBeliefPosition>(&Evidence.Estimate);
		if (Position != nullptr)
		{
			MinX = (std::min)(MinX, Position->MeanM.X);
			MaxX = (std::max)(MaxX, Position->MeanM.X);
			MaxSigma = (std::max)(MaxSigma, Position->SigmaM);
		}
	}
	if (MaxX - MinX < (std::max)(MinimumSpanM, 2.0 * Settings.Filter.TravelSigmas * MaxSigma))
	{
		return;
	}
	AssociationGrid.Bins.fill(0);
	AssociationGrid.Membership.fill(0);
	AssociationGrid.OriginX = MinX;
	AssociationGrid.BinsPerMetre = FBeliefAssociationGrid::BinCount / (MaxX - MinX);
	AssociationGrid.MaxMeasurementSigma = MaxSigma;
	AssociationGrid.FirstSample = Input.front().SampleUs;
	AssociationGrid.LastSample = Input.back().SampleUs;
	AssociationGrid.bIsEnabled = true;
	for (const FBeliefTrackRecord& Record : Candidate.Slots)
	{
		if (Record.Filtered.Handle.Generation != 0)
		{
			IndexAssociationTrack(Record);
		}
	}
}

std::size_t FBeliefStorage::AssociationBin(const double PositionX) const noexcept
{
	return static_cast<std::size_t>(std::clamp((PositionX - AssociationGrid.OriginX) * AssociationGrid.BinsPerMetre,
		0.0, static_cast<double>(FBeliefAssociationGrid::BinCount - 1)));
}

void FBeliefStorage::IndexAssociationTrack(const FBeliefTrackRecord& Record) noexcept
{
	if (!AssociationGrid.bIsEnabled)
	{
		return;
	}
	constexpr std::uint32_t AllBins = (std::uint32_t{1} << FBeliefAssociationGrid::BinCount) - 1;
	std::uint32_t Membership = AllBins;
	if (!Record.ParticleBlock)
	{
		const FBeliefTimeUs First = AssociationGrid.FirstSample;
		const FBeliefTimeUs Last = AssociationGrid.LastSample;
		const FBeliefTimeUs Filter = Record.FilterUs;
		const double NearX = PredictPosition(Record, (std::max)(Filter, First)).MeanM.X;
		const double FarX = PredictPosition(Record, (std::max)(Filter, Last)).MeanM.X;
		const FBeliefTimeUs EarlyAge = Filter > First ? Filter - First : First - Filter;
		const FBeliefTimeUs LateAge = Filter > Last ? Filter - Last : Last - Filter;
		const double Travel = Settings.Filter.MaxSpeedMps * Seconds((std::max)(EarlyAge, LateAge));
		const double Gate =
			Travel
			+ Settings.Filter.TravelSigmas * (Record.Filtered.Position.SigmaM + AssociationGrid.MaxMeasurementSigma);
		// Widen for rounding at bin boundaries. Exact gates still run for all surviving slots.
		constexpr double BoundaryPaddingM = 1.0e-5;
		const std::size_t Begin = AssociationBin((std::min)(NearX, FarX) - Gate - BoundaryPaddingM);
		const std::size_t End = AssociationBin((std::max)(NearX, FarX) + Gate + BoundaryPaddingM);
		Membership = (((std::uint32_t{1} << (End - Begin + 1)) - 1) << Begin);
	}
	const std::size_t Slot = Record.Filtered.Handle.Slot;
	const std::uint64_t Bit = std::uint64_t{1} << Slot;
	std::uint32_t Changed = Membership ^ AssociationGrid.Membership[Slot];
	AssociationGrid.Membership[Slot] = Membership;
	while (Changed != 0)
	{
		const std::size_t Bin = std::countr_zero(Changed);
		AssociationGrid.Bins[Bin] ^= Bit;
		Changed &= Changed - 1;
	}
}
}
