#include "AttentionPrepared.h"

#include "../AttentionInsights.h"

#include "AttentionRules.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Attention
{
bool FAttentionPrepared::Prepare(const FAttentionProfile& InProfile) noexcept
{
	if (!Categories.TryAssign(InProfile.Categories.begin(), InProfile.Categories.end()))
	{
		return false;
	}
	std::sort(Categories.begin(), Categories.end(), IsCategoryBefore);
	Profile = InProfile;
	Profile.Categories = Categories;
	return true;
}

std::size_t FAttentionPrepared::GetPreparedStorageBytes() const noexcept
{
	return RuntimeSupport::SharedAllocationSize<FAttentionPrepared>() + Categories.capacity() * sizeof(FAttentionCategory);
}

const FAttentionProfile& FAttentionPrepared::GetProfile() const noexcept
{
	return Profile;
}

const FAttentionCategory* FAttentionPrepared::FindCategory(const FAttentionCategoryId Id) const noexcept
{
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_LookupCategory);
	const RuntimeSupport::FBuffer<FAttentionCategory>::const_iterator Found =
		std::lower_bound(Categories.begin(), Categories.end(), Id, IsCategoryBeforeId);
	return Found != Categories.end() && Found->Id == Id ? &*Found : nullptr;
}

std::size_t FAttentionPrepared::GetCategorySlot(const FAttentionCategory& Category) const noexcept
{
	return static_cast<std::size_t>(&Category - Categories.data());
}

bool FAttentionPrepared::IsValidProfile(const FAttentionProfile& Candidate) noexcept
{
	using FRules = FAttentionRules;
	constexpr FAttentionTimeUs MaxRecoveryUs = (std::numeric_limits<FAttentionTimeUs>::max)() / FRules::MaxHabituation;
	return Candidate.Revision != 0 && !Candidate.Categories.empty() && Candidate.Categories.size() <= FRules::MaxCapacity &&
		   FRules::IsUnitFactor(Candidate.NoticeThreshold) && FRules::IsUnitFactor(Candidate.RelaxedOrientThreshold) &&
		   FRules::IsUnitFactor(Candidate.CombatOrientThreshold) && Candidate.NoticeThreshold <= Candidate.RelaxedOrientThreshold &&
		   Candidate.RelaxedOrientThreshold <= Candidate.CombatOrientThreshold && std::abs(Candidate.FocusConeCosine) <= 1.0 &&
		   FRules::IsUnitFactor(Candidate.FocusInsideBonus) && FRules::IsUnitFactor(Candidate.FocusOutsidePenalty) &&
		   Candidate.HabituationRecoveryUs != 0 && Candidate.HabituationRecoveryUs <= MaxRecoveryUs &&
		   IsValidLatency(Candidate.ReflexLatency) && IsValidLatency(Candidate.CognitiveLatency) &&
		   Candidate.NearInboxSlots <= FRules::MaxCapacity && Candidate.FarInboxSlots <= Candidate.NearInboxSlots &&
		   std::all_of(Candidate.Categories.begin(), Candidate.Categories.end(), IsValidCategory);
}

bool FAttentionPrepared::IsValidCategory(const FAttentionCategory& Category) noexcept
{
	using FRules = FAttentionRules;
	return Category.Id != 0 && FRules::IsUnitFactor(Category.Prior) && FRules::IsUnitFactor(Category.Onset) &&
		   IsValidCurve(Category.Snr, false) && IsValidCurve(Category.Proximity, true) && FRules::IsUnitFactor(Category.StartleThreshold) &&
		   Category.StartleDistanceMetres >= 0.0 && FRules::IsNumeric(Category.StartleDistanceMetres);
}

bool FAttentionPrepared::IsValidCurve(const FAttentionCurve& Curve, const bool bIsNonnegativeInput) noexcept
{
	using FRules = FAttentionRules;
	if (Curve.Count > Curve.Points.size() || !FRules::IsUnitFactor(Curve.MissingFactor))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Curve.Count; ++Index)
	{
		const FAttentionCurvePoint& Point = Curve.Points[Index];
		if (!FRules::IsNumeric(Point.Input) || !FRules::IsUnitFactor(Point.Factor) || (bIsNonnegativeInput && Point.Input < 0.0) ||
			(Index != 0 && Point.Input <= Curve.Points[Index - 1].Input))
		{
			return false;
		}
	}
	return true;
}

bool FAttentionPrepared::IsValidLatency(const FAttentionLatency& Latency) noexcept
{
	return Latency.MinUs <= Latency.MaxUs && Latency.MaxUs <= FAttentionRules::MaxDelayUs;
}

bool FAttentionPrepared::IsCategoryBefore(const FAttentionCategory& Left, const FAttentionCategory& Right) noexcept
{
	return Left.Id < Right.Id;
}

bool FAttentionPrepared::IsCategoryBeforeId(const FAttentionCategory& Left, const FAttentionCategoryId Id) noexcept
{
	return Left.Id < Id;
}
} // namespace Nexus::Attention
