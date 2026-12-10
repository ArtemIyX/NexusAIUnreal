#pragma once

#include <cstdint>

namespace Nexus::Hearing
{
enum class EHearingReceptionStatus : std::uint8_t
{
	InvalidPropagation,
	NotArrived,
	InvalidSnapshot,
	MissingEnvironment,
	Masked,
	Heard,
};
}
