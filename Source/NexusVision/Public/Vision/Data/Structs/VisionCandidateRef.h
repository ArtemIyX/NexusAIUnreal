#pragma once

#include "Vision/Data/Structs/VisionEntity.h"
#include "Vision/Data/Enums/VisionPrefilter.h"
#include <cstddef>

namespace Nexus::Vision
{
struct FVisionCandidateRef
{
	FVisionEntity Expected{};
	std::size_t TargetIndex = 0;
	EVisionPrefilter Prefilter = EVisionPrefilter::Unknown;
};
}
