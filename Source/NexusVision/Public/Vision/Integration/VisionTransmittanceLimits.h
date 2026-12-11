#pragma once

#include <cstddef>

namespace Nexus::Vision
{
struct FVisionTransmittanceLimits
{
	std::size_t MaxOutstandingBatches = 8;
	std::size_t MaxRaysPerBatch = 2048;
	std::size_t MaxReservedBytes = 2 * 1024 * 1024;
};
}
