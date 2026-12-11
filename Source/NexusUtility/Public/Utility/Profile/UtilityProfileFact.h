#pragma once

#include "Utility/Profile/UtilityFactSource.h"
#include "Utility/Profile/UtilityFactType.h"
#include "Utility/Profile/UtilityFactUnit.h"

namespace Nexus::Utility
{
struct FUtilityProfileFact
{
	std::uint32_t Id = 0;
	EUtilityFactType Type = EUtilityFactType::Float32;
	EUtilityFactUnit Unit = EUtilityFactUnit::Fraction;
	EUtilityFactSource Source = EUtilityFactSource::OwnBody;
	bool bIsSafety = false;
	bool bHasDefault = false;
	double Minimum = 0.0;
	double Maximum = 1.0;
	double DefaultValue = 0.0;

	[[nodiscard]] NEXUSUTILITY_API bool Accepts(double Value) const noexcept;
	[[nodiscard]] static NEXUSUTILITY_API bool FitsType(EUtilityFactType Type, double Value) noexcept;
};
}
