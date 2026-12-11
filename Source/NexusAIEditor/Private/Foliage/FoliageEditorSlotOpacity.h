#pragma once

#include "UObject/NameTypes.h"

class UTexture2D;

namespace Nexus::Foliage
{
struct FFoliageEditorSlotOpacity
{
	FName ImportedSlot{};
	UTexture2D* Mask = nullptr; // Optional source mip 0, G8 intensity or BGRA8 alpha.
	double Coverage = 1.0;      // Opacity of a covered texel.
	double Clip = 0.5;
};
}
