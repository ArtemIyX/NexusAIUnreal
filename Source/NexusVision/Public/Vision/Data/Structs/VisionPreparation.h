#pragma once
#include <cstddef>
namespace Nexus::Vision
{
// Exact owned storage and allocation count, excluding allocator metadata.
struct FVisionPreparation
{
	std::size_t ReservedBytes = 0, AllocationCount = 0, MaxObservations = 0, MaxTransitions = 0;
};
struct FVisionPortPreparation
{
	std::size_t ReservedBytes = 0, AllocationCount = 0;
};
} // namespace Nexus::Vision
