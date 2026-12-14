#pragma once

#include "HearingWorkKey.h"

namespace Nexus::Hearing::Tests
{
struct FHearingWork
{
	FHearingWorkKey Key;
	FHearingCount SoundIndex = 0;
	FHearingCount ListenerIndex = 0;
};
}
