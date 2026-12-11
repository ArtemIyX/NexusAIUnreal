#include "UtilityAssetCompiler.h"

#if WITH_EDITOR
namespace Nexus::Utility
{
FUtilityProfileError FUtilityAssetCompiler::CopyOptionInputs(
	const FNexusUtilityOption& Authored, FUtilityProfileOption& Out)
{
	for (const FNexusUtilityGateClause& Clause : Authored.GateClauses)
	{
		if (Clause.FactId <= 0)
		{
			return {EUtilityProfileStatus::InvalidGate, Out.Id};
		}
		Out.Clauses[Out.ClauseCount++] = {static_cast<std::uint32_t>(Clause.FactId),
			static_cast<EUtilityGateComparison>(Clause.Comparison), Clause.Operand};
	}
	for (const FNexusUtilityConsideration& Consideration : Authored.Considerations)
	{
		if (!BakeCurve(Consideration, Out.Considerations[Out.ConsiderationCount++]))
		{
			return {EUtilityProfileStatus::InvalidConsideration, Out.Id};
		}
	}
	return {};
}

bool FUtilityAssetCompiler::BakeCurve(const FNexusUtilityConsideration& Authored, FUtilityProfileConsideration& Out)
{
	if (Authored.FactId <= 0 || Authored.CurveShape > ENexusUtilityCurveShape::Custom)
	{
		return false;
	}
	const FRichCurve* Custom = nullptr;
	if (Authored.CurveShape == ENexusUtilityCurveShape::Custom)
	{
		Custom = Authored.Curve.GetRichCurveConst();
		if (!Custom || !IsCustomCurveValid(*Custom))
		{
			return false;
		}
	}

	Out.FactId = static_cast<std::uint32_t>(Authored.FactId);
	Out.Minimum = Authored.Minimum;
	Out.Maximum = Authored.Maximum;
	for (FUtilityIndex Index = 0; Index < Out.Samples.size(); ++Index)
	{
		const float Time = static_cast<float>(Index) / static_cast<float>(Out.Samples.size() - 1);
		float Sample = Time;
		if (Custom)
		{
			Sample = Custom->Eval(Time);
		}
		else if (Authored.CurveShape == ENexusUtilityCurveShape::Inverse)
		{
			Sample = 1.0F - Time;
		}
		if (!(Sample >= 0.0F && Sample <= 1.0F))
		{
			return false;
		}
		Out.Samples[Index] = Sample;
	}
	return true;
}

bool FUtilityAssetCompiler::IsCustomCurveValid(const FRichCurve& Curve)
{
	constexpr int32 MaxKeys = 256;
	const TArray<FRichCurveKey>& Keys = Curve.GetConstRefOfKeys();
	if (Keys.IsEmpty() || Keys.Num() > MaxKeys)
	{
		return false;
	}
	float PreviousTime = -1.0F;
	for (const FRichCurveKey& Key : Keys)
	{
		if (!(Key.Time >= 0.0F && Key.Time <= 1.0F && Key.Time > PreviousTime && Key.Value >= 0.0F && Key.Value <= 1.0F)
			|| !FMath::IsFinite(Key.ArriveTangent) || !FMath::IsFinite(Key.LeaveTangent)
			|| !FMath::IsFinite(Key.ArriveTangentWeight) || !FMath::IsFinite(Key.LeaveTangentWeight))
		{
			return false;
		}
		PreviousTime = Key.Time;
	}
	float MinValue = 0.0F;
	float MaxValue = 0.0F;
	Curve.GetValueRange(MinValue, MaxValue);
	return MinValue >= 0.0F && MaxValue <= 1.0F;
}
}
#endif
