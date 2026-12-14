#pragma once

#include "HearingListenerKey.h"
#include "HearingSoundKey.h"

namespace Nexus::Hearing::Tests
{
struct FHearingWorkKey
{
	FHearingSoundKey Sound;
	FHearingListenerKey Listener;

	[[nodiscard]] std::strong_ordering operator<=>(const FHearingWorkKey&) const = default;
};
}
