#pragma once

#include "HearingWorkKey.h"
#include "Hearing/Data/Structs/HearingReceptionResult.h"

namespace Nexus::Hearing::Tests
{
struct FHearingBenchmarkReceptionSignature
{
	FHearingWorkKey Key;
	FHearingTimeUs ArrivalUs = 0;
	FHearingTimeUs SampleUs = 0;
	FHearingReceptionResult Decision;

	[[nodiscard]] bool operator==(const FHearingBenchmarkReceptionSignature&) const = default;
};
}
