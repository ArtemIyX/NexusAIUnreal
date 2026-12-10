#pragma once

#include "HearingOwnedSound.h"

#include <span>

namespace Nexus::Hearing
{
class FHearing;
}

namespace Nexus::Hearing::Tests
{
class FHearingListenerSnapshot;

struct FHearingQueryRequest
{
	const FHearing& Hearing;
	const FHearingListenerSnapshot& Listeners;
	std::span<const FHearingOwnedSound> Sounds;
	bool bIsOptimized = false;
	bool bUseCertificate = false;
	bool bUseVectorRange = false;
};
}
