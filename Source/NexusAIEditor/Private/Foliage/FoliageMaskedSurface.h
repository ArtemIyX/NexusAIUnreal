#pragma once

#include "Containers/Array.h"

namespace Nexus::Foliage
{
struct FFoliageMaskedSurface
{
	TArray64<uint8> Bytes;
	int64 Width = 0;
	int64 Height = 0;
	int64 Channels = 1;
	double Coverage = 1.0;
	double Clip = 0.5;
};
}
