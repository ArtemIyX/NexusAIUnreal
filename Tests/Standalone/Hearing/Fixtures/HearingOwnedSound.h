#pragma once

#include "HearingSoundKey.h"
#include "Hearing/Data/Structs/HearingSound.h"

namespace Nexus::Hearing::Tests
{
struct FHearingOwnedSound
{
	FHearingSoundKey Key;
	FHearingSound Sound;
};
}
