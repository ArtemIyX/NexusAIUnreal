#pragma once

#include <cstdint>

namespace Nexus::ConditionVM::Tests
{
struct FConditionVMBenchmarkMeasurement
{
	double Nanoseconds = 0.0;
	std::uint64_t Checksum = 0;
};
}
