#pragma once

#include "Utility/Profile/UtilityProfileFact.h"

namespace Nexus::Utility
{
struct FUtilityFactSample
{
	std::uint32_t Id = 0;
	EUtilityFactType Type = EUtilityFactType::Float32;
	EUtilityFactSource Source = EUtilityFactSource::OwnBody;
	double Value = 0.0;
};
}
