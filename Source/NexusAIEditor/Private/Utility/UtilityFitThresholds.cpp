#include "UtilityFitModel.h"
#include "Utility/UtilityFixtureResult.h"
#include <algorithm>
#include <bit>
#include <cmath>

namespace Nexus::Utility
{
bool FUtilityFitModel::BuildCutoffs(const FNexusUtilityDecisionFixture& Fixture, const FUtilityFixtureResult& Unit,
	const FUtilityFixtureResult& Minimum, const FUtilityFixtureResult& Maximum)
{
	if (Unit.Rows.Num() != Minimum.Rows.Num() || Unit.Rows.Num() != Maximum.Rows.Num()
		|| Unit.Rows.Num() > static_cast<int32>(Cutoffs.size()))
	{
		return false;
	}
	FirstRow = Unit.Rows.GetData();
	for (int32 Index = 0; Index < Unit.Rows.Num(); ++Index)
	{
		const FUtilityFixtureRow& Row = Unit.Rows[Index];
		if (Row.Input.Key != Minimum.Rows[Index].Input.Key || Row.Input.Key != Maximum.Rows[Index].Input.Key)
		{
			return false;
		}
		Cutoffs[Index] = ResolveCutoff(Fixture, Row, IsQualified(Minimum.Rows[Index]), IsQualified(Maximum.Rows[Index]));
		const FUtilityProfileOption& Option = *Source.FindOption(Row.Input.Key.OptionId);
		if (GetMinimum(Source, Option) == GetMaximum(Option) && IsQualified(Minimum.Rows[Index]))
		{
			Cutoffs[Index].FixedQualifiedScore = Minimum.Rows[Index].Evaluation.Scores->Adjusted;
		}
		if (IsCapped())
		{
			return false;
		}
	}
	return true;
}

bool FUtilityFitModel::IsQualified(const FUtilityFixtureRow& Row)
{
	return Row.Evaluation.Disposition == EUtilityCandidateDisposition::Qualified
		&& Row.Evaluation.Scores && Row.Evaluation.Scores->Adjusted > 0.0;
}

const FUtilityFitCutoff& FUtilityFitModel::GetCutoff(const FUtilityFixtureRow& Row) const
{
	return Cutoffs[&Row - FirstRow];
}

FUtilityFitCutoff FUtilityFitModel::ResolveCutoff(const FNexusUtilityDecisionFixture& Fixture, const FUtilityFixtureRow& Row,
	bool bQualifiesAtMin, bool bQualifiesAtMax)
{
	const FUtilityProfileOption& Option = *Source.FindOption(Row.Input.Key.OptionId);
	const float Min = GetMinimum(Source, Option);
	const float Max = GetMaximum(Option);
	if (!bQualifiesAtMax)
	{
		return {.LastSuppressed = Max, .bCanSuppress = true, .bIsAlwaysSuppressed = true};
	}
	if (bQualifiesAtMin)
	{
		return {.FirstQualified = Min, .bCanQualify = true};
	}

	const double Threshold = GetThreshold(Row);
	const bool bIsIncumbent = Row.Input.Key == ToKey(Fixture.Current)
		&& Row.Input.Target.Generation == static_cast<uint32>(Fixture.CurrentTargetGeneration);
	const double Inertia = 1.0 + (bIsIncumbent ? static_cast<double>(Option.Inertia) : 0.0);
	float FirstQualified = Max;
	if (Option.PersonalityFactId == 0)
	{
		// Invert the live score's ordered double multiplications over representable authored floats.
		FirstQualified = SearchCutoff(Row.Evaluation.Scores->Base, Inertia, Threshold, Min, Max);
	}
	else
	{
		// Runtime-probed endpoints are authoritative. Interior personality arithmetic is a fit model.
		const float Approximate = static_cast<float>(Threshold / GetCoefficient(Row));
		FirstQualified = std::clamp(Approximate, std::nextafter(Min, Max), Max);
	}
	return {FirstQualified, std::nextafter(FirstQualified, Min), true, true, false};
}

float FUtilityFitModel::SearchCutoff(double UnitBase, double Inertia, double Threshold, float Min, float Max)
{
	// Nonnegative IEEE float bit patterns are ordered by value.
	uint32 Low = std::bit_cast<uint32>(Min == 0.0F ? 0.0F : Min);
	uint32 High = std::bit_cast<uint32>(Max);
	while (High - Low > 1)
	{
		if (!Spend(1))
		{
			return Max;
		}
		const uint32 Mid = Low + (High - Low) / 2;
		const double Score = (UnitBase * static_cast<double>(std::bit_cast<float>(Mid))) * Inertia;
		if (Score > 0.0 && Score >= Threshold)
		{
			High = Mid;
		}
		else
		{
			Low = Mid;
		}
	}
	return std::bit_cast<float>(High);
}
}
