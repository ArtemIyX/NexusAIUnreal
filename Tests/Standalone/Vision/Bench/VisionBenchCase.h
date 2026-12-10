#pragma once

#include <cstddef>

namespace Nexus::Vision::Tests
{
struct FVisionBenchCase
{
	const char* Name;
	std::size_t Observers;
	std::size_t Targets;
	std::size_t Near;
	std::size_t VisitCap;
	std::size_t RayCap;
	std::size_t Reserve;
	std::size_t Delay;
	std::size_t AdapterCapacity;
	bool bIsEngaged;
	bool bHasScene;
};
}
