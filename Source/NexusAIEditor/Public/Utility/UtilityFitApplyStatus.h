#pragma once

#include "CoreTypes.h"

namespace Nexus::Utility
{
enum class EUtilityFitApplyStatus : uint8
{
	Applied,
	Stale,
	InvalidProposal,
	TransactionUnavailable,
	PublicationFailed,
};
}
