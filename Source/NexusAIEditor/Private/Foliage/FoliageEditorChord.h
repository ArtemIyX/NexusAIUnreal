#pragma once

#include "Math/Vector.h"

namespace Nexus::Foliage
{
struct FFoliageEditorChord
{
	FVector From = FVector::ZeroVector;
	FVector Delta = FVector::ZeroVector;
	double SplitCentimetres = 0.0;
};
}
