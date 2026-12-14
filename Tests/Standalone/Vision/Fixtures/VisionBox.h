#pragma once

#include "Vision/Data/Structs/VisionEntity.h"
#include "Vision/Data/Structs/VisionVector.h"
#include "Vision/VisionTypes.h"

namespace Nexus::Vision::Tests
{
struct FVisionBox
{
	FVisionVector Minimum{};
	FVisionVector Maximum{};
	FVisionEntity Owner{};
	FVisionCollisionMask Category = 1;
};
}
